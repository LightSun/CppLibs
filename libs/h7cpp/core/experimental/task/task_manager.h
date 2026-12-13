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
#include "fastqueue/MPMCQueue.h"

namespace h7_task{

template<typename T>
using List = std::vector<T>;

typedef std::shared_ptr<void> ShareData;
typedef const ShareData& CShareData;
typedef ShareData& RefShareData;

//mf: can't concurrent.
enum{
    kWorkType_NONE = -1,
    kWorkType_NORMAL,
    kWorkType_MF,       //may need AI
    kWorkType_ONE_SHOT, //often need AI
};

enum QueueType{
    kQueueType_NONE = -1,
    kQueueType_OWNER,
    kQueueType_LINKLIST,
    kQueueType_ARRAY,
    kQueueType_MPMC,
};

struct WorkTypeProperty{
    int maxQueueLen {1024};
    int queueType {kQueueType_NONE};
};

struct WorkFlowConfig{
    List<WorkTypeProperty> workFlows;
};

class TaskExecutor{
public:
    void execute(CShareData context, RefShareData item);
};

class TaskQueueDelegate_Ctx;
class TaskQueueDelegate{
public:
    using OwnerQueue = h7::HAtomicObject<ShareData>;
    using LinkQueue = h7::ReadWriteLinkList<ShareData>;
    using ArrayQueue = h7::ReadWriteVector<ShareData>;
    using MPMCQueue = h7::MPMCQueue<ShareData>;

    TaskQueueDelegate();
    ~TaskQueueDelegate();

    void init(int qType);

    void push(CShareData sd);
    bool poll(RefShareData out);
    void copyAndClear(List<ShareData>& out);

private:
    TaskQueueDelegate_Ctx* m_impl {nullptr};
};

class TaskQueueManager{
public:
    TaskQueueManager(const WorkFlowConfig& tm);

    bool poolTask(RefShareData item);
};

}
