#pragma once
#include <string>
#include <map>
#include <vector>
#include <cstring>
struct Preferences{
  inline static bool failWrites=false;
  inline static std::map<std::string,std::vector<uint8_t>> blobs;
  bool begin(const char*,bool){return true;}void end(){}
  size_t getBytesLength(const char* key){return blobs.count(key)?blobs[key].size():0;}
  size_t getBytes(const char* key,void* out,size_t n){if(getBytesLength(key)!=n)return 0;memcpy(out,blobs[key].data(),n);return n;}
  size_t putBytes(const char* key,const void* in,size_t n){if(failWrites)return 0;const auto* p=static_cast<const uint8_t*>(in);blobs[key]={p,p+n};return n;}
};
