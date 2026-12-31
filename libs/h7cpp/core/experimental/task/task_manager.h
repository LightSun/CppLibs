#pragma once

#include <functional>
#include <memory>
#include <string>
#include <map>
#include <unordered_map>
#include <vector>
#include <mutex>
#include <atomic>
#include <future>
#include "utils/ReadWriteMap.h"
#include "utils/ReadWriteLinkList.h"
#include "utils/ReadWriteVector.h"
#include "utils/HAtomic.h"
#include "utils/AsyncTask.h"
#include "utils/CountDownLatch.h"
#include "fastqueue/MPMCQueue.h"

#define H7_ALIGN_LINE_SIZE 64

//work_thread: pull task from group-work-ids. has priority
//task: state, prop, workGraph
namespace h7_task{

static constexpr int TASK_STATE_NONE = -1;
static constexpr int TASK_STATE_INVALID = -2;
//indicate the task execute result ok, but should not continue next.
static constexpr int EXEC_NORMAL_END = -10000;
//indicate the work node no need do next.
static constexpr int WORK_ID_NO_NEXT = -10000;

struct WorkTypeProperty;
struct WorkIdNode;
struct ContextData;
struct TaskData;
class WorkerGroup;

template<typename T>
using List = std::vector<T>;
template<typename T>
using SP = std::shared_ptr<T>;

template<typename T>
using AtomicPtr = h7::HAtomic2Ptr<T>;

typedef const ContextData& CContextData;
typedef std::shared_ptr<TaskData> SpTaskData;
typedef std::shared_ptr<TaskData>& RefTaskData;

//mf: can't concurrent.
enum{
    kWorkType_NONE = -1,
    kWorkType_NORMAL,
    kWorkType_MF,       //no need AI
    kWorkType_MF_AI,    //should only one work-group has it.
    kWorkType_ONE_SHOT, //often need AI
};

enum QueueType{
    kQueueType_NONE = -1,
    kQueueType_OWNER,
    kQueueType_LINKLIST_FIFO,
    kQueueType_LINKLIST_LIFO,
    kQueueType_ARRAY_FIFO,
    kQueueType_ARRAY_LIFO,
    kQueueType_MPMC,
};

struct ContextData{
    std::shared_ptr<void> data;
};

struct TimeRecord {
    int workId {-1};
    long long start_ts {0};
    long long end_ts {0};
};

struct TaskColdData {
    std::map<int, std::unique_ptr<WorkIdNode>> workIdNodeMap;
    std::vector<TimeRecord> workRecords;
    TaskColdData() { workRecords.reserve(8); }
};

struct TaskData{
    std::shared_ptr<void> data;
    //indicate may need mf or not.
    bool mayHasMultiFrame {true};
    //the funtion used to get uid for data.
    std::function<long long(void*)> func_getUId;
    //
    std::unique_ptr<TaskColdData> coldData;

    struct alignas(H7_ALIGN_LINE_SIZE) AtomicState {
        AtomicPtr<WorkIdNode> curNode {nullptr};
        AtomicPtr<WorkTypeProperty> prop {nullptr};
        h7::HAtomic2Int state {TASK_STATE_NONE};

        // help for cache-line
        char padding[H7_ALIGN_LINE_SIZE - (sizeof(AtomicPtr<WorkIdNode>) +
                                        sizeof(AtomicPtr<WorkTypeProperty>) +
                                        sizeof(h7::HAtomic2Int)) % H7_ALIGN_LINE_SIZE];
        inline void setStateInQueue();
        inline bool setStateProcessing();
        inline bool setStateDone();
        inline void setTaskStateToInvalid();
    } atomicState;

    TaskData(){
        coldData = std::make_unique<TaskColdData>();
    }
    void setWorkTypeProperty(WorkTypeProperty* p){
        atomicState.prop = p;
    }
    long long getOrderUid()const{
        return func_getUId(data.get());
    }
    void setTaskStateToInvalid(){
        atomicState.setTaskStateToInvalid();
    }
    int getTaskState(){
        return atomicState.state.get();
    }
};

class TaskExecutor{
public:
    virtual ~TaskExecutor(){}

