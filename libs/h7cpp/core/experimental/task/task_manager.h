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

struct WorkTypeProperty;
struct WorkIdNode;

template<typename T>
using List = std::vector<T>;
template<typename T>
using SP = std::shared_ptr<T>;

template<typename T>
using AtomicPtr = h7::HAtomic2Ptr<T>;

struct ContextData{
    std::shared_ptr<void> data;
};

struct TaskProperty{
    // workIdNodeMap only need set once
    std::map<int,std::unique_ptr<WorkIdNode>> workIdNodeMap;
    alignas(H7_ALIGN_LINE_SIZE) AtomicPtr<WorkIdNode> curNode;
    AtomicPtr<WorkTypeProperty> prop;
    h7::HAtomicInt state;

    inline void setStateInQueue();
    inline bool setStateProcessing();
    inline bool setStateDone();
    inline void setTaskStateToInvalid();
};

struct TaskData{
    std::shared_ptr<void> data;
    //the funtion used to get uid for data.
    std::function<long long(void*)> func_getUId;
    //below is used internal
    TaskProperty taskProp;

    long long getOrderUid()const{
        return func_getUId(data.get());
    }
    void setTaskStateToInvalid(){
        taskProp.setTaskStateToInvalid();
    }
    int getTaskState(){
        return taskProp.state.get();
    }
};

typedef const ContextData& CContextData;
typedef std::shared_ptr<TaskData> SpTaskData;
typedef std::shared_ptr<TaskData>& RefTaskData;

//mf: can't concurrent.
enum{
    kWorkType_NONE = -1,
    kWorkType_NORMAL,
    kWorkType_MF,       //no need AI
    kWorkType_MF_AI,
    kWorkType_ONE_SHOT, //often need AI
};

enum QueueType{
    kQueueType_NONE = -1,
    kQueueType_OWNER,
    kQueueType_LINKLIST,
    //kQueueType_ARRAY,
    kQueueType_MPMC,
};

class TaskExecutor{
public:
    virtual ~TaskExecutor(){}

    //return. if >= 0 means used to WorkIdNode set state.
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
    std::shared_ptr<TaskExecutor> executor;
    List<int> possibleNextWorkIds;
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
};

class ITaskQueueDelegate{
public:
    virtual ~ITaskQueueDelegate(){}

    virtual void init(const WorkTypeProperty& p) = 0;

    virtual void push(SpTaskData sd) = 0;
    virtual bool poll(RefTaskData out) = 0;
    virtual void copyAndClear(List<SpTaskData>& out) = 0;
    //
    virtual std::shared_ptr<ITaskQueueDelegate> copyIns() = 0;
};

class TaskQueueDelegate{
public:
    using OwnerQueue = h7::HAtomicObject<TaskData>;
    using LinkQueue = h7::ReadWriteLinkList<SpTaskData>;
    //using ArrayQueue = h7::ReadWriteVector<SpTaskData>;
    using MPMCQueue = h7::MPMCQueue<SpTaskData>;

    bool init(const WorkTypeProperty& p);

