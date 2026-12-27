#include "runtime.h"
#include "graphics.h"
#include "services.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <cassert>
#include <filesystem>
#include <unistd.h>
#include <iostream>
int main(int argc,char** argv){
  using namespace proto;using namespace proto::linuxio;
  assert(argc==2);options.headless=true;LittleFS.root=argv[1];
  Oled oled;Menu menu;Settings menuSettings;JsonDocument menuDocument;
  oled.snapshot(menuDocument,menu,menuSettings,"12:34",{},true);
  String menuJson;serializeJson(menuDocument,menuJson);assert(menuJson.find("main_menu")!=String::npos);
  assert(menuDocument["selected_emote"].isNull());
  assert(menuDocument["visible_items"].size()==4);
  assert(normalizeFan(0)==0&&normalizeFan(1)==2&&normalizeFan(2)==2);
  Button button;assert(!button.rising(true,10));assert(!button.rising(false,20));
  assert(!button.rising(true,30));assert(!button.rising(true,54));assert(button.rising(true,55));
  assert(!button.rising(true,100));assert(!button.rising(false,110));assert(!button.rising(false,135));
  auto dir=std::filesystem::temp_directory_path()/("protoface-test-"+std::to_string(getpid()));stateDirectory=dir.string();
  Settings settings;settings.fan=1;auto record=settings.encode();assert(atomicWrite("pfs",record.data(),record.size()));
  auto bytes=readState("pfs");Settings restored;assert(restored.import(bytes.data(),bytes.size()));assert(restored.fan==1);
  restored.fan=normalizeFan(restored.fan);assert(restored.fan==2);assert(!atomicWrite("../escape",record.data(),record.size()));
  assert(!LittleFS.open("/../settings.toml"));assert(LittleFS.open("/faces/mouth.bmp"));
  Graphics graphics(LittleFS);assert(graphics.begin(settings));
  Face face;Sample sample;uint32_t now=0;
  for(int emote=0;emote<EmoteCount-1;emote++)for(int step=0;step<70;step++){
    face.update(settings,emote,sample,225,now,42,nullptr,nullptr,true);
    graphics.render(face,settings,now,"12:34",true);now+=50;
  }
  assert(graphics.error().empty());graphics.end();assert(!graphics.ready());assert(graphics.begin(settings));
  std::array<uint8_t,12288> rgb{};graphics.renderExternal(rgb.data(),true,settings);assert(graphics.ready());
  pinMode(12,OUTPUT);digitalWrite(12,HIGH);assert(digitalRead(12)==HIGH);digitalWrite(12,LOW);assert(digitalRead(12)==LOW);
  std::filesystem::remove_all(dir);
  std::cout<<"Linux persistence, fan, asset loading and all emote render paths passed\n";
}
