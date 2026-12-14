#include "panel_display.h"
#include "panel_pixels.h"
#include "panel_profile.h"
#include <Arduino.h>
#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <freertos/task.h>
#include <cmath>
#if !defined(NO_CIE1931) || defined(SPIRAM_DMA_BUFFER)
#error "DMA requires NO_CIE1931 and internal DMA RAM"
#endif
namespace proto {
class DmaDisplay final : public PanelDisplay {
  std::unique_ptr<MatrixPanel_I2S_DMA> matrix;
  bool attempted=false,running=false;
  PanelStats status;
  const char* failure="";
  uint32_t publishedAt=0;
  bool pending=false;
  void waitForBackBuffer(){
    // S3 flipDMABuffer queues the new descriptor ring but does not wait for
    // the old ring to finish. Allow two scans (including descriptor prefetch)
    // plus a scheduling margin before writing the old buffer. No DMA register
    // manipulation. This bound still permits the required 20 FPS input rate.
    uint32_t safeUs=2*uint32_t(std::ceil(1000000.f/status.refreshHz))+1000;
    while(pending&&uint32_t(micros()-publishedAt)<safeUs)vTaskDelay(1);
    pending=false;
  }
  void published(){publishedAt=micros();pending=true;}
 public:
  bool begin()override{
    if(attempted)return running;
    attempted=true;
    status.configuredBits=DmaColorBits;status.clockHz=DmaClockHz;
    status.clockPhase=DmaClockPhase;status.calculated=true;
    status.before=panelMemory();
    HUB75_I2S_CFG cfg(64,32,2);
    cfg.gpio={PanelRgbPins[0],PanelRgbPins[1],PanelRgbPins[2],
      PanelRgbPins[3],PanelRgbPins[4],PanelRgbPins[5],
      PanelAddressPins[0],PanelAddressPins[1],PanelAddressPins[2],PanelAddressPins[3],-1,
      PanelLatchPin,PanelOePin,PanelClockPin};
    cfg.double_buff=true;cfg.setPixelColorDepthBits(DmaColorBits);
    // The historical HZ_10M enum aliases 8 MHz. The S3 clock-divider build
    // flag and this numeric value must agree for truthful refresh estimates.
    cfg.i2sspeed=static_cast<HUB75_I2S_CFG::clk_speed>(DmaClockHz);
    cfg.clkphase=DmaClockPhase;cfg.min_refresh_rate=DmaMinRefreshHz;
    status.latchBlanking=cfg.latch_blanking;
    matrix.reset(new MatrixPanel_I2S_DMA(cfg));
    running=matrix->begin();
    if(running){
      matrix->setBrightness8(255);
      status.activeBits=DmaColorBits;
      status.refreshHz=matrix->calculated_refresh_rate;
      published();
    }else failure="HUB75 DMA begin failed; inspect DMA memory and serial log; reboot to retry";
    status.after=panelMemory();
    Serial.printf("Panel DMA: %u bits, %lu Hz clock, phase %u, blanking %u, calculated refresh %.1f Hz (estimate)\n",
      DmaColorBits,static_cast<unsigned long>(DmaClockHz),unsigned(DmaClockPhase),status.latchBlanking,status.refreshHz);
    return running;
  }
  bool present565(const uint16_t* pixels,PanelMode mode)override{
    if(!running)return false;
    waitForBackBuffer();
    presentPanelFrame(*matrix,[=](int i){return mode==PanelMode::Emote?emotePanelColor(pixels[i],DmaColorBits):
      ditherPanelColor(expand565(pixels[i]),DmaColorBits,i);});published();return true;
  }
  bool present888(const uint8_t* pixels,float brightness)override{
    if(!running)return false;
    waitForBackBuffer();
    presentPanelFrame(*matrix,[=](int i){return mirrorPanelColor(pixels+i*3,brightness,DmaColorBits,i);});published();return true;
  }
  bool blank()override{
    if(!running)return false;
    waitForBackBuffer();
    matrix->fillScreenRGB888(0,0,0);matrix->flipDMABuffer();published();return true;
  }
  PanelStats stats()override{status.current=panelMemory();return status;}
  const char* error()const override{return failure;}
};
std::unique_ptr<PanelDisplay> makePanelDisplay(){return std::unique_ptr<PanelDisplay>(new DmaDisplay);}
const char* panelBackend(){return "hub75-dma";}
}
