#pragma once

#include <memory>
#include <atomic>

namespace h7 {

class HAtomicInt{
public:
    HAtomicInt(std::shared_ptr<std::atomic_int> s):m_state(s){}

    HAtomicInt(int initVal){
        m_state = std::make_shared<std::atomic_int>();
        m_state->store(initVal, std::memory_order_relaxed);
    }
    std::shared_ptr<std::atomic_int> getState(){
        return m_state;
    }
    void setValue(int val){
        m_state->store(val, std::memory_order_release);
    }
    int getValue(){
        return m_state->load(std::memory_order_acquire);
    }
    int get(){
        return m_state->load(std::memory_order_acquire);
    }
    bool cas(int old, int newV){
        return m_state->compare_exchange_strong(old, newV,
                                         std::memory_order_acq_rel,
                                         std::memory_order_relaxed);
    }
    bool casWeak(int old, int newV){
        return m_state->compare_exchange_weak(old, newV,
                                                std::memory_order_acq_rel,
                                                std::memory_order_relaxed);
    }
    HAtomicInt& operator=(int v){
        setValue(v);
        return *this;
    }
    friend bool operator==(HAtomicInt& h, int v){
        return h.getValue() == v;
    }
    friend bool operator==(HAtomicInt& h, HAtomicInt& h2){
        return h.getValue() == h2.getValue();
    }
    friend bool operator!=(HAtomicInt& h, int v){
        return h.getValue() != v;
    }
private:
    alignas(64) std::shared_ptr<std::atomic_int> m_state;
};

class HUpdateTargetValue{
public:
    void setUpdateValue(int v){
        m_update_val.store(v, std::memory_order_release);
        if(v > m_target_val.load(std::memory_order_acquire)){
            m_target_val.store(v, std::memory_order_release);
        }
    }
    //return true, if skip , false otherwise.
    bool decVar(){
        auto v = m_target_val.load(std::memory_order_acquire);
        if(v == 0){
            return false;
        }
        //check if over target
        auto old = m_already_cnt.fetch_add(1, std::memory_order_acquire);
        if(old >= v){
            m_already_cnt.store(0, std::memory_order_release);
            //update target.
            auto newV = m_update_val.load(std::memory_order_acquire);
            m_target_val.store(newV, std::memory_order_release);
            return false;
        }
        return true;
    }

private:
    std::atomic_int m_update_val {0};
    std::atomic_int m_target_val {0};
    std::atomic_int m_already_cnt {0};
};

class HAtomicBool{
public:
    HAtomicBool(std::shared_ptr<std::atomic_bool> s):m_state(s){}

    HAtomicBool(bool initVal){
        m_state = std::make_shared<std::atomic_bool>();
        m_state->store(initVal, std::memory_order_relaxed);
    }
    std::shared_ptr<std::atomic_bool> getState(){
        return m_state;
    }

    void setValue(bool val){
        m_state->store(val, std::memory_order_release);
    }
    bool getValue(){
        return m_state->load(std::memory_order_acquire);
    }
    bool cas(bool old, bool newV){
        return m_state->compare_exchange_strong(old, newV,
                                                std::memory_order_acq_rel,
                                                std::memory_order_relaxed);
    }
    bool casWeak(bool old, bool newV){
        return m_state->compare_exchange_weak(old, newV,
                                              std::memory_order_acq_rel,
                                              std::memory_order_relaxed);
    }
    HAtomicBool& operator=(bool v){
        setValue(v);
        return *this;
    }
    explicit operator bool(){
        return getValue();
    }

private:
    /*alignas(64)*/ std::shared_ptr<std::atomic_bool> m_state;
};

//std::atomic_int
template<typename AtomicType, typename BaseType>
class HRawAtomic{
    typedef HRawAtomic<AtomicType,BaseType> SelfType;
public:
    HRawAtomic(std::shared_ptr<AtomicType> s):m_state(s){}

