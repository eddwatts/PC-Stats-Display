#pragma once
#include "recording_buffer.h"
namespace pcstats_daily {
constexpr char HEADER[]="segment,boot,uptime_ms,utc_epoch_ms,cpu_temp_c,cpu_load_pct,gpu_temp_c,gpu_load_pct,ram_pct,vram_pct,gpu_cable_a_c,gpu_cable_b_c,event,event_value\r\n";
constexpr uint32_t FIRST_DAY=18262,LAST_DAY=47482,MAX_BYTES=16u*1024u*1024u,RETENTION=30;
constexpr size_t LINE=224;
inline bool validDay(uint32_t d){return d==0||(d>=FIRST_DAY&&d<=LAST_DAY);}
inline uint32_t dayOf(uint64_t utc){uint64_t d=utc/86400000ULL;return d>=FIRST_DAY&&d<=LAST_DAY?uint32_t(d):0;}
inline bool expired(uint32_t d,uint32_t today,uint32_t retention=RETENTION){return d&&validDay(d)&&today&&validDay(today)&&today>=d&&today-d>=retention;}
inline bool parseName(const char* name,uint32_t& day){
  if(!name)return false;
  const char* slash=strrchr(name,'/');name=slash?slash+1:name;
  if(strlen(name)!=12||strncmp(name,"day",3)||strcmp(name+8,".csv"))return false;
  uint32_t d=0;for(unsigned i=3;i<8;++i){if(name[i]<'0'||name[i]>'9')return false;d=d*10+unsigned(name[i]-'0');}
  if(!validDay(d))return false;
  day=d;return true;
}
inline bool leap(unsigned y){return y%4==0&&(y%100!=0||y%400==0);}
inline unsigned daysIn(unsigned y,unsigned m){const unsigned n[]={31,28,31,30,31,30,31,31,30,31,30,31};return n[m-1]+(m==2&&leap(y));}
inline bool parseDate(const char* s,uint32_t& day){
  if(!strcmp(s,"unsynced")){day=0;return true;}
  if(strlen(s)!=10||s[4]!='-'||s[7]!='-')return false;
  for(unsigned i=0;i<10;++i)if(i!=4&&i!=7&&(s[i]<'0'||s[i]>'9'))return false;
  unsigned y=0;for(unsigned i=0;i<4;++i)y=y*10+unsigned(s[i]-'0');
  unsigned m=unsigned(s[5]-'0')*10+unsigned(s[6]-'0'),d=unsigned(s[8]-'0')*10+unsigned(s[9]-'0');
  if(y<2020||y>2100||m<1||m>12||d<1||d>daysIn(y,m))return false;
  uint32_t n=0;for(unsigned yy=1970;yy<y;++yy)n+=365+leap(yy);
  for(unsigned mm=1;mm<m;++mm)n+=daysIn(y,mm);
  n+=d-1;if(!validDay(n))return false;day=n;return true;
}
inline void date(uint32_t day,char* out,size_t cap){
  if(day==0){snprintf(out,cap,"unsynced");return;}
  unsigned y=1970,m=1;
  while(day>=365u+unsigned(leap(y))){day-=365u+unsigned(leap(y));++y;}
  while(day>=daysIn(y,m)){day-=daysIn(y,m);++m;}
  snprintf(out,cap,"%04u-%02u-%02u",y,m,unsigned(day+1));
}
inline const char* event(pcstats::LogKind kind){
  using namespace pcstats;
  switch(kind){
    case LOG_SAMPLE:return "sample";case LOG_BOOT:return "boot";case LOG_NEW_RUN:return "new_run";
    case LOG_TELEMETRY_LOST:return "telemetry_lost";case LOG_TELEMETRY_RESUMED:return "telemetry_resumed";
    case LOG_TIME_SYNC:return "time_sync";case LOG_CABLE_FAULT:return "cable_fault";case LOG_CABLE_GAP:return "cable_gap_warning";
    default:return nullptr;
  }
}
inline size_t format(const pcstats::RecordingRow& r,uint32_t boot,char* out,size_t cap){
  const char* type=event(r.kind);if(!type||cap<LINE)return 0;
  uint32_t day=dayOf(r.utc);
  int w=snprintf(out,cap,"%lu,%08lX,%lu,",(unsigned long)day,(unsigned long)boot,(unsigned long)r.ms);
  if(w<0||size_t(w)>=cap)return 0;
  size_t n=w;
  if(day){w=snprintf(out+n,cap-n,"%llu",(unsigned long long)r.utc);if(w<0||size_t(w)>=cap-n)return 0;n+=w;}
  for(unsigned i=0;i<8;++i){
    unsigned v=r.sample.values[i];
    w=(r.kind==pcstats::LOG_SAMPLE&&(r.sample.valid&(1u<<i)))?
      snprintf(out+n,cap-n,",%u.%u",v/10,v%10):snprintf(out+n,cap-n,",");
    if(w<0||size_t(w)>=cap-n)return 0;
    n+=w;
  }
  w=snprintf(out+n,cap-n,",%s,%u\r\n",type,unsigned(r.detail));
  return w>=0&&size_t(w)<cap-n?n+size_t(w):0;
}
// Export terminator is not written on SD; its value is the streamed byte count.
inline size_t end(uint32_t day,uint32_t bytes,char* out,size_t cap){
  int n=snprintf(out,cap,"%lu,00000000,0,,,,,,,,,,export_end,%lu\r\n",(unsigned long)day,(unsigned long)bytes);
  return n>0&&size_t(n)<cap?size_t(n):0;
}
}
