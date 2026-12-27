#pragma once
#include <algorithm>
#include <cstdint>

namespace proto {
enum class SpeechMode { None, Talk, Scream };
// Continuous envelopes, sampled by the renderer; no microphone or audio output.
struct SpeechSimulation {
  SpeechMode mode=SpeechMode::None;
  bool running=false;
  uint32_t seed=1,start=0,duration=1;
  float from=0,to=0;
  int stage=0,syllables=0;
  uint32_t random(){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;}
  void configure(SpeechMode next,bool enabled,uint32_t now,uint32_t entropy){
    enabled=enabled&&next!=SpeechMode::None;
    if(mode==next&&running==enabled)return;
    *this=SpeechSimulation{};mode=next;running=enabled;
    seed=entropy?entropy:1;start=now;
    if(running){
      syllables=3+random()%6;
      to=mode==SpeechMode::Scream?1.f:.35f+(random()%56)/100.f;
      duration=mode==SpeechMode::Scream?160:70+random()%71;
    }
  }
  float level(uint32_t now){
    if(!running)return 0;
    if(uint32_t(now-start)>=duration){
      from=to;start=now;
      if(mode==SpeechMode::Scream){to=.9f+(random()%11)/100.f;duration=80+random()%101;}
      else if(stage==0){stage=1;to=.02f+(random()%13)/100.f;duration=90+random()%121;}
      else if(stage==1){
        stage=2;to=0;
        if(--syllables==0){duration=350+random()%601;syllables=3+random()%6;}
        else duration=45+random()%101;
      }else{stage=0;to=.25f+(random()%71)/100.f;duration=65+random()%91;}
    }
    float t=std::min(1.f,uint32_t(now-start)/float(duration));
    t=t*t*(3.f-2.f*t);
    return from+(to-from)*t;
  }
};
}
