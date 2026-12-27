#pragma once
#include "Arduino.h"
#include <stdexcept>
#define SPI_MODE0 0
#define SPI_MODE1 1
#define SPI_MODE2 2
#define SPI_MODE3 3
#define SPI_HAS_TRANSACTION 1
class SPISettings {public:SPISettings(uint32_t=0,uint8_t=MSBFIRST,uint8_t=SPI_MODE0){}};
// The original drivers compile their unused SPI overloads too. No SPI pins may
// be requested: GPIO7..11 belong to HUB75.
class SPIClass {
 public:
  void begin(){throw std::runtime_error("SPI is unsupported: pins reserved for HUB75");}
  void beginTransaction(SPISettings){begin();}
  void endTransaction(){}
  uint8_t transfer(uint8_t){begin();return 0;}
  void transfer(void*,size_t){begin();}
  void setBitOrder(uint8_t){}
  void setDataMode(uint8_t){}
  void setClockDivider(uint32_t){}
};
inline SPIClass SPI;
