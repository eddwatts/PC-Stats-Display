#include <cassert>
#include <string>
#include <cstdio>
#include "source_directory.h"
#include "net_recording.h"
using namespace pcstats_source;
static const char* A="0123456789abcdef0123456789abcdef";
static const char* B="22222222222222222222222222222222";
static const char* C="33333333333333333333333333333333";
static pcstats_net::Frame f(const char* id,const char* name,uint16_t t){
  pcstats_net::Frame x{};strcpy(x.id,id);strcpy(x.name,name);x.sample.valid=1;x.sample.values[0]=t;return x;
}
int main(){
  Directory d;NetRecorder r;pcstats_net::Options policy;policy.mode=pcstats_net::RecordMode::All;
  assert(r.begin(true,42));
  auto a=f(A,"PC1",500),aUsb=f(A,"PC1",510),b=f(B,"PC2",620),c=f(C,"PC3",730);
  pcstats_machine::Tag tag{};strcpy(tag.id,A);tag.connection=1;
  const uint64_t utc=1798502401000ULL;
  auto pump=[&](uint32_t now){
    for(unsigned i=0;i<d.count();++i){pcstats_net::Frame chosen{};uint32_t at;
      if(d.take(i,now,true,chosen,at))r.sample(i,chosen,at,policy.wanted(chosen.id,true),utc+now);
    }
    r.poll(d,policy,now,utc+now,false);
  };
  for(unsigned n=0;n<40;++n){
    uint32_t now=1000+n*1000;
    a.utc=aUsb.utc=b.utc=c.utc=utc+now;
    d.network(a,now);d.network(b,now);d.network(c,now);
    if(n<15||n>=25)d.usb(aUsb,tag,now);
    pump(now);pump(now+pcstats_source::USB_GRACE_MS+1);
    // Switch the screen selection while recording all: policy remains all.
    strcpy(policy.selected,n<10?A:B);
  }
  r.flush();for(unsigned i=0;i<30;++i)r.poll(d,policy,41000+i,utc+41000,false);
  assert(r.pending()==0&&r.writeFailures==0&&d.count()==3);
  char dir[80],file[100];
  auto read=[&](const char* id){assert(NetRecorder::path(id,dir,sizeof(dir)));
    snprintf(file,sizeof(file),"%s/day%05u.csv",dir,pcstats_daily::dayOf(utc));return SD.files[file];};
  auto aRows=read(A),bRows=read(B),cRows=read(C);
  auto count=[](const std::string& s,const std::string& needle){size_t p=0,n=0;while((p=s.find(needle,p))!=std::string::npos){++n;p+=needle.size();}return n;};
  assert(count(aRows,",sample,")==40&&count(bRows,",sample,")==40&&count(cRows,",sample,")==40);
  assert(aRows.find("51.0")!=std::string::npos&&aRows.find("50.0")!=std::string::npos);
  assert(aRows.find("62.0")==std::string::npos&&bRows.find("62.0")!=std::string::npos&&cRows.find("73.0")!=std::string::npos);
  assert(aRows.find("telemetry_lost")==std::string::npos); // Wi-Fi bridged the unplug gap
  puts("PASS recording 3 PCs, USB-preferred PC1, fallback and reconnect, no duplicate SD sample");
}
