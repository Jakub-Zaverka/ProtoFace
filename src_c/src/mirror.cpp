#include "mirror.h"
#include <Arduino.h>
#include <lwip/sockets.h>
#include <freertos/task.h>
#include <esp_system.h>

namespace proto {
MirrorService mirrorService;
bool MirrorService::begin(){
  mutex=xSemaphoreCreateMutex();frames=xQueueCreate(1,sizeof(mirror::Frame));
  if(mutex&&frames&&xTaskCreatePinnedToCore(taskEntry,"proto_mirror",4096,this,1,nullptr,0)==pdPASS)return true;
  if(frames)vQueueDelete(frames);
  if(mutex)vSemaphoreDelete(mutex);
  frames=nullptr;mutex=nullptr;return false;
}
void MirrorService::expire(uint32_t now){
  if(state.active&&lease.expired(now)){state.active=state.streaming=false;lease.hasFrame=false;assembler.reset();xQueueReset(frames);}
}
uint32_t MirrorService::start(uint32_t address){
  if(!mutex)return 0;
  xSemaphoreTake(mutex,portMAX_DELAY);expire(millis());
  uint32_t id=0;
  if(state.available&&!state.active){
    do{id=esp_random();}while(!id||id==state.session);
    state.active=true;state.streaming=false;state.session=id;state.received=state.rejected=0;
    owner=address;lease.start(millis());assembler.reset();xQueueReset(frames);
  }
  xSemaphoreGive(mutex);return id;
}
bool MirrorService::stop(uint32_t session){
  if(!mutex)return false;
  xSemaphoreTake(mutex,portMAX_DELAY);
  bool ok=!session||session==state.session;
  if(ok){state.active=state.streaming=false;lease.hasFrame=false;assembler.reset();xQueueReset(frames);}
  xSemaphoreGive(mutex);return ok;
}
MirrorStatus MirrorService::status(){
  if(!mutex)return {};
  xSemaphoreTake(mutex,portMAX_DELAY);expire(millis());
  MirrorStatus result=state;result.ageMs=millis()-lease.last;
  xSemaphoreGive(mutex);return result;
}
bool MirrorService::read(mirror::Frame& frame,bool& updated){
  updated=false;if(!mutex)return false;
  xSemaphoreTake(mutex,portMAX_DELAY);expire(millis());
  bool active=state.active&&lease.hasFrame;
  if(active)updated=xQueueReceive(frames,&frame,0)==pdTRUE;
  xSemaphoreGive(mutex);return active;
}
void MirrorService::taskEntry(void* context){static_cast<MirrorService*>(context)->run();}
void MirrorService::run(){
  // Packet is small enough for this task's stack; frame storage lives on the heap/global object.
  uint8_t packet[mirror::HeaderBytes+mirror::ChunkBytes+1];
  for(;;){
    int fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    sockaddr_in local{};local.sin_family=AF_INET;local.sin_port=htons(mirror::Port);local.sin_addr.s_addr=INADDR_ANY;
    if(fd<0||bind(fd,reinterpret_cast<sockaddr*>(&local),sizeof(local))<0){if(fd>=0)close(fd);vTaskDelay(pdMS_TO_TICKS(500));continue;}
    timeval timeout{0,100000};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
    xSemaphoreTake(mutex,portMAX_DELAY);state.available=true;xSemaphoreGive(mutex);
    for(;;){
      sockaddr_in source{};socklen_t length=sizeof(source);
      int n=recvfrom(fd,packet,sizeof(packet),0,reinterpret_cast<sockaddr*>(&source),&length);
      xSemaphoreTake(mutex,portMAX_DELAY);expire(millis());
      if(n>0&&state.active){
        auto result=source.sin_addr.s_addr==owner?assembler.accept(packet,size_t(n),state.session):mirror::Result::Invalid;
        if(result==mirror::Result::Complete){
          xQueueOverwrite(frames,&assembler.frame);state.streaming=true;lease.received(millis());++state.received;
        }else if(result==mirror::Result::Invalid||result==mirror::Result::Old)++state.rejected;
      }
      xSemaphoreGive(mutex);
      // Yield even under a saturated sender so sensors and idle/watchdog run.
      if(n>0)vTaskDelay(1);
      if(n<0&&errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)break;
    }
    close(fd);stop();xSemaphoreTake(mutex,portMAX_DELAY);state.available=false;xSemaphoreGive(mutex);
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}
}
