#include "animation.h"
#include "graphics.h"
#include "mirror.h"
#include "runtime.h"
#include <LittleFS.h>
#include <sched.h>
#include <algorithm>
#include <cstdio>
namespace proto {
namespace { Graphics graphics(LittleFS);Face face;mirror::Frame externalFrame; }
AnimationWorker::~AnimationWorker(){end();}
void AnimationWorker::end(){if(!started)return;linuxio::running=false;if(worker.joinable())worker.join();graphics.end();started=false;}
bool AnimationWorker::begin(const AnimationInput& initial){if(started)return false;input=initial;started=true;worker=std::thread(&AnimationWorker::run,this);return true;}
void AnimationWorker::publish(const AnimationInput& value){std::lock_guard<std::mutex> lock(mutex);input=value;}
bool AnimationWorker::status(AnimationStatus& value){std::lock_guard<std::mutex> lock(mutex);value=output;return started;}
void AnimationWorker::run(){
  AnimationInput input;
  {std::lock_guard<std::mutex> lock(mutex);input=this->input;}
  bool first=true;
  bool wasMirroring=false;
  uint32_t displayRevision=input.displayRevision,resetRevision=input.transitionResetRevision;
  Settings applied=input.settings;
  AnimationStatus state;
  LogicalTick ticks;
  uint32_t windowStart=millis(),lastStart=0,windowFrames=0,windowPeriods=0;
  uint32_t lastPanelStats=0;
  double periodTotal=0,workTotal=0;
  float periodMax=0,workMax=0;
  while(linuxio::running){
    auto wake=std::chrono::steady_clock::now();
    uint32_t started=micros();
    if(lastStart){float ms=uint32_t(started-lastStart)/1000.f;
      periodTotal+=ms;periodMax=std::max(periodMax,ms);++windowPeriods;}
    lastStart=started;
    AnimationInput latest;
    {std::lock_guard<std::mutex> lock(mutex);latest=this->input;}input=latest;
    if(first||displayRevision!=input.displayRevision||
       applied.get(Display)!=input.settings.get(Display)){
      if(input.settings.get(Display))graphics.begin(input.settings);
      else graphics.end();
      face=Face{};ticks.first=true;
      displayRevision=input.displayRevision;
    }
    if(resetRevision!=input.transitionResetRevision||
       (applied.get(SmoothTransitions)&&!input.settings.get(SmoothTransitions))){
      for(auto& region:face.regions)if(region.transitioning){
        if(region.toIdle){region.active=false;region.current=Asset::None;region.red=false;}
        region.transitioning=region.toIdle=false;
      }
      graphics.finishTransitions();resetRevision=input.transitionResetRevision;
    }
    first=false;applied=input.settings;
    uint32_t now=millis();
    bool logicalTick=ticks.due(now);
    Sample sample=animationSample(input,now);
    bool updated=false;
    bool mirroring=mirrorService.read(externalFrame,updated);
    if(wasMirroring&&!mirroring){face=Face{};graphics.finishTransitions();ticks.first=true;}
    wasMirroring=mirroring;
    if(graphics.ready()&&mirroring){
      graphics.renderExternal(externalFrame.data.data(),externalFrame.version==2,input.settings);
    }else if(graphics.ready()){
      if(logicalTick){
        graphics.weather(sample,input.settings);
        graphics.motion(sample,input.settings.get(Accel),face.regions[3].active);
        face.update(input.settings,input.menuEmote,sample,input.boopThreshold,now,linuxio::randomWord(),
          [](void* g,Asset a,Asset b,int w,int h){return static_cast<Graphics*>(g)->hasMorph(a,b,w,h);},&graphics,input.speechRunning);
        ++state.logicalTicks;
      }else face.animate(input.settings,now);
      graphics.render(face,input.settings,now,String(input.clock),logicalTick);
    }
    float work=uint32_t(micros()-started)/1000.f;
    ++windowFrames;++state.frames;workTotal+=work;workMax=std::max(workMax,work);
    if(uint32_t(now-windowStart)>=5000){
      state.periodAvgMs=windowPeriods?periodTotal/windowPeriods:0;
      state.periodMaxMs=periodMax;state.workAvgMs=workTotal/windowFrames;state.workMaxMs=workMax;
      windowFrames=windowPeriods=0;periodTotal=workTotal=0;periodMax=workMax=0;windowStart=now;
    }
    state.ready=graphics.ready();state.boopActive=state.ready&&!mirroring&&face.boopActive();
    if(!lastPanelStats||uint32_t(now-lastPanelStats)>=1000){
      state.panel=graphics.panelStats();lastPanelStats=now;
    }
    state.panelBits=state.panel.activeBits;
    state.panelRefreshHz=state.panel.refreshHz;
    state.fullscreen=state.ready&&(mirroring||face.regions[3].active);
    state.slots=face.slots.status;
    state.inputStale=uint32_t(now-input.sampledAt)>SensorStaleMs;
    state.core=sched_getcpu();state.updatedAt=millis();
    state.stackFreeBytes=0;
    std::snprintf(state.error,sizeof(state.error),"%s",graphics.error().c_str());
    {std::lock_guard<std::mutex> lock(mutex);output=state;}
    auto until=wake+std::chrono::milliseconds(RenderMs);
    if(until>std::chrono::steady_clock::now())std::this_thread::sleep_until(until);
    else std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}
}
