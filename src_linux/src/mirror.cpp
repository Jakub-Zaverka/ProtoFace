#include "mirror.h"
#include "runtime.h"
#include <Arduino.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cerrno>
namespace proto {
MirrorService mirrorService;
MirrorService::~MirrorService(){end();}
void MirrorService::end(){linuxio::running=false;if(worker.joinable())worker.join();}
void MirrorService::expire(uint32_t now){if(state.active&&lease.expired(now)){state.active=state.streaming=pending=false;lease.hasFrame=false;assembler.reset();}}
bool MirrorService::begin(){if(worker.joinable())return false;worker=std::thread(&MirrorService::run,this);return true;}
uint32_t MirrorService::start(uint32_t address){std::lock_guard<std::mutex> lock(mutex);expire(millis());if(!state.available||state.active)return 0;
  uint32_t id;do{id=linuxio::randomWord();}while(!id||id==state.session);
  state.active=true;state.streaming=false;state.session=id;state.received=state.rejected=0;owner=address;lease.start(millis());assembler.reset();pending=false;return id;
}
bool MirrorService::stop(uint32_t session){std::lock_guard<std::mutex> lock(mutex);if(session&&session!=state.session)return false;state.active=state.streaming=pending=false;lease.hasFrame=false;assembler.reset();return true;}
MirrorStatus MirrorService::status(){std::lock_guard<std::mutex> lock(mutex);expire(millis());auto out=state;out.ageMs=millis()-lease.last;return out;}
bool MirrorService::read(mirror::Frame& out,bool& updated){std::lock_guard<std::mutex> lock(mutex);expire(millis());bool active=state.active&&lease.hasFrame;updated=active&&pending;if(updated){out=frame;pending=false;}return active;}
void MirrorService::run(){
  uint8_t packet[mirror::HeaderBytes+mirror::ChunkBytes+1];
  while(linuxio::running){
    int fd=socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0);sockaddr_in local{};local.sin_family=AF_INET;local.sin_port=htons(mirror::Port);local.sin_addr.s_addr=INADDR_ANY;
    if(fd<0||bind(fd,reinterpret_cast<sockaddr*>(&local),sizeof(local))<0){if(fd>=0)close(fd);delay(250);continue;}
    timeval timeout{0,100000};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
    {std::lock_guard<std::mutex> lock(mutex);state.available=true;}
    while(linuxio::running){
      sockaddr_in source{};socklen_t size=sizeof(source);ssize_t n=recvfrom(fd,packet,sizeof(packet),0,reinterpret_cast<sockaddr*>(&source),&size);
      {std::lock_guard<std::mutex> lock(mutex);expire(millis());if(n>0&&state.active){
        auto result=source.sin_addr.s_addr==owner?assembler.accept(packet,size_t(n),state.session):mirror::Result::Invalid;
        if(result==mirror::Result::Complete){frame=assembler.frame;pending=true;state.streaming=true;lease.received(millis());++state.received;}
        else if(result==mirror::Result::Invalid||result==mirror::Result::Old)++state.rejected;
      }}
      if(n<0&&errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)break;
    }
    close(fd);stop();{std::lock_guard<std::mutex> lock(mutex);state.available=false;}
  }
}
}
