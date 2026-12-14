#include "panel_display.h"
#include "panel_pixels.h"
#include "panel_profile.h"
#include "panels.h"
#include <Adafruit_Protomatter.h>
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
class ProtomatterDisplay final : public PanelDisplay {
  Protomatter_core core{};
  bool attempted=false,running=false;
  uint32_t allocatedBufferBytes=0,minimumPeriod=0;
  uint32_t refreshAt=0,refreshFrames=0;
  float measuredRefresh=0;
  PanelStats status;
  String failure;
  bool selectDepth(uint8_t bits);
  void swap();
 public:
  ~ProtomatterDisplay()override;
  bool begin()override;
  bool present565(const uint16_t*,PanelMode)override;
  bool present888(const uint8_t*,float)override;
  bool blank()override;
  PanelStats stats()override;
  const char* error()const override{return failure.c_str();}
};
namespace {
void IRAM_ATTR panelTimer(){_PM_row_handler(_PM_protoPtr);}
}
ProtomatterDisplay::~ProtomatterDisplay(){
  if(allocatedBufferBytes)timerDetachInterrupt(static_cast<hw_timer_t*>(core.timer));
  _PM_deallocate(&core);if(_PM_protoPtr==&core)_PM_protoPtr=nullptr;
}
bool ProtomatterDisplay::begin(){
  if(attempted)return running;
  attempted=true;status.before=panelMemory();status.configuredBits=PanelAllocatedBits;
  static uint8_t rgb[]={42,41,40,38,39,37},addr[]={45,36,48,35};
  auto initialized=_PM_init(&core,128,PanelAllocatedBits,1,rgb,4,addr,PanelClockPin,PanelLatchPin,PanelOePin,true,1,nullptr);
  if(initialized!=PROTOMATTER_OK){failure="Protomatter init failed: "+String(int(initialized));status.after=panelMemory();return false;}
  _PM_protoPtr=&core;
  auto result=_PM_begin(&core);running=result==PROTOMATTER_OK;
  if(running&&(core.bytesPerElement!=1||core.numRowPairs!=16||core.chainBits!=128||
      core.bufferSize!=size_t(128*16*core.numPlanes))){_PM_stop(&core);running=false;failure="Unsupported Protomatter scan layout";}
  if(running){allocatedBufferBytes=core.bufferSize;minimumPeriod=core.minPeriod;refreshAt=millis();refreshFrames=core.frameCount;}
  else if(failure.isEmpty())failure="Protomatter begin failed: "+String(int(result));
  status.after=panelMemory();return running;
}
bool ProtomatterDisplay::selectDepth(uint8_t bits){
  if(!running||bits<2||bits>8||uint32_t(128*16*bits)>allocatedBufferBytes)return false;
  if(core.numPlanes==bits)return true;
  // The animation owner is on the same core as the timer ISR. Detaching the
  // timer callback quiesces it before changing geometry; no DMA/timer init.
  auto* timer=static_cast<hw_timer_t*>(core.timer);
  timerDetachInterrupt(timer);_PM_timerStop(&core);digitalWrite(core.oe.pin,HIGH);
  // A line already handed to LCD_CAM can finish independently of the timer.
  uint32_t started=micros();
  while(LCD_CAM.lcd_user.lcd_start){
    if(uint32_t(micros()-started)>2000){running=false;failure="Protomatter scan timeout";return false;}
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
void ProtomatterDisplay::swap(){
  core.swapBuffers=1;
  // Eight-plane refresh can take longer. Yield while waiting for the ISR,
  // rather than the busy wait in the Arduino wrapper's show().
  while(core.swapBuffers)vTaskDelay(1);
}
PanelStats ProtomatterDisplay::stats(){
  uint32_t now=millis(),elapsed=now-refreshAt;
  if(running&&elapsed>=1000){
    uint32_t count=core.frameCount;
    measuredRefresh=float(uint32_t(count-refreshFrames))*1000.f/elapsed;
    refreshFrames=count;refreshAt=now;
  }
  status.activeBits=running?core.numPlanes:0;status.refreshHz=running?measuredRefresh:0;
  status.current=panelMemory();return status;
}
bool ProtomatterDisplay::present565(const uint16_t* pixels,PanelMode mode){
  uint8_t bits=mode==PanelMode::Emote?PanelColorBits:MirrorColorBits;
  bool dither=mode==PanelMode::Mirror;
  if(!selectDepth(bits))return false;
  auto* output=static_cast<uint8_t*>(core.screenData)+core.bufferSize*(1-core.activeBuffer);
  encodePanel888(output,core.bufferSize,static_cast<uint8_t*>(core.rgbMask),core.numPlanes,
    [pixels,bits,dither](int i){auto c=expand565(pixels[i]);return dither?ditherPanelColor(c,bits,i):c;});
  swap();
  return true;
}
bool ProtomatterDisplay::present888(const uint8_t* rgb,float brightness){
  uint8_t bits=MirrorColorBits;
  if(!selectDepth(bits))return false;
  auto* output=static_cast<uint8_t*>(core.screenData)+core.bufferSize*(1-core.activeBuffer);
  encodePanel888(output,core.bufferSize,static_cast<uint8_t*>(core.rgbMask),core.numPlanes,
    [rgb,brightness,bits](int i){return mirrorPanelColor(rgb+i*3,brightness,bits,i);});
  swap();
  return true;
}
bool ProtomatterDisplay::blank(){
  if(!running)return false;
  auto* output=static_cast<uint8_t*>(core.screenData)+core.bufferSize*(1-core.activeBuffer);
  std::memset(output,0,core.bufferSize);swap();return true;
}
std::unique_ptr<PanelDisplay> makePanelDisplay(){return std::unique_ptr<PanelDisplay>(new ProtomatterDisplay);}
const char* panelBackend(){return "protomatter";}
}
