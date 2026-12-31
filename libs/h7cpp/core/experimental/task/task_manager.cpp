#include <iostream>
#include "core/experimental/task/task_manager.h"
#include "utils/FixedMap.h"
#include "utils/_time.h"
#include "utils/collections.h"

#define LOGE(fmt, ...) fprintf(stderr,fmt, ##__VA_ARGS__)
#define LOGI(fmt, ...) printf(fmt, ##__VA_ARGS__)
#define LOGW(fmt, ...) fprintf(stderr, fmt, ##__VA_ARGS__)

namespace h7_task {

class TaskQueueDelegate_Owner: public ITaskQueueDelegate{
public:
    void init(const WorkTypeProperty& p)final{
        m_wp = p;
    }
    void push(SpTaskData sd)final{
        m_queue.set(sd);
    }
    bool poll(RefTaskData out)final{
        out = m_queue.exchange(SpTaskData());
        if(out){
            return true;
        }
        return false;
    }
    void copyAndClear(List<SpTaskData>& out)final{
        SpTaskData ele;
        if(poll(ele)){
            out.push_back(ele);
        }
    }
    std::shared_ptr<ITaskQueueDelegate> copyIns()final{
        return std::make_shared<TaskQueueDelegate_Owner>();
    }
private:
    TaskQueueDelegate::OwnerQueue m_queue;
};

class TaskQueueDelegate_Link_LIFO: public ITaskQueueDelegate{
public:
    using Queue = TaskQueueDelegate::LinkQueue;

    void init(const WorkTypeProperty& p)final{
        m_wp = p;
        m_queue = std::make_unique<Queue>(p.maxQueueLen);
    }
    void push(SpTaskData sd)final{
        m_queue->push(sd);
    }
    bool poll(RefTaskData out)final{
        if(m_queue->poll(out)){
            return true;
        }
        return false;
    }
    void copyAndClear(List<SpTaskData>& out)final{
        m_queue->drainTo(out);
    }
    std::shared_ptr<ITaskQueueDelegate> copyIns()final{
        return std::make_shared<TaskQueueDelegate_Link_LIFO>();
    }
private:
    std::unique_ptr<Queue> m_queue;
};

class TaskQueueDelegate_Link_FIFO: public ITaskQueueDelegate{
public:
    using Queue = TaskQueueDelegate::LinkQueue;

    void init(const WorkTypeProperty& p)final{
        m_wp = p;
        m_queue = std::make_unique<Queue>(p.maxQueueLen);
    }
    void push(SpTaskData sd)final{
        m_queue->push(sd);
    }
    bool poll(RefTaskData out)final{
        if(m_queue->pollLast(out)){
            return true;
        }
        return false;
    }
    void copyAndClear(List<SpTaskData>& out)final{
        m_queue->drainTo(out);
        for(auto& sd: out){
            sd->setWorkTypeProperty(&m_wp);
        }
    }
    std::shared_ptr<ITaskQueueDelegate> copyIns()final{
        return std::make_shared<TaskQueueDelegate_Link_FIFO>();
    }
private:
    std::unique_ptr<Queue> m_queue;
};

class TaskQueueDelegate_Array_LIFO: public ITaskQueueDelegate{
public:
    using Queue = TaskQueueDelegate::ArrayQueue;

    void init(const WorkTypeProperty& p)final{
        m_wp = p;
        m_queue = std::make_unique<Queue>();
    }
    void push(SpTaskData sd)final{
        m_queue->push_back(sd);
    }
    bool poll(RefTaskData out)final{
        if(m_queue->pollFirst(out)){
            return true;
        }
        return false;
    }
    void copyAndClear(List<SpTaskData>& out)final{
        m_queue->copyAndClear(out);
        for(auto& sd: out){
            sd->setWorkTypeProperty(&m_wp);
        }
    }
    std::shared_ptr<ITaskQueueDelegate> copyIns()final{
        return std::make_shared<TaskQueueDelegate_Array_LIFO>();
    }
private:
    std::unique_ptr<Queue> m_queue;
};
class TaskQueueDelegate_Array_FIFO: public ITaskQueueDelegate{
public:
    using Queue = TaskQueueDelegate::ArrayQueue;

