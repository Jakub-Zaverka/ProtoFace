#include "panel_display.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <soc/lcd_cam_struct.h>
#include <cstring>

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "RGB888 panel adapter is specific to MatrixPortal ESP32-S3"
#endif
extern Protomatter_core* _PM_protoPtr;
extern "C" void _PM_row_handler(Protomatter_core* core);
namespace proto {
namespace {
void IRAM_ATTR panelTimer(){_PM_row_handler(_PM_protoPtr);}
}
PanelDisplay::PanelDisplay(uint8_t bits,uint8_t* rgb,uint8_t* address):GFXcanvas16(128,32){
  initialized=_PM_init(&core,128,bits,1,rgb,4,address,2,47,14,true,1,nullptr);
}
PanelDisplay::~PanelDisplay(){
  if(allocatedBufferBytes)timerDetachInterrupt(static_cast<hw_timer_t*>(core.timer));
  _PM_deallocate(&core);if(_PM_protoPtr==&core)_PM_protoPtr=nullptr;
}
ProtomatterStatus PanelDisplay::begin(){
  if(initialized!=PROTOMATTER_OK)return initialized;
  if(!getBuffer())return PROTOMATTER_ERR_MALLOC;
  _PM_protoPtr=&core;
  auto result=_PM_begin(&core);running=result==PROTOMATTER_OK;
  if(running&&(core.bytesPerElement!=1||core.numRowPairs!=16||core.chainBits!=128||
      core.bufferSize!=size_t(128*16*core.numPlanes))){_PM_stop(&core);running=false;return PROTOMATTER_ERR_ARG;}
  if(running){allocatedBufferBytes=core.bufferSize;minimumPeriod=core.minPeriod;refreshAt=millis();refreshFrames=core.frameCount;}
  return result;
}
bool PanelDisplay::selectDepth(uint8_t bits){
  if(!running||bits<2||bits>8||uint32_t(128*16*bits)>allocatedBufferBytes)return false;
  if(core.numPlanes==bits)return true;
  // The animation owner is on the same core as the timer ISR. Detaching the
  // timer callback quiesces it before changing geometry; no DMA/timer init.
  auto* timer=static_cast<hw_timer_t*>(core.timer);
  timerDetachInterrupt(timer);_PM_timerStop(&core);digitalWrite(core.oe.pin,HIGH);
  // A line already handed to LCD_CAM can finish independently of the timer.
  uint32_t started=micros();
  while(LCD_CAM.lcd_user.lcd_start){
    if(uint32_t(micros()-started)>2000){running=false;return false;}
    delayMicroseconds(1);
  }
  _PM_stop(&core);
  std::memset(core.screenData,0,allocatedBufferBytes*2);
  applyPanelScanLayout(core,panelScanLayout(bits,minimumPeriod));
  refreshAt=millis();refreshFrames=0;measuredRefresh=0;
  for(uint8_t line=0;line<core.numAddressLines;++line)
    digitalWrite(core.addr[line].pin,(core.prevRow&(1u<<line))?HIGH:LOW);
  // Reuse the initialized peripheral and DMA channel. _PM_resume would call
  // _PM_timerInit again; only the callback and existing timer are restarted.
  timerWrite(timer,0);timerAttachInterrupt(timer,&panelTimer,true);_PM_timerStart(&core,1000);
  return true;
}
void PanelDisplay::swap(){
  core.swapBuffers=1;
  // Eight-plane refresh can take longer. Yield while waiting for the ISR,
  // rather than the busy wait in the Arduino wrapper's show().
  while(core.swapBuffers)vTaskDelay(1);
}
float PanelDisplay::refreshHz(){
  if(!running)return 0;
  uint32_t now=millis(),elapsed=now-refreshAt;
  if(elapsed>=1000){
    uint32_t count=core.frameCount;
    measuredRefresh=float(uint32_t(count-refreshFrames))*1000.f/elapsed;
    refreshFrames=count;refreshAt=now;
  }
  return measuredRefresh;
}
bool PanelDisplay::show(uint8_t bits,bool dither){
  if(!selectDepth(bits))return false;
  auto* output=static_cast<uint8_t*>(core.screenData)+core.bufferSize*(1-core.activeBuffer);
  encodePanel888(output,core.bufferSize,static_cast<uint8_t*>(core.rgbMask),core.numPlanes,
    [this,bits,dither](int i){auto c=expand565(getBuffer()[i]);return dither?ditherPanelColor(c,bits,i):c;});
  swap();
  return true;
}
bool PanelDisplay::show888(const uint8_t* rgb,float brightness,uint8_t bits){
  if(!selectDepth(bits))return false;
  auto* output=static_cast<uint8_t*>(core.screenData)+core.bufferSize*(1-core.activeBuffer);
  encodePanel888(output,core.bufferSize,static_cast<uint8_t*>(core.rgbMask),core.numPlanes,
    [rgb,brightness,bits](int i){const auto* p=rgb+i*3;return ditherPanelColor(Rgb888{uint8_t(p[0]*brightness),uint8_t(p[1]*brightness),uint8_t(p[2]*brightness)},bits,i);});
  swap();
  return true;
}
}
