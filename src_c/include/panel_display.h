#pragma once
#include <Adafruit_Protomatter.h>
#include "panel_rgb888.h"
namespace proto {
// Uses the pinned Protomatter 1.7.1 C scan engine. Its Arduino RGB565 wrapper
// clamps to six planes, so RGB888 has a separate, local conversion adapter.
class PanelDisplay : public GFXcanvas16 {
  Protomatter_core core{};
  ProtomatterStatus initialized;
  bool running=false;
  uint32_t allocatedBufferBytes=0,minimumPeriod=0;
  uint32_t refreshAt=0,refreshFrames=0;
  float measuredRefresh=0;
  bool selectDepth(uint8_t bits);
  void swap();
 public:
  PanelDisplay(uint8_t bits,uint8_t* rgb,uint8_t* address);
  ~PanelDisplay();
  ProtomatterStatus begin();
  bool show(uint8_t bits,bool dither=false);
  bool show888(const uint8_t* rgb,float brightness,uint8_t bits);
  uint8_t depth()const{return running?core.numPlanes:0;}
  float refreshHz();
};
}
