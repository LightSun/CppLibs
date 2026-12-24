#pragma once

#include <random>
#include <memory.h>
#include <fstream>
#include <algorithm>
#include <random>
#include <string>

#include "core/src/common.h"
#include "core/src/hash.h"

namespace med {

using String = std::string;
using CString = const std::string&;
using uint64 = unsigned long long;

class _MedEncoder{
public:
    static uint64 simpleHash(const void* data, uint64 len){
        char* buf = (char*)data;
        String str = String(buf, 16) + String(buf + len - 16, 16);
        return fasthash64(str.data(), str.length(), 11);
    }
    static String encode(const void* data, uint64 len){
        MED_ASSERT(len >= 32);
        char* buf = (char*)data;
        auto hash = simpleHash(data, len);
        short val = (short)rand();
        const int headLen = sizeof(uint64) + sizeof (short);
        std::vector<char> head;
        head.resize(headLen);
        memcpy(head.data(), &hash, sizeof(uint64));
        memcpy(head.data() + sizeof(uint64), &val, sizeof(short));
        //
        String headStr = String(head.data(), headLen);
        std::mt19937 gen;
        std::shuffle(head.begin(), head.end(), gen);
        return headStr + String(buf, len)
                + String(head.data(), 3);
    }
    static String decodeByContent(const char* cs_data, size_t fsize, bool strict){
        const int headLen = sizeof(uint64) + sizeof (short);
        if(fsize <= headLen + 3 + 32){
            String msg = "file length is error. ";
            if(strict){
                MED_ASSERT_X(false, msg);
            }else{
                printf("(may be check)%s\n", msg.data());
            }
            return "";
        }
        const uint64 realSize = fsize - headLen - 3;
        uint64 existHash;
        memcpy(&existHash, cs_data, sizeof(uint64));
        auto comHash = simpleHash(cs_data + headLen, realSize);
        if(comHash != existHash){
            if(strict){
                MED_ASSERT_X(false, "parse_hash error!");
            }else{
                printf("(may be check)hash error.\n");
            }
            return "";
        }
        return String(cs_data + headLen, realSize);
    }
    static String decode(CString filePath, bool strict){
        std::ifstream engineFile(filePath.c_str(), std::ios::binary);
        if(!engineFile.is_open()){
            if(strict){
                MED_ASSERT_X(false, filePath);
            }else{
                printf("open file failed(may be check). %s\n", filePath.data());
            }
            return "";
        }
        engineFile.seekg(0, std::ios_base::end);
        uint64 fsize = engineFile.tellg();
        engineFile.seekg(0, std::ios_base::beg);
        MED_ASSERT_X(fsize > 0, fsize);
        //
        String engData;
        engData.resize(fsize);
        engineFile.read((char*)engData.data(), fsize);
        engineFile.close();
        //
        return decodeByContent(engData.data(), engData.length(), strict);
    }
    static std::shared_ptr<std::vector<char>> readContent(CString filePath){
        std::ifstream engineFile(filePath.c_str(), std::ios::binary);
        MED_ASSERT(engineFile.is_open());
        engineFile.seekg(0, std::ios_base::end);
        long fsize = engineFile.tellg();
        engineFile.seekg(0, std::ios_base::beg);
        MED_ASSERT_X(fsize > 0, fsize);

        auto mEngineData = std::shared_ptr<std::vector<char>>(new std::vector<char>(fsize));
        engineFile.read(mEngineData->data(), fsize);
        engineFile.close();
        return mEngineData;
    }
};
}
