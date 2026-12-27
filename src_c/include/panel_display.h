#pragma once
#include <cstdint>
#include <memory>
namespace proto {
enum class PanelMode : uint8_t { Emote, Mirror };
struct PanelMemory {
  uint32_t internalFree=0,psramFree=0,dmaFree=0,dmaLargest=0;
};
struct PanelStats {
  uint8_t configuredBits=0,activeBits=0,latchBlanking=0;
  bool calculated=false,clockPhase=false;
  uint32_t clockHz=0;
  float refreshHz=0;
  PanelMemory before,after,current;
};
// Only the animation task may call a display. No driver-specific types cross
// this interface; RGB565 input is already brightness-scaled by the renderer.
class PanelDisplay {
 public:
  virtual ~PanelDisplay()=default;
  virtual bool begin()=0;
  virtual bool present565(const uint16_t*,PanelMode)=0;
  virtual bool present888(const uint8_t*,float brightness)=0;
  virtual bool blank()=0;
  virtual PanelStats stats()=0;
  virtual const char* error()const=0;
};
std::unique_ptr<PanelDisplay> makePanelDisplay();
PanelMemory panelMemory();
const char* panelBackend();

// OFF changes visibility, never hardware lifetime. Failed begin is latched.
class PanelOutput {
  bool attempted=false,available=false,enabled=false;
 public:
  bool setEnabled(PanelDisplay& panel,bool on){
    if(!on){bool ok=!enabled||panel.blank();enabled=false;return ok;}
    if(!attempted){attempted=true;available=panel.begin();}
    enabled=available;return available;
  }
  bool ready()const{return available&&enabled;}
};
}
