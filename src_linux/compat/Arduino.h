#pragma once
// Small Linux transport shim for the existing GFX and sensor drivers.
// It deliberately does not emulate ESP32, FreeRTOS, Wi-Fi or Arduino GPIO PWM.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <type_traits>
#include <thread>
#include <chrono>
#include <cstdarg>
#include <pgmspace.h>
using std::min; using std::max;
using byte=uint8_t; using boolean=bool;
using BitOrder=uint8_t;
class __FlashStringHelper;
#define F(s) (reinterpret_cast<const __FlashStringHelper*>(s))
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define HEX 16
#define DEC 10
#define MSBFIRST 1
#define LSBFIRST 0
#define PI 3.14159265358979323846
#define bitRead(v,b) (((v)>>(b))&1U)
#define bitSet(v,b) ((v)|=(1UL<<(b)))
#define bitClear(v,b) ((v)&=~(1UL<<(b)))
#define bitWrite(v,b,x) ((x)?bitSet(v,b):bitClear(v,b))
inline float radians(float v){return v*float(PI/180);}
class String:public std::string {
 public:
  using std::string::string;
  String()=default;
  String(const char* s):std::string(s?s:""){}
  String(const std::string& s):std::string(s){}
  String(const __FlashStringHelper* s):std::string(reinterpret_cast<const char*>(s)){}
  template<class T,typename std::enable_if<std::is_integral<T>::value,int>::type=0>
  String(T n):std::string(std::to_string(n)){}
  String(double n,int places=2){char b[128];std::snprintf(b,sizeof(b),"%.*f",places,n);assign(b);}
  bool isEmpty()const{return empty();}
  int indexOf(char c)const{auto p=find(c);return p==npos?-1:int(p);}
  int lastIndexOf(char c)const{auto p=rfind(c);return p==npos?-1:int(p);}
  bool startsWith(const char* s)const{return rfind(s,0)==0;}
  String substring(size_t a,size_t b=npos)const{return a>=size()?String():String(substr(a,b==npos?npos:b-a));}
  void trim(){auto a=find_first_not_of(" \t\r\n"),b=find_last_not_of(" \t\r\n");*this=a==npos?String():String(substr(a,b-a+1));}
  bool concat(const char* s,size_t n){append(s,n);return true;}
  bool concat(const char* s){append(s);return true;}
  bool concat(char c){push_back(c);return true;}
};
inline uint32_t micros(){static const auto epoch=std::chrono::steady_clock::now();return uint32_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-epoch).count());}
inline uint32_t millis(){static const auto epoch=std::chrono::steady_clock::now();return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-epoch).count());}
inline void delay(unsigned long ms){std::this_thread::sleep_for(std::chrono::milliseconds(ms));}
inline void delayMicroseconds(unsigned long us){std::this_thread::sleep_for(std::chrono::microseconds(us));}
inline void yield(){std::this_thread::yield();}
void pinMode(int pin,int mode);
void digitalWrite(int pin,int value);
int digitalRead(int pin);
class Stream {
 public:
  virtual ~Stream()=default;
  size_t print(const char* s){return std::fprintf(stderr,"%s",s);}
  size_t print(const __FlashStringHelper* s){return print(reinterpret_cast<const char*>(s));}
  size_t print(const String& s){return print(s.c_str());}
  template<class T> size_t print(T n,int base=10){if(base==16)return std::fprintf(stderr,"%llx",static_cast<unsigned long long>(n));return print(String(n));}
  void println(){print("\n");}
  template<class T> void println(const T& value){print(value);println();}
};
struct SerialOutput:public Stream {
  using Stream::println;
  void println(const String& s){std::fprintf(stderr,"%s\n",s.c_str());}
  void println(const char* s=""){std::fprintf(stderr,"%s\n",s);}
  void printf(const char* fmt,...){va_list a;va_start(a,fmt);std::vfprintf(stderr,fmt,a);va_end(a);}
};
inline SerialOutput Serial;
