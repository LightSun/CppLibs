#pragma once

#include <atomic>
#include <vector>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <thread>

namespace h7 {
template <typename T, size_t CACHE_LINE_SIZE = 64>
class SPMCQueue2 {
public:
    //default value used to avoid hold memory-longtime, like std::shared_ptr
    SPMCQueue2(size_t capacity, const T& def = T()){
        fixItem_.defVal_ = def;
        fixItem_.capacity = nextPowerOfTwo(capacity);
        fixItem_.mask_ = fixItem_.capacity - 1;
        buffer_.resize(fixItem_.capacity);
        if (fixItem_.capacity < 2) {
            throw std::invalid_argument("capacity_ < 2");
        }
        // init
        write_idx_.store(0, std::memory_order_relaxed);
        read_idx_.store(0, std::memory_order_relaxed);
    }

    ~SPMCQueue2() {
        for(auto& t: buffer_){
            t.setData(fixItem_.defVal_);
        }
    }
    //
    SPMCQueue2(const SPMCQueue2&) = delete;
    SPMCQueue2& operator=(const SPMCQueue2&) = delete;
    SPMCQueue2(SPMCQueue2&&) = delete;
    SPMCQueue2& operator=(SPMCQueue2&&) = delete;

    bool push(const T& value) {
        const uint64_t current_write = write_idx_.load(std::memory_order_relaxed);
        const uint64_t next_write = current_write + 1;

        if (next_write - read_idx_.load(std::memory_order_acquire) > fixItem_.capacity_) {
            return false;
        }
        //already have data
        if(!buffer_[next_write & fixItem_.mask_].casData(value)){
            return false;
        }
        write_idx_.store(next_write, std::memory_order_release);
        return true;
    }

    bool pop(T& value) {
        uint64_t current_read = read_idx_.load(std::memory_order_relaxed);
        uint64_t current_write = write_idx_.load(std::memory_order_acquire);
        // empty
        if (current_read == current_write) {
            return false;
        }

        const uint64_t next_read = current_read + 1;
        // CAS to read
        if (!read_idx_.compare_exchange_weak(
                current_read, next_read,
                std::memory_order_release,  // success-memory-order： update read index
                std::memory_order_relaxed   // fail-memory-order: no need
                )) {
            return false; //CAS failed
        }
        if(buffer_[next_read & fixItem_.mask_].pollData(value, fixItem_.defVal_)){
            return true;
        }
        return false;
    }
    size_t size() const {
        uint64_t w = write_idx_.load(std::memory_order_relaxed);
        uint64_t r = read_idx_.load(std::memory_order_relaxed);
        return w - r;
    }
    size_t capacity() const { return fixItem_.capacity_; }

private:
    struct alignas(CACHE_LINE_SIZE) Item{
        T data;
        std::atomic_bool hasSet {false};
        std::atomic_bool resetHandled {true};

        bool casData(const T& t){
            bool expect = false;
            //success: memory_order_release
            //success: memory_order_relaxed
            if(hasSet.compare_exchange_strong(expect, true,
                                               std::memory_order_release,
                                               std::memory_order_relaxed
                                               )){
                data = t;
                return true;
            }
            return false;
        }
        void setData(const T& t){
            hasSet.store(true, std::memory_order_release);
            data = t;
        }
        bool hasData(){
            return hasSet.load(std::memory_order_acquire);
        }
        bool pollData(T& out, const T& def){
            bool expect = true;
            if(hasSet.compare_exchange_strong(expect, false,
                                               std::memory_order_acquire,
                                               std::memory_order_relaxed)){
                out = data;
                data = def;
                return true;
            }
            return false;
        }
    };
    struct FixItem{
        size_t capacity_ = 0;
        size_t mask_ = 0;
        T defVal_;
    };
    static size_t nextPowerOfTwo(size_t n) {
        if (n == 0) return 1;
        n--;
        n |= n >> 1;
        n |= n >> 2;
        n |= n >> 4;
        n |= n >> 8;
        n |= n >> 16;
        n |= n >> 32;
        return n + 1;
    }
    alignas(CACHE_LINE_SIZE) std::atomic<uint64_t> write_idx_ = 0;
    alignas(CACHE_LINE_SIZE) std::atomic<uint64_t> read_idx_ = 0;
    alignas(CACHE_LINE_SIZE) std::vector<Item> buffer_;
    alignas(CACHE_LINE_SIZE) FixItem fixItem_;
};
}
