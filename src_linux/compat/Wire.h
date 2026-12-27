#pragma once
#include "Arduino.h"
#include <vector>
class TwoWire {
  int fd=-1;uint8_t address=0;std::vector<uint8_t> tx,pending,rx;size_t pos=0;
 public:
  ~TwoWire();
  void begin();void end();
  void setClock(uint32_t){} // Linux bus frequency is set in device tree.
  void setTimeOut(unsigned);
  void beginTransmission(uint8_t a){address=a;tx.clear();}
  size_t write(uint8_t b){tx.push_back(b);return 1;}
  size_t write(const uint8_t* b,size_t n){tx.insert(tx.end(),b,b+n);return n;}
  uint8_t endTransmission(bool stop=true);
  size_t requestFrom(uint8_t a,uint8_t n,uint8_t stop=true);
  int available()const{return int(rx.size()-pos);}
  int read(){return pos<rx.size()?rx[pos++]:-1;}
};
extern TwoWire Wire;
