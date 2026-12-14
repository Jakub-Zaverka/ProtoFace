#include "mirror_protocol.h"
#include "panel_rgb888.h"
#include "panels.h"
#include <cassert>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>
using namespace proto::mirror;
void put32(uint8_t* p,uint32_t value){for(int i=0;i<4;i++)p[i]=uint8_t(value>>(i*8));}
int main(){
  std::ifstream fixture(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"protocol/mirror-v1-vector.txt");
  uint32_t expected;std::string hex;fixture>>std::hex>>expected>>hex;assert(fixture&&hex.size()==1048*2);
  std::vector<uint8_t> first(1048);for(size_t i=0;i<first.size();i++)first[i]=uint8_t(std::stoul(hex.substr(i*2,2),nullptr,16));
  std::array<uint8_t,FrameBytes> bytes{};for(size_t i=0;i<bytes.size();i++)bytes[i]=uint8_t(i*37+11);
  assert(crc32(bytes.data(),bytes.size())==expected);
  assert(crc32(reinterpret_cast<const uint8_t*>("123456789"),9)==0xcbf43926u);
  auto packet=[&](uint8_t part,uint32_t seq=0x10203040u){auto p=first;p[6]=part;put32(p.data()+12,seq);std::memcpy(p.data()+24,bytes.data()+part*1024,1024);return p;};
  Assembler a;
  auto accept=[&](const std::vector<uint8_t>& p){return a.accept(p.data(),p.size(),0x12345678u);};
  assert(accept(first)==Result::Partial);assert(accept(first)==Result::Partial);
  for(int i=7;i>=2;i--)assert(accept(packet(uint8_t(i)))==Result::Partial);
  assert(accept(packet(1))==Result::Complete);
  assert(std::memcmp(a.frame.data.data(),bytes.data(),FrameBytes)==0);
  assert(accept(packet(1))==Result::Old);
  assert(accept(packet(1,0x1020303fu))==Result::Old);
  assert(accept(packet(0,0x10203041u))==Result::Partial);
  assert(accept(packet(2,0x10203040u))==Result::Old);
  // An incomplete older frame is abandoned as soon as a newer sequence arrives.
  for(int i=1;i<8;i++)assert(accept(packet(uint8_t(i),0x10203042u))==Result::Partial);
  assert(accept(packet(0,0x10203042u))==Result::Complete);
  auto bad=packet(0,0x10203043u);bad[24]^=1;assert(accept(bad)==Result::Partial);
  for(int i=1;i<7;i++)assert(accept(packet(uint8_t(i),0x10203043u))==Result::Partial);
  assert(accept(packet(7,0x10203043u))==Result::Invalid);
  a.reset();bad=first;bad[8]^=1;assert(accept(bad)==Result::Invalid);
  bad=first;bad[6]=8;assert(accept(bad)==Result::Invalid);
  bad=first;bad.resize(1047);assert(accept(bad)==Result::Invalid);
  bad=first;bad.push_back(0);assert(accept(bad)==Result::Invalid);
  bad=first;bad[4]=2;assert(accept(bad)==Result::Invalid);
  bad=first;bad[21]=0;assert(accept(bad)==Result::Invalid);
  a.reset();assert(accept(packet(0,0xffffffffu))==Result::Partial);assert(accept(packet(0,0))==Result::Partial);
  assert(accept(packet(0,0xffffffffu))==Result::Old);
  Lease lease;lease.start(200);assert(!lease.hasFrame&&!lease.expired(1199)&&lease.expired(1200));
  lease.received(500);assert(lease.hasFrame&&!lease.expired(1499)&&lease.expired(1500));
  lease.start(0xfffffff0u);assert(!lease.expired(100)&&lease.expired(1000));
  std::array<uint8_t,Rgb888Bytes> rgb{};
  for(size_t i=0;i<rgb.size();++i)rgb[i]=uint8_t(i*37+11);
  std::ifstream fixture2(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"protocol/mirror-v2-vector.txt");
  fixture2>>std::hex>>expected>>hex;assert(fixture2&&hex.size()==1048*2);
  assert(crc32(rgb.data(),rgb.size())==expected);
  auto packet2=[&](uint8_t part){auto p=first;std::memcpy(p.data(),"PFM2",4);p[4]=2;p[6]=part;p[7]=12;
    put32(p.data()+16,expected);put32(p.data()+20,Rgb888Bytes);std::memcpy(p.data()+24,rgb.data()+part*1024,1024);return p;};
  auto first2=packet2(0);for(size_t i=0;i<first2.size();++i)assert(first2[i]==std::stoul(hex.substr(i*2,2),nullptr,16));
  a.reset();
  for(int i=11;i>0;--i)assert(accept(packet2(uint8_t(i)))==Result::Partial);
  assert(accept(first2)==Result::Complete&&a.frame.version==2&&a.frame.data==rgb);
  // Every RGB888 level survives the bitplane conversion, including low bits
  // lost by RGB565. Verify both row halves and all three GPIO channels.
  std::array<uint8_t,16386> dma{};dma.front()=dma.back()=0xa5;
  const uint8_t masks[]={1,2,4,8,16,32};
  for(int value=0;value<256;++value){
    assert(proto::encodePanel888(dma.data()+1,16384,masks,8,[value](int){return proto::Rgb888{uint8_t(value),uint8_t(value),uint8_t(value)};}));
    for(int channel=0;channel<6;++channel){
      unsigned reconstructed=0;
      for(int bit=0;bit<8;++bit)if(dma[1+bit*128]&masks[channel])reconstructed|=1u<<bit;
      assert(reconstructed==unsigned(value));
    }
  }
  assert(dma.front()==0xa5&&dma.back()==0xa5);
  assert(!proto::encodePanel888(dma.data()+1,16383,masks,8,[](int){return proto::Rgb888{};}));
  auto color=[](int i){return proto::Rgb888{uint8_t(i*3),uint8_t(i*7+1),uint8_t(i*11+2)};};
  for(int bits=2;bits<=8;++bits){
    assert(proto::encodePanel888(dma.data()+1,size_t(128*16*bits),masks,uint8_t(bits),color));
    for(int i=0;i<4096;++i){
      auto c=color(i);uint8_t channels[]={c.r,c.g,c.b};int y=i/128,x=i%128;
      for(int channel=0;channel<3;++channel){
        unsigned value=0;int maskIndex=(y>=16?3:0)+channel;
        for(int bit=0;bit<bits;++bit)if(dma[1+((y%16)*bits+bit)*128+x]&masks[maskIndex])value|=1u<<bit;
        assert(value==unsigned(channels[channel]>>(8-bits)));
      }
    }
  }
  // Emotes retain the exact original two-plane RGB565 truncation.
  for(unsigned value=0;value<=65535;++value){
    auto c=proto::expand565(uint16_t(value));
    assert((c.r>>6)==((value>>14)&3));
    assert((c.g>>6)==((value>>9)&3));
    assert((c.b>>6)==((value>>3)&3));
  }
  struct ScanCore {
    uint8_t numPlanes=0,activeBuffer=1,plane=0,row=0,prevRow=0;
    uint32_t bufferSize=0,minPeriod=0,bitZeroPeriod=0,frameCount=123;
    bool swapBuffers=true;
  } scan;
  for(int transition=0;transition<1000;++transition){
    uint8_t bits=transition%2?2:8;
    auto layout=proto::panelScanLayout(bits,488);
    proto::applyPanelScanLayout(scan,layout);
    assert(scan.numPlanes==bits&&scan.bufferSize==uint32_t(128*16*bits));
    assert(scan.bufferSize<=uint32_t(128*16*8));
    assert(scan.activeBuffer==0&&!scan.swapBuffers&&scan.plane==bits-1&&scan.row==15&&scan.prevRow==14);
    assert(scan.bitZeroPeriod==scan.minPeriod&&scan.frameCount==0);
    if(bits==2)assert(scan.minPeriod==3333);
    if(bits==8)assert(scan.minPeriod==488);
  }
  unsigned previousSum=0;
  for(int value=0;value<256;++value){
    unsigned sum=0;
    for(int y=0;y<4;++y)for(int x=0;x<4;++x){
      auto c=proto::ditherPanelColor(proto::Rgb888{uint8_t(value),uint8_t(value),uint8_t(value)},2,y*128+x);
      assert(c.r==c.g&&c.g==c.b&&(c.r&63)==0);
      assert(c.r==proto::ditherPanelColor(proto::Rgb888{uint8_t(value),uint8_t(value),uint8_t(value)},2,y*128+x).r);
      sum+=c.r>>6;
      assert(proto::ditherPanelChannel(uint8_t(value),8,x,y)==value);
    }
    assert(sum>=previousSum);previousSum=sum;
    int error=int(sum*255)-value*48;assert(error>=-128&&error<=128);
    if(value==0)assert(sum==0);
    if(value==32)assert(sum>0); // Old two-plane truncation was entirely black.
    if(value==255)assert(sum==48);
  }
  assert(proto::panelScanLayout(8,488).minPeriod*255u*16u>40000000u/21u);
  std::cout<<"Mirror: RGB565/RGB888 fixtures, static spatial dithering, 256 levels, 2..8-plane DMA, exact legacy emote colors, depth transitions, CRC, reorder, duplicates, loss, corrupt/stale packets, wrap and lease passed\n";
}
