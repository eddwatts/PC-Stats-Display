#include "sd_recording.h"
#include "display_state.h"
#include <cassert>
#include <string>
#include <vector>
using namespace pcstats;
struct Flash : LogFlashRegion {
  std::vector<uint8_t> bytes_; size_t writes=0,erases=0; int cut=-1;
  Flash():bytes_(4*LOG_SECTOR_BYTES,0xff){}
  size_t bytes()const override{return bytes_.size();}
  bool read(size_t p,void* dst,size_t n)override{if(p+n>bytes())return false;memcpy(dst,bytes_.data()+p,n);return true;}
  bool write(size_t p,const void* src,size_t n)override{
    if(p+n>bytes())return false;
    ++writes;size_t k=cut<0?n:std::min(n,size_t(cut));cut=-1;
    for(size_t i=0;i<k;++i){uint8_t v=static_cast<const uint8_t*>(src)[i];if((bytes_[p+i]&v)!=v)return false;bytes_[p+i]&=v;}
    return k==n;
  }
  bool eraseSector(size_t i)override{if((i+1)*LOG_SECTOR_BYTES>bytes())return false;memset(bytes_.data()+i*LOG_SECTOR_BYTES,255,LOG_SECTOR_BYTES);++erases;return true;}
};
static RecordingRow sample(uint32_t ms,uint64_t utc=0){
  pad_telemetry::Sample s{};s.valid=255;for(auto& v:s.values)v=523;
  return {ms,utc,s,LOG_SAMPLE,0};
}
static unsigned countSamples(PersistentLog& log){
  std::vector<LogRecord> records(4*LOG_RECORDS_PER_SECTOR);
  PersistentSnapshot snap;snap.attach(records.data(),records.size());assert(snap.begin(log));
  while(snap.loading())snap.pump(1);
  assert(snap.ready());
  unsigned count=0;uint32_t boot=0;
  for(size_t i=1;i<=snap.rowCount();++i){
    char line[PersistentSnapshot::MAX_LINE];size_t n=snap.formatLine(i,boot,line,sizeof(line));
    if(std::string(line,n).find(",sample,")!=std::string::npos)++count;
  }
  return count;
}
int main(){
  RecordingQueue q;Flash f;PersistentLog journal;
  assert(!journal.begin(f,false)&&f.writes==0&&f.erases==0);
  assert(journal.begin(f));FlashBatch batch;
  for(unsigned i=0;i<30;++i)q.push(sample(i*2000));
  assert(!q.due(59999)&&q.due(60000));
  size_t writes=f.writes;assert(batch.pump(journal,q));assert(q.count()==0&&f.writes==writes+1);
  assert(countSamples(journal)==30);
  q.push(sample(61000));q.push({67000,0,{},LOG_TELEMETRY_LOST,0});
  assert(q.due(67000));assert(batch.pump(journal,q));assert(countSamples(journal)==31);
  for(unsigned i=0;i<10;++i)q.push(sample(70000+i*1000));
  // Some complete records and a torn record: retry only uncommitted suffix.
  f.cut=2*sizeof(LogRecord)+3;
  assert(!batch.pump(journal,q));assert(q.count()==10);
  assert(journal.recover());assert(batch.pump(journal,q));assert(!q.count());
  PersistentLog restored;assert(restored.begin(f));assert(countSamples(restored)==41);
  for(unsigned i=0;i<256;++i)q.push(sample(i));
  assert(q.count()==248&&q.dropped()==8&&q.due(0));
  q.push({300,0,{},LOG_CABLE_FAULT,1});assert(q.count()==249);
  q.consume(q.count());assert(!q.due(100000));
  SPIClass spi;SD.present=false;SdRecording absent;assert(!absent.begin(spi,10,1));
  SD.present=true;SdRecording sd;assert(sd.begin(spi,10,0xABC));
  uint32_t day;assert(pcstats_daily::parseDate("2024-02-29",day));char date[16];pcstats_daily::date(day,date,sizeof(date));
  assert(std::string(date)=="2024-02-29");assert(!pcstats_daily::parseDate("2023-02-29",day));
  assert(pcstats_daily::parseDate("2026-12-29",day));
  const uint64_t utc=uint64_t(day)*86400000;
  sd.today(day);
  for(unsigned i=0;i<30;++i)q.push(sample(1000+i*2000,utc+1000+i*2000));
  assert(!q.due(60999));assert(q.due(61000));
  auto before=fakeSdWrites;while(q.count())assert(sd.append(q));assert(fakeSdWrites==before+1&&fakeSdWrites==fakeSdFlushes);
  q.push(sample(62000,utc+62000));q.push({68000,utc+68000,{},LOG_TELEMETRY_LOST,0});
  assert(q.due(68000));while(q.count())assert(sd.append(q));
  uint32_t size;assert(sd.size(day,size));std::vector<uint8_t> copy(size);assert(sd.read(day,0,copy.data(),copy.size(),size));
  std::string csv(copy.begin(),copy.end());assert(csv.find(",telemetry_lost,0\r\n")!=std::string::npos);
  char marker[256];assert(pcstats_daily::end(day,size,marker,sizeof(marker)));assert(std::count(marker,marker+strlen(marker),',')==13);
  q.push(sample(70000,utc+86399999));q.push(sample(71000,utc+86400000));q.requestFlush();
  assert(sd.append(q)&&q.count()==1);assert(sd.append(q)&&!q.count());
  uint32_t days[64];size_t n=0;assert(sd.list(days,64,n)&&n==2&&days[0]==day+1&&days[1]==day);
  char path[48];snprintf(path,sizeof(path),"/pcstats-display-v2/day%05u.csv",day-30);
  SD.files[path]=pcstats_daily::HEADER;SD.files["/pcstats-display-v2/other.csv"]="untouched";
  SD.files["/pcstats-display-v2/day00000.csv"]=pcstats_daily::HEADER;
  assert(sd.pruneOne()&&!SD.exists(path));assert(sd.pruneOne()&&SD.exists("/pcstats-display-v2/other.csv")&&SD.exists("/pcstats-display-v2/day00000.csv"));
  SD.fail=true;q.push(sample(72000,utc+86401000));assert(!sd.append(q)&&q.count()==1);
  // The same queue can flush to flash without dropping the unwritten sample.
  assert(batch.pump(restored,q));assert(!q.count()&&countSamples(restored)==42);
  puts("60s batching, urgent writes, torn-write recovery, SD dates/retention and flash fallback passed");
}
