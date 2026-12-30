#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>
#include "net_protocol.h"

struct NetSettingsV1 {
  uint32_t magic=0x3153544eu;
  uint8_t wifi=0;
  char ssid[33]{},password[65]{},ntp[64]{};
  pcstats_net::Options options{};
  bool valid()const{
    if(magic!=0x3153544eu||wifi>1||uint8_t(options.mode)>3||
       !memchr(ssid,0,sizeof(ssid))||!memchr(password,0,sizeof(password))||!memchr(ntp,0,sizeof(ntp))||
       !memchr(options.selected,0,sizeof(options.selected))||(options.selected[0]&&!pcstats_net::hexId(options.selected,32))||
       (wifi&&!ssid[0]))return false;
    for(const auto& r:options.record)if(!memchr(r,0,sizeof(r))||(r[0]&&!pcstats_net::hexId(r,32)))return false;
    return true;
  }
};
struct NetSettings : NetSettingsV1 {
  uint8_t autoUsb=1,preferUsb=1,remember=1,flashRecord=1;
  bool valid()const{return NetSettingsV1::valid()&&autoUsb<=1&&preferUsb<=1&&remember<=1&&flashRecord<=1;}
  void load(){
    Preferences p;if(!p.begin("pcstatsnet",true))return;
    NetSettings s{};
    if(p.getBytesLength("v2")==sizeof(s)&&p.getBytes("v2",&s,sizeof(s))==sizeof(s)&&s.valid())*this=s;
    else {
      NetSettingsV1 old{};
      if(p.getBytesLength("v1")==sizeof(old)&&p.getBytes("v1",&old,sizeof(old))==sizeof(old)&&old.valid()){
        static_cast<NetSettingsV1&>(*this)=old;
      }
    }
    p.end();if(!remember)options.selected[0]=0;
  }
  bool save()const{
    if(!valid())return false;
    Preferences p;if(!p.begin("pcstatsnet",false))return false;
    NetSettings copy=*this;if(!remember)copy.options.selected[0]=0;
    bool ok=p.putBytes("v2",&copy,sizeof(copy))==sizeof(copy);p.end();return ok;
  }
};

class NetWifi {
  WiFiUDP udp_;
  bool enabled_=false,joined_=false,scan_=false,connected_=false;
  uint32_t retry_=0,reconnect_=0,localIp_=0;
  uint8_t buf_[pcstats_net::MAX_PACKET+1]{};
 public:
  struct AccessPoint {char ssid[33]{};int32_t rssi=0;bool open=false;};
  AccessPoint aps[16]{};
  unsigned apCount=0;
  pcstats_net::Directory hosts;
  uint32_t malformed=0,oversized=0;
  void begin(const NetSettings& s){
    if(!s.wifi)return;
    enabled_=true;WiFi.persistent(false);WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(true);
    WiFi.begin(s.ssid,s.password[0]?s.password:nullptr);
    reconnect_=millis()+15000u;
  }
  void stop(){
    udp_.stop();WiFi.scanDelete();WiFi.disconnect(false,false);WiFi.mode(WIFI_OFF);
    enabled_=joined_=scan_=connected_=false;apCount=0;
  }
  bool enabled()const{return enabled_;}
  bool joined()const{return joined_;}
  bool scanning()const{return scan_;}
  void beginScan(){
    if(scan_)return;
    // Explicit user action; USB mode does not start a station autonomously.
    WiFi.persistent(false);WiFi.mode(WIFI_STA);apCount=0;
    int result=WiFi.scanNetworks(true,false);scan_=result>=0||result==WIFI_SCAN_RUNNING;
    if(!scan_&&!enabled_)WiFi.mode(WIFI_OFF);
  }
  bool serviceScan(){
    if(!scan_)return false;
    int count=WiFi.scanComplete();
    if(count==WIFI_SCAN_RUNNING)return false;
    scan_=false;apCount=0;
    if(count>=0)for(int i=0;i<count&&apCount<16;++i){
      String ssid=WiFi.SSID(i);if(!ssid.length()||ssid.length()>32)continue;
      bool printable=true;for(unsigned k=0;k<ssid.length();++k)if(uint8_t(ssid[k])<32||uint8_t(ssid[k])>126)printable=false;
      if(!printable)continue;
      bool open=WiFi.encryptionType(i)==WIFI_AUTH_OPEN;
      bool duplicate=false;for(unsigned a=0;a<apCount;++a)if(!strcmp(aps[a].ssid,ssid.c_str())&&aps[a].open==open){duplicate=true;break;}
      if(duplicate)continue;
      auto& a=aps[apCount++];strcpy(a.ssid,ssid.c_str());a.rssi=WiFi.RSSI(i);a.open=open;
    }
    WiFi.scanDelete();
    if(!enabled_)WiFi.mode(WIFI_OFF); // temporary setup scan only
    return true;
  }
  // Loop task only, bounded packets per pass. No blocking waits or callbacks
  // that can race with LVGL or SD.
  template<class Accept> void poll(const NetSettings& s,uint32_t now,Accept accept){
    if(!enabled_)return;
    const bool connected=WiFi.status()==WL_CONNECTED;
    if(!connected){
      if(joined_){udp_.stop();joined_=false;}
      connected_=false;
      if(!scan_&&int32_t(now-reconnect_)>=0){WiFi.reconnect();reconnect_=now+15000u;}
      return;
    }
    const uint32_t ip=uint32_t(WiFi.localIP());
    if(!connected_||ip!=localIp_){
      if(joined_)udp_.stop();
      connected_=true;joined_=false;localIp_=ip;retry_=now;
      if(s.ntp[0])configTime(0,0,s.ntp); // opt-in, nonblocking SNTP
    }
    if(!joined_&&int32_t(now-retry_)>=0){
      joined_=udp_.beginMulticast(IPAddress(239,255,77,77),47777)!=0;retry_=now+5000u;
    }
    if(!joined_)return;
    for(unsigned budget=0;budget<32;++budget){
      int n=udp_.parsePacket();if(n<=0)break;
      const uint32_t source=uint32_t(udp_.remoteIP());
      if(n>int(pcstats_net::MAX_PACKET)){
        // Drain this datagram, without allocating n bytes.
        while(udp_.available()>0){if(udp_.read(buf_,sizeof(buf_))<=0)break;}
        ++oversized;continue;
      }
      int got=udp_.read(buf_,size_t(n));
      pcstats_net::Frame f{};
      if(got!=n||!pcstats_net::decode(reinterpret_cast<const char*>(buf_),size_t(got),f)){++malformed;continue;}
      int i=hosts.receive(f,now,source);
      if(i>=0)accept(unsigned(i),f,now);
    }
  }
  uint64_t utc(const NetSettings& s)const{
    if(!s.ntp[0])return 0;
    timeval tv{};gettimeofday(&tv,nullptr);
    if(tv.tv_sec<1577836800LL||tv.tv_sec>=4102444800LL)return 0;
    return uint64_t(tv.tv_sec)*1000u+uint64_t(tv.tv_usec/1000);
  }
};
