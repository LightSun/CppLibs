#pragma once

#include <list>
#include <shared_mutex>
#include <mutex>


namespace h7 {

template<typename T>
class RWLinkedList{
public:

    void clear(){
        std::unique_lock<std::shared_mutex> lck(m_mtx);
        m_list.clear();
    }

    void push_back(const T& t){
        std::unique_lock<std::shared_mutex> lck(m_mtx);
        m_list.push_back(t);
    }
    void push_front(const T& t){
        std::unique_lock<std::shared_mutex> lck(m_mtx);
        m_list.push_front(t);
    }
    bool poll_front(T& t){
        std::unique_lock<std::shared_mutex> lck(m_mtx);
        if(m_list.size() > 0){
            t = m_list.front();
            m_list.pop_front();
            return true;
        }
        return false;
    }
    bool poll_back(T& t){
        std::unique_lock<std::shared_mutex> lck(m_mtx);
        if(m_list.size() > 0){
            t = m_list.back();
            m_list.pop_back();
            return true;
        }
        return false;
    }

private:
    std::list<T> m_list;
    mutable std::shared_mutex m_mtx;
};

}

