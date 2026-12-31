#include "experimental/task/task_manager.h"
#include "common/common.h"

namespace test_task {
using namespace h7_task;

enum TaskState{
    kTaskState_IN_QUEUE,
    kTaskState_PROCESSING,
    kTaskState_DONE,
    kTaskState_MF_IN_QUEUE,
    kTaskState_MF_PROCESSING,
    kTaskState_MF_DONE,
    kTaskState_FEATURE_IN_QUEUE,
    kTaskState_FEATURE_PROCESSING,
    kTaskState_FEATURE_DONE,
};

static constexpr int WORK_ID_NORMAL = 1;
static constexpr int WORK_ID_MF = 2;
static constexpr int WORK_ID_CLICK = 3;

enum ExeState{
    kExeState_NONE = 0,
    kExeState_NORMAL,
    kExeState_MF,
    kExeState_CLICK,
};

struct MockData{
    long long ts {0};
    h7::HAtomic2Int exe_state {kExeState_NONE};
};
static inline void setExeState(RefTaskData item, int v){
    MockData* md = (MockData*)item->data.get();
    md->exe_state.setValue(v);
}

static inline MockData* getActData(SpTaskData item){
    return (MockData*)item->data.get();
}

struct NormalExecutor: public TaskExecutor{
    int execute(ContextData context, RefTaskData item)final{
        LOGI("NormalExecutor>> start...\n");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        setExeState(item, kExeState_NORMAL);
        LOGI("NormalExecutor>> end...\n")
        //only one next. just return 0.
        return 0;
    }
};

struct MFExecutor: public TaskExecutor{
    int execute(ContextData context, RefTaskData item)final{
        LOGI("MFExecutor>> start...\n");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        setExeState(item, kExeState_MF);
        LOGI("MFExecutor>> end...\n");
        //only one next. just return 0.
        return 0;
    }
};

struct ClickExecutor: public TaskExecutor{
    int execute(ContextData context, RefTaskData item)final{
        LOGI("ClickExecutor>> start...\n");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        setExeState(item, kExeState_CLICK);
        LOGI("ClickExecutor>> end...\n");
        //only one next. just return 0.
        return 0;
    }
};

struct MockIASTester{

    WorkFlowConfig m_wfcfg;
    std::shared_ptr<WorkerGroup> m_group;

    MockData m_mockData;
    std::unique_ptr<h7::CountDownLatch> m_cdt;

    void init(){
        m_wfcfg.workFlows.push_back(createNormalProp());
        m_wfcfg.workFlows.push_back(createMFProp());
        m_wfcfg.workFlows.push_back(createClickProp());
        //create two groups for 2 concurrent work thread.
        m_wfcfg.groups.push_back({WORK_ID_NORMAL, WORK_ID_MF});
        m_wfcfg.groups.push_back({WORK_ID_NORMAL, WORK_ID_MF});
        m_wfcfg.groups.push_back({WORK_ID_CLICK});
        //one thread for mf.
        m_wfcfg.mfGroups.push_back({0});
        //
        m_cdt = std::make_unique<h7::CountDownLatch>(1);
        m_group = WorkerGroup::make(m_wfcfg);
        //
        m_group->setDataCallback([this](SpTaskData d){
            auto md = getActData(d);
            LOGI("work_flow >> end. ts = %lld, exe_state = %d\n",
                 md->ts, md->exe_state.getValue());
            //stop all work
            stopAll();
        });
        m_group->start();
    }
    void testFlow(){
        auto ptr = std::make_shared<TaskData>();
        auto& td = *ptr;
        td.data = std::shared_ptr<void>(&m_mockData, [](MockData*){});
        td.func_getUId = [](void* p){
            MockData* md = (MockData*)p;
            return md->ts;
        };
        //m_group->addTask(WORK_ID_NORMAL, ptr);
        m_group->addTask(WORK_ID_CLICK, ptr);
        m_cdt->await();
        LOGI("testFlow >> end...\n");
    }

private:
    void stopAll(){
        m_group->stopAsync();
        m_cdt->countDown(1);
    }
    static WorkTypeProperty createNormalProp(){
        WorkTypeProperty p1;
        p1.workId = WORK_ID_NORMAL;
        p1.workType = kWorkType_NORMAL;
        p1.queueType = kQueueType_OWNER;
        p1.startState = kTaskState_IN_QUEUE;
        p1.possibleNextWorkIds = {WORK_ID_MF};
        p1.executor = std::make_shared<NormalExecutor>();
        return p1;
    }
    static WorkTypeProperty createMFProp(){
        WorkTypeProperty p1;
        p1.workId = WORK_ID_MF;
        p1.multiFrameWorkId = 0;
        p1.workType = kWorkType_MF;
        p1.queueType = kQueueType_ARRAY_LIFO;
        p1.startState = kTaskState_MF_IN_QUEUE;
        p1.possibleNextWorkIds = {WORK_ID_NO_NEXT};
        p1.executor = std::make_shared<MFExecutor>();
        return p1;
    }
    static WorkTypeProperty createClickProp(){
        WorkTypeProperty p1;
        p1.workId = WORK_ID_CLICK;
        p1.workType = kWorkType_ONE_SHOT;
        p1.queueType = kQueueType_LINKLIST_LIFO;
        p1.startState = kTaskState_FEATURE_IN_QUEUE;
        p1.possibleNextWorkIds = {WORK_ID_NO_NEXT};
        p1.executor = std::make_shared<ClickExecutor>();
        return p1;
    }
};

}

void test_AI_mock_IAS(){
    h7::initLogger({});
    test_task::MockIASTester tester;
    tester.init();
    tester.testFlow();
}
