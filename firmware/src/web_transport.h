#pragma once
// A single low-priority network task. All SD, flash, NVS, LVGL and sources
// operations belong to the Arduino loop; this layer owns sockets only.
#include <Arduino.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <ESPmDNS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <fcntl.h>
#include <errno.h>
#include <strings.h>
#include <sys/time.h>
#include "web_model.h"
#include "web_auth.h"
#include "web_page_gzip.h"

namespace pcstats_web {
enum class Job:uint8_t { Http,Next,End };
enum class Mail:uint8_t { Idle,Pending,Ready };
enum class PasswordAction:uint8_t { None,Set,Clear };
struct Request {Job job=Job::Http;bool post=false;char path[192]{},body[192]{};PasswordAction passwordAction=PasswordAction::None;PasswordRecord password{};};
struct Reply {unsigned code=200;size_t length=0;bool stream=false,done=false;char filename[80]{};};
class Server {
  std::atomic<Mail> mail_{Mail::Idle};
  std::atomic<uint32_t> link_{0};
  std::atomic<bool> listening_{false};
  std::atomic<uint32_t> requests_{0},errors_{0};
  TaskHandle_t task_=nullptr;
  uint32_t attempted_=0;
  WebAuth auth_;
  char host_[32]{},key_[17]{};
  static bool waitFd(int fd,bool write,uint32_t ms){
    fd_set set;FD_ZERO(&set);FD_SET(fd,&set);
    timeval tv{long(ms/1000),long((ms%1000)*1000)};
    return select(fd+1,write?nullptr:&set,write?&set:nullptr,nullptr,&tv)>0;
  }
  static bool nonblock(int fd){return fcntl(fd,F_SETFL,O_NONBLOCK)==0;}
  static bool sendAll(int fd,const void* data,size_t n){
    const auto* p=static_cast<const uint8_t*>(data);uint32_t progress=millis();
    while(n){
      if(uint32_t(millis()-progress)>3000u)return false;
      if(!waitFd(fd,true,100)){vTaskDelay(1);continue;}
      int wrote=send(fd,p,n>2048?2048:n,0);
      if(wrote>0){p+=wrote;n-=size_t(wrote);progress=millis();vTaskDelay(1);}
      else if(wrote==0||(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR))return false;
    }return true;
  }
  static bool line(int fd,const char* s){return sendAll(fd,s,strlen(s));}
  static const char* reason(unsigned c){
    switch(c){case 200:return "OK";case 400:return "Bad Request";case 401:return "Unauthorized";case 404:return "Not Found";case 409:return "Conflict";case 413:return "Payload Too Large";case 429:return "Too Many Requests";case 503:return "Service Unavailable";default:return "Internal Server Error";}
  }
  static bool headers(int fd,unsigned code,const char* mime,size_t n,bool gzip=false,bool stream=false,const char* fn=nullptr){
    char h[768];int len=snprintf(h,sizeof(h),"HTTP/1.1 %u %s\r\nContent-Type: %s\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\nContent-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; img-src 'self' data:; frame-ancestors 'none'; base-uri 'none'; form-action 'none'\r\n%s",code,reason(code),mime,gzip?"Content-Encoding: gzip\r\n":"");
    if(len<0||size_t(len)>=sizeof(h))return false;
    int w=stream?snprintf(h+len,sizeof(h)-len,"Transfer-Encoding: chunked\r\nContent-Disposition: attachment; filename=\"%s\"\r\n\r\n",fn?fn:"recording.csv"):snprintf(h+len,sizeof(h)-len,"Content-Length: %u\r\n\r\n",unsigned(n));
    return w>0&&size_t(w)<sizeof(h)-len&&sendAll(fd,h,size_t(len+w));
  }
  static void error(int fd,unsigned code,const char* message){if(headers(fd,code,"text/plain; charset=utf-8",strlen(message)))line(fd,message);}
  static bool chunk(int fd,const char* data,size_t n){
    char size[20];snprintf(size,sizeof(size),"%x\r\n",unsigned(n));
    return line(fd,size)&&(!n||sendAll(fd,data,n))&&line(fd,"\r\n");
  }
  bool job(const Request& r){
    if(mail_.load(std::memory_order_acquire)==Mail::Pending)return false;
    request=r;mail_.store(Mail::Pending,std::memory_order_release);
    uint32_t start=millis();
    while(mail_.load(std::memory_order_acquire)!=Mail::Ready){
      if(uint32_t(millis()-start)>20000u)return false;
      vTaskDelay(pdMS_TO_TICKS(10)+1);
    }
    return true;
  }
  // Fixed-size HTTP/1.1 parser. No chunked requests, no pipelining, no URL
  // decoding/path traversal, no arbitrary headers forwarded into responses.
  void client(int fd){
    char in[2048]{};size_t used=0;uint32_t start=millis();char* end=nullptr;
    while(!(end=strstr(in,"\r\n\r\n"))){
      if(used>=sizeof(in)-1){error(fd,413,"Request too large");return;}
      if(uint32_t(millis()-start)>3000u)return;
      if(!waitFd(fd,false,100))continue;
      int n=recv(fd,in+used,sizeof(in)-1-used,0);
      if(n<=0)return;
      if(memchr(in+used,0,size_t(n)))return;
      used+=size_t(n);in[used]=0;
    }
    size_t headerBytes=size_t(end-in)+4;
    // Split header lines without invalidating body already read.
    *end=0;char* next=strstr(in,"\r\n");if(!next){error(fd,400,"Bad request");return;}*next=0;next+=2;
    Request r{};char method[8]{},version[16]{};
    if(sscanf(in,"%7s %191s %15s",method,r.path,version)!=3||(strcmp(version,"HTTP/1.1")&&strcmp(version,"HTTP/1.0"))){error(fd,400,"Bad request");return;}
    r.post=!strcmp(method,"POST");
    if(!r.post&&strcmp(method,"GET")){error(fd,400,"Unsupported method");return;}
    const char* key=nullptr;size_t content=0;bool sawLength=false;
    for(char* p=next;p<end&&*p;){
      char* e=strstr(p,"\r\n");if(e)*e=0;
      if(!strncasecmp(p,"X-PCStats-Key:",14)){if(key){error(fd,400,"Duplicate key");return;}key=p+14;while(*key==' ')++key;}
      else if(!strncasecmp(p,"Content-Length:",15)){
        if(sawLength){error(fd,400,"Duplicate length");return;}sawLength=true;
        const char* s=p+15;while(*s==' ')++s;
        if(!*s||strlen(s)>3){error(fd,413,"Invalid length");return;}
        for(;*s;++s){if(*s<'0'||*s>'9'){error(fd,400,"Invalid length");return;}content=content*10+unsigned(*s-'0');}
      }else if(!strncasecmp(p,"Transfer-Encoding:",18)){error(fd,400,"Unsupported transfer");return;}
      if(!e)break;
      p=e+2;
    }
    if(!r.post&&!strcmp(r.path,"/")&&!content){
      if(headers(fd,200,"text/html; charset=utf-8",sizeof(WEB_PAGE_GZIP),true))sendAll(fd,WEB_PAGE_GZIP,sizeof(WEB_PAGE_GZIP));
      return;
    }
    if(strncmp(r.path,"/api/",5)){error(fd,404,"Not found");return;}
    const bool login=r.post&&!strcmp(r.path,"/api/login");
    if(!login&&!auth_.authorized(key,key_)){error(fd,401,"Sign in with the web password or recovery code.");return;}
    if(content>=sizeof(r.body)||(!r.post&&content)){error(fd,413,"Body too large");return;}
    size_t have=used-headerBytes;
    if(have>content){error(fd,400,"Unexpected body");return;}
    memcpy(r.body,in+headerBytes,have);
    while(have<content){
      if(uint32_t(millis()-start)>3000u)return;
      if(!waitFd(fd,false,100))continue;
      int n=recv(fd,r.body+have,content-have,0);
      if(n<=0||memchr(r.body+have,0,size_t(n)))return;
      have+=size_t(n);
    }
    r.body[have]=0;
    if(login){
      if(content){error(fd,400,"Login requires an empty body.");return;}
      char token[33]{};
      const unsigned code=auth_.login(key,key_,millis(),token);
      forget(in,sizeof(in));
      if(code!=200){error(fd,code,code==429?"Wait two seconds before trying the password again.":"Incorrect password or recovery code.");return;}
      char response[64];const int n=snprintf(response,sizeof(response),"{\"session\":\"%s\"}",token);
      if(headers(fd,200,"application/json; charset=utf-8",size_t(n)))sendAll(fd,response,size_t(n));
      forget(token,sizeof(token));forget(response,sizeof(response));++requests_;return;
    }
    // Derive password verifiers on the network worker, not on the loop.
    // Plaintext is never forwarded to the loop task or written to NVS.
    if(r.post&&!strcmp(r.path,"/api/password")){
      const bool clear=!strcmp(r.body,"clear");
      const bool set=!strncmp(r.body,"set\n",4)&&makePassword(r.body+4,r.password);
      forget(r.body,sizeof(r.body));forget(in,sizeof(in));
      if(!clear&&!set){error(fd,400,"Password must be 12–64 printable ASCII characters, with no leading or trailing space.");return;}
      r.passwordAction=clear?PasswordAction::Clear:PasswordAction::Set;
    }
    if(!job(r)){error(fd,503,"Display busy; retry");return;}
    ++requests_;
    if(reply.stream&&reply.code==200){
      bool ok=headers(fd,200,"text/csv; charset=utf-8",0,false,true,reply.filename);
      const uint32_t started=millis();
      while(ok){
        if(uint32_t(millis()-started)>360000u){ok=false;break;}
        if(reply.length&&!chunk(fd,buffer,reply.length)){ok=false;break;}
        if(reply.done){ok=chunk(fd,"",0);break;}
        Request n{};n.job=Job::Next;
        // Each request is serviced AFTER display and logging. Never hold a
        // storage lock while waiting for TCP or a remote client.
        if(!job(n)||reply.code!=200){ok=false;break;}
      }
      if(!ok)++errors_;
      Request e{};e.job=Job::End;job(e);
    }else{
      if(!headers(fd,reply.code,"application/json; charset=utf-8",reply.length)||!sendAll(fd,buffer,reply.length))++errors_;
    }
  }
  void run(){
    int listener=-1;uint32_t bound=0;bool mdns=false;
    for(;;){
      uint32_t ip=link_.load(std::memory_order_acquire);
      if(ip!=bound||listener<0){
        listening_.store(false);
        if(listener>=0){close(listener);listener=-1;}
        if(mdns){MDNS.end();mdns=false;}
        bound=ip;
        if(!ip){vTaskDelay(pdMS_TO_TICKS(250)+1);continue;}
        listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
        if(listener<0){vTaskDelay(pdMS_TO_TICKS(1000)+1);continue;}
        sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons(80);addr.sin_addr.s_addr=ip;
        int yes=1;setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof(yes));
        if(!nonblock(listener)||bind(listener,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))<0||listen(listener,1)<0){
          close(listener);listener=-1;vTaskDelay(pdMS_TO_TICKS(1000)+1);continue;
        }
        mdns=MDNS.begin(host_);if(mdns)MDNS.addService("http","tcp",80);
        listening_.store(true);
      }
      if(!waitFd(listener,false,100)){vTaskDelay(1);continue;}
      int fd=accept(listener,nullptr,nullptr);
      if(fd>=0){if(nonblock(fd))client(fd);shutdown(fd,SHUT_RDWR);close(fd);}
      vTaskDelay(1);
    }
  }
  static void entry(void* self){static_cast<Server*>(self)->run();}
 public:
  Request request{};Reply reply{};char* buffer=nullptr;
  void identity(){
    const uint64_t mac=ESP.getEfuseMac();
    snprintf(host_,sizeof(host_),"pcstats-%012llx",(unsigned long long)(mac&0xffffffffffffULL));
    snprintf(key_,sizeof(key_),"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
  }
  const char* hostname()const{return host_;}const char* key()const{return key_;}
  bool passwordConfigured()const{return auth_.configured();}
  void setPassword(const PasswordRecord& p){auth_.replace(p);}
  bool ready()const{return listening_.load();}
  uint32_t requests()const{return requests_.load();}uint32_t errors()const{return errors_.load();}
  void link(uint32_t ip){
    link_.store(ip,std::memory_order_release);
    if(!ip||task_)return;
    uint32_t now=millis();if(attempted_&&uint32_t(now-attempted_)<10000u)return;attempted_=now?now:1;
    // Internal memory is reserved for DMA, Wi-Fi, TCP, and the task stack.
    // Do not jeopardize display startup or logging for an optional website.
    if(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)<40000||heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)<12000)return;
    if(!buffer)buffer=static_cast<char*>(heap_caps_malloc(BUFFER_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    if(buffer&&xTaskCreatePinnedToCore(entry,"pcstats-web",8192,this,1,&task_,0)!=pdPASS)task_=nullptr;
  }
#ifdef PCSTATS_WEB_TEST
  void testClient(int fd){if(nonblock(fd))client(fd);}
#endif
  bool pending()const{return mail_.load(std::memory_order_acquire)==Mail::Pending;}
  void complete(){mail_.store(Mail::Ready,std::memory_order_release);}
};
}
