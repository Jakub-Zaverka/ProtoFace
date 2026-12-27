#include "Adafruit_GFX.h"
#include "core.h"
#include "fonts.h"
#include <memory>
#include <map>
#include <fstream>
#include <iostream>
#include <cassert>
using namespace proto;
struct Image{int width=0,height=0;std::vector<uint16_t> pixels;};
struct AssetStore{
  std::string root;float brightness=1.f;
  std::map<std::string,std::shared_ptr<Image>> cache;
  std::shared_ptr<Image> image(Asset a){return bitmap(assetName(a));}
  std::shared_ptr<Image> bitmap(const char* name){
    if(cache.count(name))return cache.at(name);
    std::ifstream f(root+"/"+name+".bmp",std::ios::binary);assert(f);
    uint8_t header[54];f.read(reinterpret_cast<char*>(header),54);assert(f);
    auto read32=[&](int at){return uint32_t(header[at])|(uint32_t(header[at+1])<<8)|(uint32_t(header[at+2])<<16)|(uint32_t(header[at+3])<<24);};
    auto img=std::make_shared<Image>();img->width=read32(18);img->height=read32(22);
    assert(header[28]==24&&img->width>0&&img->height>0);
    img->pixels.resize(img->width*img->height);int stride=(img->width*3+3)&~3;
    f.seekg(read32(10));std::vector<uint8_t> row(stride);
    for(int y=img->height-1;y>=0;y--){f.read(reinterpret_cast<char*>(row.data()),stride);assert(f);
      for(int x=0;x<img->width;x++)img->pixels[y*img->width+x]=facePaletteColor(panelColor(row[x*3+2],row[x*3+1],row[x*3],1));}
    return cache[name]=img;
  }
};
struct Graphics{
  AssetStore assets;
  std::unique_ptr<GFXcanvas16> dynamicCanvas{new GFXcanvas16(64,32)},reelCanvas{new GFXcanvas16(17,22)};
  struct Layer{Image bitmap;uint32_t start=0;};
  void dynamic(Layer&,Asset,const Face&,const String&,uint32_t,const Settings&);
  void legacy(Layer&,Asset,const Face&,const String&,uint32_t,const Settings&);
};
#include "legacy_procedural.inc"
