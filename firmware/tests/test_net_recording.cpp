#include <cassert>
#include <string>
#include "net_recording.h"
using namespace pcstats_net;
int main(){
 Directory hosts;Options options;options.mode=RecordMode::All;
 Frame a{},b{};strcpy(a.id,"0123456789abcdef0123456789abcdef");strcpy(b.id,"22222222222222222222222222222222");
 strcpy(a.session,"0123456789abcdef");strcpy(b.session,a.session);strcpy(a.name,"A");strcpy(b.name,"B");
 a.sample.valid=1;a.sample.values[0]=421;b.sample.valid=1;b.sample.values[0]=654;
 a.utc=b.utc=1798502401000ULL;
 NetRecorder rec;assert(!rec.begin(false,123));rec.sample(0,a,0,true,a.utc);assert(!rec.pending());
 assert(rec.begin(true,123));
 for(unsigned n=0;n<31;++n){
   a.seq=b.seq=n;a.utc=b.utc=1798502401000ULL+n*2000u;
   uint32_t now=n*2000;
   assert(hosts.receive(a,now,1)==0&&hosts.receive(b,now,2)==1);
   rec.sample(0,a,now,true,a.utc);rec.sample(1,b,now,true,b.utc);
   rec.poll(hosts,options,now,a.utc,false);
 }
 // force loss when A and B go quiet; immediate flush independent of batching
 for(unsigned n=0;n<10;++n)rec.poll(hosts,options,66000+n,a.utc+6000,false);
 assert(rec.pending()==0&&rec.writeFailures==0);
 char pa[80],pb[80];assert(NetRecorder::path(a.id,pa,sizeof(pa))&&NetRecorder::path(b.id,pb,sizeof(pb)));
 char file[100];snprintf(file,sizeof(file),"%s/day%05u.csv",pa,pcstats_daily::dayOf(a.utc));auto dataA=SD.files[file];
 snprintf(file,sizeof(file),"%s/day%05u.csv",pb,pcstats_daily::dayOf(b.utc));auto dataB=SD.files[file];
 assert(dataA.find("42.1")!=std::string::npos&&dataA.find("65.4")==std::string::npos);
 assert(dataB.find("65.4")!=std::string::npos&&dataB.find("42.1")==std::string::npos);
 assert(dataA.find("telemetry_lost")!=std::string::npos&&dataB.find("telemetry_lost")!=std::string::npos);
 assert(!NetRecorder::path("../etc",file,sizeof(file)));
 // Config selection changes cannot redirect a queued record to the other machine.
 options.mode=RecordMode::Displayed;strcpy(options.selected,a.id);
 a.seq++;b.seq++;hosts.receive(a,67000,1);hosts.receive(b,67000,2);
 rec.sample(0,a,67000,options.wanted(a.id,true),a.utc);
 rec.sample(1,b,67000,options.wanted(b.id,true),b.utc);
 for(unsigned n=0;n<10;++n)rec.poll(hosts,options,67000+n,a.utc,false);
 assert(rec.pending()==0);
 // Configurable sampling is separate from the 60s flush and six-second loss.
 NetRecorder slower;assert(slower.begin(true,124));slower.configure(5,14);
 Directory three;Frame c=a;strcpy(c.id,"33333333333333333333333333333333");strcpy(c.name,"C");
 options.mode=RecordMode::All;
 for(unsigned i=0;i<=10;++i){c.seq=i;c.utc=1798502401000ULL+i*1000u;assert(three.receive(c,i*1000u,3)==0);slower.sample(0,c,i*1000u,true,c.utc);slower.poll(three,options,i*1000u,c.utc,false);}
 for(unsigned i=0;i<10;++i)slower.poll(three,options,16000u+i,c.utc+6000u,false);
 assert(!slower.pending());
 char pc[80];assert(NetRecorder::path(c.id,pc,sizeof(pc)));
 snprintf(file,sizeof(file),"%s/day%05u.csv",pc,pcstats_daily::dayOf(c.utc));
 const auto& data=SD.files[file];size_t samples=0,pos=0;
 while((pos=data.find(",sample,",pos))!=std::string::npos){++samples;pos+=8;}
 assert(samples==3&&data.find("telemetry_lost")!=std::string::npos);
 assert(pcstats_daily::expired(20000,20014,14)&&!pcstats_daily::expired(20000,20013,14));
}
