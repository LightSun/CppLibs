#pragma once

#include <functional>
#include <unordered_map>
#include <vector>
#include <shared_mutex>
#include "utils/locks.h"

namespace h7 {
//string, cacheItem
template<typename K, typename V, class Lock = NullLock>
class FixedOrderMap{
    typedef Lock Lock_type;
    using Guard = std::lock_guard<Lock_type>;
    using Pair = std::pair<K,V>;
public:
    FixedOrderMap(int size){
        m_vec.resize(size);
    }

    int getTotaoCapcity()const{
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        return m_vec.size();
    }
    int getUsedCapcity(){
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        return m_usedIdx + 1;
    }

    void clear(){
         std::unique_lock<std::shared_mutex> lck(m_mutex);
        m_vec.clear();
        m_map.clear();
    }

    V* requireItem(const K& k){
        std::unique_lock<std::shared_mutex> lck(m_mutex);
        if(m_usedIdx < m_vec.size() - 1){
            ++m_usedIdx;
        }else{
            m_usedIdx = 0;
            //remove 0
            m_map.erase(m_vec[0].first);
        }
        auto& item = m_vec[m_usedIdx];
        item.first = k;
        m_map[k] = &item;
        return &item.second;
    }
    V* getItem(const K& k){
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        auto it = m_map.find(k);
        if(it != m_map.end()){
            return &it->second->second;
        }
        return nullptr;
    }
    std::shared_ptr<V> removeItem(const K& k){
        std::unique_lock<std::shared_mutex> lck(m_mutex);
        auto it = m_map.find(k);
        if(it != m_map.end()){
            std::shared_ptr<V> val = it->second->second;
            m_map.erase(it);
            return val;
        }
        return nullptr;
    }
    void setItem(const K& k, std::shared_ptr<V> v){
        std::unique_lock<std::shared_mutex> lck(m_mutex);
        if(m_usedIdx < m_vec.size() - 1){
            ++m_usedIdx;
        }else{
            m_usedIdx = 0;
        }
        m_map.erase(m_vec[m_usedIdx].first);
        //
        auto& item = m_vec[m_usedIdx];
        item.first = k;
        item.second = v;
        m_map[k] = &item;
    }
    std::vector<K> getKeys(){
        std::vector<K> keys;
        keys.reserve(m_map.size());
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        for(auto& [k,v]: m_map){
            keys.push_back(k);
        }
        return keys;
    }
    void visitItems(std::function<void(int, std::pair<K,V>* p)> func){
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        func(m_usedIdx + 1, nullptr);
        for(int i = 0 ; i <= m_usedIdx ; ++i){
            auto& item = m_vec[i];
            func(i, &item);
        }
    }
    template<typename Func>
    long long memorySize(Func func){
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        long long total = 0;
        const int size = m_vec.size();
        total += sizeof(K) * size;
        for(int i = 0 ; i < size ; ++i){
            total += func(m_vec[i].second);
        }
        return total;
    }
private:
    int m_usedIdx {-1};
    std::vector<Pair> m_vec;
    std::unordered_map<K,Pair*> m_map;
    mutable std::shared_mutex m_mutex;
};

template<typename K, typename V>
class SharedFixedOrderMap{
public:
    using Pair = std::pair<K,std::shared_ptr<V>>;
    SharedFixedOrderMap(int size, const K& def){
        m_vec.resize(size);
        for(auto& e: m_vec){
            e.first = def;
        }
    }

    void clear(){
        std::unique_lock<std::shared_mutex> lck(m_mutex);
        m_vec.clear();
        m_map.clear();
    }

    int getTotaoCapcity()const{
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        return m_vec.size();
    }
    int getUsedCapcity(){
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        return m_usedIdx + 1;
    }

    std::shared_ptr<V> requireItem(const K& k){
        std::unique_lock<std::shared_mutex> lck(m_mutex);
        if(m_usedIdx < m_vec.size() - 1){
            ++m_usedIdx;
        }else{
            m_usedIdx = 0;
        }
        m_map.erase(m_vec[m_usedIdx].first);
        //
        auto& item = m_vec[m_usedIdx];
        item.first = k;
        item.second = std::make_shared<V>();
        m_map[k] = &item;
        return item.second;
    }

    std::shared_ptr<V> getItem(const K& k){
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        auto it = m_map.find(k);
        if(it != m_map.end()){
            return it->second->second;
        }
        return nullptr;
    }
    std::shared_ptr<V> removeItem(const K& k){
        std::unique_lock<std::shared_mutex> lck(m_mutex);
        auto it = m_map.find(k);
        if(it != m_map.end()){
            std::shared_ptr<V> val = it->second->second;
            m_map.erase(it);
            return val;
        }
        return nullptr;
    }
    void setItem(const K& k, std::shared_ptr<V> v){
        std::unique_lock<std::shared_mutex> lck(m_mutex);
        if(m_usedIdx < m_vec.size() - 1){
            ++m_usedIdx;
        }else{
            m_usedIdx = 0;
        }
        m_map.erase(m_vec[m_usedIdx].first);
        //
        auto& item = m_vec[m_usedIdx];
        item.first = k;
        item.second = v;
        m_map[k] = &item;
    }
    std::vector<K> getKeys(){
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        std::vector<K> keys;
        keys.reserve(m_map.size());
        for(auto& [k,v]: m_map){
            keys.push_back(k);
        }
        return keys;
    }
    void visitItems(std::function<void(int, Pair* p)> func){
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        func(m_usedIdx + 1, nullptr);
        for(int i = 0 ; i <= m_usedIdx ; ++i){
            auto& item = m_vec[i];
            func(i, &item);
        }
    }
    template<typename Func>
    long long memorySize(Func func){
        std::shared_lock<std::shared_mutex> lck(m_mutex);
        long long total = 0;
        const int size = m_vec.size();
        total += sizeof(K) * size;
        for(int i = 0 ; i < size ; ++i){
            total += func(m_vec[i].second);
        }
        return total;
    }
private:
    int m_usedIdx {-1};
    mutable std::shared_mutex m_mutex;
    std::vector<Pair> m_vec;
    std::unordered_map<K,Pair*> m_map;
};
}
