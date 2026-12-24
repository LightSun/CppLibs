#pragma once

#include <vector>
#include <set>
#include <unordered_map>
#include <functional>
#include <string>
//#include "core/src/common.h"

namespace med_qa {

template <typename T>
std::string concat(const std::vector<T>& vec, const std::string& sep){
    std::string ret;
    ret.reserve(4096);
    const int size = vec.size();
    for(int i = 0 ; i < size ; ++i){
        ret.append(std::to_string(vec[i]));
        if( i != size - 1){
            ret.append(sep);
        }
    }
    return ret;
}
static inline std::string concatStr(const std::vector<std::string>& vec, const std::string& sep){
    std::string ret;
    ret.reserve(4096);
    const int size = vec.size();
    for(int i = 0 ; i < size ; ++i){
        ret.append(vec[i]);
        if( i != size - 1){
            ret.append(sep);
        }
    }
    return ret;
}

template <typename T>
std::vector<T> merge(const std::vector<std::vector<T>>& vec, bool removeDup){
    std::vector<T> ret;
    if(removeDup){
        std::set<std::vector<T>> set(vec.begin(), vec.end());
        auto it = set.begin();
        for(;it != set.end(); ++it){
            ret.insert(ret.end(), it->begin(), it->end());
        }
    }else{
        const int size = vec.size();
        for(int i = 0 ; i < size ; ++i){
            ret.insert(ret.end(), vec[i].begin(), vec[i].end());
        }
    }
    return ret;
}

template <typename T,typename R>
std::vector<R> extract(const std::vector<std::vector<T>>& vec,
                       std::function<R(const std::vector<T>&)> func){

    std::vector<R> ret;
    const int size = vec.size();
    for(int i = 0 ; i < size ; ++i){
        ret.push_back(func(vec[i]));
    }
    return ret;
}

template <typename T>
T avg(const std::vector<T>& vec){
    T sum = 0;
    const int size = vec.size();
    for(int i = 0 ; i < size ; ++i){
        sum += vec[i];
    }
    return size > 0 ? sum / size : 0;
}

template <typename T>
bool contains(const std::vector<T>& vec, const T& t){
    const int size = vec.size();
    for(int i = 0 ; i < size ; ++i){
        if(vec[i] == t) return true;
    }
    return false;
}

template <typename T>
bool setContains(const std::set<T>& vec, const T& t){
    auto it = vec.begin();
    for(; it != vec.end(); ++it){
        if(*it == t) return true;
    }
    return false;
}

template <typename T>
bool containsAny(const std::vector<T>& vec1, const std::vector<T>& vec2){
    if(vec1.empty()) return false;
    for(auto& it : vec2){
        if(contains(vec1, it)){
            return true;
        }
    }
    return false;
}

template <typename T>
std::vector<T> vecBoth(const std::vector<T>& vec1,
                            const std::vector<T>& vec2){
    std::vector<T> list;
    for(auto& v : vec1){
        if(contains<T>(vec2, v)){
            list.push_back(v);
        }
    }
    return list;
}

template <typename T>
std::set<T> vecBoth2set(const std::vector<T>& vec1,
                       const std::vector<T>& vec2){
    std::set<T> list;
    for(auto& v : vec1){
        if(contains<T>(vec2, v)){
            list.insert(v);
        }
    }
    return list;
}

template <typename T>
bool isSubVec(const std::vector<T>& vec,
                            const std::vector<T>& sub){
    if(sub.size() == 0){
        return false;
    }
    for(auto& s : sub){
        if(!contains<T>(vec, s)){
            return false;
        }
    }
    return true;
}

template <typename T>
int indexOf(const std::vector<T>& vec, const T& t){
    const int size = vec.size();
    for(int i = 0 ; i < size ; ++i){
        if(vec[i] == t) return i;
    }
    return -1;
}

template <typename T>
bool maxElement(const std::vector<T>& vec, T& outT){
    const int size = vec.size();
    if(size > 0){
        int maxIdx = 0;
        for(int i = 1 ; i < size ; ++i){
            if(vec[i] > vec[maxIdx]){
                maxIdx = i;
            }
        }
        outT = vec[maxIdx];
        return true;
    }
    return false;
}

template <typename T>
T findMaxTimes(const std::vector<T>& vec){
    std::unordered_map<T, int> cntMap;
    int size = vec.size();
    for(int i = 0 ; i < size ; ++i){
        auto it = cntMap.find(vec[i]);
        if(it != cntMap.end()){
            it->second ++;
        }else{
            cntMap[vec[i]] = 1;
        }
    }
    auto it = cntMap.begin();
    int maxCnt = 0;
    T key;
    for(;it != cntMap.end();++it){
        if(it->second > maxCnt){
            key = it->first;
            maxCnt = it->second;
        }
    }
    //assert(maxCnt > 0);
    return key;
}

template <typename T>
bool vecEquals(const std::vector<T>& vec1, const std::vector<T>& vec2){
    if(vec1.size() != vec2.size()) return false;
    const int size = vec1.size();
    for(int i = 0 ; i < size ; ++i){
        if(vec1[i] != vec2[i]){
            return false;
        }
    }
    return true;
}

template <typename T>
bool vecAllNotEquals(const std::vector<T>& vec1, const std::vector<T>& vec2){
    if(vec1.size() != vec2.size()) return false;
    const int size = vec1.size();
    for(int i = 0 ; i < size ; ++i){
        if(vec1[i] == vec2[i]){
            return false;
        }
    }
    return true;
}

template<typename It, typename T>
It find_nearest(It first, It last, const T& k) {
    if (first == last) return last;

    auto it = std::lower_bound(first, last, k);   // 第一个 >= k

    if (it == first) return first;                 // k 小于等于所有元素
    if (it == last)  return std::prev(last);       // k 大于所有元素
    if (*it == k)    return it;                    // ⭐ 相等优先，直接返回

    // 此时 *prev(it) < k < *it，两者都是候选
    auto prev_it = std::prev(it);
    // 因为 prev_it < k < it，差值都非负，直接比较即可
    return (k - *prev_it <= *it - k) ? prev_it : it;
}
template <typename T>
bool setEquals(const std::set<T>& vec1,
                            const std::set<T>& vec2){
    if(vec1.size() != vec2.size()){
        return false;
    }
    for(auto& v: vec1){
        if(!setContains<T>(vec2, v)){
            return false;
        }
    }
    return true;
}

template <typename T>
std::set<T> vec2set(const std::vector<T>& vec1){
    std::set<T> vset;
    for(auto& e : vec1){
        vset.insert(e);
    }
    return vset;
}

template <typename T>
bool setEquals2(const std::vector<T>& vec1,
                            const std::vector<T>& vec2){

    auto set1 = vec2set<T>(vec1);
    auto set2 = vec2set<T>(vec2);
    return setEquals<T>(set1, set2);
}

template <typename T>
std::vector<int> sortReturnIndex(std::vector<T> &array,int start, int end,
                                 bool sortArray, bool desc) {

    //MED_ASSERT(start >=0 && start < end);
    //MED_ASSERT(end > 0 && end <= (int)array.size());
    //array not changed
    const int array_len = end - start;
    std::vector<int> indexes(array_len, 0);
    for (int i = 0; i < array_len; ++i){
        indexes[i] = i + start;
    }
    if(desc){
        std::sort(
          indexes.begin(), indexes.end(),
          [&array](int pos1, int pos2) {
            return array[pos1] != array[pos2] ? (array[pos1] > array[pos2])
                                              : (pos1 > pos2);
        });
    }else{
        std::sort(
          indexes.begin(), indexes.end(),
          [&array](int pos1, int pos2) {
            return array[pos1] != array[pos2] ? (array[pos1] < array[pos2])
                                              : (pos1 < pos2);
        });
    }
    if(sortArray){
        std::vector<T> copyArr(array);
        for(int i = 0 ; i < array_len ; i ++){
            array[i + start] = copyArr[indexes[i]];
        }
    }
    return indexes;
}

template <typename T, typename Cmp>
std::vector<int> sortReturnIndexV2(std::vector<T> &array,int start, int end,
                                 bool sortArray, bool desc, Cmp cmp) {

    //MED_ASSERT(start >=0 && start < end);
    //MED_ASSERT(end > 0 && end <= (int)array.size());
    //array not changed
    const int array_len = end - start;
    std::vector<int> indexes(array_len, 0);
    for (int i = 0; i < array_len; ++i){
        indexes[i] = i + start;
    }
    if(desc){
        std::sort(
            indexes.begin(), indexes.end(), cmp);
    }else{
        std::sort(
            indexes.begin(), indexes.end(), cmp);
    }
    if(sortArray){
        std::vector<T> copyArr(array);
        for(int i = 0 ; i < array_len ; i ++){
            array[i + start] = copyArr[indexes[i]];
        }
    }
    return indexes;
}

template <typename T>
std::vector<int> sortReturnIndex2(std::vector<T> &array,
                                 bool sortArray, bool desc) {
    return sortReturnIndex<T>(array, 0, array.size(), sortArray, desc);
}

template <typename T, typename Cmp>
std::vector<int> sortReturnIndex2V2(std::vector<T> &array,
                                  bool sortArray, bool desc, Cmp cmp) {
    return sortReturnIndexV2<T, Cmp>(array, 0, array.size(), sortArray, desc, cmp);
}

static inline std::vector<float> generateProbs(int label, float prob, int len){
    std::vector<float> l(len, 0);
    l[label + 1] = prob;
    l[0] = label + 1;
    return l;
}

//------------------------------

}
