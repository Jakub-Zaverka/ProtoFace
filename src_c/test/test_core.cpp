#include "core.h"
#include "snow.h"
#include "animation_state.h"
#include "panels.h"
#include "panel_rgb888.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
using namespace proto;

void settingsTests(){
  for(int mask=0;mask<16;++mask){
    Settings s;s.set(Accel,mask&1);s.set(FallingSnow,mask&2);s.set(SnowShake,mask&4);s.set(SnowMelt,mask&8);
    auto bytes=s.encode();Settings loaded;assert(loaded.import(bytes.data(),bytes.size()));
    assert(loaded.get(Accel)==bool(mask&1)&&loaded.get(FallingSnow)==bool(mask&2)&&loaded.get(SnowShake)==bool(mask&4)&&loaded.get(SnowMelt)==bool(mask&8));
  }
  Settings festive;assert(!festive.get(Festive));festive.set(Festive,true);
  auto festiveRecord=festive.encode();Settings festiveLoaded;
  assert(festiveLoaded.import(festiveRecord.data(),festiveRecord.size())&&festiveLoaded.get(Festive));
  festiveRecord[3]='6';assert(festiveLoaded.import(festiveRecord.data(),10)&&!festiveLoaded.get(Festive));
  assert(festiveRegionColor(0,0,7000)==0);
  assert(festiveRegionColor(0x1234,3,7000)==0x1234); // Fullscreen art untouched.
  assert(festiveRegionColor(0xffff,0,0)==0xf800);
  assert(festiveRegionColor(0xffff,1,0)==0x07e0);
  assert(festiveRegionColor(0xffff,2,0)==0xffff);
  assert(festiveRegionColor(0xffff,0,24000)==festiveRegionColor(0xffff,0,0));
  assert(festiveRegionColor(0xffff,0,7000)!=festiveRegionColor(0xffff,0,6000));
  assert(festiveRegionColor(0xffff,0,8000)==0x07e0);
  Settings speedSetting;
  for(int percent:{1,10,50,100,150,200}){
    speedSetting.snowMeltSpeed=percent;auto bytes=speedSetting.encode();Settings loaded;
    assert(loaded.import(bytes.data(),bytes.size())&&loaded.snowMeltSpeed==percent);
    bytes[12]=0;assert(loaded.import(bytes.data(),bytes.size())&&loaded.snowMeltSpeed==100);
    bytes[3]='8';assert(loaded.import(bytes.data(),13)&&loaded.snowMeltSpeed==100);
    bytes[3]='7';assert(loaded.import(bytes.data(),12)&&loaded.snowMeltSpeed==100);
  }
  Sample still;
  // Repeated grow/thaw cycles reach eight rows and stop thawing at two.
  for(int speed:{1,100,200}){
    SnowOverlay cycle;bool wasThawing=false;int completed=0;
    for(int i=0;i<20000;++i){
      int previousDepth=cycle.depth();
      cycle.update(still,true,false,true,speed);
      assert(cycle.depth()<=8);
      if(!wasThawing&&cycle.thawing())assert(previousDepth==8);
      if(wasThawing&&!cycle.thawing()){assert(cycle.depth()<=2);++completed;}
      wasThawing=cycle.thawing();
    }
    assert(completed>=2);
  }
  SnowOverlay fastMelt,slowMelt;
  for(int i=0;i<30000;++i){fastMelt.update(still,true,false);slowMelt.update(still,true,false);}
  for(int i=0;i<100;++i){fastMelt.update(still,true,false,true,200);slowMelt.update(still,true,false,true,1);}
  assert(fastMelt.settled()<slowMelt.settled()-100);
  SnowOverlay snow;Sample motion;
  for(int i=0;i<1000;++i)snow.update(motion,true,true);
  assert(snow.settled()>0);
  motion.motionValid=true;snow.update(motion,true,true);
  int beforeShake=snow.settled();
  motion.dx=4;snow.update(motion,true,true);
  assert(snow.settled()>beforeShake-10); // No instantaneous full clear.
  for(int i=0;i<30;++i)snow.update(motion,true,true);
  assert(snow.settled()>beforeShake/2&&snow.settled()<beforeShake-20);
  // Disabling shake cancels pending shedding immediately.
  int paused=snow.settled();
  for(int i=0;i<10;++i)snow.update(motion,true,false);
  assert(snow.settled()>=paused);
  for(int i=0;i<1000;++i)snow.update(motion,true,false);
  int accumulated=snow.settled();motion.dx=-12;snow.update(motion,true,false);
  assert(snow.settled()>=accumulated);
  snow.update(motion,false,true);assert(snow.settled()==0);
  // Snow grows through the mouth and eye regions, up to the panel top.
  for(int i=0;i<30000;++i)snow.update(motion,true,false);
  assert(snow.settled()==128*32);
  std::array<uint16_t,128*32+2> snowFrame{};
  snowFrame.front()=0x1234;snowFrame.back()=0x5678;
  snow.draw(snowFrame.data()+1,0xffff);
  assert(snowFrame.front()==0x1234&&snowFrame.back()==0x5678);
  for(int i=1;i<=128*32;++i)assert(snowFrame[i]==0xffff);
  snow.update(motion,false,true);assert(snow.settled()==0);

  // Switching a full bank to melt mode melts gradually instead of instantly clearing.
  for(int i=0;i<30000;++i)snow.update(motion,true,false);
  int bank=snow.settled();
  snow.update(motion,true,false,true);assert(snow.settled()>=bank-10);
  for(int i=0;i<120000;++i){
    int previous=snow.settled();snow.update(motion,true,false,true);
    assert(snow.settled()<=previous+48&&snow.settled()>=previous-10);

  }
  assert(snow.settled()>0&&snow.settled()<=128*8);
  // Producer detected a brief shake, but animation only received the final resting sample.
  SnowOverlay latched;Sample resting;
  for(int i=0;i<1000;++i)latched.update(resting,true,true);
  resting.motionValid=true;latched.update(resting,true,true);
  int beforeEvent=latched.settled();++resting.shakeCount;
  for(int i=0;i<30;++i)latched.update(resting,true,true);
  assert(latched.settled()<beforeEvent-20);
  std::array<uint16_t,128*32> meltFrame{};
  snow.draw(meltFrame.data(),0xffff);
  bool visible=false;
  for(auto pixel:meltFrame)visible|=pixel!=0;
  assert(visible);
  // Fresh snowfall in melt mode must land and persist, even at minimum speed.
  SnowOverlay freshMelt;
  for(int i=0;i<2000;++i)freshMelt.update(still,true,false,true,1);
  assert(freshMelt.settled()>0&&freshMelt.settled()<=128*8);
  int landed=freshMelt.settled();
  freshMelt.update(still,true,false,true,1);
  assert(freshMelt.settled()>=landed-3);

  Settings effects;assert(effects.get(WhiskerWind)&&effects.get(NoseBreathing));
  effects.set(WhiskerWind,false);effects.set(NoseBreathing,false);
  auto disabled=effects.encode();Settings reloaded;
  assert(disabled[3]=='9'&&reloaded.import(disabled.data(),disabled.size()));
  assert(!reloaded.get(WhiskerWind)&&!reloaded.get(NoseBreathing));
  effects.set(WhiskerWind,true);auto mixed=effects.encode();
  assert(reloaded.import(mixed.data(),mixed.size()));
  assert(reloaded.get(WhiskerWind)&&!reloaded.get(NoseBreathing));
  disabled[3]='4';assert(reloaded.import(disabled.data(),disabled.size()));
  assert(reloaded.get(WhiskerWind)&&reloaded.get(NoseBreathing));
  assert(SettingFlags[14]==WhiskerWind&&SettingFlags[15]==NoseBreathing);

  for(int i=0;i<BoopThresholdCount;i++){
    Settings choice;choice.boopThreshold=i;auto record=choice.encode();Settings loaded;
    assert(loaded.import(record.data(),record.size())&&loaded.boopThreshold==i);
    record[9]=255;assert(loaded.import(record.data(),record.size())&&loaded.boopThreshold==2);
    record[3]='5';assert(loaded.import(record.data(),9)&&loaded.boopThreshold==2);
  }
  auto v6record=effects.encode();v6record[3]='6';
  Settings upgraded;assert(upgraded.import(v6record.data(),10));
  assert(!upgraded.get(FallingSnow)&&upgraded.get(SnowShake));
  SpeakSettings audio;assert(audio.valid());
  for(int i=0;i<SpeakParamCount;i++){
    auto invalid=audio;invalid.values[i]=-1;assert(!invalid.valid());
    invalid.values[i]=std::numeric_limits<float>::infinity();assert(!invalid.valid());
    invalid.values[i]=std::numeric_limits<float>::quiet_NaN();assert(!invalid.valid());
  }
  auto invalid=audio;invalid[SpeakFloor]=invalid[SpeakFull];assert(!invalid.valid());
  invalid=audio;invalid[SpeakActivation]=13;assert(!invalid.valid());
  invalid=audio;invalid[SpeakActivation]=2;assert(!invalid.valid());
  invalid=audio;invalid[SpeakStretch]=12.5f;assert(!invalid.valid());
  invalid=audio;invalid[SpeakSmooth]=0;assert(!invalid.valid());
  audio[SpeakStretch]=0;audio[SpeakHold]=0;assert(audio.valid());

  Settings s;s.brightness=4;s.fan=2;s.font=1;s.set(SmoothSpeak,true);
  auto bytes=s.encode();Settings restored;
  assert(restored.import(bytes.data(),bytes.size()));assert(restored.encode()==bytes);
  bytes[6]=255;bytes[7]=255;bytes[8]=255;
  assert(!restored.import(bytes.data(),9));assert(restored.import(bytes.data(),bytes.size()));assert(restored.brightness==2&&restored.font==0&&restored.fan==0);
  uint8_t old[]={'P','F','S','1',0};Settings legacy;
  assert(legacy.import(old,5));assert(!legacy.get(Mic));assert(legacy.get(WifiBroadcast));
  assert(legacy.get(Wifi));assert(!legacy.import(old,4));old[3]='2';assert(!legacy.import(old,5));
  uint8_t v3[]={'P','F','S','3',0xff,0};assert(legacy.import(v3,6));
  assert(legacy.get(Mic)&&!legacy.get(WifiConnect)&&!legacy.get(WifiBroadcast)&&!legacy.get(Wifi));
}
void inputTests(){
  uint8_t packet[]={0x78,0x56,0x34,0x12,1,0,1,1};Input i;
  assert(decode(packet,8,i)&&i.counter==0x12345678&&i.up&&!i.down&&i.ok&&i.back);
  assert(decode(packet,7,i)&&!i.back);assert(!decode(packet,6,i));assert(!decode(packet,9,i));
  Menu m;assert(m.screen==Screen::Main);m.action(Action::Up);assert(m.selected[0]==3);
  m.action(Action::Down);assert(m.selected[0]==0);m.action(Action::Ok);assert(m.screen==Screen::Emotes);
  m.action(Action::Ok);assert(m.activeEmote()==0);m.action(Action::Ok);assert(m.activeEmote()==0);
  m.action(Action::Down);assert(m.screen==Screen::Emotes&&m.activeEmote()==-1);
  m.action(Action::Back);m.action(Action::Down);m.action(Action::Ok);
  assert(m.screen==Screen::Settings);assert(m.action(Action::Ok)==0);
  m.action(Action::Back);m.action(Action::Down);m.action(Action::Ok);
  assert(m.screen==Screen::Speak&&std::string(m.screenName())=="speak_settings");
  assert(m.activeEmote()==-1);m.action(Action::Back);assert(m.screen==Screen::Main);
  m.action(Action::Down);m.action(Action::Ok);assert(m.screen==Screen::Debug);
  m.action(Action::Back);assert(m.screen==Screen::Main);
  Menu click;auto original=click.selected;
  assert(!click.select(-1)&&!click.select(4)&&click.selected==original);
  assert(click.select(0));click.action(Action::Ok);assert(click.screen==Screen::Emotes);
  click.scroll[1]=5;
  for(int index=0;index<EmoteCount-1;index++){
    assert(click.select(index));assert(click.scroll[1]==5);
    click.action(Action::Ok);assert(click.activeEmote()==index);
    assert(!click.select(0));click.action(Action::Back);
  }
  assert(click.select(EmoteCount-1));click.action(Action::Ok);assert(click.screen==Screen::Main);
  assert(click.select(1));click.action(Action::Ok);assert(click.screen==Screen::Settings);
  assert(click.select(1));
}
void boopTests(){
  BoopTracker adjustable;
  adjustable.update(100,true,0,false,5);adjustable.update(100,true,3000,false,5);
  assert(adjustable.ready()&&adjustable.threshold==105);
  adjustable.update(100,true,3050,false,60);assert(adjustable.threshold==160);
  adjustable.calibrate(240,true,60);assert(adjustable.threshold==255);
  BoopTracker t;
  t.update(0,false,10000,false);assert(!t.ready());
  // All startup data counts, including spikes; no boop freeze during learning.
  t.update(100,true,11000,true);assert(!t.ready());
  t.update(200,true,12000,true);t.update(100,true,13999,true);
  assert(!t.ready());t.update(100,true,14000,true);
  assert(t.ready()&&t.threshold==140);
  // Rolling normalization remains active after startup.
  t.update(100,true,15050,false);t.update(100,true,15100,false);
  assert(t.threshold==115);
  t.update(200,true,15150,false);assert(t.threshold==115);
  t.update(200,true,15600,false);assert(t.threshold==115);
  t.update(100,true,16200,false);assert(t.threshold==115);
  t.update(80,true,17300,false);t.update(80,true,17350,false);
  assert(t.threshold==95);
  t.calibrate(250,true);assert(t.ready()&&t.threshold==255);
  t.calibrate(0,false);assert(t.threshold==225);
  BoopTracker interrupted;interrupted.update(100,true,0,false);
  interrupted.update(0,false,2000,false);interrupted.update(100,true,3000,false);
  interrupted.update(100,true,5999,false);assert(!interrupted.ready());
  interrupted.update(100,true,6000,false);assert(interrupted.ready());
  BoopTracker wrap;wrap.update(250,true,0xfffffff0u,false);
  wrap.update(250,true,uint32_t(0xfffffff0u+2999),false);assert(!wrap.ready());
  wrap.update(250,true,uint32_t(0xfffffff0u+3000),false);
  assert(wrap.ready()&&wrap.threshold==255);
}
void boopCrashTests(){
  BoopCrash crash;
  auto read=[&](int value,uint32_t now,bool valid=true){crash.update(true,valid,value,100,now);};
  auto release=[&](uint32_t now){for(uint32_t dt=0;dt<=150;dt+=50)read(0,now+dt);};
  read(150,0);
  // Repeated 50/100 ms dips separated by >150 ms used to count as extra boops.
  for(uint32_t t=50;t<=1500;t+=250){read(0,t);read(0,t+50);read(150,t+100);}
  assert(!crash.active());
  release(1700);read(150,1900);assert(!crash.active()); // second real contact
  read(0,1950);read(150,2000);assert(!crash.active());
  release(2100);read(150,2300);assert(crash.active()); // third real contact
  read(150,7299);assert(crash.active());read(150,7300);assert(!crash.active());
  read(150,7350);assert(!crash.active()); // held through recovery
  crash.reset();read(150,0);
  read(0,50);read(0,100,false);read(0,150);read(150,250);
  read(0,300);read(0,1000);read(150,1050); // missing time must not confirm release
  release(1100);read(150,1300);assert(!crash.active());
  release(1400);read(150,1600);assert(crash.active());
  crash.update(false,true,150,100,1650);assert(!crash.active());
  crash.reset();read(150,0);release(100);read(150,2000);assert(!crash.active());
  release(2100);read(150,4000);assert(crash.active()); // inclusive 2-second gaps
  crash.reset();read(150,0);release(100);read(150,2001);
  release(2100);read(150,3000);assert(!crash.active()); // expired first contact
  release(3100);read(150,3400);assert(crash.active());
  crash.reset();uint32_t start=0xffffff00u;
  read(150,start);release(start+50);read(150,start+250);
  release(start+300);read(150,start+500);assert(crash.active());
  Settings settings;settings.set(RainbowOverride,true);settings.set(SpeakOverride,true);
  Face face;Sample sample;sample.proxValid=sample.micValid=true;sample.mic=12;
  auto step=[&](int value,uint32_t now,int menu=3){sample.proximity=value;face.update(settings,menu,sample,100,now,1);};
  auto sequence=[&](int menu){
    step(150,0,menu);
    for(uint32_t t=50;t<=200;t+=50)step(0,t,menu);
    step(150,250,menu);
    for(uint32_t t=300;t<=450;t+=50)step(0,t,menu);
    step(150,500,menu);
  };
  sequence(3);
  assert(face.crash.active()&&face.regions[3].shown()==Asset::Bsod&&face.speakLevel==0);
  step(0,5500);assert(!face.crash.active()&&face.regions[0].shown()==Asset::Angry);
  step(0,5600,BsodEmote);assert(face.regions[3].shown()==Asset::Bsod);
  step(0,5700,-1);assert(!face.regions[3].active);
  face=Face{};sequence(5);
  assert(face.crash.active()&&!face.slots.status.spinning);
  step(150,5500,5);assert(!face.crash.active()&&!face.slots.status.spinning);
  for(uint32_t t=5550;t<=5700;t+=50)step(0,t,5);
  step(150,5750,5);assert(face.slots.status.spinning);
}
void faceTests(){
  Settings s;s.set(Blink,false);Face f;Sample v;
  v.micValid=true;v.mic=12;f.update(s,-1,v,225,0,1);
  assert(f.regions[2].shown()==Asset::Mouth&&f.speakLevel==1);
  v.mic=7.5f;f.update(s,-1,v,225,50,1);assert(f.speakLevel==.5f);
  v.mic=0;f.update(s,-1,v,225,100,1);assert(f.speakLevel==0);
  v.mic=12;f.update(s,15,v,225,150,1);
  assert(f.regions[2].shown()==Asset::SadMouth&&f.speakTarget==0);
  s.set(SpeakOverride,true);f.update(s,15,v,225,200,1);
  assert(f.regions[2].shown()==Asset::SadMouth&&f.speakLevel==1);
  f.update(s,6,v,225,250,1);assert(f.regions[2].shown()==Asset::Blep&&f.speakLevel==1);
  f.update(s,16,v,225,300,1);assert(f.regions[2].shown()==Asset::W&&f.speakLevel==1);
  f.update(s,12,v,225,350,1);assert(f.regions[2].shown()==Asset::Flat);
  for(int fullscreen:{1,2,4,5,9,10,17}){
    f.update(s,fullscreen,v,225,400+fullscreen*50,1);
    assert(f.regions[3].active&&f.speakLevel==0&&f.speakTarget==0);
  }
  f.update(s,3,v,225,1400,1);f.update(s,3,v,225,1450,1);
  assert(f.regions[0].shown()==Asset::Angry);
  for(int i=0;i<3;i++)assert(f.regions[i].red);
  f.update(s,8,v,225,1500,1);
  for(int i=0;i<3;i++)assert(!f.regions[i].red);
  assert(f.regions[2].shown()==Asset::SadMouth);
  v.micValid=false;f.update(s,8,v,225,1550,1);assert(f.speakTarget==0);
  v.micValid=true;s.set(Mic,false);f.update(s,8,v,225,1600,1);assert(f.speakTarget==0);
  s.set(Mic,true);
  Menu em;em.screen=Screen::Emotes;em.selected[1]=17;
  assert(em.count()==22);em.action(Action::Ok);assert(em.activeEmote()==17);
  em.action(Action::Back);em.action(Action::Down);em.action(Action::Ok);
  assert(em.activeEmote()==BsodEmote);
  em.action(Action::Back);assert(em.select(EmoteCount-1));
  em.action(Action::Ok);
  assert(em.screen==Screen::Main);
  // Custom sensitivity, gain, hold and smoothing are applied to the live model.
  f=Face{};s.speak[SpeakGain]=2;s.speak[SpeakActivation]=4;
  s.speak[SpeakFloor]=2;s.speak[SpeakFull]=10;s.speak[SpeakHold]=500;
  v.mic=3;f.update(s,-1,v,225,1700,1);assert(f.speakLevel==.5f);
  v.mic=5;f.update(s,-1,v,225,1750,1);assert(f.speakLevel==1);
  v.mic=1.5f;f.update(s,-1,v,225,2000,1);assert(f.speaking&&f.speakLevel==.125f);
  f.update(s,-1,v,225,2250,1);assert(!f.speaking&&f.speakLevel==0);
  s.speak[SpeakHold]=0;v.mic=5;f.update(s,-1,v,225,2300,1);assert(f.speakLevel==1);
  s.speak[SpeakSmooth]=400;s.set(SmoothSpeak,true);f=Face{};
  f.update(s,-1,v,225,2400,1);f.animate(s,2500);assert(f.speakLevel==.25f);
  s.speak=SpeakSettings{};s.set(SmoothSpeak,false);
  // Blink only counts eligible ticks, and boop prevents blink.
  f=Face{};v={};s.set(Blink,true);
  for(int tick=0;tick<124;tick++)f.update(s,-1,v,225,tick*50,1);
  assert(!f.regions[0].active);f.update(s,-1,v,225,6200,1);assert(f.regions[0].current==Asset::Blink);
  for(int tick=0;tick<16;tick++)f.update(s,-1,v,225,6250+tick*50,1);
  assert(!f.regions[0].active);
  v.proxValid=true;v.proximity=225;f.update(s,-1,v,225,7100,1);assert(!f.boopActive());
  v.proximity=226;f.update(s,-1,v,225,7150,1);assert(f.boopActive());
  // Slots: one rising edge, no automatic restart with held proximity.
  f=Face{};for(int tick=0;tick<70;tick++)f.update(s,5,v,225,tick*50,123);
  assert(!f.slots.status.spinning&&f.slots.status.hasResult);auto symbols=f.slots.status.symbols;
  f.update(s,5,v,225,3500,123);assert(f.slots.status.symbols==symbols&&f.slots.status.spinId==1);
  v.proximity=0;f.update(s,5,v,225,3550,123);v.proximity=226;f.update(s,5,v,225,3600,123);assert(f.slots.status.spinning&&f.slots.status.spinId==2);
  f.update(s,-1,v,225,3650,123);assert(!f.slots.status.spinning&&!f.slots.boopLatched);
  // Smooth Speak turns around from the current level, not from an endpoint.
  f=Face{};s.set(SmoothSpeak,true);v={};v.micValid=true;v.mic=12;
  f.update(s,-1,v,225,0,1);assert(f.speakLevel==0);
  f.update(s,-1,v,225,100,1);assert(std::abs(f.speakLevel-.5f)<1e-6);
  v.mic=0;f.update(s,-1,v,225,300,1);assert(f.speakLevel==0);
  v.mic=12;f.update(s,-1,v,225,350,1);assert(std::abs(f.speakLevel-.25f)<1e-6);
  // Monotonic wrap-around must not terminate a new microphone hold.
  f=Face{};s.set(SmoothSpeak,false);f.update(s,-1,v,225,0xfffffff0u,1);
  v.mic=4;f.update(s,-1,v,225,30,1);assert(f.speaking&&f.speakLevel>0&&f.regions[2].shown()==Asset::Mouth);
}
void graphicsMathTests(){
  assert(std::abs(noseBreathScale(0)-1.f)<1e-6);
  assert(std::abs(noseBreathScale(2100)-1.18f)<1e-5);
  assert(std::abs(noseBreathScale(4200)-1.f)<1e-6);
  bool whiskersMove=false,staggered=false;
  for(uint32_t now=0;now<8400;now+=10){
    assert(noseBreathScale(now)>=1.f&&noseBreathScale(now)<=1.181f);
    for(int strand=0;strand<3;strand++){
      assert(whiskerOffset(12,strand,now)==0&&whiskerOffset(13,strand,now)==0);
      int tip=whiskerOffset(25,strand,now);assert(tip>=-1&&tip<=1);
      whiskersMove|=tip!=0;
    }
    staggered|=whiskerOffset(25,0,now)!=whiskerOffset(25,1,now);
  }
  assert(whiskersMove&&staggered);
  for(auto bounds:{std::pair<int,int>{8,14},{10,12},{6,15}}){
    int top=bounds.first,bottom=bounds.second;
    for(int growth=0;growth<=12;growth++){
      assert(stretchedMouthRow(top-growth,top,bottom,growth)==top);
      assert(stretchedMouthRow(bottom,top,bottom,growth)==bottom);
      int last=top;
      for(int row=top-growth;row<=bottom;row++){
        int source=stretchedMouthRow(row,top,bottom,growth);
        assert(source>=last&&source>=top&&source<=bottom);last=source;
        if(!growth)assert(source==row);
      }
    }
  }
  assert(sadTearY(0,0)==8&&sadTearY(0,1)==-1);
  assert(sadTearY(999,1)==-1&&sadTearY(1000,1)==5);
  assert(sadTearY(800,0)>sadTearY(0,0));
  assert(sadTearY(1800,1)>sadTearY(1000,1));
  assert(sadTearY(1600,0)==-1&&sadTearY(2399,0)==-1);
  assert(sadTearY(2400,0)==8&&sadTearY(3400,1)==5);
  std::array<uint16_t,16> from{},to{},out{};
  from[0]=0xf800;to[3]=0xf800;
  auto moves=buildPixelMoves(from.data(),to.data(),8,2,4);
  assert(moves.size()==1&&moves[0].x==0&&moves[0].toX==3);
  renderPixelMoves(moves,out.data(),8,2,0);assert(out==from);
  renderPixelMoves(moves,out.data(),8,2,100);
  assert(out[2]==0xf800&&out[0]==0&&out[3]==0); // Travels, not a crossfade.
  renderPixelMoves(moves,out.data(),8,2,200);assert(out==to);
  from={};to={};from[3]=0xf800;to[4]=0x001f;
  moves=buildPixelMoves(from.data(),to.data(),8,2,4);
  assert(moves.size()==2);
  for(auto move:moves)assert(move.x/4==move.toX/4);
  renderPixelMoves(moves,out.data(),8,2,0);assert(out==from);
  renderPixelMoves(moves,out.data(),8,2,200);assert(out==to);
  for(int i=0;i<16;i++){from[i]=i%3?0xffff:0;to[i]=i%2?0:0xffe0;}
  moves=buildPixelMoves(from.data(),to.data(),8,2,4);
  renderPixelMoves(moves,out.data(),8,2,0);assert(out==from);
  renderPixelMoves(moves,out.data(),8,2,200);assert(out==to);
  from={};to={};moves=buildPixelMoves(from.data(),to.data(),8,2,4);
  renderPixelMoves(moves,out.data(),8,2,100);assert(out==to);
  MenuTransition transition;
  assert(!transition.select(-1,true,0));
  for(int emote=0;emote<EmoteCount-1;emote++){
    assert(transition.select(emote,true,1000+emote*300));
    assert(transition.elapsed(1100+emote*300)==100&&transition.active);
    assert(transition.elapsed(1200+emote*300)==200&&!transition.active);
  }
  assert(transition.select(-1,true,10000));
  assert(transition.select(1,true,10050)); // Interrupt and start from displayed frame.
  assert(transition.elapsed(10100)==50);
  assert(!transition.select(2,false,10110)&&!transition.active);
  assert(!transition.select(2,true,10120));
  assert(transition.select(3,true,0xfffffff0u));
  assert(transition.elapsed(34)==50);
  assert(blendPanelColor(0xffe0,0x001f,0)==0xffe0);
  assert(blendPanelColor(0xffe0,0x001f,200)==0x001f);
  assert(blendPanelColor(0xffe0,0x001f,500)==0x001f);
  for(uint32_t ms=0;ms<=200;ms++){
    uint16_t c=blendPanelColor(0xffff,0,ms);
    assert(((c>>11)&31)==(c&31)&&((c>>6)&31)==(c&31));
    assert(blendPanelColor(0xffe0,0xffe0,ms)==0xffe0);
  }
  assert(fanDuty(0)==0&&fanDuty(50)==512&&fanDuty(100)==1023);
  assert(fanDuty(-1)==0&&fanDuty(101)==1023);
  for(float brightness:Brightness){
    assert(scalePanelColor(0xffff,brightness)==panelColor(255,255,255,brightness));
    assert(scalePanelColor(0xf800,brightness)==panelColor(255,0,0,brightness));
    assert(scalePanelColor(0x07e0,brightness)==panelColor(0,255,0,brightness));
    assert(scalePanelColor(0x001f,brightness)==panelColor(0,0,255,brightness));
  }
  assert(scalePanelColor(0,1)==0&&scalePanelColor(0xabcd,1)==0xabcd);
  // Model Protomatter's actual bit-plane truncation, not just RGB565 values.
  auto visible=[](uint16_t c,int bits){
    auto rgb=expand565(c);
    int r=rgb.r>>(8-bits),g=rgb.g>>(8-bits),b=rgb.b>>(8-bits);
    return (r<<(2*bits))|(g<<bits)|b;
  };
  static_assert(PanelColorBits>=2&&PanelColorBits<=8,"Supported RGB888 panel depths");
  auto grayLevels=[&](int bits){
    int count=0,last=-1;
    for(int value=0;value<256;++value){
      int level=visible(scalePanelColor(panelColor(uint8_t(value),uint8_t(value),uint8_t(value),1.f),.3f),bits);
      if(level!=last){++count;last=level;}
    }
    return count;
  };
  assert(grayLevels(2)==2&&grayLevels(4)==5);
  if(PanelColorBits>2)assert(grayLevels(PanelColorBits)>grayLevels(2));
  // Old midpoint crossfade was black on the actual two-plane output.
  assert(visible(scalePanelColor(panelColor(129,126,0,1.f),.3f),2)==0);
  assert(visible(scalePanelColor(rainbowColor(42),.3f),PanelColorBits)!=0);
  for(float brightness:Brightness)for(int hue=0;hue<256;hue++)
    assert(visible(scalePanelColor(rainbowColor(uint8_t(hue)),brightness),PanelColorBits)!=0);
  assert(rainbowColor(0)==0xf800&&rainbowColor(85)==0x07e0&&rainbowColor(170)==0x001f);
  // At least one full-intensity channel must survive dimming at every hue.
  for(int hue=0;hue<256;hue++){
    uint16_t c=rainbowColor(uint8_t(hue));
    assert(((c>>11)&31)==31||((c>>5)&63)==63||(c&31)==31);
  }
  // Two-plane output has coarse brightness steps; levels must never decrease.
  for(uint16_t primary:{uint16_t(0xf800),uint16_t(0x07e0),uint16_t(0x001f)}){
    int previous=-1;
    for(float brightness:Brightness){
      int level=visible(scalePanelColor(primary,brightness),PanelColorBits);
      assert(level>=previous);previous=level;
    }
  }
  assert(panelColor(255,0,0,1)==0xf800);
  // Standard RGB565: yellow is red + green, never red + blue.
  const uint16_t yellow=panelColor(255,255,0,1);
  assert(yellow==0xffe0&&yellow!=panelColor(255,0,255,1));
  for(float brightness:Brightness)
    assert(scalePanelColor(yellow,brightness)==panelColor(255,255,0,brightness));
  assert(panelColor(0,255,0,1)==0x07e0);
  assert(panelColor(0,0,255,1)==0x001f);
  // Every star fade step, at every brightness, has equal visible RGB planes.
  for(float brightness:Brightness)for(int step=0;step<=1600;step++){
    uint16_t c=scalePanelColor(panelColor(255,255,255,step/1600.f),brightness);
    assert(((c>>11)&31)==(c&31));assert(((c>>6)&31)==(c&31));
    // The configured panel bit planes must also remain neutral.
    auto rgb=expand565(c);
    int r=rgb.r>>(8-PanelColorBits),g=rgb.g>>(8-PanelColorBits),b=rgb.b>>(8-PanelColorBits);
    assert(r==g&&g==b);
  }
  assert(canonicalColor(0xf800,1)==0xf800);
  assert(transitionStep(0,7)==0&&transitionStep(100,7)==3&&transitionStep(200,7)==6&&transitionStep(999,7)==6);
  assert(panelColor(255,255,255,.5f)==((15<<11)|(30<<5)|15));
}
void regionTransitionTests(){
  auto probe=[](void*,Asset a,Asset b,int,int){return a!=b&&a!=Asset::None&&b!=Asset::None;};
  Region eye(Asset::Eye);
  eye.update({Asset::Blink,2,false},0,true,probe);
  assert(eye.active&&eye.transitioning&&eye.shown()==Asset::Blink);
  eye.update({},100,true,probe);assert(eye.transitioning&&eye.elapsed==0);
  eye.update({},200,true,probe);assert(!eye.transitioning&&eye.active);
  eye.update({},250,true,probe);assert(eye.elapsed==1);
  eye.update({},300,true,probe);assert(eye.transitioning&&eye.toIdle&&eye.active&&eye.shown()==Asset::Eye);
  eye.update({},499,true,probe);assert(eye.active);
  eye.update({},500,true,probe);assert(!eye.active&&!eye.transitioning&&!eye.toIdle);
  // Starting another expression cancels a return-to-idle animation.
  eye.update({Asset::Blink,1,false},600,true,probe);
  eye.update({},800,true,probe);eye.update({},850,true,probe);assert(eye.toIdle);
  eye.update({Asset::Cross,1,false},900,true,probe);assert(!eye.toIdle&&eye.current==Asset::Cross);
}
void snapshotTests(){
  AnimationInput input;input.samples.micValid=input.samples.proxValid=input.samples.motionValid=true;
  input.samples.mic=5;input.samples.proximity=230;input.sampledAt=100;
  AnimationInput copied=input;
  input.settings.brightness=4;input.samples.mic=0;input.clock[0]='2';
  assert(copied.settings.brightness==2&&copied.samples.mic==5&&copied.clock[0]=='0');
  assert(animationSample(copied,350).micValid);
  Sample stale=animationSample(copied,351);
  assert(!stale.micValid&&!stale.proxValid&&!stale.motionValid);
  copied.sampledAt=0xfffffff0u;
  assert(animationSample(copied,30).micValid);
  assert(!animationSample(copied,300).micValid);
  LogicalTick timer;assert(timer.due(0));assert(!timer.due(49));assert(timer.due(50));
  assert(timer.due(1000));assert(!timer.due(1001));assert(timer.due(1050));
  timer.last=0xfffffff0u;timer.first=false;
  assert(!timer.due(20));assert(timer.due(40));
}
void independentAnimationTests(){
  Face f;Settings s;s.set(SmoothSpeak,true);Sample sample;sample.micValid=true;sample.mic=12;
  f.update(s,-1,sample,225,0,1);
  int blink=f.blinkTicks;uint32_t hold=f.speakUntil;
  for(uint32_t now=10;now<=100;now+=10)f.animate(s,now);
  assert(std::abs(f.speakLevel-.5f)<1e-5);
  assert(f.blinkTicks==blink&&f.slots.status.spinId==0&&f.speakUntil==hold);
  f.animate(s,200);assert(std::abs(f.speakLevel-1)<1e-5);
  // With stalled logic, fresh animation ticks do not extend the mic deadline.
  AnimationInput input;input.settings=s;input.samples=sample;input.sampledAt=0;
  f.update(s,-1,animationSample(input,300),225,300,1);
  float level=f.speakLevel;
  f.animate(s,350);assert(f.speakLevel<level);
  f.animate(s,550);assert(f.speakLevel==0&&f.regions[2].shown()==Asset::Mouth);
  // Reels animate between sensor ticks without retriggering the spin.
  f=Face{};sample={};sample.proxValid=true;sample.proximity=230;
  f.update(s,5,sample,225,0,1);float slot=f.slots.position[0];
  for(uint32_t now=10;now<50;now+=10)f.animate(s,now);
  assert(f.slots.position[0]>slot&&f.slots.status.spinning&&f.slots.status.spinId==1);
}
void stationAttemptsTests(){
  StationAttempts attempts;
  assert(attempts.count==0&&!attempts.exhausted());
  assert(attempts.start()&&attempts.count==1&&!attempts.exhausted());
  assert(attempts.start()&&attempts.count==2&&attempts.exhausted());
  assert(!attempts.start()&&attempts.count==2);
  attempts.reset();assert(attempts.start()&&attempts.count==1);
}
void restartTests(){
  Menu menu;menu.screen=Screen::Settings;menu.selected[2]=HwResetSetting;
  assert(menu.action(Action::Ok)==HwResetSetting&&menu.screen==Screen::Settings);
  menu.selected[2]=BackSetting;assert(menu.action(Action::Ok)==-1&&menu.screen==Screen::Main);
  RestartRequest restart;assert(!restart.due(1000));
  restart.request(100);assert(!restart.due(399)&&restart.due(400));
  restart.request(390);assert(restart.due(400)); // repeated click doesn't postpone
  restart=RestartRequest{};restart.request(0xfffffff0u);
  assert(!restart.due(20)&&restart.due(284));
}
void panelTests(){
  // Sleep mirrors across the face; readable fullscreen emotes do not.
  for(Asset a:{Asset::Night,Asset::Danger,Asset::QuestionFull,Asset::Slots,
              Asset::Name,Asset::Clock,Asset::UwuFull,Asset::Bsod}){
    assert(fullscreenFlipY(a)==(a==Asset::Night));
    for(int x=0;x<64;x++){
      assert(Panels[0].pixelX(x,64,true,fullscreenFlipY(a))==(a==Asset::Night?63-x:x));
      assert(Panels[1].pixelX(x,64,true,fullscreenFlipY(a))==x);
    }
  }
  // Face mapping stays symmetric; text reads forward in both logical halves.
  for(int width:{32,64})for(int x=0;x<width;x++){
    assert(Panels[0].pixelX(x,width,false)==width-1-x);
    assert(Panels[0].pixelX(x,width,true)==x);
    assert(Panels[1].pixelX(x,width,false)==x);
    assert(Panels[1].pixelX(x,width,true)==x);
  }
  // An asymmetric row must retain its source order in BOTH fullscreen halves.
  const int row[]={1,0,0,1,1,0,0,0};int left[8]{},rightFace[8]{},rightText[8]{};
  for(int x=0;x<8;x++){
    left[Panels[0].pixelX(x,8,true)]=row[x];
    rightFace[Panels[1].pixelX(x,8,false)]=row[x];
    rightText[Panels[1].pixelX(x,8,true)]=row[x];
  }
  for(int x=0;x<8;x++){assert(left[x]==row[x]);assert(rightFace[x]==row[x]);assert(rightText[x]==row[x]);}
  assert(Panels[0].contains(0,0)&&Panels[0].contains(63,31));
  assert(!Panels[0].contains(64,0)&&!Panels[0].contains(-1,0));
  assert(Panels[1].contains(64,0)&&Panels[1].contains(127,31));
  assert(!Panels[1].contains(63,0)&&!Panels[1].contains(128,0));
  assert(!Panels[0].contains(0,32)&&!Panels[1].contains(64,-1));
}
void slotMachineTests(){
  assert(SlotMachine::evaluate({{0,0,0}})==SlotOutcome::Jackpot);
  assert(SlotMachine::evaluate({{2,2,2}})==SlotOutcome::Triple);
  assert(SlotMachine::evaluate({{1,2,1}})==SlotOutcome::Pair);
  assert(SlotMachine::evaluate({{1,1,2}})==SlotOutcome::Pair);
  assert(SlotMachine::evaluate({{2,1,1}})==SlotOutcome::Pair);
  assert(SlotMachine::evaluate({{0,1,2}})==SlotOutcome::Miss);
  SlotMachine a,b;a.update(true,0,123);b.update(true,0,123);
  for(uint32_t t=10;t<1700;t+=10)a.advance(t);
  assert(a.status.stoppedMask==0&&a.status.spinning);
  a.advance(1700);assert(a.status.stoppedMask==1);
  float first=a.position[0];a.advance(2200);assert(a.status.stoppedMask==3&&a.position[0]==first);
  a.advance(2700);b.advance(2700);
  assert(a.status.hasResult&&!a.status.spinning&&a.status.stoppedMask==7);
  assert(a.position==b.position&&a.status.symbols==b.status.symbols);
  for(int i=0;i<3;i++)assert(int(a.position[i])%6==a.status.symbols[i]);
  a.update(true,3000,456);assert(a.status.spinId==1);
  a.update(false,3050,456);a.update(true,3100,456);assert(a.status.spinId==2);
  a.update(false,3150,456);a.update(true,3200,456);assert(a.status.spinId==2); // no retrigger during a spin
  a.leave();assert(!a.status.spinning&&!a.status.hasResult&&!a.boopLatched);
  b=SlotMachine{};b.update(true,0xfffffff0u,99);b.advance(uint32_t(0xfffffff0u+2700));assert(b.status.hasResult);
}
void tofBoopTests(){
  TofBoopTracker t;
  for(uint32_t ms=0;ms<=3000;ms+=50)t.update(52,true,ms,10);
  assert(t.ready()&&t.baselineMm()==52&&!t.active()&&t.triggerMm(10)==42);
  t.update(43,true,3050,10);assert(!t.active());
  t.update(37,true,3100,10);assert(t.active());
  for(uint32_t ms=3150;ms<10000;ms+=50)t.update(37,true,ms,10);
  assert(t.active()&&t.baselineMm()==52);
  t.update(-1,false,10000,10);assert(t.active());
  t.update(44,true,10050,10);assert(t.active());
  t.update(45,true,10100,10);assert(t.active());
  // Even a full return to the visor must persist before another contact is possible.
  t.update(52,true,10150,10);t.update(37,true,10200,10);assert(t.active());
  for(uint32_t ms=10250;ms<=10400;ms+=50)t.update(52,true,ms,10);
  assert(!t.active());
  t.update(37,true,10450,10);assert(t.active());
  t.update(52,true,10500,10);t.update(-1,false,10550,10);
  t.update(52,true,10600,10);t.update(37,true,10650,10);assert(t.active());
  t.update(52,true,10700,10);t.update(52,true,11000,10);assert(t.active());
  t.reset();assert(!t.ready()&&!t.active());
  t.update(52,true,0,10);t.update(37,true,2900,10);
  t.update(37,true,3000,10);assert(!t.ready());
  t.update(-1,false,3100,10);t.update(52,true,3200,10);
  t.update(52,true,6100,10);assert(!t.ready());
  for(uint32_t ms=6150;ms<=6350;ms+=25)t.update(52,true,ms,10);
  assert(t.ready()&&t.baselineMm()==52);
  // End-to-end ToF -> crash: jitter within each of two touches must never crash.
  t.reset();BoopCrash crash;
  for(uint32_t ms=0;ms<=3000;ms+=50)t.update(52,true,ms,10);
  for(uint32_t ms=3050;ms<=5100;ms+=50){
    bool contact=(ms>=3100&&ms<3500)||(ms>=3900&&ms<4300)||(ms>=4700&&ms<5100);
    bool glitch=ms==3250||ms==3300||ms==4050||ms==4100;
    t.update(contact&&!glitch?37:52,true,ms,10);
    crash.update(true,t.ready(),t.active()?255:0,127,ms);
    if(ms<4700)assert(!crash.active());
  }
  assert(crash.active());
  // Unsigned timing remains valid across millis() wraparound.
  t.reset();for(uint32_t ms=0;ms<=3000;ms+=50)t.update(52,true,0xffffff00u+ms,10);
  assert(t.ready());
}
void speechSimulationTests(){
  for(int emote:{SpeakEmote,ScreamEmote}){
    Menu menu;menu.screen=Screen::Emotes;assert(menu.select(emote));
    menu.action(Action::Ok);assert(menu.activeEmote()==emote&&!menu.speechRunning);
    menu.action(Action::Ok);assert(menu.speechRunning);
    menu.action(Action::Ok);assert(!menu.speechRunning);
    menu.action(Action::Ok);menu.action(Action::Back);assert(!menu.speechRunning);
    assert(menu.screen==Screen::Emotes);
  }
  SpeechSimulation talk,other,scream;
  talk.configure(SpeechMode::Talk,true,0,1234);
  other.configure(SpeechMode::Talk,true,0,1234);
  scream.configure(SpeechMode::Scream,true,0,42);
  float previous=0;int quiet=0,loud=0;
  for(uint32_t now=0;now<30000;now+=10){
    float level=talk.level(now);
    assert(level==other.level(now)&&level>=0&&level<=1);
    assert(std::abs(level-previous)<.26f);previous=level;
    quiet+=level<.05f;loud+=level>.6f;
    float shouting=scream.level(now);assert(shouting>=0&&shouting<=1);
    if(now>=160)assert(shouting>=.89f);
  }
  assert(quiet>100&&loud>100);
  talk.configure(SpeechMode::Talk,false,30000,1234);assert(talk.level(30010)==0);
  scream.configure(SpeechMode::Scream,true,0xfffffff0u,42);
  // Restart, then cross millis() wrap without losing the attack envelope.
  scream.configure(SpeechMode::Scream,false,0xfffffff0u,42);
  scream.configure(SpeechMode::Scream,true,0xfffffff0u,42);
  assert(scream.level(64)>.4f&&scream.level(144)>=.89f);
  Settings settings;settings.set(Mic,false);Sample silent;Face face;
  face.update(settings,SpeakEmote,silent,225,0,1234,nullptr,nullptr,false);
  assert(face.speakLevel==0&&face.regions[2].shown()==Asset::Mouth);
  face.update(settings,SpeakEmote,silent,225,50,1234,nullptr,nullptr,true);
  face.animate(settings,100);assert(face.speakLevel>0&&!face.boopActive());
  face.update(settings,SpeakEmote,silent,225,150,1234,nullptr,nullptr,false);
  assert(face.speakLevel==0);
  settings.set(Mic,true);settings.set(SpeakOverride,true);silent.micValid=true;silent.mic=100;
  face.update(settings,ScreamEmote,silent,225,200,1234,nullptr,nullptr,false);
  assert(face.speakLevel==0); // Selected demos ignore the real microphone.
  face.update(settings,ScreamEmote,silent,225,250,1234,nullptr,nullptr,true);
  face.animate(settings,450);assert(face.speakLevel>=.89f);
  face.update(settings,1,silent,225,500,1234,nullptr,nullptr,true);
  assert(face.speakLevel==0&&face.speech.mode==SpeechMode::None);
}
int main(){tofBoopTests();settingsTests();inputTests();boopTests();boopCrashTests();faceTests();graphicsMathTests();regionTransitionTests();snapshotTests();independentAnimationTests();stationAttemptsTests();restartTests();panelTests();slotMachineTests();speechSimulationTests();std::cout<<"15 C++ test groups passed\n";}
