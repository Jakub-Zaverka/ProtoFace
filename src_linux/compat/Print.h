#pragma once
#include "Arduino.h"
class Print {
 public:
  virtual ~Print()=default;
  virtual size_t write(uint8_t)=0;
  virtual size_t write(const uint8_t* b,size_t n){size_t out=0;while(n--)out+=write(*b++);return out;}
  size_t print(const char* s){return write(reinterpret_cast<const uint8_t*>(s),std::strlen(s));}
  size_t print(const String& s){return print(s.c_str());}
  size_t print(const __FlashStringHelper* s){return print(reinterpret_cast<const char*>(s));}
  int getWriteError()const{return 0;}
  void setWriteError(int=1){}
};
