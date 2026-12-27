#pragma once
#include "animation_state.h"
#include <mutex>
#include <thread>
namespace proto {
class AnimationWorker {
  std::mutex mutex;std::thread worker;AnimationInput input;AnimationStatus output;bool started=false;
  void run();
 public:
  ~AnimationWorker();
  void end();
  bool begin(const AnimationInput&);
  void publish(const AnimationInput&);
  bool status(AnimationStatus&);
};
}
