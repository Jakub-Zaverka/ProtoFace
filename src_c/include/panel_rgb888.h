#pragma once
#include <cstddef>
#include <cstdint>
namespace proto {
struct Rgb888 { uint8_t r,g,b; };
// Ordered spatial dithering only: the threshold never changes with time.
// Shared RGB thresholds preserve neutral grays. Output is bitplane-aligned.
inline uint8_t ditherPanelChannel(uint8_t value,uint8_t bits,int x,int y){
  if(bits==8)return value;
  constexpr uint8_t bayer[]={0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};
  unsigned levels=(1u<<bits)-1u,scaled=value*levels;
  unsigned level=scaled/255u,remainder=scaled%255u;
  unsigned rank=bayer[(y&3)*4+(x&3)];
  if(remainder*32u>(rank*2u+1u)*255u&&level<levels)++level;
  return uint8_t(level<<(8-bits));
}
inline Rgb888 ditherPanelColor(Rgb888 c,uint8_t bits,int index){
  int x=index%128,y=index/128;
  return {ditherPanelChannel(c.r,bits,x,y),ditherPanelChannel(c.g,bits,x,y),ditherPanelChannel(c.b,bits,x,y)};
}
struct PanelScanLayout {
  uint8_t bits;
  uint32_t bufferBytes,minPeriod;
};
inline PanelScanLayout panelScanLayout(uint8_t bits,uint32_t minimumPeriod){
  // Match Protomatter 1.7.1 / ESP32-S3: 40 MHz timer, 250 Hz target, 16 row pairs.
  uint32_t period=40000000u/250u/16u/((1u<<bits)-1u);
  return {bits,uint32_t(128*16*bits),period>minimumPeriod?period:minimumPeriod};
}
template<class Core>
void applyPanelScanLayout(Core& core,const PanelScanLayout& layout){
  core.numPlanes=layout.bits;core.bufferSize=layout.bufferBytes;
  core.minPeriod=core.bitZeroPeriod=layout.minPeriod;
  core.activeBuffer=0;core.swapBuffers=false;core.frameCount=0;
  core.plane=layout.bits-1;core.row=15;core.prevRow=14;
}
inline Rgb888 expand565(uint16_t c){
  unsigned r=(c>>11)&31,g=(c>>5)&63,b=c&31;
  uint8_t rr=uint8_t((r<<3)|(r>>2)),bb=uint8_t((b<<3)|(b>>2));
  return {rr,uint8_t(r==b&&(g>>1)==r?rr:(g<<2)|(g>>4)),bb};
}
// MatrixPortal S3: one 128x32 chain, byte-format DMA, no scanline padding.
// Caller supplies the inactive DMA buffer and the six core-provided GPIO masks.
template<class Pixel>
bool encodePanel888(uint8_t* output,size_t size,const uint8_t* masks,uint8_t bits,Pixel pixel){
  if(bits<2||bits>8||size!=size_t(128*16*bits))return false;
  for(int row=0;row<16;++row)for(int plane=0;plane<bits;++plane){
    uint8_t bit=uint8_t(1u<<(8-bits+plane));
    for(int x=0;x<128;++x){
      auto upper=pixel(row*128+x),lower=pixel((row+16)*128+x);
      output[(row*bits+plane)*128+x]=
        (upper.r&bit?masks[0]:0)|(upper.g&bit?masks[1]:0)|(upper.b&bit?masks[2]:0)|
        (lower.r&bit?masks[3]:0)|(lower.g&bit?masks[4]:0)|(lower.b&bit?masks[5]:0);
    }
  }
  return true;
}
}
