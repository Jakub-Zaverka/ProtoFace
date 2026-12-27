#include "runtime.h"
#include <Arduino.h>
#include <Wire.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <gpiod.h>
#include <linux/i2c.h>
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>
#include <sys/random.h>
#include <fcntl.h>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <cerrno>
fs::FS LittleFS;
TwoWire Wire;
namespace proto::linuxio {
Options options;
std::atomic<bool> running{true};
std::string stateDirectory;
uint32_t randomWord(){uint32_t n=0;if(getrandom(&n,sizeof(n),0)!=sizeof(n))throw std::runtime_error("getrandom failed");return n;}
std::vector<uint8_t> readState(const std::string& key){
  std::ifstream f(std::filesystem::path(stateDirectory)/key,std::ios::binary);
  return {std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
}
bool atomicWrite(const std::string& key,const uint8_t* bytes,size_t size){
  if(key!="pfs"&&key!="speak")return false;
  std::error_code ec;std::filesystem::create_directories(stateDirectory,ec);if(ec)return false;
  auto target=(std::filesystem::path(stateDirectory)/key).string();auto temporary=target+".tmp";
  int fd=open(temporary.c_str(),O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0600);if(fd<0)return false;
  size_t pos=0;bool ok=true;
  while(pos<size){ssize_t n=write(fd,bytes+pos,size-pos);if(n<0&&errno==EINTR)continue;if(n<=0){ok=false;break;}pos+=size_t(n);}
  if(fsync(fd)<0)ok=false;
  if(close(fd)<0)ok=false;
  if(ok&&rename(temporary.c_str(),target.c_str())==0){
    int dir=open(stateDirectory.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC);if(dir>=0){ok=fsync(dir)==0;close(dir);}return ok;
  }
  unlink(temporary.c_str());return false;
}
namespace {
gpiod_chip* chip=nullptr;
#ifdef PROTO_GPIOD_V2
std::map<int,gpiod_line_request*> lines;
#else
std::map<int,gpiod_line*> lines;
#endif
std::map<int,int> virtualLines;
}
bool gpioReady(int pin){return options.headless||lines.count(pin);}
void releaseGpio(){
  // Leave the PWM input high on an orderly stop so cooling is available while
  // Linux is still powered. No PWM timing or motor power is driven by GPIO.
  if(gpioReady(12))digitalWrite(12,HIGH);
  for(auto& line:lines){
#ifdef PROTO_GPIOD_V2
    gpiod_line_request_release(line.second);
#else
    gpiod_line_release(line.second);
#endif
  }
  lines.clear();if(chip)gpiod_chip_close(chip);chip=nullptr;
}
}
void pinMode(int pin,int mode){
  using namespace proto::linuxio;
  if(pin!=5&&pin!=6&&pin!=16&&pin!=12)throw std::runtime_error("GPIO not in ProtoFace peripheral pin map");
  if(options.headless){virtualLines[pin]=mode==OUTPUT?LOW:HIGH;return;}
  if(lines.count(pin))return;
  if(!chip)chip=gpiod_chip_open(options.gpio.c_str());
  if(!chip){Serial.printf("Cannot open GPIO chip: %s\n",std::strerror(errno));return;}
#ifdef PROTO_GPIOD_V2
  auto* settings=gpiod_line_settings_new();auto* config=gpiod_line_config_new();auto* request=gpiod_request_config_new();
  if(!settings||!config||!request)throw std::bad_alloc();
  gpiod_line_settings_set_direction(settings,mode==OUTPUT?GPIOD_LINE_DIRECTION_OUTPUT:GPIOD_LINE_DIRECTION_INPUT);
  if(mode==INPUT_PULLUP)gpiod_line_settings_set_bias(settings,GPIOD_LINE_BIAS_PULL_UP);
  gpiod_line_settings_set_output_value(settings,GPIOD_LINE_VALUE_INACTIVE);
  unsigned offset=unsigned(pin);gpiod_line_config_add_line_settings(config,&offset,1,settings);
  gpiod_request_config_set_consumer(request,"protoface");auto* line=gpiod_chip_request_lines(chip,request,config);
  gpiod_line_settings_free(settings);gpiod_line_config_free(config);gpiod_request_config_free(request);
#else
  auto* line=gpiod_chip_get_line(chip,unsigned(pin));
  int result=-1;
  if(line){
    if(mode==OUTPUT)result=gpiod_line_request_output(line,"protoface",0);
    else result=gpiod_line_request_input_flags(line,"protoface",GPIOD_LINE_REQUEST_FLAG_BIAS_PULL_UP);
  }
  if(result<0)line=nullptr;
#endif
  if(line)lines[pin]=line;else Serial.printf("Cannot request GPIO%d: %s\n",pin,std::strerror(errno));
}
void digitalWrite(int pin,int value){using namespace proto::linuxio;if(options.headless){virtualLines[pin]=value;return;}auto it=lines.find(pin);if(it==lines.end())return;
#ifdef PROTO_GPIOD_V2
  if(gpiod_line_request_set_value(it->second,unsigned(pin),value?GPIOD_LINE_VALUE_ACTIVE:GPIOD_LINE_VALUE_INACTIVE)<0)
#else
  if(gpiod_line_set_value(it->second,value?1:0)<0)
#endif
    Serial.printf("GPIO%d write failed: %s\n",pin,std::strerror(errno));
}
int digitalRead(int pin){using namespace proto::linuxio;if(options.headless)return virtualLines[pin];auto it=lines.find(pin);if(it==lines.end())return HIGH;
#ifdef PROTO_GPIOD_V2
  int value=gpiod_line_request_get_value(it->second,unsigned(pin));
#else
  int value=gpiod_line_get_value(it->second);
#endif
  return value<0?HIGH:value;
}
TwoWire::~TwoWire(){end();}
void TwoWire::begin(){if(fd>=0||proto::linuxio::options.headless)return;fd=open(proto::linuxio::options.i2c.c_str(),O_RDWR|O_CLOEXEC);if(fd>=0)setTimeOut(25);}
void TwoWire::end(){if(fd>=0)close(fd);fd=-1;}
void TwoWire::setTimeOut(unsigned ms){if(fd>=0){ioctl(fd,I2C_TIMEOUT,std::max(1u,(ms+9)/10));ioctl(fd,I2C_RETRIES,0);}}
uint8_t TwoWire::endTransmission(bool stop){
  begin();if(fd<0)return 4;
  if(!stop){pending=tx;return 0;}
  i2c_msg msg{address,0,uint16_t(tx.size()),tx.data()};i2c_rdwr_ioctl_data data{&msg,1};
  pending.clear();return ioctl(fd,I2C_RDWR,&data)==1?0:4;
}
size_t TwoWire::requestFrom(uint8_t a,uint8_t n,uint8_t){
  begin();rx.clear();pos=0;if(fd<0){pending.clear();return 0;}
  rx.resize(n);i2c_msg messages[2]{};unsigned count=0;
  if(!pending.empty())messages[count++]={address,0,uint16_t(pending.size()),pending.data()};
  messages[count++]={a,I2C_M_RD,n,rx.data()};i2c_rdwr_ioctl_data data{messages,count};
  if(ioctl(fd,I2C_RDWR,&data)!=int(count))rx.clear();pending.clear();return rx.size();
}
