#pragma once

#include <memory>
#include <thread>
#include <string>
#include "utils/ReadWriteList.h"
#include "utils/CountDownLatch.h"

namespace h7 {

template<typename T>
class AsyncTask{
public:
    AsyncTask(bool autoStop):m_autoStop(autoStop){};

    AsyncTask(const AsyncTask&) = delete;
    AsyncTask& operator=(const AsyncTask&) = delete;

    virtual ~AsyncTask(){
        if(m_autoStop){
            stopTask0();
        }
    };
    void setTag(const std::string& tag){
        this->m_tag = tag;
    }
    void setFixSleep(bool fixSleep){
        this->m_fixSleepStep = fixSleep;
    }
    void setSleepTime(long long ms){
        this->m_sleepTimeMs = ms;
    }
    void startTask0(const std::string& tag){
        bool old = false;
        if(m_started.compare_exchange_strong(old, true)){
            this->m_tag = tag;
            onInitBeforeTaskStart();
            std::thread thd([this](){
                while (!m_reqStop.load()) {
                    T spfi;
                    bool ok = false;
                    if(pollTask(spfi)){
                        ok = true;
                        handleMsg(spfi);
                    }
                    if(m_fixSleepStep){
                        std::this_thread::sleep_for(std::chrono::microseconds(m_sleepTimeUMs));
                    }else if(!ok){
                        std::this_thread::sleep_for(std::chrono::microseconds(m_sleepTimeUMs));
                    }
                    //add below will effect performance. so we move to no task.
                    //std::this_thread::sleep_for(std::chrono::milliseconds(1));
                }
                m_started = false;
                m_reqStop = false;
                m_cdt->countDown(1);
            });
            thd.detach();
        }else{
            fprintf(stderr, "%s >> startTask, already start...\n", tag.data());
        }
    }
    void stopTask0(){
        printf("[%s] stopEvent >> start...\n", m_tag.data());
        if(m_started.load()){
            bool oldStop = false;
            if(m_reqStop.compare_exchange_strong(oldStop, true)){
                //printf("[%s] stopEvent >> after compare_exchange_strong...\n", m_tag.data());
                if(m_cdt){
                    m_cdt->await();
                }else{
                    fprintf(stderr,"[%s] stopTask >> m_ldt not init ???\n", m_tag.data());
                }
            }else{
                fprintf(stderr, "[%s] stopTask >> already req stop.\n", m_tag.data());
            }
        }else{
            fprintf(stderr,"[%s] stopTask >> not start.\n", m_tag.data());
        }
        printf("[%s] stopEvent >> end...\n", m_tag.data());
    }
protected:
    virtual void onInitBeforeTaskStart(){
        m_cdt = std::make_unique<h7::CountDownLatch>(1);
    }
    virtual bool pollTask(T& t) = 0;

    virtual void handleMsg(T& t) = 0;

protected:
    std::string m_tag;
    std::unique_ptr<h7::CountDownLatch> m_cdt;
    long long m_sleepTimeUMs {1000};
    std::atomic_bool m_reqStop {false};
    std::atomic_bool m_started {false};
    bool m_autoStop {true};
    bool m_fixSleepStep {false};
};

template<typename T>
class BaseAsyncTask: public AsyncTask<T>{
public:
    BaseAsyncTask(bool autoStop):AsyncTask<T>(autoStop){};

    virtual ~BaseAsyncTask(){}

    void addTask0(const T& t){
        m_frames.push_back(t);
    }
    void clearTask0(){
        m_frames.clear();
    }

protected:
    bool pollTask(T& t) override{
        return m_frames.poll_front(t);
    }
protected:
    h7::RWLinkedList<T> m_frames;
};
//-------------------

template<typename T>
class AsyncTaskTemplate{
public:
    AsyncTaskTemplate(bool autoStop):m_autoStop(autoStop){};

    virtual ~AsyncTaskTemplate(){
        if(m_autoStop){
            stopTask0();
        }
    };
    void setTag(const std::string& tag){
        this->m_tag = tag;
    }
    void setFixSleep(bool fixSleep){
        this->m_fixSleepStep = fixSleep;
    }
    void setSleepTime(long long ms){
        this->m_sleepTimeMs = ms;
    }
    template<typename Executor>
    void startTask0(Executor* exe, const std::string& tag){
        bool old = false;
        if(m_started.compare_exchange_strong(old, true)){
            this->m_tag = tag;
            m_cdt = std::make_unique<h7::CountDownLatch>(1);
            exe->onPreRun();
            std::thread thd([this, exe](){
                while (!m_reqStop.load()) {
                    T spfi;
                    bool ok = false;
                    if(exe->pollTask(spfi)){
                        ok = true;
                        exe->handleMsg(spfi);
                    }
                    if(m_fixSleepStep){
                        std::this_thread::sleep_for(std::chrono::microseconds(m_sleepTimeUMs));
                    }else if(!ok){
                        std::this_thread::sleep_for(std::chrono::microseconds(m_sleepTimeUMs));
                    }
                }
                m_started = false;
                m_reqStop = false;
                m_cdt->countDown(1);
                //
                exe->onPostRun();
            });
            thd.detach();
        }else{
            fprintf(stderr, "%s >> startTask, already start...\n", tag.data());
        }
    }
    void stopTask0(){
        printf("[%s] stopEvent >> start...\n", m_tag.data());
        if(m_started.load()){
            bool oldStop = false;
            if(m_reqStop.compare_exchange_strong(oldStop, true)){
                //printf("[%s] stopEvent >> after compare_exchange_strong...\n", m_tag.data());
                if(m_cdt){
                    m_cdt->await();
                }else{
                    fprintf(stderr,"[%s] stopTask >> m_ldt not init ???\n", m_tag.data());
                }
            }else{
                fprintf(stderr, "[%s] stopTask >> already req stop.\n", m_tag.data());
            }
        }else{
            fprintf(stderr,"[%s] stopTask >> not start.\n", m_tag.data());
        }
        printf("[%s] stopEvent >> end...\n", m_tag.data());
    }

protected:
    std::string m_tag;
    std::unique_ptr<h7::CountDownLatch> m_cdt;
    long long m_sleepTimeUMs {1000};
    std::atomic_bool m_reqStop {false};
    std::atomic_bool m_started {false};
    bool m_autoStop {true};
    bool m_fixSleepStep {false};
};

}
