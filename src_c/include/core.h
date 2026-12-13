#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>
#include "slots.h"
#include "speech.h"

namespace proto {
// Original Python loop measured about 50 ms. Use one logical tick per 50 ms
// (without catch-up bursts) for counter-based blink/boop/motion.
constexpr uint32_t TickMs = 50;
constexpr uint32_t WifiAttemptMs=10000;
struct StationAttempts {
  static constexpr uint8_t Limit=2;
  uint8_t count=0;
  void reset(){count=0;}
  bool exhausted()const{return count>=Limit;}
  bool start(){if(exhausted())return false;++count;return true;}
};
inline bool before(uint32_t now, uint32_t deadline) {
  return static_cast<int32_t>(now - deadline) < 0;
}
enum Flag { Accel=0, Mic=1, Boop=2, Wifi=3, Verbose=4, Blink=5,
  Display=6, BoopRainbow=7, RainbowOverride=8, WifiConnect=9,
  WifiBroadcast=10, SmoothTransitions=11, SmoothSpeak=12, SpeakOverride=13, WhiskerWind=14, NoseBreathing=15, FallingSnow=16, SnowShake=17, SnowMelt=18, Festive=19 };
inline constexpr const char* FlagKeys[] = {"ACCELEROMETER_ON", "MIC_ON",
  "APDS_ON", "WIFI_ON", "VERBOSE", "BLINK_ON", "DISPLAY_ON",
  "BOOP_RAINBOW_ON", "RAINBOW_OVERRIDE_ON", "WIFI_CONNECT_ON",
  "WIFI_BROADCAST_ON", "SMOOTH_TRANSITIONS_ON", "SMOOTH_SPEAK_ON", "SPEAK_OVERRIDE_ON", "WHISKER_WIND_ON", "NOSE_BREATHING_ON", "FALLING_SNOW_ON", "SNOW_SHAKE_ON", "SNOW_MELT_ON", "FESTIVE_ON"};
enum SpeakParam { SpeakActivation,SpeakFloor,SpeakFull,SpeakGain,SpeakHold,SpeakSmooth,SpeakStretch,SpeakParamCount };
inline constexpr const char* SpeakKeys[]={"activation","floor","full","gain","hold_ms","smooth_ms","stretch_px"};
struct SpeakSettings {
  std::array<float,SpeakParamCount> values{{5,3,12,1,200,200,12}};
  float operator[](SpeakParam key)const{return values[key];}
  float& operator[](SpeakParam key){return values[key];}
  bool valid()const;
};
struct Settings {
  SpeakSettings speak;
  uint32_t flags=(1<<Accel)|(1<<Mic)|(1<<Boop)|(1<<Blink)|(1<<Display)|
    (1<<BoopRainbow)|(1<<WifiBroadcast)|(1<<Wifi)|(1<<WhiskerWind)|(1<<NoseBreathing)|(1<<SnowShake);
  uint8_t brightness=2, font=0, fan=0, boopThreshold=2;
  uint8_t snowMeltSpeed=100; // percent of the default melt rate, 1..200
  bool oled=true;
  bool get(Flag f) const { return flags & (1<<f); }
  void set(Flag f, bool v) { flags = v ? flags|(1<<f) : flags&~(1<<f); }
  void deriveWifi() { set(Wifi,get(WifiConnect)||get(WifiBroadcast)); }
  bool import(const uint8_t* bytes, size_t size);
  std::array<uint8_t,13> encode() const;
};
inline constexpr float Brightness[] = {.3f,.4f,.5f,.7f,1.f};
inline constexpr int BoopThresholds[]={5,10,15,20,30,40,60};
constexpr int BoopThresholdCount=7;
inline constexpr int FanPercent[] = {0,50,100};
constexpr uint32_t FanPwmHz=25000;
constexpr uint8_t FanPwmBits=10;
constexpr uint32_t FanDutyMax=(1u<<FanPwmBits)-1;
static_assert(FanPwmHz*(1u<<FanPwmBits)<=40000000u,"PWM must fit the S3 40 MHz XTAL clock");
inline uint32_t fanDuty(int percent){
  percent=percent<0?0:percent>100?100:percent;
  return (uint32_t(percent)*FanDutyMax+50)/100;
}
struct Sample {
  bool micValid=false, proxValid=false, motionValid=false;
  float mic=0, dx=0, dy=0, dz=0;
  uint32_t shakeCount=0; // Latched by sensor producer; survives overwritten snapshots.
  int proximity=0;
};
class BoopTracker {
  std::deque<std::pair<uint32_t,int>> samples;
  uint32_t frozenUntil=0;
  bool frozen=false;
  bool collecting=false,calibrated=false;
  uint32_t calibrationStart=0,calibrationSum=0,calibrationCount=0;
 public:
  static constexpr uint32_t StartupMs=3000;
  bool ready()const{return calibrated;}
  int threshold=225;
  int update(int value, bool valid, uint32_t now, bool freeze, int margin=15);
  void calibrate(int value, bool valid, int margin=15);
};
// Relative distance detector for a fixed cover/visor. Feed completed measurements only.
inline constexpr int TofBoopMargins[]={5,7,10,12,15,20,30}; // mm; same saved index as APDS
class TofBoopTracker {
  bool collecting=false,calibrated=false,held=false,releasing=false;
  uint32_t releaseAt=0,lastRead=0;
  uint32_t started=0,count=0;
  uint64_t sum=0;
  int low=0,high=0,baseline=0;
 public:
  void reset(){*this=TofBoopTracker{};}
  bool ready()const{return calibrated;}
  bool active()const{return held;}
  int baselineMm()const{return baseline;}
  int triggerMm(int margin)const{return baseline-margin;}
  void update(int mm,bool valid,uint32_t now,int margin){
    if(!valid||mm<0){releasing=false;if(!calibrated){collecting=false;count=0;sum=0;}return;}
    if(!calibrated){
      // Require a stable uncovered visor for three seconds; motion restarts collection.
      if(!collecting||mm<high-6||mm>low+6){
        collecting=true;started=now;count=0;sum=0;low=high=mm;
      }
      if(mm<low)low=mm;
      if(mm>high)high=mm;
      sum+=mm;++count;
      if(uint32_t(now-started)>=3000&&count>=10){baseline=int(sum/count);calibrated=true;}
      return;
    }
    int trigger=triggerMm(margin);
    if(uint32_t(now-lastRead)>100)releasing=false;
    lastRead=now;
    if(!held&&mm<=trigger){held=true;releasing=false;}
    else if(held&&mm>=trigger+5){
      if(!releasing){releasing=true;releaseAt=now;}
      if(uint32_t(now-releaseAt)>=150){held=false;releasing=false;}
    }else releasing=false;
    // Never learn a held boop into the baseline. Recalibrate explicitly if mounting moves.
  }
};

enum class Action { Up, Down, Ok, Back };
struct Input { uint32_t counter=0; bool up=false,down=false,ok=false,back=false; };
bool decode(const uint8_t* data,size_t len,Input& out);
enum class Screen { Main, MainScreen, Emotes, Detail, Settings, Debug, Speak };
inline constexpr const char* MainItems[] = {"Emotes","Settings","Speak","Debug"};
inline constexpr const char* EmoteItems[] = {"Hearth","Sleep","Danger","Angry",
  "Question","Slots","Blep","Dead","Annoyed","Name","Clock","Cross",
  "Narrow","Open eye","OwO","Sad","UwU","UwU Full","BSOD","Speak","Scream","Back"};
constexpr int BsodEmote=18;
constexpr int SpeakEmote=19,ScreamEmote=20;
constexpr bool isSpeechEmote(int emote){return emote==SpeakEmote||emote==ScreamEmote;}
constexpr int EmoteCount=sizeof(EmoteItems)/sizeof(EmoteItems[0]);
inline constexpr const char* SettingItems[] = {"Display","Brightness","Font","Fan",
  "Boop","Boop Calibrate","Boop Rainbow","Rainbow Override","Mic",
  "Smooth Speak","Speak Override","Blink","Smooth Transitions","Accelerometer",
  "Whisker Wind","Nose Breathing",
  "Wifi_Broadcast","Wifi_Connect","Verbose","Boop Threshold","HW Reset","Falling Snow","Snow Shake","Snow Melt","Melt Speed","Festive","Back"};
constexpr int BoopThresholdSetting=19;
constexpr int HwResetSetting=20;
constexpr int SnowMeltSpeedSetting=24;
constexpr int SettingCount=sizeof(SettingItems)/sizeof(SettingItems[0]);
constexpr int BackSetting=SettingCount-1;
inline constexpr int SettingFlags[] = {Display,-1,-1,-1,Boop,-1,BoopRainbow,
  RainbowOverride,Mic,SmoothSpeak,SpeakOverride,Blink,SmoothTransitions,Accel,
  WhiskerWind,NoseBreathing,WifiBroadcast,WifiConnect,Verbose,-1,-1,FallingSnow,SnowShake,SnowMelt,-1,Festive,-1};
static_assert(sizeof(SettingFlags)/sizeof(SettingFlags[0])==SettingCount,"Setting metadata must match menu");
struct RestartRequest {
  bool pending=false;
  uint32_t requestedAt=0;
  void request(uint32_t now){if(!pending){pending=true;requestedAt=now;}}
  bool due(uint32_t now)const{return pending&&uint32_t(now-requestedAt)>=300;}
};
struct Menu {
  Screen screen=Screen::Main;
  std::array<int,3> selected{{0,0,0}}, scroll{{0,0,0}};
  int emote=-1;
  bool speechRunning=false;
  // Returns a selected settings index, or -1.
  int action(Action a);
  bool select(int index);
  int list() const;
  int count() const;
  const char* item(int i) const;
  const char* screenName() const;
  int activeEmote() const { return screen==Screen::Detail ? emote : -1; }
};
enum class Asset { None, Eye, Blink, Open, Nose, Mouth, Speak, Cross,
  Hearth, Question, Flat, SadEye, SadMouth, Blep, Sleep, U, W, UwuFull,
  Blank, Clock, Name, Slots, Annoyed, Night, Angry, QuestionFull, Danger, Bsod };
const char* assetName(Asset a);
struct Request { Asset asset=Asset::None; int duration=0; bool red=false; };
using MorphProbe = bool (*)(void*,Asset,Asset,int,int);
struct Region {
  Asset idle, current=Asset::None;
  int elapsed=0,duration=0;
  bool active=false,red=false;
  bool transitioning=false,toIdle=false;
  uint32_t transitionStart=0;
  explicit Region(Asset a):idle(a){}
  bool update(Request req,uint32_t now=0,bool smooth=false,MorphProbe probe=nullptr,
              void* context=nullptr,int width=32,int height=16);
  Asset shown() const { return toIdle ? idle : active ? current : idle; }
};
// Menu transitions use the displayed frame, including procedural/fullscreen art.
struct MenuTransition {
  bool initialized=false,active=false;
  int selected=-1;
  uint32_t started=0;
  bool select(int menu,bool enabled,uint32_t now){
    if(!initialized||!enabled){initialized=true;selected=menu;active=false;return false;}
    if(selected==menu)return false;
    selected=menu;started=now;active=true;return true;
  }
  uint32_t elapsed(uint32_t now){
    uint32_t ms=uint32_t(now-started);
    if(ms>=200)active=false;
    return ms<200?ms:200;
  }
};
uint16_t festiveRegionColor(uint16_t source,int region,uint32_t now);
uint16_t blendPanelColor(uint16_t from,uint16_t to,uint32_t elapsed);
// Returns the tear tip row, or -1 during its initial delay / cycle pause.
int sadTearY(uint32_t elapsed,int tear);
float noseBreathScale(uint32_t now);
int whiskerOffset(int x,int strand,uint32_t now);
int stretchedMouthRow(int row,int top,int bottom,int growth);
struct PixelMove { uint8_t x,y,toX,toY; uint16_t color,toColor; };
std::vector<PixelMove> buildPixelMoves(const uint16_t* from,const uint16_t* to,
                                     int width,int height,int panelWidth);
void renderPixelMoves(const std::vector<PixelMove>& moves,uint16_t* out,
                      int width,int height,uint32_t elapsed);
// Count real proximity rising edges, with release hysteresis and contact debounce.
class BoopCrash {
  uint8_t count=0;
  bool held=false,crashed=false,haveEdge=false,releasing=false;
  uint32_t lastEdge=0,crashedAt=0,releaseAt=0,lastValid=0;
 public:
  static constexpr uint32_t GapMs=2000,HoldMs=5000,DebounceMs=150,ReleaseMs=150;
  bool active()const{return crashed;}
  void reset(){*this=BoopCrash{};}
  void update(bool enabled,bool valid,int proximity,int threshold,uint32_t now);
};
struct Face {
  int menuEmote=-1;
  std::array<Region,4> regions{{Region(Asset::Eye),Region(Asset::Nose),
    Region(Asset::Mouth),Region(Asset::None)}};
  std::array<Request,4> requests;
  uint32_t speakUntil=0,lastSpeak=0;
  bool speaking=false,speakManaged=false;
  float speakLevel=0,speakTarget=0;
  int blinkTicks=0;
  SlotMachine slots;
  SpeechSimulation speech;
  BoopCrash crash;
  bool boopActive() const { return regions[0].active && regions[0].current==Asset::Open; }
  // randomWord is supplied by hardware or by deterministic host tests.
  void update(const Settings&,int menuEmote,const Sample&,int threshold,
              uint32_t now,uint32_t randomWord,MorphProbe probe=nullptr,void* context=nullptr,
              bool speechRunning=false);
  // Advance only time-based mouth animation between 50 ms logical ticks.
  // Does not advance blink/Slots/motion or retrigger microphone hold.
  void animate(const Settings&,uint32_t now);
};
uint16_t panelColor(uint8_t r,uint8_t g,uint8_t b,float brightness);
// Scale standard RGB565, preserving neutral grays during fading.
uint16_t scalePanelColor(uint16_t color,float brightness);
uint16_t rainbowColor(uint8_t phase);
uint16_t canonicalColor(uint16_t rgb565,float brightness);
uint16_t facePaletteColor(uint16_t rgb565);
int transitionStep(uint32_t elapsed,size_t frames);
}
