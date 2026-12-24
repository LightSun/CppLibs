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
            out->taskProp.prop.setValue(&m_wp);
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
    WorkTypeProperty m_wp;
    TaskQueueDelegate::OwnerQueue m_queue;
};
class TaskQueueDelegate_Link: public ITaskQueueDelegate{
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
            out->taskProp.prop.setValue(&m_wp);
            return true;
        }
        return false;
    }
    void copyAndClear(List<SpTaskData>& out)final{
        m_queue->drainTo(out);
    }
    std::shared_ptr<ITaskQueueDelegate> copyIns()final{
        return std::make_shared<TaskQueueDelegate_Link>();
    }
private:
    WorkTypeProperty m_wp;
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
            out->taskProp.prop.setValue(&m_wp);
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
    WorkTypeProperty m_wp;
    std::unique_ptr<Queue> m_queue;
};
//----------------
struct TaskQueueDelegateFactory{
    std::unordered_map<int, std::shared_ptr<ITaskQueueDelegate>> map0;

    TaskQueueDelegateFactory(){
        map0[kQueueType_OWNER] = std::make_shared<TaskQueueDelegate_Owner>();
        map0[kQueueType_LINKLIST] = std::make_shared<TaskQueueDelegate_Link>();
        map0[kQueueType_MPMC] = std::make_shared<TaskQueueDelegate_Mpmc>();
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

    bool nextMayHasMultiFrame()const final{
        return next->nextMayHasMultiFrame();
    }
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
    bool nextMayHasMultiFrame()const final{
        return trueNode->nextMayHasMultiFrame()
               || falseNode->nextMayHasMultiFrame();
    }
};
struct EnumCondition: public IConditionNode{
    h7::HAtomic2Int type {0};
    std::map<int,WorkIdNode*> idMap;

    WorkIdNode* nextNode()final{
        auto it = idMap.find(type.get());
        return it != idMap.end() ? it->second : nullptr;
    }
    void setCaseId(int v)final{
        type.setValue(v);
    }
    bool nextMayHasMultiFrame()const final{
        for(auto& p: idMap){
            if(p.second->nextMayHasMultiFrame()){
                return true;
            }
        }
        return false;
    }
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
    void clearOldData();
    void logDebugInfo(int idx, SortBufKey ts);
    void logDebugInfo0(int idx, SortBufKey ts);
    void logDebugInfoAll();

private:
    h7::ReadWriteVector<SortBufKey> m_orderTSs;
    std::shared_ptr<h7::HAtomic2Bool> m_reqStop;
    h7::ReadWriteMap<SortBufKey, FinishStateItem> m_finishDropTsMap;
    std::unique_ptr<FixedTaskCtxMap> m_taskCtxMap;
    std::atomic_int m_expected {0};
    int m_concurrentCnt {1};
    int m_lastOrderSize {0};
    int m_orderEqCnt {0};
};

//1个多帧线程，可能有多个 TaskSortBuffer
//1个TaskSortBuffer对应 多个排序的任务。
class TaskQueueManager::MultiFrameWorker{
    std::string m_tag;
    std::shared_ptr<h7::HAtomic2Bool> m_reqStop;
    std::map<int, std::unique_ptr<TaskSortBuffer>> m_sortBufMap;
public:
    MultiFrameWorker(const std::string& tag, std::shared_ptr<h7::HAtomic2Bool> stopState,
                     const List<int>& mfIds,int conCnt, int sbCacheCnt){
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

private:
    void start0(TaskQueueManager* tqm, std::shared_ptr<h7::CountDownLatch> cdt){
        LOGI("MultiFrameWorker-[%s] >> start...\n", m_tag.data());
        while (!m_reqStop->getValue()) {
            for(auto& [mid, sb]: m_sortBufMap){
                List<SpTaskData> datas;
                tqm->copyAndClearForMF(mid, datas);
                sb->processExpected_fast(tqm);
            }
        }
        cdt->countDown(1);
        LOGI("MultiFrameWorker-[%s] >> end...\n", m_tag.data());
    }
};

TaskQueueManager::TaskQueueManager(WorkFlowConfig* wfc,
                                   std::shared_ptr<h7::HAtomic2Bool> reqStop)
    :m_wfc(wfc), m_reqStop(reqStop){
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
        auto mfWorker = std::make_shared<MultiFrameWorker>("MFWorker:" + tag, reqStop,
                                           mfg, conCnt, tm.sortBufferCacheCnt);
        m_mfWorkers.push_back(mfWorker);
        for(auto& mid : mfg){
            m_mfWorkerMap[mid] = mfWorker.get();
        }
    }
    m_cdt = std::make_shared<h7::CountDownLatch>(tm.mfGroups.size() + 1);
}
void TaskQueueManager::prepareMFWorkContext(int mf_workId, SpTaskData data){
     auto ptr = m_mfWorkerMap.at(mf_workId);
     ptr->prepareTaskContext(data);
}
void TaskQueueManager::addOrderUid(int mf_workId, SpTaskData data){
    auto ptr = m_mfWorkerMap.at(mf_workId);
    ptr->addOrderUid(data);
}
void TaskQueueManager::startMultiFrameWorkers(){
    for(auto& worker: m_mfWorkers){
        worker->start(this, m_cdt);
    }
}
void TaskQueueManager::stopMultiFrameWorkers(){
    m_cdt->countDown(1);
    m_cdt->await();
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
            }
        }break;
        case 1: {
            auto sn = std::make_shared<detail::SimpleConditionNode>();
            sn->next = workIdMap[p.possibleNextWorkIds[0]].get();
            idNode->condition = sn;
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
            idNode->condition = sn;
        }break;
        };
    }
}

//--------------------
//-------- impl ------
//--------------------

static inline void pushMFTask0(TaskQueueManager* tqm, SpTaskData t){
    auto& tp = t->taskProp;
    auto curNode = tp.curNode.getValue();
    if(tp.setStateDone()){
        auto next = curNode->nextNode();
        if(next != nullptr){
            tp.curNode.setValue(next);
            tqm->pushTask(next->workId, t, false);
        }else{
            //TODO send to result.
            tqm->onTaskEnd(t);
        }
    }
}
void TaskSortBuffer::processExpected_fast(TaskQueueManager* tqm){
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
