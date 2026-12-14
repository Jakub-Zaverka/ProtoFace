#pragma once
#include "mirror_protocol.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>

namespace proto {
struct MirrorStatus {
  bool available=false,active=false,streaming=false;
  uint32_t session=0,received=0,rejected=0,ageMs=0;
};
class MirrorService {
  SemaphoreHandle_t mutex=nullptr;
  QueueHandle_t frames=nullptr;
  mirror::Assembler assembler;
  MirrorStatus state;
  uint32_t owner=0;
  mirror::Lease lease;
  static void taskEntry(void* context);
  void run();
  void expire(uint32_t now);
 public:
  bool begin();
  uint32_t start(uint32_t address);
  bool stop(uint32_t session=0);
  MirrorStatus status();
  // Called only by the animation owner. Queue contains the newest complete frame.
  bool read(mirror::Frame& frame,bool& updated);
};
extern MirrorService mirrorService;
}
