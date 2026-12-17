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
#include "fastqueue/MPMCQueue.h"

namespace h7_task{

struct WorkTypeProperty;
struct WorkIdNode;

template<typename T>
using List = std::vector<T>;
template<typename T>
using SP = std::shared_ptr<T>;

template<typename T>
using AtomicRawPtr = h7::HRawAtomic2<std::atomic<T*>,T*>;

struct ContextData{
    std::shared_ptr<void> data;
};

struct alignas(64) TaskProperty{
    AtomicRawPtr<WorkTypeProperty> prop;
    AtomicRawPtr<WorkIdNode> curNode;
};

struct TaskData{
    typedef bool (*Func_CasState)(void*,int,int);

    std::shared_ptr<void> data;
    Func_CasState func_casState;
    //below is used internal
    SP<TaskProperty> tProp_;

    TaskData(){
        tProp_ = std::make_shared<TaskProperty>();
    }

    static inline TaskData make(std::shared_ptr<void> data, Func_CasState func){
        TaskData td;
        td.data = data;
        td.func_casState = func;
        return td;
    }
    bool casState(int oldV,int newV){
        return func_casState(data.get(), oldV, newV);
    }
};

typedef const ContextData& CContextData;
typedef const TaskData& CTaskData;
typedef TaskData& RefTaskData;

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
    kQueueType_ARRAY,
    kQueueType_MPMC,
};

class TaskExecutor{
public:
    virtual ~TaskExecutor(){}

    virtual void execute(ContextData context, RefTaskData item) = 0;
};


struct WorkTypeProperty{
    int workId {-1};                //required. also indicate the task-priority(DESC)
    int workType {kWorkType_NONE};
    int queueType {kQueueType_NONE};
    int maxQueueLen {1024};
    //the start state of this work, eg: IN_QUEUE, PROCESSING,DONE.
    //    startState = IN_QUEUE, PROCESSING = IN_QUEUE + 1, DONE = PROCESSING + 1
    int startState {-1};
    std::shared_ptr<TaskExecutor> executor;
    List<int> possibleNextWorkIds;
};

struct WorkFlowConfig{
    ContextData ctxData;
    List<WorkTypeProperty> workFlows;
    List<List<int>> groups; //every element used by a thread.
};

//TODO impl
class TaskQueueDelegate_Ctx;
class TaskQueueDelegate{
public:
    using OwnerQueue = h7::HAtomicObject<TaskData>;
    using LinkQueue = h7::ReadWriteLinkList<TaskData>;
    using ArrayQueue = h7::ReadWriteVector<TaskData>;
    using MPMCQueue = h7::MPMCQueue<TaskData>;

    TaskQueueDelegate();
    ~TaskQueueDelegate();

    void init(const WorkTypeProperty& p);

    void push(CTaskData sd);
    bool poll(RefTaskData out);
    void copyAndClear(List<TaskData>& out);

    bool execute(CContextData context);
private:
    TaskQueueDelegate(TaskQueueDelegate&) = delete;
    TaskQueueDelegate(const TaskQueueDelegate&) = delete;
    TaskQueueDelegate& operator=(TaskQueueDelegate&) = delete;
    TaskQueueDelegate& operator=(const TaskQueueDelegate&) = delete;
private:
    TaskQueueDelegate_Ctx* m_impl {nullptr};
};

namespace detail {
struct IConditionNode{
    virtual ~IConditionNode(){}

    virtual WorkIdNode* nextNode() = 0;
    virtual void setCaseId(int ) = 0;
};
}
struct WorkIdNode{
    int workId {-1};
    std::shared_ptr<detail::IConditionNode> condition;

    WorkIdNode* nextNode(){
        return condition ? condition->nextNode() : nullptr;
    }
    void setCaseId(int v){
        if(condition){
            condition->setCaseId(v);
        }
    }
};

class TaskQueueManager{
public:
    TaskQueueManager(WorkFlowConfig*);

    //must in one thread.
    int bindGroup(const List<int>& workIds){
        int id = m_id++;
        m_groups[id] = getQueueDelegate(workIds);
        return id;
    }
    void pushTask(CTaskData sd){
        pushTask(m_firstWorkId, sd);
    }
    void pushTask(int workId,CTaskData sd){
        m_queueMap.at(workId)->push(sd);
    }
    bool execute(int work_id, CContextData context){
        return m_queueMap.at(work_id)->execute(context);
    }
    bool executeGroup(int group_id, CContextData context){
        auto vec = m_groups.at(group_id);
        for(auto& del: vec){
            if(del->execute(context)){
                return true;
            }
        }
        return false;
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
    void copyAndClear(int workId, List<TaskData>& out){
        m_queueMap.at(workId)->copyAndClear(out);
    }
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
    WorkFlowConfig* m_wfc {nullptr};
    std::map<int,std::unique_ptr<TaskQueueDelegate>> m_queueMap;
    std::map<int,List<TaskQueueDelegate*>> m_groups;
    std::map<int,std::unique_ptr<WorkIdNode>> m_workIdNodeMap;
    int m_id {0};
    int m_firstWorkId {-1};
};

struct TaskWorker: public h7::AsyncTask<TaskData>{

    ContextData ctxData;
    TaskQueueManager* tqm;
    List<int> workIds;
    int group_id; //be friend of feature/mfAi

    TaskWorker(CContextData data, TaskQueueManager* tqm,
               int group_id, const List<int>& workIds)
        :h7::AsyncTask<TaskData>(false){
        //
        this->tqm = tqm;
        this->group_id = group_id;
        this->ctxData = data;
        this->workIds = workIds;
    }
protected:
    bool pollTask(TaskData& t) final{
        return tqm->pollTask(group_id, t);
    }
    void handleMsg(TaskData& t)final{
        //tast_state, next_workId
        t.tProp_->curNode.load()
        t.tProp_->executor->execute(ctxData, t);
    }
};

//auto
class WorkerGroup{
public:
    WorkerGroup(const WorkFlowConfig& wf):m_config(wf){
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
        for(int i = 0 ;i < (int)m_groupIds.size() ; ++i){
            auto exe = std::make_shared<TaskWorker>(m_config.ctxData, m_tqm.get(),
                                                    m_groupIds[i], m_config.groups[i]);
            exe->startTask0("TaskWorker__" + std::to_string(i));
            m_workers.push_back(exe);
        }
    }
    void stop(){
        for(auto& h: m_workers){
            h->stopTask0();
        }
        m_workers.clear();
    }

private:
    WorkFlowConfig m_config;
    std::unique_ptr<TaskQueueManager> m_tqm;
    List<int> m_groupIds;
    List<std::shared_ptr<TaskWorker>> m_workers;
};

}
