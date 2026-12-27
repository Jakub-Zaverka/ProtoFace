#include "panel_display.h"
#include "panel_rgb888.h"
#include "runtime.h"
#include <Arduino.h>
#include <array>
#include <fstream>
#ifdef PROTO_MATRIX
#include <led-matrix.h>
#endif
namespace proto {
namespace {
class LinuxPanel:public PanelDisplay {
  std::string failure;bool initialized=false,visible=false;
  std::array<uint8_t,128*32*3> frame{};
#ifdef PROTO_MATRIX
  std::unique_ptr<rgb_matrix::RGBMatrix> matrix;
  rgb_matrix::FrameCanvas* canvas=nullptr;
#endif
  bool present(){
    if(!initialized)return false;
#ifdef PROTO_MATRIX
    if(matrix){for(int y=0;y<32;y++)for(int x=0;x<128;x++){
      int sourceX=linuxio::options.swapHalves?(x+64)%128:x;size_t p=size_t(y*128+sourceX)*3;
      canvas->SetPixel(x,y,frame[p],frame[p+1],frame[p+2]);
    }canvas=matrix->SwapOnVSync(canvas);}
#endif
    visible=true;return true;
  }
 public:
  bool begin()override {
    if(initialized)return true;
    if(linuxio::options.headless){initialized=true;return true;}
#ifdef PROTO_MATRIX
    rgb_matrix::RGBMatrix::Options o;o.hardware_mapping="regular";o.rows=32;o.cols=64;o.chain_length=2;o.parallel=1;
    o.pwm_bits=linuxio::options.panelBits;o.brightness=100;o.show_refresh_rate=true;
    rgb_matrix::RuntimeOptions runtime;runtime.gpio_slowdown=linuxio::options.slowdown;runtime.drop_privileges=-1;
    runtime.daemon=0;
    matrix.reset(rgb_matrix::RGBMatrix::CreateFromOptions(o,runtime));
    if(!matrix){failure="HUB75 initialization failed (root, GPIO/audio ownership or timing)";return false;}
    matrix->set_luminance_correct(false);canvas=matrix->CreateFrameCanvas();canvas->SetPWMBits(o.pwm_bits);canvas->SetBrightness(100);initialized=true;return blank();
#else
    failure="Built without HUB75 support; rebuild with PROTO_MATRIX=ON or explicitly use --headless";return false;
#endif
  }
  bool present565(const uint16_t* pixels,PanelMode)override{
    for(size_t p=0;p<4096;p++){auto c=expand565(pixels[p]);frame[p*3]=c.r;frame[p*3+1]=c.g;frame[p*3+2]=c.b;}return present();
  }
  bool present888(const uint8_t* pixels,float brightness)override{
    brightness=std::max(0.f,std::min(1.f,brightness));for(size_t p=0;p<frame.size();p++)frame[p]=uint8_t(pixels[p]*brightness+.5f);return present();
  }
  bool blank()override{frame.fill(0);bool ok=present();visible=false;return ok;}
  PanelStats stats()override{PanelStats s;s.configuredBits=uint8_t(linuxio::options.panelBits);s.activeBits=initialized&&visible?s.configuredBits:0;return s;}
  const char* error()const override{return failure.c_str();}
};
}
std::unique_ptr<PanelDisplay> makePanelDisplay(){return std::make_unique<LinuxPanel>();}
PanelMemory panelMemory(){return {};}
const char* panelBackend(){return linuxio::options.headless?"headless":"rpi-rgb-led-matrix";}
}