    HRawAtomic(BaseType initVal){
        m_state = std::make_shared<AtomicType>();
        m_state->store(initVal, std::memory_order_relaxed);
    }
    void setValue(BaseType val){
        m_state->store(val, std::memory_order_release);
    }
    BaseType getValue(){
        return m_state->load(std::memory_order_acquire);
    }
    BaseType get(){
        return m_state->load(std::memory_order_acquire);
    }
    bool cas(BaseType old, BaseType newV){
        return m_state->compare_exchange_strong(old, newV,
                                                std::memory_order_acq_rel,
                                                std::memory_order_relaxed);
    }
    bool casWeak(BaseType old, BaseType newV){
        return m_state->compare_exchange_weak(old, newV,
                                              std::memory_order_acq_rel,
                                              std::memory_order_relaxed);
    }
    SelfType& operator=(BaseType v){
        setValue(v);
        return *this;
    }
    friend bool operator==(SelfType& h, BaseType v){
        return h.getValue() == v;
    }
    friend bool operator==(SelfType& h, SelfType& h2){
        return h.getValue() == h2.getValue();
    }
    friend bool operator!=(SelfType& h, BaseType v){
        return h.getValue() != v;
    }
    friend BaseType operator-(SelfType& end, SelfType& start){
        return end.getValue() - start.getValue();
    }
private:
    std::shared_ptr<AtomicType> m_state;
};

template<typename AtomicType, typename BaseType>
class HRawAtomic2{
    typedef HRawAtomic2<AtomicType,BaseType> SelfType;
public:
    HRawAtomic2(BaseType initVal){
        m_state.store(initVal, std::memory_order_relaxed);
    }
    void setValue(BaseType val){
        m_state.store(val, std::memory_order_release);
    }
    BaseType getValue(){
        return m_state.load(std::memory_order_acquire);
    }
    BaseType get(){
        return m_state.load(std::memory_order_acquire);
    }
    BaseType fetchAdd(int v){
        m_state.fetch_add(v);
    }
    bool cas(BaseType old, BaseType newV){
        return m_state.compare_exchange_strong(old, newV,
                                                std::memory_order_acq_rel,
                                                std::memory_order_relaxed);
    }
    bool casWeak(BaseType old, BaseType newV){
        return m_state.compare_exchange_weak(old, newV,
                                              std::memory_order_acq_rel,
                                              std::memory_order_relaxed);
    }
    SelfType& operator=(BaseType v){
        setValue(v);
        return *this;
    }
    friend bool operator==(SelfType& h, BaseType v){
        return h.getValue() == v;
    }
    friend bool operator==(SelfType& h, SelfType& h2){
        return h.getValue() == h2.getValue();
    }
    friend bool operator!=(SelfType& h, BaseType v){
        return h.getValue() != v;
    }
    friend BaseType operator-(SelfType& end, SelfType& start){
        return end.getValue() - start.getValue();
    }
private:
    AtomicType m_state;
};

typedef HRawAtomic<std::atomic_llong,long long> HAtomicLLong;
typedef HRawAtomic<std::atomic_int,int> HAtomicInt2;

typedef HRawAtomic2<std::atomic_llong,long long> HAtomic2LLong;
typedef HRawAtomic2<std::atomic_int,int> HAtomic2Int;
typedef HRawAtomic2<std::atomic_bool,bool> HAtomic2Bool;
template<typename T>
using HAtomic2Ptr = HRawAtomic2<std::atomic<T*>,T*>;

template <typename T>
class HAtomicObject{
    using Type = std::shared_ptr<T>;
public:
    HAtomicObject(){
    }
    void set(const Type& t){
        std::atomic_store_explicit(&m_obj, t, std::memory_order_release);
    }
    Type get(){
        return std::atomic_load_explicit(&m_obj, std::memory_order_acquire);
    }
    Type exchange(const Type& t){
        return std::atomic_exchange_explicit(&m_obj, t, std::memory_order_release);
    }
    //success to std::memory_order_seq_cst ?
    bool cas(Type& old, const Type& nv){
        return std::atomic_compare_exchange_strong_explicit(&m_obj, old, nv,
                   std::memory_order_acq_rel, std::memory_order_relaxed);
    }
    bool casWeak(Type& old, const Type& nv){
        return std::atomic_compare_exchange_weak_explicit(&m_obj, old, nv,
                  std::memory_order_acq_rel, std::memory_order_relaxed);
    }
private:
    Type m_obj;
};

template <typename T>
class HAtomicObject2{
    using Type = T;
public:
    HAtomicObject2(){
    }
    void set(const Type& t){
        std::atomic_store_explicit(&m_obj, t, std::memory_order_release);
    }
    Type get(){
        return std::atomic_load_explicit(&m_obj, std::memory_order_acquire);
    }
    Type exchange(const Type& t){
        return std::atomic_exchange_explicit(&m_obj, t, std::memory_order_release);
    }
    //success to std::memory_order_seq_cst ?
    bool cas(Type& old, const Type& nv){
        return std::atomic_compare_exchange_strong_explicit(&m_obj, old, nv,
                                                            std::memory_order_acq_rel, std::memory_order_relaxed);
    }
    bool casWeak(Type& old, const Type& nv){
        return std::atomic_compare_exchange_weak_explicit(&m_obj, old, nv,
                                                          std::memory_order_acq_rel, std::memory_order_relaxed);
    }
private:
    Type m_obj;
};

}
