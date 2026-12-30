#pragma once
#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include "daily_recording.h"

// Called on the Arduino loop only. The resistive touch controller shares this
// SPI host, so all File handles are local and closed before returning.
class SdRecording {
  char dir_[80]="/pcstats-display-v2";
  bool mounted_=false;
  uint32_t boot_=0,today_=0,retention_=pcstats_daily::RETENTION;
  bool prune_=false,limited_=false;
  uint32_t dropped_=0;
  uint8_t writeBuffer_[4096]{};
  void path(uint32_t day,char* out,size_t cap)const{snprintf(out,cap,"%s/day%05lu.csv",dir_,(unsigned long)day);}
  bool header(File& f)const{
    char hdr[sizeof(pcstats_daily::HEADER)-1];
    return f&&!f.isDirectory()&&f.size()>=sizeof(hdr)&&f.seek(0)&&
      f.read(reinterpret_cast<uint8_t*>(hdr),sizeof(hdr))==sizeof(hdr)&&!memcmp(hdr,pcstats_daily::HEADER,sizeof(hdr));
  }
 public:
  bool begin(SPIClass& spi,int cs,uint32_t boot){
    boot_=boot;
    if(!SD.begin(cs,spi,10000000u)||SD.cardType()==CARD_NONE)return false;
    if(!SD.exists(dir_)&&!SD.mkdir(dir_))return false;
    File dir=SD.open(dir_,FILE_READ);
    mounted_=dir&&dir.isDirectory();dir.close();return mounted_;
  }
  // Reuse the already mounted SD bus, without reinitializing shared touch SPI.
  bool useDirectory(const char* path,uint32_t boot,bool create){
    if(!path||strlen(path)>=sizeof(dir_))return false;
    if(strcmp(dir_,path)){strcpy(dir_,path);today_=0;prune_=false;limited_=false;}
    boot_=boot;mounted_=false;
    if(!SD.exists(dir_)){if(!create||!SD.mkdir(dir_))return false;}
    File dir=SD.open(dir_,FILE_READ);mounted_=dir&&dir.isDirectory();dir.close();
    return mounted_;
  }
  bool mounted()const{return mounted_;}
  bool pruning()const{return prune_;}
  bool limited()const{return limited_;}
  uint32_t dropped()const{return dropped_;}
  void retention(uint32_t days){if(days>=1&&days<=30&&days!=retention_){retention_=days;prune_=true;}}
  void today(uint32_t d){if(d!=today_){today_=d;prune_=true;}}
  // Bounded automatic retention: one deletion of a recognised, header-valid
  // old day per loop. Never format and never touch EmojiPad or foreign files.
  bool pruneOne(){
    if(!mounted_||!prune_||!today_)return true;
    File dir=SD.open(dir_,FILE_READ);if(!dir||!dir.isDirectory()){dir.close();return false;}
    uint32_t day=UINT32_MAX;
    for(File f=dir.openNextFile();f;f=dir.openNextFile()){
      uint32_t d;
      if(!f.isDirectory()&&pcstats_daily::parseName(f.name(),d)&&pcstats_daily::expired(d,today_,retention_)&&header(f)){
        day=d;f.close();break;
      }
      f.close();
    }
    dir.close();
    if(day==UINT32_MAX){prune_=false;return true;}
    char name[100];path(day,name,sizeof(name));return SD.remove(name);
  }
  // Return false on media failure without consuming any unwritten queue
  // rows; the coordinator will persist them in the flash fallback.
  bool append(pcstats::RecordingQueue& q){
    if(!mounted_||!q.count())return mounted_;
    const uint32_t day=pcstats_daily::dayOf(q.at(0).utc);
    if(pcstats_daily::expired(day,today_,retention_)){q.consume(1);return true;}
    char name[100];path(day,name,sizeof(name));bool exists=SD.exists(name);size_t stored=0;
    if(exists){
      File f=SD.open(name,FILE_READ);bool ok=header(f);
      if(ok){stored=f.size();ok=f.seek(stored-1)&&f.read()=='\n';}
      f.close();if(!ok)return false;
    }
    size_t used=0;unsigned rows=0;
    if(!exists){used=sizeof(pcstats_daily::HEADER)-1;memcpy(writeBuffer_,pcstats_daily::HEADER,used);}
    while(rows<q.count()&&rows<64){
      const auto& r=q.at(rows);if(pcstats_daily::dayOf(r.utc)!=day)break;
      char line[pcstats_daily::LINE];size_t n=pcstats_daily::format(r,boot_,line,sizeof(line));
      if(!n)return false;
      // Preserve a bounded unsynchronised/archive file and switch to the
      // flash fallback rather than silently discarding new readings.
      if(stored+used+n>pcstats_daily::MAX_BYTES){limited_=true;if(!rows)return false;break;}
      if(used+n>sizeof(writeBuffer_))break;
      memcpy(writeBuffer_+used,line,n);used+=n;++rows;
    }
    if(!rows)return false;
    File f=SD.open(name,FILE_APPEND);if(!f)return false;
    bool ok=f.write(writeBuffer_,used)==used;f.flush();f.close();
    if(!ok)return false;
    q.consume(rows);return true;
  }
  bool list(uint32_t* days,size_t cap,size_t& count){
    count=0;if(!mounted_)return false;
    File dir=SD.open(dir_,FILE_READ);if(!dir||!dir.isDirectory()){dir.close();return false;}
    for(File f=dir.openNextFile();f;f=dir.openNextFile()){
      uint32_t d;if(!f.isDirectory()&&pcstats_daily::parseName(f.name(),d)&&header(f)){
        if(count>=cap){f.close();dir.close();return false;}days[count++]=d;
      }
      f.close();
    }
    dir.close();
    // newest first; unsynced last
    for(size_t i=1;i<count;++i){uint32_t d=days[i];size_t j=i;while(j&&days[j-1]<d){days[j]=days[j-1];--j;}days[j]=d;}
    return true;
  }
  bool size(uint32_t day,uint32_t& bytes){
    bytes=0;if(!mounted_||!pcstats_daily::validDay(day))return false;
    char name[100];path(day,name,sizeof(name));
    File f=SD.open(name,FILE_READ);bool ok=header(f)&&f.size()<=pcstats_daily::MAX_BYTES;
    if(ok){bytes=f.size();ok=f.seek(bytes-1)&&f.read()=='\n';}
    f.close();return ok;
  }
  bool read(uint32_t day,uint32_t pos,uint8_t* out,size_t len,uint32_t snapshot){
    if(!mounted_||!len||len>4096||pos>snapshot||len>snapshot-pos)return false;
    char name[100];path(day,name,sizeof(name));
    File f=SD.open(name,FILE_READ);
    bool ok=f&&!f.isDirectory()&&f.size()>=snapshot&&f.seek(pos)&&f.read(out,len)==len;
    f.close();return ok;
  }
};
