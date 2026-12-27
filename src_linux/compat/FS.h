#pragma once
#include "Arduino.h"
#include <fstream>
#include <memory>
#include <filesystem>
class File {
  std::shared_ptr<std::ifstream> stream;
 public:
  File()=default;
  explicit File(const std::string& p):stream(std::make_shared<std::ifstream>(p,std::ios::binary)){}
  explicit operator bool()const{return stream&&stream->is_open();}
  size_t read(uint8_t* p,size_t n){if(!*this)return 0;stream->read(reinterpret_cast<char*>(p),n);return size_t(stream->gcount());}
  bool seek(size_t n){if(!*this)return false;stream->clear();stream->seekg(n);return bool(*stream);}
  bool available(){return *this&&stream->peek()!=EOF;}
  String readStringUntil(char c){std::string s;if(*this)std::getline(*stream,s,c);return s;}
  size_t size(){if(!*this)return 0;auto p=stream->tellg();stream->seekg(0,std::ios::end);auto n=stream->tellg();stream->seekg(p);return size_t(n);}
};
namespace fs {class FS {
 public:
  std::string root,config;
  File open(const char* p,const char* mode="r")const {
    if(std::strcmp(mode,"r"))return {};
    if(std::string(p)=="/settings.toml"&&!config.empty())return File(config);
    std::filesystem::path relative=std::filesystem::path(p).relative_path();
    for(auto& part:relative)if(part=="..")return {};
    return File((std::filesystem::path(root)/relative).string());
  }
  File open(const String& p,const char* mode="r")const{return open(p.c_str(),mode);}
};}