    void init(const WorkTypeProperty& p)final{
        m_wp = p;
        m_queue = std::make_unique<Queue>();
    }
    void push(SpTaskData sd)final{
        m_queue->push_back(sd);
    }
    bool poll(RefTaskData out)final{
        if(m_queue->pollLast(out)){
            return true;
        }
        return false;
    }
    void copyAndClear(List<SpTaskData>& out)final{
        m_queue->copyAndClear(out);
    }
    std::shared_ptr<ITaskQueueDelegate> copyIns()final{
        return std::make_shared<TaskQueueDelegate_Array_FIFO>();
    }
private:
    std::unique_ptr<Queue> m_queue;
};

class TaskQueueDelegate_Mpmc: public ITaskQueueDelegate{
public:
    using Queue = TaskQueueDelegate::MPMCQueue;

    void init(const WorkTypeProperty& p)final{
        m_wp = p;
        m_queue = std::make_unique<Queue>(p.maxQueueLen);
    }
    void push(SpTaskData sd)final{
        int try_cnt = 0;
        while (true) {
            if(m_queue->enqueue(sd)){
                break;
            }
            try_cnt++;
            if(try_cnt % 10 == 0){
                printf("TaskQueueDelegate_Mpmc >> try_cnt = %d.\n", try_cnt);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    bool poll(RefTaskData out)final{
        if(m_queue->dequeue(out)){
            return true;
        }
        return false;
    }
    void copyAndClear(List<SpTaskData>& out)final{
         SpTaskData rd;
         while (poll(rd)) {
             out.push_back(rd);
         }
    }
    std::shared_ptr<ITaskQueueDelegate> copyIns()final{
        return std::make_shared<TaskQueueDelegate_Mpmc>();
    }
private:
    std::unique_ptr<Queue> m_queue;
};
//----------------
struct TaskQueueDelegateFactory{
    std::unordered_map<int, std::shared_ptr<ITaskQueueDelegate>> map0;

    TaskQueueDelegateFactory(){
        map0[kQueueType_OWNER] = std::make_shared<TaskQueueDelegate_Owner>();
        map0[kQueueType_MPMC] = std::make_shared<TaskQueueDelegate_Mpmc>();
        map0[kQueueType_LINKLIST_LIFO] = std::make_shared<TaskQueueDelegate_Link_LIFO>();
        map0[kQueueType_LINKLIST_FIFO] = std::make_shared<TaskQueueDelegate_Link_FIFO>();
        map0[kQueueType_ARRAY_LIFO] = std::make_shared<TaskQueueDelegate_Array_LIFO>();
        map0[kQueueType_ARRAY_FIFO] = std::make_shared<TaskQueueDelegate_Array_FIFO>();
    }
    void reg(int qType, std::shared_ptr<ITaskQueueDelegate> ins){
        map0[qType] = ins;
    }
    std::shared_ptr<ITaskQueueDelegate> createTaskQueueDelegate(int qType){
        auto it = map0.find(qType);
        if(it != map0.end()){
            return it->second->copyIns();
        }
        return nullptr;
    }
};
static TaskQueueDelegateFactory sTaskQDfactory;

bool TaskQueueDelegate::init(const WorkTypeProperty& p){
    m_impl = sTaskQDfactory.createTaskQueueDelegate(p.queueType);
    if(m_impl){
        m_impl->init(p);
        return true;
    }
    return false;
}
void TaskQueueDelegate::registerQueueDelegate(int qType,
                                              std::shared_ptr<ITaskQueueDelegate> ins){
    sTaskQDfactory.reg(qType, ins);
}

//-------------------

namespace detail {
struct SimpleConditionNode: public IConditionNode{
    WorkIdNode* next {nullptr};

    WorkIdNode* nextNode()final{
        return next;
    }
    void setCaseId(int)final{}

    int getFirstValidMFWorkId() const final{
        return next->getFirstValidMFWorkId();
    }
    const List<WorkIdNode*> getDirectMaybeNodes()const final{
        return {next};
    };
};
struct IfConditionNode: public IConditionNode{
    h7::HAtomic2Bool condition {true};
    WorkIdNode* trueNode {nullptr};
    WorkIdNode* falseNode {nullptr};

    WorkIdNode* nextNode()final{
        return condition.getValue() ? trueNode : falseNode;
    }
    void setCaseId(int v) final{
        condition.setValue(v != 0);
    }
    int getFirstValidMFWorkId()const final{
        auto id = trueNode->getFirstValidMFWorkId();
        if(id >= 0) return id;
        return falseNode->getFirstValidMFWorkId();
    }
    const List<WorkIdNode*> getDirectMaybeNodes()const final{
        return {trueNode, falseNode};
    };
};
struct EnumCondition: public IConditionNode{
    h7::HAtomic2Int type {0};
    std::map<int,WorkIdNode*> idMap;
    List<WorkIdNode*> maybeNodes;

    void setupMaybeNodes(){
        for(auto& p: idMap){
            maybeNodes.push_back(p.second);
        }
    }
    WorkIdNode* nextNode()final{
        auto it = idMap.find(type.get());
        return it != idMap.end() ? it->second : nullptr;
    }
    void setCaseId(int v)final{
        type.setValue(v);
    }
    int getFirstValidMFWorkId()const final{
        for(auto& p: idMap){
            int id = p.second->getFirstValidMFWorkId();
            if(id >= 0){
                return id;
            }
        }
        return -1;
    }
    const List<WorkIdNode*> getDirectMaybeNodes()const final{
        return maybeNodes;
    };
};
}

class TaskSortBuffer{
    struct TaskState{
        SpTaskData cmd;
        void setTaskStateToInvalid(){
            if(cmd){
                cmd->setTaskStateToInvalid();
            }
        }
    };
    using SortBufKey = long long;
    using FixedTaskCtxMap = h7::SharedFixedOrderMap<SortBufKey, TaskState>;
    struct FinishStateItem{
        SpTaskData cmd;
        long long expireTime {0}; // 0 means not care

        FinishStateItem() = default;
        FinishStateItem(SpTaskData cmd, long long expireTime = 0)
            : cmd(cmd), expireTime(expireTime){}
    };
public:
    using SpInferCmdState = std::shared_ptr<TaskState>;
    TaskSortBuffer(std::shared_ptr<h7::HAtomic2Bool> stopState,
                   int concurrentCnt, int cacheCnt)
        :m_reqStop(stopState),m_concurrentCnt(concurrentCnt){
        m_taskCtxMap = std::make_unique<FixedTaskCtxMap>(cacheCnt, SortBufKey());
    }
    void clear(){
        m_orderTSs.clear();
        m_finishDropTsMap.clear();
        m_taskCtxMap->clear();
    }
    SpInferCmdState newTaskContext(SortBufKey ts){
        return m_taskCtxMap->requireItem(ts);
    }
    SpInferCmdState getTaskContext(SortBufKey ts){
        return m_taskCtxMap->getItem(ts);
    }
    void setTaskContext(SortBufKey ts, SpInferCmdState s){
        m_taskCtxMap->setItem(ts, s);
    }
    void addOrderTimestamp(SortBufKey ts){
        //ID not the time
        m_orderTSs.insertByTail(ts);
    }
    void addRMOrderTimestamp(SortBufKey ts){
        m_rmTSs.push_back(ts);
    }
    void onTaskFinish(SpTaskData cmd, int deltaExpireTime){
        auto key = cmd->getOrderUid();
        if(deltaExpireTime > 0){
            m_finishDropTsMap.put(key, FinishStateItem(cmd,
                              h7_handler_os::getCurTime2() + deltaExpireTime));
        }else{
            m_finishDropTsMap.put(key, FinishStateItem(cmd));
        }
    }
    void processExpected_fast(TaskQueueManager* tqm);

private:
    void checkExpireTimes(TaskQueueManager* tqm,int idx, int checkCnt, SortBufKey curTs);
    bool processExpireTime(TaskQueueManager* tqm,int idx, int checkCnt,
                           std::vector<SortBufKey>& toMarkTss);
    void processRMTss();
    void clearOldData();
    void logDebugInfo(int idx, SortBufKey ts);
    void logDebugInfo0(int idx, SortBufKey ts);
    void logDebugInfoAll();

private:
    h7::ReadWriteMap<SortBufKey, FinishStateItem> m_finishDropTsMap;
    h7::ReadWriteVector<SortBufKey> m_orderTSs;
    h7::ReadWriteVector<SortBufKey> m_rmTSs;
    std::shared_ptr<h7::HAtomic2Bool> m_reqStop;
    std::unique_ptr<FixedTaskCtxMap> m_taskCtxMap;
    std::atomic_int m_expected {0};
    int m_concurrentCnt {1};
    int m_lastOrderSize {0};
    int m_orderEqCnt {0};
};

//1个多帧线程，可能有多个 TaskSortBuffer
//1个TaskSortBuffer对应 多个排序的任务。
class TaskQueueManager::MultiFrameWorker{
    ContextData m_ctxData;
    std::string m_tag;
    std::shared_ptr<h7::HAtomic2Bool> m_reqStop;
    std::map<int, std::unique_ptr<TaskSortBuffer>> m_sortBufMap;
public:
    MultiFrameWorker(CContextData ctxData, const std::string& tag,
                     std::shared_ptr<h7::HAtomic2Bool> stopState,
                     const List<int>& mfIds,int conCnt, int sbCacheCnt){
        this->m_ctxData = ctxData;
        this->m_tag = tag;
        this->m_reqStop = stopState;
        for(auto& id: mfIds){
            auto buffer = std::make_unique<TaskSortBuffer>(stopState, conCnt, sbCacheCnt);
            m_sortBufMap.emplace(id, std::move(buffer));
        }
    }
    void start(TaskQueueManager* tqm, std::shared_ptr<h7::CountDownLatch> cdt){
        std::thread thd([this,tqm, cdt](){
            start0(tqm, cdt);
        });
        thd.detach();
    }
    //when to call this is best ?
    // addTask or before execute mf ?
    void prepareTaskContext(SpTaskData data){
        auto uid = data->getOrderUid();
        TaskSortBuffer::SpInferCmdState kstate;
        for(auto& p: m_sortBufMap){
            if(kstate){
                p.second->setTaskContext(uid, kstate);
            }else{
                kstate = p.second->newTaskContext(uid);
                kstate->cmd = data;
            }
        }
    }
    void addOrderUid(SpTaskData data){
        auto uid = data->getOrderUid();
        for(auto& p: m_sortBufMap){
            p.second->addOrderTimestamp(uid);
        }
    }
    void removeOrderUid(SpTaskData data){
        auto uid = data->getOrderUid();
        for(auto& p: m_sortBufMap){
            p.second->addRMOrderTimestamp(uid);
        }
    }

private:
    void start0(TaskQueueManager* tqm, std::shared_ptr<h7::CountDownLatch> cdt){
        LOGI("MultiFrameWorker-[%s] >> start...\n", m_tag.data());
        while (!m_reqStop->getValue()) {
            for(auto& [mid, sb]: m_sortBufMap){
                List<SpTaskData> datas;
                tqm->copyAndClearForMF(mid, datas);
                //exe mf
                for(auto& t: datas){
                    doMf_impl(tqm, t);
                }
                //do sort-buf
                sb->processExpected_fast(tqm);
            }
        }
        cdt->countDown(1);
        LOGI("MultiFrameWorker-[%s] >> end...\n", m_tag.data());
    }
    void doMf_impl(TaskQueueManager* tqm, SpTaskData t){
        auto& tp = t->atomicState;
        if(tp.setStateProcessing()){
            auto curNode = tp.curNode.getValue();
            auto propPtr = tp.prop.getValue();
            int caseState = propPtr->executor->execute(m_ctxData, t);
            if(tp.setStateDone()){
                //if caseState < 0, return default for nextNode().
                bool doNext = true;
                if(caseState >= 0){
                    curNode->setCaseId(caseState);
                }else if(caseState == EXEC_NORMAL_END){
                    doNext = false;
                }
                if(doNext){
                    auto next = curNode->nextNode();
                    if(next != nullptr){
                        tp.curNode.setValue(next);
                        tqm->pushTask(next->workId, t);
                    }else{
                        tqm->onTaskEnd(t);
                    }
                }else{
                    tqm->onTaskEnd(t);
                }
            }
        }
    }
};

TaskQueueManager::TaskQueueManager(WorkerGroup* wg,WorkFlowConfig* wfc,
                                   std::shared_ptr<h7::HAtomic2Bool> reqStop)
    :m_wg(wg), m_wfc(wfc), m_reqStop(reqStop){
    //
    auto& tm = *wfc;
    m_firstWorkId = tm.workFlows[0].workId;
    for(auto& p: tm.workFlows){
        auto del = std::make_unique<TaskQueueDelegate>();
        assert(del->init(p));
        if(p.multiFrameWorkId >= 0){
            m_mfQueueMap[p.multiFrameWorkId] = del.get();
        }
        m_queueMap[p.workId] = std::move(del);
    }
    //mf workers.
    const int conCnt = tm.groups.size();
    for(auto& mfg: tm.mfGroups){
        auto tag = med_qa::concat<int>(mfg, "_");
        auto mfWorker = std::make_shared<MultiFrameWorker>(wfc->ctxData,
                                          "MFWorker:" + tag, reqStop,
                                           mfg, conCnt, tm.sortBufferCacheCnt);
        m_mfWorkers.push_back(mfWorker);
        for(auto& mid : mfg){
            m_mfWorkerMap[mid] = mfWorker.get();
        }
    }
    if(tm.mfGroups.size() > 0){
        m_cdt_mf = std::make_shared<h7::CountDownLatch>(tm.mfGroups.size() + 1);
    }
}
void TaskQueueManager::prepareMFWorkContext(int mf_workId, SpTaskData data){
     auto ptr = m_mfWorkerMap.at(mf_workId);
     ptr->prepareTaskContext(data);
}
void TaskQueueManager::addOrderUid(int mf_workId, SpTaskData data){
    auto ptr = m_mfWorkerMap.at(mf_workId);
    ptr->addOrderUid(data);
}
void TaskQueueManager::removeOrderUid(int mf_workId, SpTaskData data){
    auto ptr = m_mfWorkerMap.at(mf_workId);
    ptr->removeOrderUid(data);
}
void TaskQueueManager::startMultiFrameWorkers(){
    for(auto& worker: m_mfWorkers){
        worker->start(this, m_cdt_mf);
    }
}
void TaskQueueManager::stopMultiFrameWorkers(){
    if(m_cdt_mf){
        m_cdt_mf->countDown(1);
        m_cdt_mf->await();
    }
}
void TaskQueueManager::createWorkGraph(std::map<int,std::unique_ptr<WorkIdNode>>& workIdMap){
    for(auto& p: m_wfc->workFlows){
        auto idNode = std::make_unique<WorkIdNode>();
        idNode->workId = p.workId;
        idNode->mfWorkId = p.multiFrameWorkId;
        workIdMap[p.workId] = std::move(idNode);
    }
    const int workIdCnt = m_wfc->workFlows.size();
    //set condition.
    for(int i = 0 ; i < workIdCnt; ++i){
        auto& p = m_wfc->workFlows[i];
        auto idNode = workIdMap[p.workId].get();
        //end.
        switch (p.possibleNextWorkIds.size()) {
        case 0: {
            int nextWid = i < workIdCnt - 1 ? i + 1 : -1;
            if(nextWid >= 0){
                auto sn = std::make_shared<detail::SimpleConditionNode>();
                sn->next = workIdMap[nextWid].get();
                idNode->condition = sn;
            }else{
                //no next
            }
        }break;
        case 1: {
            if(p.possibleNextWorkIds[0] != WORK_ID_NO_NEXT){
                auto sn = std::make_shared<detail::SimpleConditionNode>();
                sn->next = workIdMap[p.possibleNextWorkIds[0]].get();
                idNode->condition = sn;
            }
        }break;

        case 2: {
            auto sn = std::make_shared<detail::IfConditionNode>();
            sn->trueNode = workIdMap[p.possibleNextWorkIds[0]].get();
            sn->falseNode = workIdMap[p.possibleNextWorkIds[1]].get();
            idNode->condition = sn;
        }break;

        default:{
            auto sn = std::make_shared<detail::EnumCondition>();
            for(auto& id: p.possibleNextWorkIds){
                sn->idMap[id] = workIdMap[id].get();
            }
            sn->setupMaybeNodes();
            idNode->condition = sn;
        }break;
        };
    }
}

//------------------
void TaskWorker::handleMsg(RefTaskData t){
    //tast_state, next_workId
    auto& tp = t->atomicState;
    if(tp.setStateProcessing()){
        auto curNode = tp.curNode.getValue();
        //MED_ASSERT(curNode)

        //check next may be mf or not
        int mf_worId = -1;
        if(t->mayHasMultiFrame){
            for(auto& next: curNode->getDirectMaybeNodes()){
                if(next->mfWorkId >= 0){
                    tqm->addOrderUid(next->mfWorkId, t);
                    mf_worId = next->mfWorkId;
                    break;
                }
            }
        }
        auto caseState = tp.prop.get()->executor->execute(ctxData, t);
        if(tp.setStateDone()){
            //if caseState < 0, return default for nextNode().
            bool doNext = true;
            if(caseState >= 0){
                curNode->setCaseId(caseState);
            }else if(caseState == EXEC_NORMAL_END){
                doNext = false;
            }
            if(doNext){
                auto next = curNode->nextNode();
                if(next != nullptr){
                    //has_mf -> none , need remove
                    if(mf_worId >= 0 && next->mfWorkId < 0){
                        tqm->removeOrderUid(mf_worId, t);
                    }
                    tp.curNode.setValue(next);
                    tqm->pushTask(next->workId, t);
                }else{
                    tqm->onTaskEnd(t);
                }
            }else{
                //no need next, remove mf_order_uid
                if(mf_worId >= 0){
                    tqm->removeOrderUid(mf_worId, t);
                }
                tqm->onTaskEnd(t);
            }
        }else{
            //may be cancel by MF?
        }
    }
}
//-----------------------
WorkerGroup::WorkerGroup(const WorkFlowConfig& wf):m_config(wf){
    m_reqStop = std::make_shared<h7::HAtomic2Bool>(false);
    if(wf.needQueryQueue){
        m_queryHandler = std::make_unique<QueueHandler>(this);
        m_queryHandler->startTask0("QueueHandler");
    }
    m_tqm = std::make_unique<TaskQueueManager>(this, &m_config, m_reqStop);
    m_resSender = std::make_unique<ResponseSender>();
    m_resSender->startTask0("ResponseSender");
    //
    std::unordered_map<int,int> wid_wtype_map;
    for(auto& f: wf.workFlows){
        wid_wtype_map[f.workId] = f.workType;
    }
    for(auto& l: wf.groups){
        //new work_ids for bind-group, as some task priority is high.
        //if work_id is mf, no need add to group. for concurrent -> TaskWorker
        List<int> newWorkIds;
        for(auto& id: l){
            auto it = wid_wtype_map.find(id);
            assert(it != wid_wtype_map.end());
            if(it->second != kWorkType_MF){
                newWorkIds.push_back(id);
            }
        }
        //DESC
        std::sort(newWorkIds.begin(), newWorkIds.end(), std::greater<int>());
        m_groupIds.push_back(m_tqm->bindGroup(newWorkIds));
    }
}
void QueueHandler::handleMsg(WrappedTaskData& t){
    m_wg->addTaskDirect(t.workId, t.data);
}
//--------------------
//-------- impl ------
//--------------------

static inline void pushMFTask0(TaskQueueManager* tqm, SpTaskData t){
    auto& tp = t->atomicState;
    auto curNode = tp.curNode.getValue();
    if(tp.setStateDone()){
        auto next = curNode->nextNode();
        if(next != nullptr){
            tp.curNode.setValue(next);
            tqm->pushTask(next->workId, t);
        }else{
            tqm->onTaskEnd(t);
        }
    }
}
void TaskSortBuffer::processExpected_fast(TaskQueueManager* tqm){
    processRMTss();
    const int checkCnt = m_concurrentCnt;
    SortBufKey ts;
    int idx = -1;
    for(;;){
        if(m_reqStop->get()){
            break;
        }
        idx = m_expected.load(std::memory_order_acquire);
        if(m_orderTSs.getAt(idx, ts)){
            //logDebugInfo(idx, ts);
            FinishStateItem fsi;
            if(m_finishDropTsMap.remove(ts, fsi)){
                auto task = fsi.cmd;
                //LOGI("m_finishDropTsMap.remove >> ok. ts = %lld\n", ts);
                if(task){
                    if(!m_reqStop->get()){
                        m_expected.store(idx + 1, std::memory_order_relaxed);
                        pushMFTask0(tqm, task);
                    }else{
                        //stream close
                    }
                    break;
                }else{
                    //drop
                    LOGI("processExpected >> dropped, ts = %lld\n", ts);
                    m_expected.store(idx + 1, std::memory_order_relaxed);
                    continue;
                }
            }else{
                //not drop and not done. check overtime.
                if(checkCnt > 0){
                    checkExpireTimes(tqm, idx, checkCnt, ts);
                }
                break;
            }
        }else{
            //frame not come in
            break;
        }
    }
    clearOldData();
}
void TaskSortBuffer::checkExpireTimes(TaskQueueManager* tqm,
                                      int idx, int checkCnt, SortBufKey curTs){
    std::vector<SortBufKey> toMarkTss;
    toMarkTss.push_back(curTs);
    if(processExpireTime(tqm, idx, checkCnt, toMarkTss)){
        //1,mark-invalid
        //2,remove from finish-q.
        for(auto& ts0: toMarkTss){
            auto ctx = getTaskContext(ts0);
            if(ctx){
                ctx->setTaskStateToInvalid();
            }
        }
        for(auto& ts0 : toMarkTss){
            m_finishDropTsMap.remove2(ts0);
        }
        auto tss_str = med_qa::concat<SortBufKey>(toMarkTss, ",");
        LOGI("checkExpireTimes >> [ %s ].\n", tss_str.data());
    }
}
bool TaskSortBuffer::processExpireTime(TaskQueueManager* tqm,int idx, int checkCnt,
                                       std::vector<SortBufKey>& toMarkTss){
    auto curTime = h7_handler_os::getCurTime2();
    std::vector<SpTaskData> finishTasks;
    bool processOk = false;
    SortBufKey ts;
    for(int i = 0 ; i < checkCnt; ++i){
        int tidx = idx + i + 1;
        if(m_orderTSs.getAt(tidx, ts)){
            FinishStateItem fsi;
            if(m_finishDropTsMap.get(ts, fsi)){
                //exist.
                if(curTime >= fsi.expireTime){
                    m_expected.store(tidx + 1, std::memory_order_relaxed);
                    finishTasks.push_back(fsi.cmd);
                    processOk = true;
                    break;
                }else{
                    finishTasks.push_back(fsi.cmd);
                }
            }else{
                //not done.
                toMarkTss.push_back(ts);
            }
        }else{
            break;
        }
    }
    //found expire item, so remove previous.
    if(processOk){
        for(auto& ft: finishTasks){
            pushMFTask0(tqm, ft);
        }
        //List<long long> tss0;
        for(auto& ft: finishTasks){
            //tss0.push_back(ft->getTimestamp());
            m_finishDropTsMap.remove2(ft->getOrderUid());
        }
        //        if(!tss0.empty()){
        //            auto rmstr = med_qa::concat<long long>(tss0, ",");
        //            LOGI("processExpireTime >> remove tss = %s.\n", rmstr.data());
        //        }
    }
    return processOk;
}

//process the tss to remove, this is useful when some ts is not ensure will be mf or not.
//  it is decide to by runtime.
void TaskSortBuffer::processRMTss(){
    //remove the ids to rm
    std::vector<SortBufKey> rm_tss;
    m_rmTSs.copyAndClear(rm_tss);
    if(!rm_tss.empty()){
        //check cur expect if is in tss.
        //AESC
        std::sort(rm_tss.begin(), rm_tss.end(), std::greater());
        auto expect_idx = m_expected.load(std::memory_order_acquire);
        for(auto& rm_ts: rm_tss){
            SortBufKey ts;
            if(m_orderTSs.getAt(expect_idx, ts)){
                //if the remove ele is before current.
                if(ts >= rm_ts){
                    expect_idx -= 1;
                    m_expected.store(expect_idx, std::memory_order_relaxed);
                }
            }
        }
        //remove values.
        std::sort(rm_tss.begin(), rm_tss.end(), std::less());
        m_orderTSs.removeValues(rm_tss);
    }
}
void TaskSortBuffer::clearOldData(){
    using TS = SortBufKey;
    if(!m_reqStop->get()){
        if(m_orderTSs.size() >= 16){
            auto idx = m_expected.load(std::memory_order_acquire);
            if(idx > 0){
                //idx as clean_size
                std::vector<TS> removeTss;
                m_orderTSs.removeRange(0, idx, &removeTss);
                m_expected.store(0, std::memory_order_relaxed);
            }
        }
    }
    int curSize = m_orderTSs.size();
    if(curSize != m_lastOrderSize){
        m_orderEqCnt = 0;
        auto expect_idx = m_expected.load(std::memory_order_acquire);
        LOGI("clearOldData >> now m_orderTSs.size = %d, expect_idx = %d.\n", curSize, expect_idx);
        m_lastOrderSize = curSize;
    }else {
        m_orderEqCnt ++;
        if(m_orderEqCnt >= 200){
            m_orderEqCnt = 0;
            logDebugInfoAll();
        }
    }
}
void TaskSortBuffer::logDebugInfo(int idx, SortBufKey ts){
    logDebugInfo0(idx, ts);
}
void TaskSortBuffer::logDebugInfo0(int idx, SortBufKey ts){
    auto ts0 = m_orderTSs.subList(idx, 3);
    auto str = med_qa::concat(ts0, ", ");
    //
    List<int> dropHas;
    for(auto& k : ts0){
        FinishStateItem fsi;
        if(m_finishDropTsMap.get(k, fsi)){
            dropHas.push_back(1);
        }else{
            dropHas.push_back(0);
        }
    }
    auto str2 = med_qa::concat(dropHas, ", ");
    LOGI("logDebugInfo >> idx = %d, ts = %lld, "
         "m_orderTSs.size = %d, center_tss = %s, finishDropTsMap(%ld) = %s\n",
         idx, ts, m_orderTSs.size(), str.data(),
         m_finishDropTsMap.size(), str2.data());
}
void TaskSortBuffer::logDebugInfoAll(){
    auto expect_idx = m_expected.load(std::memory_order_acquire);
    if(expect_idx == m_orderTSs.size()){
        //work ok. no need log
        return;
    }
    auto ts0 = m_orderTSs.subList(0, 10);
    auto str = med_qa::concat(ts0, ", ");
    //
    List<int> dropHas;
    for(auto& k : ts0){
        FinishStateItem fsi;
        if(m_finishDropTsMap.get(k, fsi)){
            dropHas.push_back(1);
        }else{
            dropHas.push_back(0);
        }
    }
    auto str2 = med_qa::concat(dropHas, ", ");
    LOGI("logDebugInfo >> expect_idx = %d, "
         "m_orderTSs.size = %d, center_tss = %s, finishDropTsMap(%ld) = %s\n",
         expect_idx, m_orderTSs.size(), str.data(),
         m_finishDropTsMap.size(), str2.data());
}

}