    void push(SpTaskData sd){
        if(m_impl){
            sd->taskProp.setStateInQueue();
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
    virtual bool nextMayHasMultiFrame()const = 0;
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
    bool nextMayHasMultiFrame()const{
        return mfWorkId >= 0 || condition->nextMayHasMultiFrame();
    }
};

class TaskQueueManager{
public:
    TaskQueueManager(WorkFlowConfig*, std::shared_ptr<h7::HAtomic2Bool>);

    //must in one thread.
    int bindGroup(const List<int>& workIds){
        int id = m_id++;
        m_groups[id] = getQueueDelegate(workIds);
        return id;
    }
    void startMultiFrameWorkers();
    void stopMultiFrameWorkers();

    void pushTask(SpTaskData sd, bool mayHasMultiFrame){
        pushTask(m_firstWorkId, sd, true, mayHasMultiFrame);
    }
    void pushTask(int workId, SpTaskData sd, bool firstTime,
                  bool mayHasMultiFrame){
        if(firstTime){
            createWorkGraph(sd->taskProp.workIdNodeMap);
            auto curNode = sd->taskProp.workIdNodeMap.at(m_firstWorkId).get();
            sd->taskProp.curNode = curNode;
            if(mayHasMultiFrame && curNode->nextMayHasMultiFrame()){
                prepareMFWorkContext(curNode->mfWorkId, sd);
            }
        }
        m_queueMap.at(workId)->push(sd);
    }
    //TODO latter opt
    void createWorkGraph(std::map<int,std::unique_ptr<WorkIdNode>>& out);
    void onTaskEnd(SpTaskData dat){
        //TODO
    }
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
    WorkFlowConfig* m_wfc {nullptr};
    std::map<int,TaskQueueDelegate*> m_mfQueueMap;               //key is mf-workId
    std::map<int,std::unique_ptr<TaskQueueDelegate>> m_queueMap; //key is workId
    std::map<int,List<TaskQueueDelegate*>> m_groups;             //key is group_id
    std::map<int,MultiFrameWorker*> m_mfWorkerMap;
    List<std::shared_ptr<MultiFrameWorker>> m_mfWorkers;
    std::shared_ptr<h7::HAtomic2Bool> m_reqStop;
    std::shared_ptr<h7::CountDownLatch> m_cdt;
    int m_id {0};
    int m_firstWorkId {-1};
};

struct TaskWorker: public h7::AsyncTask<SpTaskData>{

    ContextData ctxData;
    TaskQueueManager* tqm;
    List<int> workIds;
    int group_id; //may be friend of feature/mfAi

    TaskWorker(CContextData data, TaskQueueManager* tqm,
               int group_id, const List<int>& workIds)
        :h7::AsyncTask<SpTaskData>(false){
        //
        this->tqm = tqm;
        this->group_id = group_id;
        this->ctxData = data;
        this->workIds = workIds;
    }
protected:
    bool pollTask(RefTaskData t) final{
        return tqm->pollTask(group_id, t);
    }
    void handleMsg(RefTaskData t)final;
};

//auto
class WorkerGroup{
public:
    WorkerGroup(const WorkFlowConfig& wf):m_config(wf){
        m_reqStop = std::make_shared<h7::HAtomic2Bool>(false);
        m_tqm = std::make_unique<TaskQueueManager>(&m_config);
        for(auto& l: wf.groups){
            //new work_ids for bind-group, as some task priority is high.
            auto copyIds = l;
            //DESC
            std::sort(copyIds.begin(), copyIds.end(), std::greater<int>());
            m_groupIds.push_back(m_tqm->bindGroup(copyIds));
        }
    }
    void start(){
        if(m_started.cas(false, true)){
            m_tqm->startMultiFrameWorkers();
            for(int i = 0 ;i < (int)m_groupIds.size() ; ++i){
                auto exe = std::make_shared<TaskWorker>(m_config.ctxData, m_tqm.get(),
                                                        m_groupIds[i], m_config.groups[i]);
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

private:
    WorkFlowConfig m_config;
    std::unique_ptr<TaskQueueManager> m_tqm;
    List<int> m_groupIds;
    List<std::shared_ptr<TaskWorker>> m_workers;
    std::shared_ptr<h7::HAtomic2Bool> m_reqStop;
    h7::HAtomic2Bool m_started {false};
};

//------------------------
//------- impl -----------
//------------------------
void TaskProperty::setStateInQueue(){
    state.setValue(prop.get()->startState);
}
bool TaskProperty::setStateProcessing(){
    return state.cas(prop.get()->startState, prop.get()->startState + 1);
}
bool TaskProperty::setStateDone(){
    return state.cas(prop.get()->startState + 1, prop.get()->startState + 2);
}
void TaskProperty::setTaskStateToInvalid(){
    state.setValue(-1);
}

void TaskWorker::handleMsg(RefTaskData t){
    //tast_state, next_workId
    auto& tp = t->taskProp;
    if(tp.setStateProcessing()){
        auto curNode = tp.curNode.getValue();
        //MED_ASSERT(curNode)

        {//check next is mf or not
            auto next = curNode->nextNode();
            if(next->mfWorkId >= 0){
                tqm->addOrderUid(next->mfWorkId, t);
            }
        }
        auto caseState = tp.prop.get()->executor->execute(ctxData, t);
        if(tp.setStateDone()){
            //if caseState < 0, return default for nextNode().
            if(caseState >= 0){
                curNode->setCaseId(caseState);
            }
            auto next = curNode->nextNode();
            if(next != nullptr){
                tp.curNode.setValue(next);
                tqm->pushTask(next->workId, t, false, true);
            }else{
                tqm->onTaskEnd(t);
            }
        }else{
            //may be cancel by MF?
        }
    }
}
}
