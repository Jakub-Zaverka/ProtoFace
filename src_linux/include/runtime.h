#pragma once
#include <atomic>
#include <array>
#include <string>
#include <cstdint>
namespace proto::linuxio {
struct Options {
  std::string assets="/usr/share/protoface",config="/etc/protoface/settings.toml",state="/var/lib/protoface";
  std::string i2c="/dev/i2c-1",gpio="/dev/gpiochip0",network="/usr/libexec/protoface-network";
  bool headless=false,manageNetwork=true,panelTest=false,swapHalves=false;
  int httpPort=80,panelBits=8,slowdown=1,runSeconds=0;
};
extern Options options;
extern std::atomic<bool> running;
uint32_t randomWord();
void releaseGpio();
bool gpioReady(int pin);
inline uint8_t normalizeFan(uint8_t index){return index?2:0;}
inline int fanPercent(uint8_t index){return index?100:0;}
struct Button {
  bool stable=false,candidate=false;
  uint32_t changedAt=0;
  bool rising(bool down,uint32_t now){
    if(down!=candidate){candidate=down;changedAt=now;}
    if(candidate!=stable&&uint32_t(now-changedAt)>=25){stable=candidate;return stable;}
    return false;
  }
};
}
