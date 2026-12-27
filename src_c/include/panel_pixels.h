#pragma once
#include "panel_rgb888.h"
namespace proto {
// Legacy two-plane truncation AFTER brightness, spread over the full range.
inline Rgb888 emotePanelColor(uint16_t c,uint8_t bits=8){
  // The library rounds linear input to the selected depth. Supply aligned
  // codes, as with dithering, so e.g. legacy level 2 stays 2 at two bits.
  unsigned step=((1u<<bits)-1u)/3u;
  return {uint8_t((((c>>14)&3)*step)<<(8-bits)),
    uint8_t((((c>>9)&3)*step)<<(8-bits)),uint8_t((((c>>3)&3)*step)<<(8-bits))};
}
inline Rgb888 mirrorPanelColor(const uint8_t* p,float brightness,uint8_t bits,int index){
  return ditherPanelColor({uint8_t(p[0]*brightness),uint8_t(p[1]*brightness),uint8_t(p[2]*brightness)},bits,index);
}
// Sink is the library adapter (or a recording sink in host tests). Write every
// pixel of the inactive buffer before the single publication operation.
template<class Sink,class Pixel>
void presentPanelFrame(Sink& sink,Pixel pixel){
  for(int i=0;i<128*32;++i){
    auto c=pixel(i);sink.drawPixelRGB888(i%128,i/128,c.r,c.g,c.b);
  }
  sink.flipDMABuffer();
}
}
