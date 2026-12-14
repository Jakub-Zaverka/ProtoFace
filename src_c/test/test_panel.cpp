#include "panel_display.h"
#include "panel_pixels.h"
#include <array>
#include <cassert>
#include <iostream>
using namespace proto;
struct RecordingDisplay : PanelDisplay {
  unsigned starts=0,blanks=0,frames=0;
  bool succeeds=true;
  bool begin()override{++starts;return succeeds;}
  bool present565(const uint16_t*,PanelMode)override{++frames;return true;}
  bool present888(const uint8_t*,float)override{++frames;return true;}
  bool blank()override{++blanks;return true;}
  PanelStats stats()override{return {};}
  const char* error()const override{return "test";}
};
struct RecordingSink {
  unsigned written=0,flips=0;
  std::array<Rgb888,4096> pixels{};
  void drawPixelRGB888(int x,int y,uint8_t r,uint8_t g,uint8_t b){
    assert(flips==0&&x==int(written%128)&&y==int(written/128));
    pixels[written++]={r,g,b};
  }
  void flipDMABuffer(){assert(written==4096);++flips;}
};
int main(){
  RecordingDisplay display;PanelOutput output;
  assert(output.setEnabled(display,false)&&display.starts==0&&!output.ready());
  for(int cycle=0;cycle<1000;++cycle){
    assert(output.setEnabled(display,true)&&output.ready());
    // Brightness / mirror start-stop only submit frames to the same driver.
    display.present888(nullptr,.3f);display.present565(nullptr,PanelMode::Mirror);
    display.present565(nullptr,PanelMode::Emote);
    assert(output.setEnabled(display,true));
    assert(output.setEnabled(display,false)&&!output.ready());
    assert(output.setEnabled(display,false));
  }
  assert(display.starts==1&&display.blanks==1000&&display.frames==3000);
  RecordingDisplay failed;failed.succeeds=false;PanelOutput failure;
  for(int cycle=0;cycle<100;++cycle){
    assert(!failure.setEnabled(failed,true)&&!failure.ready());
    failure.setEnabled(failed,false);
  }
  assert(failed.starts==1&&failed.blanks==0);
  for(uint8_t bits:{2,4,6,8}){
    for(unsigned value=0;value<65536;++value){
      auto c=emotePanelColor(uint16_t(value),bits);
      unsigned step=((1u<<bits)-1)/3;
      assert(unsigned(c.r>>(8-bits))==((value>>14)&3)*step);
      assert(unsigned(c.g>>(8-bits))==((value>>9)&3)*step);
      assert(unsigned(c.b>>(8-bits))==((value>>3)&3)*step);
    }
    unsigned last=0;
    for(unsigned v=0;v<256;++v){
      unsigned sum=0;
      for(int y=0;y<4;++y)for(int x=0;x<4;++x){
        uint8_t input[]={uint8_t(v),uint8_t(v),uint8_t(v)};
        auto c=mirrorPanelColor(input,1.f,bits,y*128+x);
        assert(c.r==c.g&&c.g==c.b);
        sum+=c.r>>(8-bits);
        if(bits==8)assert(c.r==v);
        auto dim=mirrorPanelColor(input,.5f,8,y*128+x);
        assert(dim.r==v/2&&dim.g==dim.r&&dim.b==dim.r);
      }
      assert(sum>=last);last=sum;
      if(v==0)assert(sum==0);
      if(v==255)assert(sum==16*((1u<<bits)-1));
    }
  }
  RecordingSink sink;
  presentPanelFrame(sink,[](int i){return Rgb888{uint8_t(i),uint8_t(i/128),uint8_t(i^0x55)};});
  assert(sink.flips==1);
  for(int i=0;i<4096;++i)assert(sink.pixels[i].r==uint8_t(i)&&sink.pixels[i].g==i/128&&sink.pixels[i].b==uint8_t(i^0x55));
  std::cout<<"Panel: exact legacy quantization at 2/4/6/8 bits, RGB888, brightness, dithering, full-frame publication, OFF/ON and failed init passed\n";
}
