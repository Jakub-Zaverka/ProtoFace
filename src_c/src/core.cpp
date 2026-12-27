#include "core.h"
#include <algorithm>
#include <cmath>
#include <cstring>
namespace proto {
bool SpeakSettings::valid()const{
  const float low[]={0,0,.01f,.1f,0,10,0};
  const float high[]={1000,1000,1000,20,2000,2000,16};
  for(int i=0;i<SpeakParamCount;i++){
    float v=values[i];if(!std::isfinite(v)||v<low[i]||v>high[i])return false;
    if(i>=SpeakHold&&v!=std::floor(v))return false;
  }
  return values[SpeakFull]>values[SpeakFloor]&&values[SpeakActivation]>=values[SpeakFloor]&&
         values[SpeakActivation]<=values[SpeakFull];
}
bool Settings::import(const uint8_t* b,size_t n) {
  if(n<5) return false;
  size_t flagBytes=0;
  bool v9=!std::memcmp(b,"PFS9",4);
  bool v8=v9||!std::memcmp(b,"PFS8",4);
  if(v8&&n<13)return false;
  bool v7=v8||!std::memcmp(b,"PFS7",4);
  if(v7&&n<12)return false;
  bool v6=v7||!std::memcmp(b,"PFS6",4);
  if(v6&&n<10)return false;
  bool current=v6||!std::memcmp(b,"PFS5",4);
  if(current||!std::memcmp(b,"PFS4",4)) { if(n<9)return false; flagBytes=2; }
  else if(!std::memcmp(b,"PFS3",4)) {if(n<6)return false;flagBytes=2;}
  else if(!std::memcmp(b,"PFS1",4))flagBytes=1;
  else return false;
  // Older records have no animation bits; retain the enabled default on upgrade.
  if(!current){set(WhiskerWind,true);set(NoseBreathing,true);}
  for(int i=0;i<(current?16:14);i++) if(size_t(i/8)<flagBytes)
    set(static_cast<Flag>(i),b[4+i/8]&(1<<(i%8)));
  set(FallingSnow,v7&&(b[10]&1));set(SnowShake,!v7||(b[10]&2));set(SnowMelt,v7&&(b[10]&4));set(Festive,v7&&(b[10]&8));
  boopThreshold=v6&&b[9]<BoopThresholdCount?b[9]:2;
  if(b[3]=='4'||current) {
    brightness=b[6]<5?b[6]:2; font=b[7]<3?b[7]:0; fan=b[8]<3?b[8]:0;
  }
  snowMeltSpeed=v9&&b[12]>=1&&b[12]<=200?b[12]:100;
  deriveWifi(); return true;
}
std::array<uint8_t,13> Settings::encode() const {
  return {{'P','F','S','9',uint8_t(flags),uint8_t(flags>>8),brightness,font,fan,boopThreshold,uint8_t(flags>>16),uint8_t(flags>>24),snowMeltSpeed}};
}
int BoopTracker::update(int value,bool valid,uint32_t now,bool freeze,int margin) {
  auto trim=[&] {while(!samples.empty() && uint32_t(now-samples.front().first)>1000) samples.pop_front();};
  if(!calibrated){
    if(!valid){
      collecting=false;calibrationSum=calibrationCount=0;samples.clear();
      return threshold;
    }
    if(!collecting){collecting=true;calibrationStart=now;}
    calibrationSum+=value;++calibrationCount;
    trim();samples.push_back({now,value});
    threshold=std::min(255,int(calibrationSum/calibrationCount)+margin);
    if(uint32_t(now-calibrationStart)>=StartupMs)calibrated=true;
    return threshold;
  }
  if(!valid){trim();return threshold;}
  bool paused=freeze||(frozen&&before(now,frozenUntil));
  if(!paused)trim();
  if(!samples.empty()) { int sum=0; for(auto s:samples)sum+=s.second;
    threshold=std::min(255,sum/int(samples.size())+margin); }
  if(paused)return threshold;
  frozen=false;
  if(value>threshold){frozen=true;frozenUntil=now+1000;}
  else samples.push_back({now,value});
  return threshold;
}
void BoopTracker::calibrate(int v,bool valid,int margin){
  samples.clear();frozen=false;threshold=valid?std::min(255,v+margin):225;
  // Manual calibration does not bypass the startup collection window.
  if(!calibrated){collecting=false;calibrationSum=calibrationCount=0;}
}
bool decode(const uint8_t* d,size_t n,Input& out) {
  if(n!=7&&n!=8)return false;
  out.counter=uint32_t(d[0])|(uint32_t(d[1])<<8)|(uint32_t(d[2])<<16)|(uint32_t(d[3])<<24);
  out.up=d[4];out.down=d[5];out.ok=d[6];out.back=n==8&&d[7];return true;
}
int Menu::list()const{return screen==Screen::Main?0:screen==Screen::Emotes?1:screen==Screen::Settings?2:-1;}
int Menu::count()const{int l=list();return l==0?int(sizeof(MainItems)/sizeof(MainItems[0])):l==1?EmoteCount:l==2?SettingCount:0;}
const char* Menu::item(int i)const{int l=list();return l==0?MainItems[i]:l==1?EmoteItems[i]:SettingItems[i];}
const char* Menu::screenName()const{
  static const char* names[]={"main_menu","main_screen","emotes_menu","emote_detail","settings_menu","debug_menu","speak_settings"};
  return names[int(screen)];
}
bool Menu::select(int index){
  int l=list();if(l<0||index<0||index>=count())return false;
  selected[l]=index;return true;
}
int Menu::action(Action a) {
  if(a==Action::Back){speechRunning=false;screen=screen==Screen::Detail?Screen::Emotes:Screen::Main;return -1;}
  int l=list();
  if(l<0){
    if(screen==Screen::Detail&&isSpeechEmote(emote)&&a==Action::Ok)speechRunning=!speechRunning;
    else if(screen==Screen::Debug||a!=Action::Ok)action(Action::Back);
    return -1;
  }
  int& i=selected[l];
  if(a==Action::Up)i=(i+count()-1)%count();
  if(a==Action::Down)i=(i+1)%count();
  if(a!=Action::Ok)return -1;
  if(l==0){screen=i==0?Screen::Emotes:i==1?Screen::Settings:i==2?Screen::Speak:Screen::Debug;}
  else if(l==1){speechRunning=false;if(i==EmoteCount-1)screen=Screen::Main;else{emote=i;screen=Screen::Detail;}}
  else if(i==BackSetting)screen=Screen::Main;
  else return i;
  return -1;
}
const char* assetName(Asset a){
  static const char* names[]={"","eye","eye_blink","eye_open","nose","mouth",
    "mouth_speak","cross","hearth","question","flat_mouth","sad_eye",
    "sad_mouth","blep","sleep","u","wwww","uwu_text","blank","clock","name","slots","annoyed","night","angry","question_full","danger","bsod"};
  return names[int(a)];
}
bool Region::update(Request r,uint32_t now,bool smooth,MorphProbe probe,void* context,int width,int height) {
  bool started=false;
  if(r.asset!=Asset::None){
    started=!active||current!=r.asset||red!=r.red;
    if(started){
      transitioning=smooth&&probe&&probe(context,current!=Asset::None?current:idle,r.asset,width,height);
      transitionStart=now;toIdle=false;
    }else if(transitioning&&uint32_t(now-transitionStart)>=200)transitioning=false;
    active=true;current=r.asset;red=r.red;elapsed=0;duration=r.duration;
  }else if(active){
    if(transitioning){
      if(uint32_t(now-transitionStart)>=200){transitioning=false;
        if(toIdle){active=false;current=Asset::None;red=false;toIdle=false;}}
      return false;
    }
    if(++elapsed>=duration){
      if(smooth&&probe&&idle!=Asset::None&&probe(context,current,idle,width,height)){
        transitioning=toIdle=true;transitionStart=now;elapsed=0;
      }else{active=false;current=Asset::None;red=false;toIdle=false;}
    }
  }
  return started;
}
void BoopCrash::update(bool enabled,bool valid,int proximity,int threshold,uint32_t now){
  if(!enabled){reset();return;}
  if(crashed&&uint32_t(now-crashedAt)>=HoldMs){crashed=false;count=0;}
  // Missing readings must not look like a release and create duplicate boops.
  if(!valid){releasing=false;return;}
  // A single low reading cannot re-arm the counter. Require continuous release;
  // neither missing samples nor long pauses count towards that interval.
  if(uint32_t(now-lastValid)>100)releasing=false;
  lastValid=now;
  if(proximity<=std::max(0,threshold-3)){
    if(held){
      if(!releasing){releasing=true;releaseAt=now;}
      if(uint32_t(now-releaseAt)>=ReleaseMs){held=false;releasing=false;}
    }
    return;
  }
  releasing=false;
  if(proximity<=threshold||held)return;
  held=true;
  if(crashed)return;
  if(haveEdge&&uint32_t(now-lastEdge)<DebounceMs)return;
  // Each accepted boop extends the sequence by another two seconds.
  if(haveEdge&&uint32_t(now-lastEdge)>GapMs)count=0;
  haveEdge=true;lastEdge=now;
  if(++count==3){crashed=true;crashedAt=now;count=0;}
}
void Face::update(const Settings& s,int menu,const Sample& v,int threshold,uint32_t now,uint32_t rnd,MorphProbe probe,void* context,bool speechRunning){
  menuEmote=menu;requests={};
  auto req=[&](int region,Asset a,int duration=1,bool red=false){requests[region]={a,duration,red};};
  crash.update(s.get(Boop),v.proxValid,v.proximity,threshold,now);
  bool slotBoop=s.get(Boop)&&v.proxValid&&v.proximity>threshold;
  if(menu==5&&!crash.active())slots.update(slotBoop,now,rnd);
  else{
    slots.leave();
    // A held third boop must not restart Slots as the crash expires.
    if(crash.active())slots.boopLatched=slotBoop;
  }
  switch(menu){
    case 0:req(0,Asset::Hearth);break;
    case 1:req(3,Asset::Night);break;
    case 2:req(3,Asset::Danger);break;
    case 3:req(0,Asset::Angry,1,true);req(1,Asset::Nose,1,true);req(2,Asset::SadMouth,1,true);break;
    case 4:req(3,Asset::QuestionFull);break;
    case 5:req(3,Asset::Slots);break;
    case 6:req(2,Asset::Blep);break;
    case 7:req(0,Asset::Cross,1,true);req(1,Asset::Nose,1,true);req(2,Asset::SadMouth,1,true);break;
    case 8:req(0,Asset::Annoyed);req(2,Asset::SadMouth);break;
    case 9:req(3,Asset::Name);break;
    case 10:req(3,Asset::Clock);break;
    case 11:req(0,Asset::Cross);break;
    case 12:req(0,Asset::Blink);req(2,Asset::Flat);break;
    case 13:req(0,Asset::Open);req(2,Asset::Speak);break;
    case 14:req(0,Asset::Open);req(1,Asset::Blank);req(2,Asset::W);break;
    case 15:req(0,Asset::SadEye);req(2,Asset::SadMouth);break;
    case 16:req(0,Asset::U);req(1,Asset::Blank);req(2,Asset::W);break;
    case 17:req(3,Asset::UwuFull);break;
    case BsodEmote:req(3,Asset::Bsod);break;
    case SpeakEmote:req(2,Asset::Mouth);break;
    case ScreamEmote:req(2,speechRunning?Asset::Speak:Asset::Mouth);break;
  }
  if(crash.active()){requests={};req(3,Asset::Bsod);}
  bool whole=regions[3].active||requests[3].asset!=Asset::None;
  speech.configure(!whole&&isSpeechEmote(menu)?(menu==SpeakEmote?SpeechMode::Talk:SpeechMode::Scream):SpeechMode::None,
                   speechRunning,now,rnd);
  bool micAllowed=!isSpeechEmote(menu)&&(menu<0||s.get(SpeakOverride))&&s.get(Mic)&&v.micValid&&!whole;
  float volume=v.mic*s.speak[SpeakGain];
  if(micAllowed&&volume>=s.speak[SpeakActivation]){speaking=true;speakUntil=now+uint32_t(s.speak[SpeakHold]);}
  speaking=micAllowed&&(volume>=s.speak[SpeakActivation]||before(now,speakUntil));
  // Keep the selected mouth; microphone controls geometry, never the asset.
  speakTarget=micAllowed&&speaking?std::max(0.f,std::min(1.f,(volume-s.speak[SpeakFloor])/(s.speak[SpeakFull]-s.speak[SpeakFloor]))):0.f;
  if(!speakManaged){lastSpeak=now;speakManaged=true;}
  if(whole){speakLevel=speakTarget=0;}
  animate(s,now);
  if(menu<0&&slotBoop&&!whole)req(0,Asset::Open,5);
  if(s.get(Blink)&&menu<0&&!whole&&requests[0].asset==Asset::None){
    if(!regions[0].active){if(++blinkTicks>=125){req(0,Asset::Blink,16);blinkTicks=0;}}
    else if(regions[0].current!=Asset::Blink)blinkTicks=0;
  }
  bool started=false;
  for(int i=0;i<4;i++){
    started|=regions[i].update(requests[i],now,s.get(SmoothTransitions),probe,context,
                               i<2?32:64,i==3?32:16);
  }
  if((started&&regions[0].current!=Asset::Blink)||menu>=0)blinkTicks=0;
}
void Face::animate(const Settings& s,uint32_t now){
  slots.advance(now);
  if(speech.mode!=SpeechMode::None){
    speakLevel=speakTarget=speech.level(now);lastSpeak=now;return;
  }
  if(!speakManaged)return;
  float delta=uint32_t(now-lastSpeak)/s.speak[SpeakSmooth];lastSpeak=now;
  if(s.get(SmoothSpeak)||s.get(SmoothTransitions))
    speakLevel=speakTarget>speakLevel?std::min(speakTarget,speakLevel+delta):std::max(speakTarget,speakLevel-delta);
  else speakLevel=speakTarget;

}
uint16_t blendPanelColor(uint16_t from,uint16_t to,uint32_t elapsed){
  if(!elapsed)return from;
  if(elapsed>=200)return to;
  auto mix=[&](int a,int b){return (a*int(200-elapsed)+b*int(elapsed)+100)/200;};
  int r=mix((from>>11)&31,(to>>11)&31);
  int g=mix((from>>5)&63,(to>>5)&63);
  int b=mix(from&31,to&31);
  auto neutral=[](uint16_t c){return ((c>>11)&31)==(c&31)&&((c>>6)&31)==(c&31);};
  if(neutral(from)&&neutral(to))g=(r<<1)|(r>>4);
  return uint16_t((r<<11)|(g<<5)|b);
}
uint16_t festiveRegionColor(uint16_t source,int region,uint32_t now){
  if(!source||region<0||region>=3)return source;
  const uint16_t colors[]={0xf800,0x07e0,0xffff};
  // Each region holds its own color for six seconds, then blends for two.
  uint32_t phase=(now%24000+uint32_t(region)*8000)%24000;
  int index=phase/8000;uint32_t step=phase%8000;
  return step<6000?colors[index]:blendPanelColor(colors[index],colors[(index+1)%3],(step-6000)/10);
}
int stretchedMouthRow(int row,int top,int bottom,int growth){
  if(growth>0&&row>=top-growth&&row<=bottom)
    return top+(row-(top-growth))*(bottom-top+1)/(bottom-top+1+growth);
  return row;
}
float noseBreathScale(uint32_t now){
  return 1.f+.09f*(1.f-std::cos(float(now%4200)*6.283185307f/4200.f));
}
int whiskerOffset(int x,int strand,uint32_t now){
  float tip=std::max(0.f,std::min(1.f,(x-13)/12.f));
  float wave=std::sin(float(now%2800)*6.283185307f/2800.f+strand*.85f-tip*.6f);
  return int(std::round(wave*tip*tip*1.2f));
}
int sadTearY(uint32_t elapsed,int tear){
  uint32_t delay=tear?1000:0;
  if(elapsed<delay)return -1;
  uint32_t t=(elapsed-delay)%2400;
  if(t>=1600)return -1;
  return (tear?5:8)+int(t*13/1600);
}
std::vector<PixelMove> buildPixelMoves(const uint16_t* from,const uint16_t* to,
                                     int width,int height,int panelWidth){
  struct Point {uint8_t x,y;uint16_t color;};
  std::vector<PixelMove> moves;
  // Pair independently on each physical panel, so pixels never cross the seam.
  for(int side=0;side<width;side+=panelWidth){
    std::vector<Point> available;
    for(int y=0;y<height;y++)for(int x=side;x<std::min(side+panelWidth,width);x++)
      if(to[y*width+x])available.push_back({uint8_t(x),uint8_t(y),to[y*width+x]});
    for(int y=0;y<height;y++)for(int x=side;x<std::min(side+panelWidth,width);x++){
      uint16_t color=from[y*width+x];if(!color)continue;
      if(available.empty()){moves.push_back({uint8_t(x),uint8_t(y),uint8_t(x),uint8_t(y),color,0});continue;}
      size_t nearest=0;int distance=100000;
      for(size_t i=0;i<available.size();i++){
        int dx=available[i].x-x,dy=available[i].y-y,d=dx*dx+dy*dy;
        if(d<distance){distance=d;nearest=i;if(!d)break;}
      }
      auto point=available[nearest];
      moves.push_back({uint8_t(x),uint8_t(y),point.x,point.y,color,point.color});
      available.erase(available.begin()+nearest);
    }
    for(auto point:available)moves.push_back({point.x,point.y,point.x,point.y,0,point.color});
  }
  return moves;
}
void renderPixelMoves(const std::vector<PixelMove>& moves,uint16_t* out,
                      int width,int height,uint32_t elapsed){
  int step=int(std::min<uint32_t>(elapsed,200));
  std::fill(out,out+width*height,0);
  // Same nearest-free-pixel pairing and rounded movement as the MPH generator.
  auto position=[&](int from,int to){
    int n=(to-from)*step+100;
    int delta=n>=0?n/200:-((-n+199)/200);
    return from+delta;
  };
  for(auto move:moves){
    uint16_t color=blendPanelColor(move.color,move.toColor,step);if(!color)continue;
    int x=position(move.x,move.toX),y=position(move.y,move.toY);
    out[y*width+x]=color;
  }
}
uint16_t panelColor(uint8_t r,uint8_t g,uint8_t b,float scale){
  int rr=int((r>>3)*scale),gg=int((g>>2)*scale),bb=int((b>>3)*scale);
  // Keep neutral colors neutral at the matrix's low bit depth. RGB565's
  // extra green bit must not let green survive after red/blue fade out.
  if(r==g&&g==b)gg=(rr<<1)|(rr>>4);
  return uint16_t((rr<<11)|(gg<<5)|bb);
}
uint16_t scalePanelColor(uint16_t c,float scale){
  int r=(c>>11)&31,g=(c>>5)&63,b=c&31;
  int rr=int(r*scale),gg=int(g*scale),bb=int(b*scale);
  if(r==b&&(g>>1)==r)gg=(rr<<1)|(rr>>4);
  return uint16_t((rr<<11)|(gg<<5)|bb);
}
uint16_t rainbowColor(uint8_t phase){
  int p=phase,r,g,b;
  if(p<85){r=255-p*3;g=p*3;b=0;}
  else if(p<170){p-=85;r=0;g=255-p*3;b=p*3;}
  else{p-=170;r=p*3;g=0;b=255-p*3;}
  // Keep hue, but normalize the strongest channel to full intensity. The old
  // crossfade dimmed both channels at mid-hue, disappearing at 30/40% on the
  // two-plane panel. Brightness is still applied once by the frame renderer.
  int peak=std::max(r,std::max(g,b));
  return panelColor(uint8_t(r*255/peak),uint8_t(g*255/peak),uint8_t(b*255/peak),1.f);
}
// Recolor the original face blue consistently in BMP and MPH artwork.
uint16_t facePaletteColor(uint16_t c){
  return c==panelColor(20,231,255,1.f)?panelColor(80,235,255,1.f):c;
}
uint16_t canonicalColor(uint16_t c,float scale){return panelColor(((c>>11)&31)*255/31,((c>>5)&63)*255/63,(c&31)*255/31,scale);}
int transitionStep(uint32_t elapsed,size_t frames){return frames?int(std::min<uint32_t>(elapsed,200)*(frames-1)/200):0;}
}
