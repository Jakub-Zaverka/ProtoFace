// Standalone panel exerciser: no filesystem, network or sensors. The display
// is allocated and used exclusively by the task pinned to core 1.
#include "panel_display.h"
#include "panel_rgb888.h"
#include "core.h"
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <freertos/task.h>
#include <array>
namespace {
std::array<uint8_t,128*32*3> pixels;
constexpr unsigned BrightnessCount=sizeof(proto::Brightness)/sizeof(proto::Brightness[0]);
void printMemory(const char* label,const proto::PanelMemory& m){
  Serial.printf("%s internal=%lu psram=%lu dma=%lu largest_dma=%lu\n",label,
    (unsigned long)m.internalFree,(unsigned long)m.psramFree,(unsigned long)m.dmaFree,(unsigned long)m.dmaLargest);
}
void runPanel(void*){
  auto panel=proto::makePanelDisplay();proto::PanelOutput output;
  if(!output.setEnabled(*panel,true)){
    Serial.println(panel->error());auto s=panel->stats();printMemory("before",s.before);printMemory("after",s.after);
    vTaskDelete(nullptr);return;
  }
  GFXcanvas16 labels(128,32);
  if(!labels.getBuffer()){Serial.println("Cannot allocate test labels");vTaskDelete(nullptr);return;}
  labels.fillScreen(0);labels.setTextColor(0xffff);labels.setTextSize(1);labels.setTextWrap(false);
  labels.setCursor(3,5);labels.print("RIGHT 0");labels.setCursor(67,5);labels.print("LEFT 1");
  labels.setCursor(3,19);labels.print("BOTTOM");labels.setCursor(67,19);labels.print("BOTTOM");
  auto initial=panel->stats();printMemory("before",initial.before);printMemory("after",initial.after);
  Serial.println("Auto: 9 patterns x all brightness levels, 3s each. n=next pattern, b=brightness, o=OFF/ON, a=auto/pause.");
  unsigned pattern=0,brightness=0,frame=0;bool enabled=true,automatic=true;
  uint32_t changed=millis(),logged=0;
  for(;;){
    uint32_t now=millis();bool announce=false;
    while(Serial.available()){
      switch(Serial.read()){
        case 'n':pattern=(pattern+1)%9;changed=now;announce=true;break;
        case 'b':brightness=(brightness+1)%BrightnessCount;changed=now;announce=true;break;
        case 'a':automatic=!automatic;changed=now;announce=true;break;
        case 'o':enabled=!enabled;output.setEnabled(*panel,enabled);announce=true;break;
      }
    }
    if(automatic&&uint32_t(now-changed)>=3000){
      brightness=(brightness+1)%BrightnessCount;
      if(!brightness)pattern=(pattern+1)%9;
      changed=now;announce=true;
    }
    if(announce)Serial.printf("pattern=%u brightness=%u enabled=%u auto=%u\n",pattern,brightness,enabled,automatic);
    if(output.ready()){
      for(int y=0;y<32;++y)for(int x=0;x<128;++x){
        proto::Rgb888 c{};
        switch(pattern){
          case 0:
            c=proto::expand565(labels.getBuffer()[y*128+x]);
            if((x%64<3||x%64>=61)&&(y<3||y>=29)){
              c=y<3?(x%64<3?proto::Rgb888{255,0,0}:proto::Rgb888{0,255,0}):
                (x%64<3?proto::Rgb888{0,0,255}:proto::Rgb888{255,255,255});
            }break;
          case 1:c={255,0,0};break;
          case 2:c={0,255,0};break;
          case 3:c={0,0,255};break;
          case 4:c={255,255,255};break;
          case 5:{auto v=uint8_t(x+(y>=16?128:0));c={v,v,v};break;}
          case 6:{auto v=uint8_t(x/4);c={v,v,v};break;}
          case 7:c=(frame&1)?proto::Rgb888{255,0,0}:proto::Rgb888{0,0,255};break;
          case 8:{auto v=uint8_t((x/32)*85);c={v,v,v};break;}
        }
        size_t i=(y*128+x)*3;pixels[i]=c.r;pixels[i+1]=c.g;pixels[i+2]=c.b;
      }
      panel->present888(pixels.data(),proto::Brightness[brightness]);++frame;
    }
    if(uint32_t(now-logged)>=1000){
      auto s=panel->stats();printMemory("current",s.current);
      Serial.printf("configured=%u active=%u calculated_refresh=%.1f Hz (estimate)\n",s.configuredBits,s.activeBits,s.refreshHz);
      logged=now;
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}
}
void setup(){
  Serial.begin(115200);
  if(xTaskCreatePinnedToCore(runPanel,"panel_test",8192,nullptr,2,nullptr,1)!=pdPASS)
    Serial.println("Cannot start panel test task");
}
void loop(){delay(1000);}
