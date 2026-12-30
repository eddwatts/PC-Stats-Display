#include <cassert>
#include <cstdio>
#include <string>
#include <vector>
#include <map>
#include "flash_owner.h"
#include "recording_buffer.h"
#include "cable_gap.h"
static uint32_t fakeNow=1000;
static uint32_t millis(){return fakeNow;}
static void delay(unsigned){}
struct MockPartition:pcstats::LogFlashRegion{
  std::vector<uint8_t> v=std::vector<uint8_t>(4*pcstats::LOG_SECTOR_BYTES,0xff);
  bool begin(){return true;}
  size_t bytes()const override{return v.size();}
  bool read(size_t off,void* dst,size_t n)override{if(off+n>v.size())return false;memcpy(dst,v.data()+off,n);return true;}
  bool write(size_t off,const void* src,size_t n)override{
    if(off+n>v.size())return false;
    auto* b=static_cast<const uint8_t*>(src);
    for(size_t i=0;i<n;++i){if((v[off+i]&b[i])!=b[i])return false;v[off+i]&=b[i];}return true;
  }
  bool eraseSector(size_t i)override{
    if((i+1)*pcstats::LOG_SECTOR_BYTES>v.size())return false;
    memset(v.data()+i*pcstats::LOG_SECTOR_BYTES,0xff,pcstats::LOG_SECTOR_BYTES);return true;
  }
};
struct Preferences{
  static inline std::map<std::string,std::vector<uint8_t>> values;
  static inline bool fail=false;
  bool begin(const char*,bool){return true;}void end(){}
  size_t getBytesLength(const char* k){return values.count(k)?values[k].size():0;}
  size_t getBytes(const char* k,void* out,size_t n){if(getBytesLength(k)!=n)return 0;memcpy(out,values[k].data(),n);return n;}
  size_t putBytes(const char* k,const void* p,size_t n){if(fail)return 0;auto* b=static_cast<const uint8_t*>(p);values[k]={b,b+n};return n;}
  bool isKey(const char* k){return values.count(k);}
  bool remove(const char* k){return values.erase(k)>0;}
};
static MockPartition logPartition;
static pcstats::PersistentLog flashLog;
static pcstats::RecordingQueue recordingQueue;
static pcstats::FlashBatch flashBatch;
static pcstats::RecordingClock recordingClock;
static bool sdAvailable=false,logHealthy=false,modeRestart=false,flashBootWritten=false;
static uint32_t nextLogRetryMs=0;
static uint16_t bootReason=1;
enum class ExportState{Idle,Preparing};static ExportState exportState=ExportState::Idle;
static struct Settings{bool flashRecord=true;}netSettings;
static bool webTransferActive=false;
static struct Config{uint8_t interval=1;}webConfig;
static struct Clock {uint64_t utc(const Settings&)const{return 0;}}network;
#include "flash_recording.inc"
static const char* A="0123456789abcdef0123456789abcdef";
static const char* B="22222222222222222222222222222222";
static pcstats_net::Frame frame(const char* id,uint16_t t){
  pcstats_net::Frame f{};strcpy(f.id,id);f.sample.valid=1;f.sample.values[0]=t;
  f.utc=1798502401000ULL;return f;
}
int main(){
  inspectFlash();assert(flashBlank&&!flashBound());
  assert(bindFlash(A,false,1000)&&flashAllows(A)&&!flashAllows(B));
  auto a=frame(A,500),b=frame(B,600);sampleFlash(a,1000);
  unsigned n=recordingQueue.count();sampleFlash(b,1001);assert(recordingQueue.count()==n);
  recordingQueue.requestFlush();pollFlash(1001);assert(!recordingQueue.count());
  assert(!bindFlash(B,false)&&flashAllows(A));
  webTransferActive=true;assert(!bindFlash(B,true));webTransferActive=false;
  fakeNow=2000;auto gen=flashLog.generation();assert(bindFlash(B,true,2000));
  assert(flashLog.generation()==gen+1&&flashAllows(B)&&!flashAllows(A));
  n=recordingQueue.count();sampleFlash(a,2000);assert(recordingQueue.count()==n);
  sampleFlash(b,2000);assert(recordingQueue.count()>n);
  recordingQueue.requestFlush();serviceFlash(2001);
  Preferences::fail=true;fakeNow=3000;assert(!bindFlash(A,true));assert(!flashBound());
  n=recordingQueue.count();sampleFlash(a,3000);sampleFlash(b,3000);assert(recordingQueue.count()==n);
  Preferences::fail=false;
  // The previous NVS owner record cannot authorize the new generation on boot.
  flashOwner={};inspectFlash();assert(!flashBound()&&!flashBlank);
  // A legacy nonblank journal is exportable but cannot be automatically bound.
  Preferences::values.clear();flashOwner={};flashLog={};logPartition=MockPartition{};
  assert(flashLog.begin(logPartition)&&flashLog.event(pcstats::LOG_BOOT,0,1));flashLog={};
  inspectFlash();assert(flashLog.ready()&&!flashBlank&&!flashBound()&&!bindFlash(A,false));
  puts("PASS flash recorder: blank bind, owner-only queue, explicit rebind, NVS failure lock, legacy preservation");
}
