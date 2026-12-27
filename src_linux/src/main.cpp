#include "core.h"
#include "animation.h"
#include "mirror.h"
#include "panels.h"
#include "services.h"
#include "http.h"
#include "runtime.h"
#include <sched.h>
#include <ifaddrs.h>
#include <sys/wait.h>
#include <sys/reboot.h>
#include <signal.h>
#include <unistd.h>
#include <fstream>
#include <deque>
#include <cmath>
#include <Preferences.h>
using namespace proto;
namespace {
Settings settings;
Config config;
Menu menu;
AnimationWorker animation;
AnimationStatus animationStatus;
BoopTracker tracker;
Sensors sensors;
Oled oled;
Perf perf;
Sample samples;
std::unique_ptr<WebServer> webOwner;
#define web (*webOwner)

bool httpRunning=false;
bool fanPwmReady=false;
linuxio::Button buttons[3];
uint32_t lastDebug=0,connectAt=0,sampledAt=0;
uint32_t displayRevision=0,transitionResetRevision=0;
bool stationPending=false,backupAttempt=false;
bool broadcastRetry=false;
uint32_t broadcastRetryAt=0;
StationAttempts stationAttempts;
int pendingNetwork=-1;
std::vector<String> debug;
std::deque<String> logs;
String lastAnimationError;
RestartRequest restartRequest;

AnimationInput animationInput(){
  AnimationInput input;
  input.settings=settings;input.samples=samples;input.sampledAt=sampledAt;
  input.menuEmote=menu.activeEmote();
  input.speechRunning=menu.speechRunning;
  input.boopThreshold=sensors.usesTof()?127:tracker.threshold;
  input.samples.proxValid=input.samples.proxValid&&(sensors.usesTof()||tracker.ready());
  input.displayRevision=displayRevision;input.transitionResetRevision=transitionResetRevision;
  std::snprintf(input.clock,sizeof(input.clock),"%s",clockText().c_str());
  return input;
}
void addTaskMetrics(JsonDocument& doc){
  doc["platform"]="linux";doc["fan_control"]="digital";doc["fan_percent"]=linuxio::fanPercent(settings.fan);
  doc["fan_gpio_ready"]=fanPwmReady;doc["logic_core"]=sched_getcpu();
  doc["wifi"]["managed"]=linuxio::options.manageNetwork;
  doc["wifi"]["connect_enabled"]=settings.get(WifiConnect);doc["wifi"]["connecting"]=stationPending;
  doc["wifi"]["broadcast_retry"]=broadcastRetry;doc["wifi"]["attempt"]=stationAttempts.count;
  doc["wifi"]["max_attempts"]=2;doc["wifi"]["profile"]=backupAttempt?"backup":"main";
  doc["wifi"]["http_running"]=httpRunning;
  doc["animation"]["ready"]=animationStatus.ready;doc["animation"]["frames"]=animationStatus.frames;
  doc["animation"]["logical_ticks"]=animationStatus.logicalTicks;
  doc["animation"]["period_avg_ms"]=animationStatus.periodAvgMs;doc["animation"]["period_max_ms"]=animationStatus.periodMaxMs;
  doc["animation"]["work_avg_ms"]=animationStatus.workAvgMs;doc["animation"]["work_max_ms"]=animationStatus.workMaxMs;
  doc["animation"]["input_stale"]=animationStatus.inputStale;doc["animation"]["error"]=animationStatus.error;
  const auto& slots=animationStatus.slots;auto slot=doc["slots"].to<JsonObject>();
  slot["spin_id"]=slots.spinId;slot["spinning"]=slots.spinning;slot["has_result"]=slots.hasResult;
  slot["result"]=slotOutcomeName(slots.outcome);auto symbols=slot["symbols"].to<JsonArray>();for(auto v:slots.symbols)symbols.add(slotSymbolName(v));
}

void log(const String& message){Serial.println(message);logs.push_back(message);if(logs.size()>100)logs.pop_front();}
void applyFan(){settings.fan=linuxio::normalizeFan(settings.fan);digitalWrite(12,settings.fan?HIGH:LOW);}
// Network helper children only change OS networking. The logic thread owns the
// two-attempt policy and persistent flags. Credentials never enter argv/logs.
pid_t networkChild=-1;uint32_t helperAt=0,lastNetworkCheck=0,lastNetworkProbe=0;int networkMode=0;
bool networkReady=false,stationConnected=false;
std::string networkIp;
void startHttp(bool){if(!httpRunning){httpRunning=web.begin();if(!httpRunning)throw std::runtime_error("HTTP bind failed");}}
void beginHelper(const char* mode,bool probe=false){
  if(networkChild>0){kill(-networkChild,SIGTERM);waitpid(networkChild,nullptr,0);}
  if(!probe)networkReady=false;
  helperAt=lastNetworkProbe=millis();networkChild=fork();
  if(networkChild==0){setsid();execl(linuxio::options.network.c_str(),linuxio::options.network.c_str(),linuxio::options.config.c_str(),mode,nullptr);_exit(127);}
  if(networkChild<0){log("Cannot start network helper");if(networkMode==2){broadcastRetry=true;broadcastRetryAt=millis()+5000;}}
}
void requestBroadcast(){stationPending=false;pendingNetwork=2;}
void beginStation(bool backup){
  backupAttempt=backup;
  if(config.get(backup?"BACKUP_WIFI_SSID":"HOME_WIFI_SSID").isEmpty())backupAttempt=!backup;
  if(config.get(backupAttempt?"BACKUP_WIFI_SSID":"HOME_WIFI_SSID").isEmpty()||!stationAttempts.start()){requestBroadcast();return;}
  connectAt=millis();stationPending=true;beginHelper(backupAttempt?"station-backup":"station-main");
}
void changeNetwork(int mode,bool persist){
  mirrorService.stop();stationPending=stationConnected=false;broadcastRetry=false;networkMode=mode;
  settings.set(WifiConnect,mode==1);settings.set(WifiBroadcast,mode==2);settings.deriveWifi();
  if(persist)config.save(settings);
  if(!linuxio::options.manageNetwork)return;
  if(mode==1){stationAttempts.reset();beginStation(false);}
  else beginHelper(mode==2?"ap":"off");
}
std::string ipv4(){
  ifaddrs* list=nullptr;std::string result;
  if(getifaddrs(&list)==0){for(auto* p=list;p;p=p->ifa_next)if(p->ifa_addr&&p->ifa_addr->sa_family==AF_INET&&std::string(p->ifa_name)=="wlan0"){
    char text[INET_ADDRSTRLEN];inet_ntop(AF_INET,&reinterpret_cast<sockaddr_in*>(p->ifa_addr)->sin_addr,text,sizeof(text));result=text;
  }freeifaddrs(list);}return result;
}
void pollNetwork(){
  if(pendingNetwork>=0){int mode=pendingNetwork;pendingNetwork=-1;changeNetwork(mode,true);}
  if(!linuxio::options.manageNetwork){
    if(uint32_t(millis()-lastNetworkCheck)>=250){lastNetworkCheck=millis();networkIp=ipv4();}
    return;
  }
  if(networkChild>0){int status=0;auto result=waitpid(networkChild,&status,WNOHANG);
    if(result==networkChild){networkChild=-1;networkReady=WIFEXITED(status)&&WEXITSTATUS(status)==0;if(!networkReady&&networkMode==2){mirrorService.stop();broadcastRetry=true;broadcastRetryAt=millis()+5000;}}
    else if(uint32_t(millis()-helperAt)>12000){kill(-networkChild,SIGKILL);waitpid(networkChild,nullptr,0);networkChild=-1;networkReady=false;if(networkMode==2){broadcastRetry=true;broadcastRetryAt=millis()+5000;}}
  }
  if(broadcastRetry&&!before(millis(),broadcastRetryAt))changeNetwork(2,false);
  if(uint32_t(millis()-lastNetworkCheck)<250)return;
  lastNetworkCheck=millis();
  // Query NM outside the logic thread; verify profile UUID as well as carrier
  // so an unrelated autoconnect profile cannot mask a failed STA/AP transition.
  if(networkMode&&networkReady&&networkChild<0&&uint32_t(millis()-lastNetworkProbe)>=1000)beginHelper("check",true);
  networkIp=ipv4();int carrier=0;std::ifstream("/sys/class/net/wlan0/carrier")>>carrier;
  bool connected=networkMode==1&&networkReady&&carrier==1&&!networkIp.empty();
  if(stationPending){if(connected){stationPending=false;stationConnected=true;stationAttempts.reset();}
    else if(uint32_t(millis()-connectAt)>=WifiAttemptMs){if(stationAttempts.exhausted())requestBroadcast();else beginStation(!backupAttempt);}}
  else if(networkMode==1&&stationConnected&&!connected){stationConnected=false;mirrorService.stop();stationAttempts.reset();beginStation(false);}
}
void setSetting(int index){
  if(index<0||index>=BackSetting)return;
  if(index==HwResetSetting){
    restartRequest.request(millis());
    log("HW Reset requested; OS reboot in 300 ms");
    return;
  }
  if(index==1){settings.brightness=(settings.brightness+1)%5;}
  else if(index==2){settings.font=(settings.font+1)%3;oled.font(settings.font);}
  else if(index==3){settings.fan=settings.fan?0:2;applyFan();}
  else if(index==SnowMeltSpeedSetting){
    const uint8_t speeds[]={1,10,25,50,75,100,150,200};
    uint8_t next=speeds[0];
    for(auto speed:speeds)if(speed>settings.snowMeltSpeed){next=speed;break;}
    settings.snowMeltSpeed=next;
  }
  else if(index==BoopThresholdSetting){settings.boopThreshold=(settings.boopThreshold+1)%BoopThresholdCount;}
  else if(index==5){if(sensors.usesTof()){sensors.calibrateTof();samples.proxValid=false;return;}tracker.calibrate(samples.proximity,samples.proxValid,BoopThresholds[settings.boopThreshold]);return;}
  else if(SettingFlags[index]>=0){Flag f=Flag(SettingFlags[index]);bool enabled=!settings.get(f);
    settings.set(f,enabled);
    // The rendering task owns all display lifetime and transition operations.
    if(f==Display)++displayRevision;
    if(f==SmoothTransitions&&!enabled)++transitionResetRevision;
    if(f==WifiConnect||f==WifiBroadcast){
      settings.set(f==WifiConnect?WifiBroadcast:WifiConnect,false);settings.deriveWifi();
      pendingNetwork=enabled?(f==WifiConnect?1:2):0;
    }
  }
  config.save(settings);
}
void action(Action a){setSetting(menu.action(a));}
String json(const JsonDocument& document){String result;serializeJson(document,result);return result;}
void updateDebug();
void replyMenu(){
  if(menu.screen==Screen::Debug){updateDebug();lastDebug=millis();}
  oled.render(menu,settings,clockText(),debug);
  JsonDocument doc;oled.snapshot(doc,menu,settings,clockText(),debug,true);web.sendHeader("Cache-Control","no-store");web.send(200,"application/json",json(doc));
}
void routeAction(Action a){setSetting(menu.action(a));replyMenu();}
void replySpeak(){
  JsonDocument doc;doc["ok"]=true;
  for(int i=0;i<SpeakParamCount;i++)doc["values"][SpeakKeys[i]]=settings.speak.values[i];
  doc["mic_raw"]=samples.micValid? samples.mic:0;
  doc["mic_valid"]=samples.micValid;
  doc["mic_scaled"]=samples.mic*settings.speak[SpeakGain];
  doc["mic_enabled"]=settings.get(Mic);doc["speak_override"]=settings.get(SpeakOverride);
  web.sendHeader("Cache-Control","no-store");web.send(200,"application/json",json(doc));
}
void setupRoutes(){
  web.on("/api/mirror",HTTP_GET,[]{
    auto s=mirrorService.status();JsonDocument doc;
    doc["version"]=1;doc["width"]=128;doc["height"]=32;doc["format"]="rgb565le";
    doc["panel_bits"]=MirrorColorBits;doc["emote_panel_bits"]=PanelColorBits;doc["active_panel_bits"]=animationStatus.panelBits;
    doc["panel_refresh_hz"]=animationStatus.panelRefreshHz;doc["mirror_dithering"]=MirrorColorBits<8?"spatial-4x4":"none";
    const auto& panel=animationStatus.panel;
    doc["panel_backend"]=panelBackend();doc["panel_configured_bits"]=panel.configuredBits;
    doc["panel_refresh_hz"]=nullptr;doc["panel_refresh_source"]="unavailable";
    doc["panel_clock_hz"]=panel.clockHz;doc["panel_clock_phase"]=panel.clockPhase;
    doc["panel_latch_blanking"]=panel.latchBlanking;
    doc["display_enabled"]=settings.get(Display);doc["panel_ready"]=animationStatus.ready;
    doc["panel_error"]=animationStatus.error;
    doc["panel_memory"]=nullptr;doc["panel_clock_hz"]=nullptr;doc["panel_clock_phase"]=nullptr;doc["panel_latch_blanking"]=nullptr;
    doc["panel_bits"]=linuxio::options.panelBits;doc["platform"]="linux";doc["mirror_dithering"]="none";
    doc["rgb888"]=true;
    doc["port"]=mirror::Port;doc["timeout_ms"]=mirror::TimeoutMs;doc["available"]=s.available;
    doc["active"]=s.active;doc["streaming"]=s.streaming;doc["session"]=s.session;
    doc["received"]=s.received;doc["rejected"]=s.rejected;doc["age_ms"]=s.ageMs;
    web.sendHeader("Cache-Control","no-store");web.send(200,"application/json",json(doc));
  });
  web.on("/api/mirror/start",HTTP_POST,[]{
    String requested=web.hasArg("version")?web.arg("version"):String("1");
    if(requested!="1"&&requested!="2"){web.send(400,"application/json","{\"error\":\"Unsupported mirror version\"}");return;}
    int version=requested=="2"?2:1;
    auto s=mirrorService.status();
    if(!s.available){web.send(503,"application/json","{\"error\":\"Mirror receiver unavailable\"}");return;}
    uint32_t session=mirrorService.start(uint32_t(web.client().remoteIP()));
    if(!session){web.send(409,"application/json","{\"error\":\"Mirror session already active\"}");return;}
    JsonDocument doc;doc["session"]=session;doc["version"]=version;doc["port"]=mirror::Port;
    web.send(200,"application/json",json(doc));
  });
  web.on("/api/mirror/stop",HTTP_POST,[]{
    String value=web.arg("session");char* end=nullptr;
    unsigned long session=strtoul(value.c_str(),&end,10);
    if(value.isEmpty()||!end||*end||!session){web.send(400,"application/json","{\"error\":\"Invalid session\"}");return;}
    bool ok=mirrorService.stop(uint32_t(session));
    web.send(ok?200:409,"application/json",ok?"{\"ok\":true}":"{\"error\":\"Session changed\"}");
  });
  web.on("/",HTTP_GET,[]{File f=LittleFS.open("/static/portal.html","r");if(f)web.streamFile(f,"text/html");
    else web.send(200,"text/html","<!doctype html><h1>Menu UI unavailable</h1><p>Missing /static/index.html</p>");});
  web.on("/api/snow/melt-speed",HTTP_POST,[]{
    String text=web.arg("percent");text.trim();char* end=nullptr;
    long percent=strtol(text.c_str(),&end,10);
    if(!web.hasArg("percent")||text.isEmpty()||!end||*end||percent<1||percent>200){
      web.send(400,"application/json","{\"ok\":false,\"error\":\"Rychlost musi byt 1 az 200 procent.\"}");return;
    }
    settings.snowMeltSpeed=uint8_t(percent);config.save(settings);
    animation.publish(animationInput());replyMenu();
  });
  web.on("/api/speak",HTTP_GET,replySpeak);
  web.on("/api/speak",HTTP_POST,[]{
    SpeakSettings candidate=settings.speak;
    for(int i=0;i<SpeakParamCount;i++){
      String text=web.arg(SpeakKeys[i]);text.trim();char* end=nullptr;
      float value=strtof(text.c_str(),&end);
      if(!web.hasArg(SpeakKeys[i])||text.isEmpty()||!end||*end||!std::isfinite(value)){
        web.send(400,"application/json","{\"ok\":false,\"error\":\"Vyplnte vsechna pole platnymi cisly.\"}");return;
      }
      candidate.values[i]=value;
    }
    if(!candidate.valid()){
      web.send(400,"application/json","{\"ok\":false,\"error\":\"Zkontrolujte rozsahy: sum <= aktivace <= plne otevreni; plne otevreni musi byt vetsi nez sum.\"}");return;
    }
    if(!config.saveSpeak(candidate)){
      web.send(500,"application/json","{\"ok\":false,\"error\":\"Nastaveni se nepodarilo ulozit.\"}");return;
    }
    settings.speak=candidate;animation.publish(animationInput());replySpeak();
  });
  web.on("/menu",HTTP_GET,replyMenu);web.on("/api/menu",HTTP_GET,replyMenu);
  web.on("/up",HTTP_GET,[]{routeAction(Action::Up);});
  web.on("/down",HTTP_GET,[]{routeAction(Action::Down);});
  web.on("/ok",HTTP_GET,[]{routeAction(Action::Ok);});
  web.on("/api/select",HTTP_POST,[]{
    if(!web.hasArg("screen")||web.arg("screen")!=menu.screenName()){
      web.send(409,"application/json","{\"ok\":false,\"error\":\"Menu se zmenilo. Obnovte stranku.\"}");return;
    }
    String index=web.arg("index");index.trim();char* end=nullptr;
    long value=strtol(index.c_str(),&end,10);
    if(!web.hasArg("index")||index.isEmpty()||!end||*end||value<0||value>=menu.count()||!menu.select(int(value))){
      web.send(400,"application/json","{\"ok\":false,\"error\":\"Neplatna polozka menu.\"}");return;
    }
    setSetting(menu.action(Action::Ok));replyMenu();
  });
  web.on("/api/action/up",HTTP_GET,[]{routeAction(Action::Up);});
  web.on("/api/action/down",HTTP_GET,[]{routeAction(Action::Down);});
  web.on("/api/action/ok",HTTP_GET,[]{routeAction(Action::Ok);});
  web.on("/api/action/back",HTTP_GET,[]{routeAction(Action::Back);});
  web.on("/api/motion",HTTP_GET,[]{
    JsonDocument doc;doc["valid"]=samples.motionValid;doc["x"]=samples.dx;
    doc["y"]=samples.dy;doc["z"]=samples.dz;doc["shakes"]=samples.shakeCount;
    doc["age_ms"]=uint32_t(millis()-sampledAt);
    web.send(200,"application/json",json(doc));
  });
  web.on("/api/perf",HTTP_GET,[]{addTaskMetrics(perf.snapshot);perf.snapshot["wifi"]["ip"]=networkIp;perf.snapshot["wifi"]["station_connected"]=stationConnected;web.send(200,"application/json",json(perf.snapshot));});
  web.on("/api/time",HTTP_GET,[]{
    const char* names[]={"year","month","day","hour","minute","second"};int v[6]{};bool valid=true;
    for(int i=0;i<6;i++){String value=web.arg(names[i]);if(!web.hasArg(names[i])||value.isEmpty()){valid=false;break;}
      char* end=nullptr;long number=strtol(value.c_str(),&end,10);if(*end||number<0||number>9999){valid=false;break;}v[i]=int(number);}
    JsonDocument doc;
    if(valid&&setLocalTime(v[0],v[1],v[2],v[3],v[4],v[5])){doc["ok"]=true;doc["clock_text"]=clockText();}
    else{doc["ok"]=false;doc["error"]="invalid_datetime";}
    web.send(200,"application/json",json(doc));
  });
  web.serveStatic("/static/",LittleFS,"/static/");
}
void updateDebug(){
  debug={String("IP: ")+networkIp, String("WiFi: ")+(stationPending?"connecting":broadcastRetry?"AP retry":settings.get(WifiBroadcast)?"Broadcast":stationConnected?"connected":"--"),
    String(sensors.boopName()),String("Fan: ")+String(linuxio::fanPercent(settings.fan))+"%",
    String(panelBackend()),String("Anim: ")+String(animationStatus.periodAvgMs)+"ms"};

}
}
void initializeLogic(){
  Wire.begin();Wire.setClock(400000);Wire.setTimeOut(25);
  config.load(settings);settings.fan=linuxio::normalizeFan(settings.fan);
  pinMode(5,INPUT_PULLUP);pinMode(6,INPUT_PULLUP);pinMode(16,INPUT_PULLUP);pinMode(12,OUTPUT);
  fanPwmReady=linuxio::gpioReady(12);applyFan();
  oled.begin(settings.oled);oled.font(settings.font);setupRoutes();startHttp(false);
  changeNetwork(settings.get(WifiBroadcast)?2:settings.get(WifiConnect)?1:0,false);
  mirrorService.begin();animation.begin(animationInput());
  for(auto key:{"loops","loop_avg_ms","loop_max_ms","work_avg_ms","work_max_ms","load_pct","mem_free","mem_alloc","slowest_section_ms"})perf.snapshot[key]=0;
  perf.snapshot["ok"]=true;perf.snapshot["slowest_section"]="";
}
void logicStep(){
  // Run after the previous HTTP handler returned so its reply can leave first.
  if(restartRequest.due(millis())){linuxio::running=false;return;}
  uint32_t now=millis();perf.begin(micros());
  if(animation.status(animationStatus)){
    oled.setSlots(animationStatus.slots);
    String error=animationStatus.error;
    if(error!=lastAnimationError){if(error.length())log(error);lastAnimationError=error;}
  }
  perf.beginSection("sensors");samples=sensors.read(settings,now);
  sampledAt=millis();
  oled.setTofMode(sensors.usesTof());
  static bool previousTof=false;
  if(previousTof!=sensors.usesTof()){tracker=BoopTracker{};previousTof=sensors.usesTof();}
  if(!sensors.usesTof())tracker.update(samples.proximity,samples.proxValid,sampledAt,animationStatus.boopActive,BoopThresholds[settings.boopThreshold]);
  perf.endSection();
  // Deliver fresh sensor values before OLED redraws or HTTP handlers can block.
  animation.publish(animationInput());
  perf.beginSection("buttons");Input remote;
  bool have=false;
  bool pressed[]={digitalRead(16)==LOW,digitalRead(6)==LOW,digitalRead(5)==LOW};
  bool confirm=buttons[0].rising(pressed[0],now)||(have&&remote.ok);
  bool next=buttons[1].rising(pressed[1],now)||(have&&remote.down);
  bool prev=buttons[2].rising(pressed[2],now)||(have&&remote.up);
  perf.endSection();
  perf.beginSection("ui");bool wasDebug=menu.screen==Screen::Debug;
  if(have&&remote.back)action(Action::Back);
  // Match Python's simultaneous-input order. Do not turn confirm into a cursor-up.
  Screen inputScreen=menu.screen;
  if(inputScreen==Screen::Debug){if(prev||next||confirm)action(Action::Back);}
  else if(menu.list()<0){if(prev||next)action(Action::Back);else if(confirm)action(Action::Ok);}
  else{if(prev)action(Action::Up);if(next)action(Action::Down);if(confirm)action(Action::Ok);}
  if(menu.screen==Screen::Debug&&(!wasDebug||uint32_t(now-lastDebug)>=1000)){updateDebug();lastDebug=now;}
  oled.render(menu,settings,clockText(),debug);perf.endSection();
  perf.beginSection("server");pollNetwork();if(httpRunning)web.handleClient();perf.endSection();
  perf.beginSection("animation_publish");animation.publish(animationInput());perf.endSection();
  if(perf.end()){addTaskMetrics(perf.snapshot);if(settings.get(Verbose))log(json(perf.snapshot));}
  if(settings.get(Verbose)){log(String("Mic: ")+(samples.micValid?String(samples.mic):"--")+" "+sensors.boopName()+": "+(samples.proxValid?String(samples.proximity):"--")+" T: "+String(sensors.usesTof()?127:tracker.threshold));}
}
int main(int argc,char** argv){
  using namespace proto::linuxio;
  try {
    for(int i=1;i<argc;i++){
      std::string arg=argv[i];auto value=[&](){if(i+1>=argc)throw std::runtime_error("Missing argument value");return std::string(argv[++i]);};
      if(arg=="--assets")options.assets=value();else if(arg=="--config")options.config=value();else if(arg=="--state")options.state=value();
      else if(arg=="--i2c")options.i2c=value();else if(arg=="--gpiochip")options.gpio=value();
      else if(arg=="--network-helper")options.network=value();else if(arg=="--port")options.httpPort=std::stoi(value());
      else if(arg=="--panel-bits")options.panelBits=std::stoi(value());else if(arg=="--slowdown")options.slowdown=std::stoi(value());
      else if(arg=="--run-seconds")options.runSeconds=std::stoi(value());else if(arg=="--swap-halves")options.swapHalves=true;
      else if(arg=="--headless"){options.headless=true;options.manageNetwork=false;}
      else if(arg=="--no-network-management")options.manageNetwork=false;
      else if(arg=="--panel-test")options.panelTest=true;
      else if(arg=="--help"){std::puts("protoface [--assets DIR] [--config FILE] [--state DIR] [--port N] [--headless] [--no-network-management] [--panel-bits 2..8] [--slowdown N] [--swap-halves] [--panel-test] [--run-seconds N]");return 0;}
      else throw std::runtime_error("Unknown option: "+arg);
    }
    if(options.panelBits<2||options.panelBits>8||options.httpPort<1||options.httpPort>65535||options.slowdown<0||options.slowdown>10||options.runSeconds<0)throw std::runtime_error("Option out of range");
    setenv("TZ","Europe/Prague",1);tzset();LittleFS.root=options.assets;LittleFS.config=options.config;stateDirectory=options.state;
    if(!std::filesystem::exists(options.assets+"/faces/mouth.bmp"))throw std::runtime_error("Missing assets: "+options.assets);
    signal(SIGINT,[](int){running=false;});signal(SIGTERM,[](int){running=false;});signal(SIGPIPE,SIG_IGN);
    if(options.panelTest){
      auto panel=makePanelDisplay();if(!panel->begin())throw std::runtime_error(panel->error());
      std::array<uint16_t,4096> pixels{};
      for(int y=0;y<32;y++)for(int x=0;x<128;x++)pixels[y*128+x]=x<64?0xf800:0x001f;
      // R on framebuffer right-half (red), L on framebuffer left-half (blue).
      for(int y=5;y<27;y++){pixels[y*128+7]=0xffff;pixels[y*128+71]=0xffff;}
      for(int x=7;x<19;x++){pixels[5*128+x]=0xffff;pixels[15*128+x]=0xffff;pixels[26*128+x+64]=0xffff;}
      for(int y=6;y<15;y++)pixels[y*128+18]=0xffff;
      for(int y=16;y<27;y++)pixels[y*128+7+(y-15)]=0xffff;
      panel->present565(pixels.data(),PanelMode::Emote);auto end=std::chrono::steady_clock::now()+std::chrono::seconds(options.runSeconds?options.runSeconds:30);
      while(running&&std::chrono::steady_clock::now()<end)delay(50);
      panel->blank();return 0;
    }
    webOwner=std::make_unique<WebServer>(options.httpPort);initializeLogic();
    auto started=std::chrono::steady_clock::now();
    while(running){auto wake=std::chrono::steady_clock::now();logicStep();
      if(options.runSeconds&&wake-started>=std::chrono::seconds(options.runSeconds))running=false;
      std::this_thread::sleep_until(wake+std::chrono::milliseconds(TickMs));
    }
    web.stop();animation.end();mirrorService.end();if(networkChild>0){kill(-networkChild,SIGTERM);waitpid(networkChild,nullptr,0);}releaseGpio();
    if(restartRequest.pending&&!options.headless){sync();if(reboot(RB_AUTOBOOT)!=0)throw std::runtime_error("Reboot failed");}
    return 0;
  }catch(const std::exception& e){running=false;if(webOwner)web.stop();animation.end();mirrorService.end();releaseGpio();std::fprintf(stderr,"ProtoFace: %s\n",e.what());return 1;}
}
