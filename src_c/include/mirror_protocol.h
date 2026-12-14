#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace proto { namespace mirror {
constexpr uint16_t Port=4242;
constexpr size_t FrameBytes=8192,ChunkBytes=1024,HeaderBytes=24,Chunks=8;
constexpr size_t Rgb888Bytes=12288;
constexpr uint32_t TimeoutMs=1000;
struct Lease {
  uint32_t last=0;
  bool hasFrame=false;
  void start(uint32_t now){last=now;hasFrame=false;}
  void received(uint32_t now){last=now;hasFrame=true;}
  bool expired(uint32_t now)const{return uint32_t(now-last)>=TimeoutMs;}
};
inline uint32_t u32(const uint8_t* p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);}
inline uint32_t crc32(const uint8_t* data,size_t n){
  uint32_t c=0xffffffffu;
  for(size_t i=0;i<n;++i){c^=data[i];for(int b=0;b<8;++b)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}
  return ~c;
}
struct Frame { std::array<uint8_t,Rgb888Bytes> data{};uint8_t version=1; };
enum class Result { Invalid,Partial,Complete,Old };
// Single receiver owner. No dynamic allocations and no platform dependencies.
class Assembler {
  bool haveSequence=false,finished=false;
  uint32_t sequence=0,checksum=0;
  uint16_t mask=0;
 public:
  Frame frame;
  void reset(){haveSequence=finished=false;mask=0;}
  Result accept(const uint8_t* p,size_t size,uint32_t session){
    if(size!=HeaderBytes+ChunkBytes)return Result::Invalid;
    bool rgb888=p[4]==2;
    size_t bytes=rgb888?Rgb888Bytes:FrameBytes,count=bytes/ChunkBytes;
    if(std::memcmp(p,rgb888?"PFM2":"PFM1",4)||(p[4]!=1&&p[4]!=2)||p[5]!=24||
       p[7]!=count||p[6]>=count||u32(p+8)!=session||!session)return Result::Invalid;
    uint32_t incoming=u32(p+12),crc=u32(p+16);
    if(u32(p+20)!=bytes)return Result::Invalid;
    if(haveSequence&&incoming!=sequence&&uint32_t(incoming-sequence)>=0x80000000u)return Result::Old;
    if(!haveSequence||incoming!=sequence){haveSequence=true;finished=false;sequence=incoming;checksum=crc;mask=0;frame.version=p[4];}
    if(finished)return Result::Old;
    if(crc!=checksum||frame.version!=p[4])return Result::Invalid;
    std::memcpy(frame.data.data()+p[6]*ChunkBytes,p+HeaderBytes,ChunkBytes);
    mask|=uint16_t(1u<<p[6]);
    if(mask!=(1u<<count)-1)return Result::Partial;
    finished=true;
    return crc32(frame.data.data(),bytes)==checksum?Result::Complete:Result::Invalid;
  }
};
}}
