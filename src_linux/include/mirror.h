#pragma once
#include "mirror_protocol.h"
#include <mutex>
#include <thread>
namespace proto {
struct MirrorStatus {bool available=false,active=false,streaming=false;uint32_t session=0,received=0,rejected=0,ageMs=0;};
class MirrorService {
  std::mutex mutex;std::thread worker;mirror::Assembler assembler;MirrorStatus state;
  mirror::Lease lease;uint32_t owner=0;bool pending=false;mirror::Frame frame;
  void expire(uint32_t);void run();
 public:
  ~MirrorService();bool begin();uint32_t start(uint32_t);bool stop(uint32_t=0);
  void end();
  MirrorStatus status();bool read(mirror::Frame&,bool&);
};
extern MirrorService mirrorService;
}
