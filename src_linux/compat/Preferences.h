#pragma once
#include "Arduino.h"
#include <vector>
namespace proto::linuxio {
extern std::string stateDirectory;
bool atomicWrite(const std::string&,const uint8_t*,size_t);
std::vector<uint8_t> readState(const std::string&);
}
class Preferences {
 public:
  bool begin(const char*,bool=false){return true;}
  void end(){}
  size_t getBytesLength(const char* k){return proto::linuxio::readState(k).size();}
  size_t getBytes(const char* k,void* p,size_t n){auto b=proto::linuxio::readState(k);n=std::min(n,b.size());std::memcpy(p,b.data(),n);return n;}
  size_t putBytes(const char* k,const void* p,size_t n){return proto::linuxio::atomicWrite(k,static_cast<const uint8_t*>(p),n)?n:0;}
  String getString(const char* k,const char* fallback){auto b=proto::linuxio::readState(k);return b.empty()?String(fallback):String(reinterpret_cast<const char*>(b.data()),b.size());}
  size_t putString(const char* k,const String& s){return putBytes(k,s.data(),s.size());}
};
