#include "core/experimental/task/task_manager.h"

namespace h7_task {

namespace detail {
struct SimpleConditionNode: public IConditionNode{
    WorkIdNode* next {nullptr};

    WorkIdNode* nextNode()final{
        return next;
    }
    void setCaseId(int)final{}
};
struct IfConditionNode: public IConditionNode{
    h7::HAtomic2Bool condition {true};
    WorkIdNode* trueNode {nullptr};
    WorkIdNode* falseNode {nullptr};

    WorkIdNode* nextNode(){
        return condition.getValue() ? trueNode : falseNode;
    }
    void setCaseId(int v){
        condition.setValue(v != 0);
    }
};
struct EnumCondition: public IConditionNode{
    h7::HAtomic2Int type {0};
    std::map<int,WorkIdNode*> idMap;

    WorkIdNode* nextNode(){
        auto it = idMap.find(type.get());
        return it != idMap.end() ? it->second : nullptr;
    }
    void setCaseId(int v){
        type.setValue(v);
    }
};
}

TaskQueueManager::TaskQueueManager(WorkFlowConfig* wfc):m_wfc(wfc){
    auto& tm = *wfc;
    m_firstWorkId = tm.workFlows[0].workId;
    const int workIdCnt = tm.workFlows.size();
    for(auto& p: tm.workFlows){
        auto del = std::make_unique<TaskQueueDelegate>();
        del->init(p);
        m_queueMap[p.workId] = std::move(del);
        //
        auto idNode = std::make_unique<WorkIdNode>();
        idNode->workId = p.workId;
        m_workIdNodeMap[p.workId] = std::move(idNode);
    }
    //set condiction.
    for(int i = 0 ; i < workIdCnt; ++i){
        auto& p = tm.workFlows[i];
        auto idNode = m_workIdNodeMap[p.workId].get();
        //end.
        switch (p.possibleNextWorkIds.size()) {
        case 0: {
            int nextWid = i < workIdCnt - 1 ? i + 1 : -1;
            if(nextWid >= 0){
                auto sn = std::make_shared<detail::SimpleConditionNode>();
                sn->next = m_workIdNodeMap[nextWid].get();
                idNode->condition = sn;
            }
        }break;
        case 1: {
            auto sn = std::make_shared<detail::SimpleConditionNode>();
            sn->next = m_workIdNodeMap[p.possibleNextWorkIds[0]].get();
            idNode->condition = sn;
        }break;

        case 2: {
            auto sn = std::make_shared<detail::IfConditionNode>();
            sn->trueNode = m_workIdNodeMap[p.possibleNextWorkIds[0]].get();
            sn->falseNode = m_workIdNodeMap[p.possibleNextWorkIds[1]].get();
            idNode->condition = sn;
        }break;

        default:{
            auto sn = std::make_shared<detail::EnumCondition>();
            for(auto& id: p.possibleNextWorkIds){
                sn->idMap[id] = m_workIdNodeMap[id].get();
            }
            idNode->condition = sn;
        }break;
        };
    }
}

}
