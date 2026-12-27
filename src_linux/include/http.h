#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include <microhttpd.h>
#include <arpa/inet.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#define HTTP_GET 0
#define HTTP_POST 1
// libmicrohttpd owns network connections. Firmware handlers and all mutable
// device state execute only on the logic thread through a bounded handoff.
class WebServer {
  struct Reply {int status=200;std::string body,type="application/json";std::map<std::string,std::string> headers;};
  struct Work {
    std::string method,path,body;std::map<std::string,std::string> params;uint32_t address=0;
    Reply reply;std::mutex mutex;std::condition_variable changed;bool done=false;
    void finish(Reply out){
      {std::lock_guard<std::mutex> lock(mutex);reply=std::move(out);done=true;}
      changed.notify_one();
    }
  };
  struct Connection {std::shared_ptr<Work> work=std::make_shared<Work>();bool sent=false;};
  MHD_Daemon* daemon=nullptr;int port;std::atomic<bool> listening{false};
  std::mutex mutex;std::deque<std::shared_ptr<Work>> queue;
  std::map<std::string,std::function<void()>> handlers;
  Work* current=nullptr;Reply* response=nullptr;
  static std::string decode(const std::string& value){
    auto hex=[](char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;};
    std::string result;for(size_t i=0;i<value.size();i++){
      if(value[i]=='+')result+=' ';
      else if(value[i]=='%'&&i+2<value.size()&&hex(value[i+1])>=0&&hex(value[i+2])>=0){result+=char(hex(value[i+1])*16+hex(value[i+2]));i+=2;}
      else result+=value[i];
    }return result;
  }
  static MHD_Result query(void* cls,MHD_ValueKind,const char* key,const char* value){
    if(key)static_cast<Work*>(cls)->params[key]=value?value:"";
    return MHD_YES;
  }
  static void completed(void*,MHD_Connection*,void** context,MHD_RequestTerminationCode){delete static_cast<Connection*>(*context);*context=nullptr;}
  static MHD_Result access(void* cls,MHD_Connection* connection,const char* url,const char* method,const char*,const char* upload,size_t* size,void** context){
    auto& server=*static_cast<WebServer*>(cls);
    if(!*context){
      auto* state=new Connection;*context=state;state->work->path=url;state->work->method=method;
      auto* info=MHD_get_connection_info(connection,MHD_CONNECTION_INFO_CLIENT_ADDRESS);
      if(info&&info->client_addr&&info->client_addr->sa_family==AF_INET)state->work->address=reinterpret_cast<const sockaddr_in*>(info->client_addr)->sin_addr.s_addr;
      MHD_get_connection_values(connection,MHD_GET_ARGUMENT_KIND,query,state->work.get());return MHD_YES;
    }
    auto& state=*static_cast<Connection*>(*context);auto work=state.work;
    if(*size){if(work->body.size()+*size>16384)return MHD_NO;work->body.append(upload,*size);*size=0;return MHD_YES;}
    if(state.sent)return MHD_YES;
    state.sent=true;
    if(work->method=="POST"){
      size_t start=0;while(start<work->body.size()){
        auto end=work->body.find('&',start);if(end==std::string::npos)end=work->body.size();
        auto equal=work->body.find('=',start);if(equal<end)work->params[decode(work->body.substr(start,equal-start))]=decode(work->body.substr(equal+1,end-equal-1));
        start=end+1;
      }
    }
    bool accepted=false;
    {std::lock_guard<std::mutex> lock(server.mutex);if(server.listening&&server.queue.size()<16){server.queue.push_back(work);accepted=true;}}
    Reply out;
    if(accepted){std::unique_lock<std::mutex> lock(work->mutex);work->changed.wait(lock,[&](){return work->done;});out=std::move(work->reply);}
    else{out.status=503;out.body="{\"error\":\"Server busy\"}";}
    auto* reply=MHD_create_response_from_buffer(out.body.size(),const_cast<char*>(out.body.data()),MHD_RESPMEM_MUST_COPY);
    if(!reply)return MHD_NO;
    MHD_add_response_header(reply,"Content-Type",out.type.c_str());
    MHD_add_response_header(reply,"Connection","close");
    for(auto& header:out.headers)MHD_add_response_header(reply,header.first.c_str(),header.second.c_str());
    auto result=MHD_queue_response(connection,unsigned(out.status),reply);MHD_destroy_response(reply);return result;
  }
 public:
  explicit WebServer(int p):port(p){}
  ~WebServer(){stop();}
  void on(const char* path,int method,std::function<void()> fn){handlers[(method==HTTP_POST?"POST ":"GET ")+std::string(path)]=std::move(fn);}
  bool begin(){
    if(listening)return true;
    listening=true;
    daemon=MHD_start_daemon(MHD_USE_INTERNAL_POLLING_THREAD|MHD_USE_THREAD_PER_CONNECTION|MHD_USE_ERROR_LOG,uint16_t(port),nullptr,nullptr,access,this,
      MHD_OPTION_CONNECTION_LIMIT,unsigned(16),MHD_OPTION_CONNECTION_TIMEOUT,unsigned(5),
      MHD_OPTION_NOTIFY_COMPLETED,completed,this,MHD_OPTION_END);
    if(!daemon)listening=false;
    return daemon!=nullptr;
  }
  void stop(){
    if(!listening)return;
    listening=false;
    {std::lock_guard<std::mutex> lock(mutex);for(auto& work:queue){Reply out;out.status=503;work->finish(std::move(out));}queue.clear();}
    MHD_stop_daemon(daemon);daemon=nullptr;
  }
  void handleClient(){for(int count=0;count<4;count++){
    std::shared_ptr<Work> work;{std::lock_guard<std::mutex> lock(mutex);if(queue.empty())break;work=queue.front();queue.pop_front();}
    Reply out;current=work.get();response=&out;
    try{
      auto it=handlers.find(work->method+" "+work->path);
      if(it!=handlers.end())it->second();
      else if(work->method=="GET"&&work->path.rfind("/static/",0)==0){auto file=LittleFS.open(work->path.c_str());if(file)streamFile(file,mime(work->path).c_str());else out.status=404;}
      else out.status=404;
    }catch(const std::exception& e){out.status=500;out.body="{\"error\":\"Internal request error\"}";Serial.println(e.what());}
    current=nullptr;response=nullptr;work->finish(std::move(out));
  }}
  bool hasArg(const char* key)const{return current->params.count(key);}
  String arg(const char* key)const{auto it=current->params.find(key);return it==current->params.end()?String():String(it->second);}
  struct Client {uint32_t address;uint32_t remoteIP()const{return address;}};
  Client client()const{return {current->address};}
  void sendHeader(const char* key,const char* value){response->headers[key]=value;}
  void send(int status,const char* type,const String& body){response->status=status;response->type=type;response->body=body;}
  void streamFile(File file,const char* type){auto size=file.size();if(size>2*1024*1024){send(413,"text/plain","Too large");return;}std::string body(size,'\0');file.read(reinterpret_cast<uint8_t*>(body.data()),size);send(200,type,body);}
  static std::string mime(const std::string& path){if(path.size()>=3&&path.substr(path.size()-3)==".js")return "application/javascript";if(path.size()>=4&&path.substr(path.size()-4)==".css")return "text/css";if(path.size()>=5&&path.substr(path.size()-5)==".html")return "text/html";return "application/octet-stream";}
  void serveStatic(const char*,fs::FS&,const char*){}
};
