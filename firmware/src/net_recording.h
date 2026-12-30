#pragma once
#include "net_protocol.h"
#include "sd_recording.h"
#include "cable_gap.h"
#include <esp_heap_caps.h>
#include <new>
// Independent queues with one shared writer and directory per PC. This
// preview never appends network data into the legacy anonymous USB journal.
class NetRecorder {
 public:
  static constexpr const char* ROOT="/pcstats-net-v1";
 private:
  struct Track {
    pcstats::RecordingQueue queue{};
    pcstats::RecordingClock clock{};
    pcstats::CableGap gap{};
    bool online=false,wanted=false,failed=false,haveSample=false;
    uint8_t faults=0;bool warning=false;
    uint32_t last=0,prunedDay=0,lastClock=0,lastSample=0;
  };
  Track* tracks_[pcstats_net::MAX_HOSTS]{};
  SdRecording writer_{};
  bool active_=false;uint32_t boot_=0,interval_=900,retention_=30;unsigned cursor_=0;
  Track* get(unsigned i){
    if(i>=pcstats_net::MAX_HOSTS)return nullptr;
    if(!tracks_[i]){
      void* m=heap_caps_malloc(sizeof(Track),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
      if(m)tracks_[i]=new(m) Track{};
      else ++allocationFailures;
    }return tracks_[i];
  }
  void event(Track& t,pcstats::LogKind kind,uint32_t now,uint64_t utc,uint16_t detail=0){
    t.queue.push({now,utc,{},kind,detail});
  }
 public:
  uint32_t allocationFailures=0,writeFailures=0;
  static bool path(const char* id,char* out,size_t len){
    if(!pcstats_net::hexId(id,32))return false;
    const int n=snprintf(out,len,"%s/%s",ROOT,id);return n>0&&size_t(n)<len;
  }
  bool begin(bool mounted,uint32_t boot){
    boot_=boot;active_=mounted&&(SD.exists(ROOT)||SD.mkdir(ROOT));return active_;
  }
  bool active()const{return active_;}
  void configure(uint32_t seconds,uint32_t days){
    interval_=seconds*1000u-100u;
    if(days!=retention_){retention_=days;writer_.retention(days);for(auto* t:tracks_)if(t)t->prunedDay=0;}
  }
  void sample(unsigned i,const pcstats_net::Frame& f,uint32_t now,bool wanted,uint64_t deviceUtc){
    if(!active_||i>=pcstats_net::MAX_HOSTS)return;
    Track* t=tracks_[i];if(!wanted&&!t)return;
    if(!t)t=get(i);
    if(!t||t->failed)return;
    if(!wanted){if(t->wanted)t->queue.requestFlush();t->wanted=false;t->online=false;return;}
    const bool newRecording=!t->wanted;
    // Sender clock for samples; independent device NTP only for safe retention
    // and as a fallback timestamp when the sender clock is absent.
    if(f.utc)t->clock.receive({f.utc,now});
    const uint64_t utc=f.utc?f.utc:(deviceUtc?deviceUtc:t->clock.at(now));
    if(newRecording){event(*t,pcstats::LOG_BOOT,now,utc);t->faults=0;t->gap=pcstats::CableGap{};t->warning=false;}
    else if(!t->online)event(*t,pcstats::LOG_TELEMETRY_RESUMED,now,utc);
    if(f.utc&&(!t->lastClock||uint32_t(now-t->lastClock)>=60000)){event(*t,pcstats::LOG_TIME_SYNC,now,utc);t->lastClock=now;}
    uint8_t faults=uint8_t(f.faults&~t->faults);
    if(faults)event(*t,pcstats::LOG_CABLE_FAULT,now,utc,faults);
    if(f.faults!=t->faults)t->queue.requestFlush();
    t->faults=f.faults;
    t->gap.update(f.sample,true,now);
    if(t->gap.warning()&&!t->warning)event(*t,pcstats::LOG_CABLE_GAP,now,utc,t->gap.gap());
    if(t->gap.warning()!=t->warning)t->queue.requestFlush();
    t->warning=t->gap.warning();
    t->wanted=t->online=true;t->last=now;
    if(!t->haveSample||newRecording||faults||uint32_t(now-t->lastSample)>=interval_){
      t->queue.push({now,utc,f.sample,pcstats::LOG_SAMPLE,0});t->lastSample=now;t->haveSample=true;
    }
  }
  template<class Directory> void poll(const Directory& hosts,const pcstats_net::Options& options,uint32_t now,uint64_t utc,bool allowPrune){
    if(!active_)return;
    for(unsigned i=0;i<hosts.count();++i){
      auto* t=tracks_[i];if(!t||t->failed)continue;
      if(!options.wanted(hosts.at(i).frame.id,true)){
        if(t->wanted)t->queue.requestFlush();
        t->wanted=t->online=false;continue;
      }
      if(t->wanted&&t->online&&uint32_t(now-t->last)>=pcstats_net::LOST_MS){
        event(*t,pcstats::LOG_TELEMETRY_LOST,now,utc?utc:t->clock.at(now));
        t->online=false;
      }
    }
    // Only one bounded SD append or prune operation per loop, round-robin.
    for(unsigned n=0;n<hosts.count();++n){
      unsigned i=cursor_++%hosts.count();auto* t=tracks_[i];if(!t||t->failed)continue;
      const uint32_t today=pcstats_daily::dayOf(utc);
      bool write=t->queue.due(now);
      bool prune=allowPrune&&today&&today!=t->prunedDay;
      if(!write&&!prune)continue;
      char dir[80];if(!path(hosts.at(i).frame.id,dir,sizeof(dir))||!writer_.useDirectory(dir,boot_,true)){
        t->failed=true;++writeFailures;return;
      }
      // Machine metadata contains no credentials and never influences paths.
      char fn[100];snprintf(fn,sizeof(fn),"%s/machine.json",dir);
      if(!SD.exists(fn)&&hosts.at(i).frame.name[0]&&strcmp(hosts.at(i).frame.name,"USB-PC")){
        File f=SD.open(fn,FILE_WRITE);if(f){char json[120];int len=snprintf(json,sizeof(json),"{\"id\":\"%s\",\"name\":\"%s\"}\n",hosts.at(i).frame.id,hosts.at(i).frame.name);
          if(len>0&&size_t(len)<sizeof(json))f.write(reinterpret_cast<const uint8_t*>(json),size_t(len));
          f.close();}
      }
      writer_.today(today);
      if(write){if(!writer_.append(t->queue)){t->failed=true;++writeFailures;}return;}
      if(prune){if(!writer_.pruneOne()){t->failed=true;++writeFailures;}else if(!writer_.pruning())t->prunedDay=today;return;}
    }
  }
  void flush(int index=-1){for(unsigned i=0;i<pcstats_net::MAX_HOSTS;++i)if(tracks_[i]&&(index<0||int(i)==index))tracks_[i]->queue.requestFlush();}
  unsigned pending(int index=-1)const{unsigned n=0;for(unsigned i=0;i<pcstats_net::MAX_HOSTS;++i)if(tracks_[i]&&(index<0||int(i)==index))n+=tracks_[i]->queue.count();return n;}
  bool highWater()const{for(auto* t:tracks_)if(t&&t->queue.count()>160)return true;return false;}
  uint32_t dropped()const{uint32_t n=0;for(auto* t:tracks_)if(t)n+=t->queue.dropped();return n;}
  bool failed(unsigned i)const{return i<pcstats_net::MAX_HOSTS&&tracks_[i]&&tracks_[i]->failed;}
  void newRun(unsigned i,uint32_t now,uint64_t utc){if(i<pcstats_net::MAX_HOSTS&&tracks_[i]&&!tracks_[i]->failed)event(*tracks_[i],pcstats::LOG_NEW_RUN,now,utc);}
};
