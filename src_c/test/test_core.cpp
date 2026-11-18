#include "core.h"
#include "animation_state.h"
#include "panels.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
using namespace proto;

void settingsTests(){
  Settings effects;assert(effects.get(WhiskerWind)&&effects.get(NoseBreathing));
  effects.set(WhiskerWind,false);effects.set(NoseBreathing,false);
  auto disabled=effects.encode();Settings reloaded;
  assert(disabled[3]=='6'&&reloaded.import(disabled.data(),disabled.size()));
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
  read(150,0);for(uint32_t t=50;t<3000;t+=50)read(150,t);
  assert(!crash.active()); // A held hand counts once.
  crash.reset();read(150,0);read(0,50,false);read(150,200);assert(!crash.active());
  read(0,250);read(150,400);assert(!crash.active());
  read(0,450);read(150,600);assert(crash.active());
  read(150,5599);assert(crash.active());read(150,5600);assert(!crash.active());
  // Held contact at recovery cannot immediately count again.
  read(150,5650);read(0,5700);read(150,5800);assert(!crash.active());
  crash.reset();read(150,0);read(0,50);read(150,100); // debounce ignores chatter
  read(0,200);read(150,400);assert(!crash.active());
  read(0,500);read(150,2401);assert(!crash.active()); // previous gap exceeded 2 seconds
  read(0,2500);read(150,2700);assert(!crash.active());
  read(0,2800);read(150,3000);assert(crash.active());
  crash.reset();read(150,0);read(99,200);read(150,400);assert(!crash.active());
  read(0,500);read(150,600);assert(!crash.active()); // hysteresis ignored near-threshold chatter
  read(0,700);read(150,800);assert(crash.active());
  crash.update(false,true,150,100,900);assert(!crash.active());
  crash.reset();uint32_t start=0xffffff00u;
  read(150,start);read(0,start+50);read(150,start+200);read(0,start+250);read(150,start+400);
  assert(crash.active());read(0,start+5400);assert(!crash.active());
  Settings settings;settings.set(RainbowOverride,true);settings.set(SpeakOverride,true);
  Face face;Sample sample;sample.proxValid=sample.micValid=true;sample.mic=12;
  auto step=[&](int value,uint32_t now,int menu=3){sample.proximity=value;face.update(settings,menu,sample,100,now,1);};
  step(150,0);step(0,100);step(150,400);step(0,500);step(150,800);
  assert(face.crash.active()&&face.regions[3].shown()==Asset::Bsod&&face.speakLevel==0);
  step(0,5800);assert(!face.crash.active()&&face.regions[0].shown()==Asset::Angry&&!face.regions[3].active);
  step(0,5900,BsodEmote);assert(face.regions[3].shown()==Asset::Bsod);
  step(0,6000,-1);assert(!face.regions[3].active);
  face=Face{};step(150,0,5);step(0,100,5);step(150,400,5);step(0,500,5);step(150,800,5);
  assert(face.crash.active()&&!face.slots.status.spinning&&face.regions[3].shown()==Asset::Bsod);
  step(150,5800,5);assert(!face.crash.active()&&!face.slots.status.spinning);
  step(0,5900,5);step(150,6100,5);assert(face.slots.status.spinning);
  crash.reset();read(150,0);read(0,100);read(150,2000);assert(!crash.active());
  read(0,2100);read(150,4000);assert(crash.active()); // Two inclusive 2-second gaps count.
  crash.reset();read(150,0);read(0,100);read(150,1500);read(0,1600);read(150,3000);
  assert(crash.active()); // Total sequence may exceed 2 seconds.
  crash.reset();read(150,0);read(0,100);read(150,2500);read(0,2600);read(150,5000);
  assert(!crash.active()); // Slow separate contacts do not crash.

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
  assert(em.count()==20);em.action(Action::Ok);assert(em.activeEmote()==17);
  em.action(Action::Back);em.action(Action::Down);em.action(Action::Ok);
  assert(em.activeEmote()==BsodEmote);
  em.action(Action::Back);em.action(Action::Down);em.action(Action::Ok);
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
    // Protomatter uses the top two bits of each channel.
    assert((c>>14)==((c>>9)&3)&&((c>>9)&3)==((c>>3)&3));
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
int main(){settingsTests();inputTests();boopTests();boopCrashTests();faceTests();graphicsMathTests();regionTransitionTests();snapshotTests();independentAnimationTests();stationAttemptsTests();restartTests();panelTests();slotMachineTests();std::cout<<"13 C++ test groups passed\n";}
