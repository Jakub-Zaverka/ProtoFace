#pragma once
#include "core.h"

namespace proto {
constexpr int PanelWidth=64,PanelHeight=32,PanelCount=2;
// Keep the panel's original scan timing; higher depth caused purple-line flicker.
constexpr uint8_t PanelColorBits=2;
// Per-emote Y-axis reflection (horizontal flip on the mirrored panel).
// Sleep is the menu name for Asset::Night; Asset::Sleep is a regional eye BMP.
constexpr bool fullscreenFlipY(Asset asset){
  switch(asset){
    case Asset::Night: return true; // Sleep
    case Asset::Danger: return false;
    case Asset::QuestionFull: return false;
    case Asset::Slots: return false;
    case Asset::Name: return false;
    case Asset::Clock: return false;
    case Asset::UwuFull: return false;
    case Asset::Bsod: return false;
    default: return false;
  }
}
struct PanelMapping {
  int offsetX;
  bool mirrorFaceX;
  bool mirrorFullscreenX;
  constexpr int pixelX(int sourceX,int width,bool fullscreen,bool flipY=false)const{
    bool mirror=fullscreen?(flipY?mirrorFaceX:mirrorFullscreenX):mirrorFaceX;
    return mirror?width-1-sourceX:sourceX;
  }
  constexpr bool contains(int x,int y)const{
    return x>=offsetX&&x<offsetX+PanelWidth&&y>=0&&y<PanelHeight;
  }
};
// Physical chain: ESP -> LEFT -> RIGHT. The physical left panel corresponds
// to framebuffer half 1, not half 0 (confirmed by the wearer's text test).
// Faces retain their symmetric mapping; fullscreen reflection is per emote.
inline constexpr PanelMapping Panels[PanelCount]={
  {0, true, false}, // Physical RIGHT, framebuffer columns 0..63
  {64,false,false},// Physical LEFT, framebuffer columns 64..127
};
}