    //return workId. if >= 0 means used to WorkIdNode set state.
    //which is indicate next workNode.
    virtual int execute(ContextData context, RefTaskData item) = 0;
};

struct WorkTypeProperty{
    int workId {-1};                //required. also indicate the task-priority(DESC)
    int workType {kWorkType_NONE};
    int queueType {kQueueType_NONE};
    int maxQueueLen {128};
    //the start state of this work, eg: IN_QUEUE, PROCESSING,DONE.
    //    startState = IN_QUEUE, PROCESSING = IN_QUEUE + 1, DONE = PROCESSING + 1
    int startState {-1};
    //-1 means is not MF. 1 mf -> multi sort-buffer, 1 sort-buffer -> multi tasks.
    int multiFrameWorkId {-1};
    //the work executor, may be mf.
    std::shared_ptr<TaskExecutor> executor;
    List<int> possibleNextWorkIds {WORK_ID_NO_NEXT};
};

struct WorkFlowConfig{
    ContextData ctxData;
    List<WorkTypeProperty> workFlows;
    //every element used by a thread. 1 group -> multi workIds
    List<List<int>> groups;
    //every element used by a thread. 1 group -> multi mfWorkId
    List<List<int>> mfGroups;
    //often set based on concurrent threads.
    int sortBufferCacheCnt {64};
    //indicate need QueueHandler or not.
    bool needQueryQueue {true};
};

class ITaskQueueDelegate{
public:
    virtual ~ITaskQueueDelegate(){}

    virtual void init(const WorkTypeProperty& p) = 0;

    virtual void push(SpTaskData sd) = 0;
    virtual bool poll(RefTaskData out) = 0;
    virtual void copyAndClear(List<SpTaskData>& out) = 0;
    //only clone instance, no deep copy.
    virtual std::shared_ptr<ITaskQueueDelegate> copyIns() = 0;

protected:
    WorkTypeProperty m_wp;

private:
    friend class TaskQueueDelegate;
};

class TaskQueueDelegate{
public:
    using OwnerQueue = h7::HAtomicObject<TaskData>;
    using LinkQueue = h7::ReadWriteLinkList<SpTaskData>;
    using ArrayQueue = h7::ReadWriteVector<SpTaskData>;
    using MPMCQueue = h7::MPMCQueue<SpTaskData>;

    TaskQueueDelegate(){}

    bool init(const WorkTypeProperty& p);

    void push(SpTaskData sd){
        if(m_impl){
            sd->setWorkTypeProperty(&m_impl->m_wp);
            sd->atomicState.setStateInQueue();
            m_impl->push(sd);
        }
    }
    bool poll(RefTaskData out){
        return m_impl ? m_impl->poll(out) : false;
    }
    void copyAndClear(List<SpTaskData>& out){
        if(m_impl){
            m_impl->copyAndClear(out);
        }
    }
    static void registerQueueDelegate(int qType, std::shared_ptr<ITaskQueueDelegate> ins);

private:
    TaskQueueDelegate(TaskQueueDelegate&) = delete;
    TaskQueueDelegate(const TaskQueueDelegate&) = delete;
    TaskQueueDelegate& operator=(TaskQueueDelegate&) = delete;
    TaskQueueDelegate& operator=(const TaskQueueDelegate&) = delete;
private:
    std::shared_ptr<ITaskQueueDelegate> m_impl;
};

namespace detail {
struct IConditionNode{
    virtual ~IConditionNode(){}

    virtual WorkIdNode* nextNode() = 0;
    virtual void setCaseId(int ) = 0;
    virtual int getFirstValidMFWorkId() const = 0;
    virtual const List<WorkIdNode*> getDirectMaybeNodes() const = 0;
};
}
struct WorkIdNode{
    int workId {-1};
    int mfWorkId {-1};
    std::shared_ptr<detail::IConditionNode> condition;

    WorkIdNode* nextNode(){
        return condition ? condition->nextNode() : nullptr;
    }
    void setCaseId(int v){
        if(condition){
            condition->setCaseId(v);
        }
    }
    int getFirstValidMFWorkId()const{
        if(mfWorkId >= 0) return mfWorkId;
        return condition ? condition->getFirstValidMFWorkId() : -1;
    }
    const List<WorkIdNode*> getDirectMaybeNodes() const{
        return condition ? condition->getDirectMaybeNodes() : List<WorkIdNode*>{};
    }
};

class TaskQueueManager{
public:
    TaskQueueManager(WorkerGroup*, WorkFlowConfig*, std::shared_ptr<h7::HAtomic2Bool>);

