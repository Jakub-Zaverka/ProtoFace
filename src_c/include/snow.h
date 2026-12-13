#pragma once
#include "core.h"
#include <algorithm>
#include <cmath>
namespace proto {
// One update per logical 50 ms tick; all coordinates belong to the overlay.
class SnowOverlay {
  struct Flake { int x=0,y=-1; bool plus=false; };
  std::array<Flake,48> flakes{};
  std::array<uint8_t,128> height{};
  uint32_t randomState=0x5a17;
  uint32_t tick=0,lastShakeCount=0;
  int cooldown=0, shedding=0;
  bool tracking=false,fastMelting=false;
  float lastX=0,lastY=0,lastZ=0;
  float meltBudget=0;
  uint32_t random(){randomState^=randomState<<13;randomState^=randomState>>17;randomState^=randomState<<5;return randomState;}
 public:
  int depth()const{return *std::max_element(height.begin(),height.end());}
  bool thawing()const{return fastMelting;}
  int settled()const{int n=0;for(auto h:height)n+=h;return n;}
  void update(const Sample& sample,bool enabled,bool shake,bool melt=false,uint8_t speedPercent=100){
    if(!melt||!enabled){fastMelting=false;meltBudget=0;}
    bool shakeEvent=sample.shakeCount!=lastShakeCount;
    lastShakeCount=sample.shakeCount;
    if(!enabled){height.fill(0);for(auto& f:flakes)f.y=-1;tracking=false;cooldown=0;shedding=0;return;}
    if(cooldown)--cooldown;
    if(shake&&sample.motionValid){
      float dx=sample.dx-lastX,dy=sample.dy-lastY,dz=sample.dz-lastZ;
      if(!cooldown&&(shakeEvent||(tracking&&dx*dx+dy*dy+dz*dz>9))){
        // Queue only a quarter of the bank; continued shaking cannot stack
        // an instantaneous full clear. Remove small patches over time below.
        shedding=std::max(shedding,(settled()+3)/4);cooldown=30;
      }
      lastX=sample.dx;lastY=sample.dy;lastZ=sample.dz;tracking=true;
    }else tracking=false;
    if(!shake)shedding=0;
    ++tick;
    // Hysteresis: grow to eight rows, then melt down to two before growing again.
    if(melt&&!fastMelting&&depth()>=8)fastMelting=true;
    bool thawingThisTick=melt&&fastMelting;
    if(thawingThisTick){
      float rate=40.f+.8f*std::max(1,std::min(200,int(speedPercent)));
      meltBudget+=rate*.05f;
      int remaining=int(meltBudget);meltBudget-=remaining;
      while(remaining>0){
        int start=random()%128,col=-1;
        for(int step=0;step<128;++step){
          int candidate=(start+step)%128;
          if(height[candidate]>2){col=candidate;break;}
        }
        if(col<0){fastMelting=false;meltBudget=0;break;}
        --height[col];--remaining;
      }
      if(depth()<=2){fastMelting=false;meltBudget=0;}
    }

    if(shedding&&tick%2==0){
      // Every 100 ms loosen one short patch on each panel.
      for(int side=0;side<2&&shedding;++side){
        int left=side*64,start=random()%64;
        for(int step=0;step<64;++step){
          int col=left+(start+step)%64;
          if(!height[col])continue;
          for(int x=col;x<std::min(col+4,left+64)&&shedding;++x)
            if(height[x]){--height[x];--shedding;}
          break;
        }
      }
      if(!settled())shedding=0;
    }
    for(auto& f:flakes){
      if(f.y<0)continue;
      // Slight drift, clipped to each independent physical panel.
      if(random()%5==0){int left=(f.x/64)*64;f.x=std::max(left,std::min(left+63,f.x+int(random()%3)-1));}
      if(++f.y>=32-height[f.x]){
        int col=f.x,left=(col/64)*64;
        // Let flakes slide to a lower neighbouring column for a soft snow bank.
        for(int nx=std::max(left,f.x-1);nx<=std::min(left+63,f.x+1);++nx)
          if(height[nx]<height[col])col=nx;
        // Melt mode retains a shallow bank instead of deleting incoming flakes.
        if(height[col]<(melt?(thawingThisTick?2:8):32))++height[col];
        f.y=-1;
      }
    }
    // Twice the snowfall: spawn every 50 ms instead of every 100 ms.
    for(auto& f:flakes)if(f.y<0){f.x=random()%128;f.y=0;f.plus=(random()&1)!=0;break;}
  }
  void draw(uint16_t* frame,uint16_t color)const{
    for(int x=0;x<128;++x)for(int y=32-height[x];y<32;++y)frame[y*128+x]=color;
    for(auto f:flakes)if(f.y>=0&&f.y<32){
      // Bottom-anchored 2x2 square or 3x3 plus; keep either shape
      // inside its own physical panel, including during sideways drift.
      int left=(f.x/64)*64;
      int size=f.plus?3:2,x=std::min(f.x,left+64-size);
      for(int dy=0;dy<size;++dy)if(f.y-dy>=0)
        for(int dx=0;dx<size;++dx)
          if(!f.plus||dx==1||dy==1)frame[(f.y-dy)*128+x+dx]=color;
    }
  }
};
}