    //must in one thread.
    int bindGroup(const List<int>& workIds){
        int id = m_id++;
        m_groups[id] = getQueueDelegate(workIds);
        return id;
    }
    void startMultiFrameWorkers();
    void stopMultiFrameWorkers();

    void pushTask(SpTaskData sd){
        pushTask(m_firstWorkId, sd);
    }
    inline void pushTask(int workId, SpTaskData sd);
    inline void onTaskEnd(SpTaskData data);
    //TODO latter opt
    void createWorkGraph(std::map<int,std::unique_ptr<WorkIdNode>>& out);
public:
    //------------------
    bool pollTask(int group_id, RefTaskData item){
        auto vec = m_groups.at(group_id);
        for(auto& del: vec){
            if(del->poll(item)){
                return true;
            }
        }
        return false;
    }
    bool pollTask(RefTaskData item){
        for(auto& [k,v]: m_queueMap){
            if(v->poll(item)){
                return true;
            }
        }
        return false;
    }
    void copyAndClear(int workId, List<SpTaskData>& out){
        m_queueMap.at(workId)->copyAndClear(out);
    }
    void copyAndClearForMF(int mf_workId, List<SpTaskData>& out){
        m_mfQueueMap.at(mf_workId)->copyAndClear(out);
    }
    void prepareMFWorkContext(int mf_workId, SpTaskData data);
    void addOrderUid(int mf_workId, SpTaskData data);
    void removeOrderUid(int mf_workId, SpTaskData data);
private:
    List<TaskQueueDelegate*> getQueueDelegate(const List<int>& workIds){
        List<TaskQueueDelegate*> list;
        for(auto& id: workIds){
            auto it = m_queueMap.find(id);
            if(it != m_queueMap.end()){
                list.push_back(it->second.get());
            }else{
                fprintf(stderr, "getQueueDelegate >>can't find work_id = %d\n", id);
                abort();
            }
        }
        return list;
    }

private:
    //prepare, addOrderTs...
    class MultiFrameWorker;
    WorkerGroup* m_wg {nullptr};
    WorkFlowConfig* m_wfc {nullptr};
    std::map<int,TaskQueueDelegate*> m_mfQueueMap;               //key is mf-workId
    std::map<int,std::unique_ptr<TaskQueueDelegate>> m_queueMap; //key is workId
    std::map<int,List<TaskQueueDelegate*>> m_groups;             //key is group_id
    std::map<int,MultiFrameWorker*> m_mfWorkerMap;
    List<std::shared_ptr<MultiFrameWorker>> m_mfWorkers;
    //
    std::shared_ptr<h7::HAtomic2Bool> m_reqStop;
    std::shared_ptr<h7::CountDownLatch> m_cdt_mf;
    int m_id {0};
    int m_firstWorkId {-1};
};
struct WrappedTaskData{
    SpTaskData data;
    int workId {-1};
};
struct QueueHandler: public h7::BaseAsyncTask<WrappedTaskData>{

    WorkerGroup* m_wg {nullptr};
    QueueHandler(WorkerGroup* wg):h7::BaseAsyncTask<WrappedTaskData>(true){
        this->m_wg = wg;
    }
protected:
    void handleMsg(WrappedTaskData& t)final;
};
struct TaskWorker: public h7::AsyncTask<SpTaskData>{

    ContextData ctxData;
    TaskQueueManager* tqm;
    int group_id; //may be friend of feature/mfAi

    TaskWorker(CContextData data, TaskQueueManager* tqm, int group_id)
        :h7::AsyncTask<SpTaskData>(false){
        //
        this->tqm = tqm;
        this->group_id = group_id;
        this->ctxData = data;
    }
protected:
    bool pollTask(RefTaskData t) final{
        return tqm->pollTask(group_id, t);
    }
    void handleMsg(RefTaskData t)final;
};

struct ResponseSender: public h7::BaseAsyncTask<SpTaskData>{

    std::function<void(SpTaskData)> m_dataCallback;

    ResponseSender():h7::BaseAsyncTask<SpTaskData>(true){
    }
    bool isValid()const{
        return m_dataCallback != nullptr;
    }
protected:
    void handleMsg(SpTaskData& t)final{
        if(m_dataCallback){
            m_dataCallback(t);
        }else{
            fprintf(stderr, "ResponseSender >> callback not set.\n");
        }
    }
};

//auto
class WorkerGroup: public std::enable_shared_from_this<WorkerGroup>{
public:
    using PtrType = std::shared_ptr<WorkerGroup>;

    //disable copy and move
    WorkerGroup(const WorkerGroup&) = delete;
    WorkerGroup& operator=(const WorkerGroup&) = delete;
    //-------------

    WorkerGroup(const WorkFlowConfig& wf);

    static inline PtrType make(const WorkFlowConfig& wf){
        return std::make_shared<WorkerGroup>(wf);
    }
    void setDataCallback(std::function<void(SpTaskData)> dcb){
        m_resSender->m_dataCallback = dcb;
    }
    bool isStopped(){
        return m_reqStop->getValue();
    }
    void start(){
        if(m_started.cas(false, true)){
            m_tqm->startMultiFrameWorkers();
            for(int i = 0 ;i < (int)m_groupIds.size() ; ++i){
                auto exe = std::make_shared<TaskWorker>(m_config.ctxData, m_tqm.get(),
                                                        m_groupIds[i]);
                exe->startTask0("TaskWorker__" + std::to_string(i));
                m_workers.push_back(exe);
            }
        }
    }
    void stop(){
        if(m_reqStop->cas(false, true)){
            for(auto& h: m_workers){
                h->stopTask0();
            }
            m_workers.clear();
            m_tqm->stopMultiFrameWorkers();
        }
    }
    void stopAsync(){
        auto sp = shared_from_this();
        std::thread thd([sp](){
            sp->stop();
        });
        thd.detach();
    }
    void addTask(int workId, SpTaskData sd){
        if(m_config.needQueryQueue){
            WrappedTaskData wt; wt.workId = workId; wt.data = sd;
            m_queryHandler->addTask0(wt);
        }else{
            m_tqm->pushTask(workId, sd);
        }
    }
    void pushResponse(SpTaskData sd){
        m_resSender->addTask0(sd);
    }
private:
    void addTaskDirect(int workId, SpTaskData sd){
        m_tqm->pushTask(workId, sd);
    }

private:
    friend struct QueueHandler;
    WorkFlowConfig m_config;
    std::unique_ptr<TaskQueueManager> m_tqm;
    std::unique_ptr<QueueHandler> m_queryHandler;
    std::unique_ptr<ResponseSender> m_resSender;
    //group id: TaskWorker used to pull task by priority.
    List<int> m_groupIds;
    List<std::shared_ptr<TaskWorker>> m_workers;
    std::shared_ptr<h7::HAtomic2Bool> m_reqStop;
    h7::HAtomic2Bool m_started {false};
};

//------------------------
//------- impl -----------
//------------------------
void TaskData::AtomicState::setStateInQueue(){
    state.setValue(prop.get()->startState);
}
bool TaskData::AtomicState::setStateProcessing(){
    return state.cas(prop.get()->startState, prop.get()->startState + 1);
}
bool TaskData::AtomicState::setStateDone(){
    return state.cas(prop.get()->startState + 1, prop.get()->startState + 2);
}
void TaskData::AtomicState::setTaskStateToInvalid(){
    state.setValue(TASK_STATE_INVALID);
}
void TaskQueueManager::pushTask(int workId, SpTaskData sd){
    if(workId == -1){
        workId = m_firstWorkId;
    }
    if(sd->atomicState.curNode == nullptr){
        createWorkGraph(sd->coldData->workIdNodeMap);
        auto curNode = sd->coldData->workIdNodeMap.at(workId).get();
        sd->atomicState.curNode = curNode;
        if(sd->mayHasMultiFrame){
            auto mfId = curNode->getFirstValidMFWorkId();
            if(mfId >= 0){
                prepareMFWorkContext(mfId, sd);
            }
        }
    }
    m_queueMap.at(workId)->push(sd);
}
void TaskQueueManager::onTaskEnd(SpTaskData data){
    m_wg->pushResponse(data);
}
}
