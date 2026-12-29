#pragma once
#include "persistent_log.h"
#include "extra_telemetry.h"
namespace pcstats {
// A single queue is shared by both storage modes. Switching to fallback never
// discards unwritten samples. All timestamps are taken before entering it.
struct RecordingRow {
  uint32_t ms=0;
  uint64_t utc=0;
  pad_telemetry::Sample sample{};
  LogKind kind=LOG_SAMPLE;
  uint16_t detail=0;
};
struct RecordingClock {
  pcstats_ext::ClockSample anchor{};
  bool known=false;
  void receive(const pcstats_ext::ClockSample& c){anchor=c;known=true;}
  uint64_t at(uint32_t ms) const{
    uint32_t age=ms-anchor.received;
    return known&&age<=125000u?anchor.epochMs+age:0;
  }
};
class RecordingQueue {
 public:
  static constexpr unsigned CAPACITY=256, HIGH_WATER=224;
  static constexpr uint32_t INTERVAL_MS=60000;
 private:
  RecordingRow rows_[CAPACITY]{};
  unsigned head_=0,count_=0;
  uint32_t dropped_=0;
  bool drain_=false;
 public:
  unsigned count()const{return count_;}
  uint32_t dropped()const{return dropped_;}
  const RecordingRow& at(unsigned i)const{return rows_[(head_+i)%CAPACITY];}
  void requestFlush(){if(count_)drain_=true;}
  void push(const RecordingRow& row){
    const bool urgent=row.kind!=LOG_SAMPLE&&row.kind!=LOG_TIME_SYNC;
    if(count_==CAPACITY||(!urgent&&count_>=CAPACITY-8)){++dropped_;requestFlush();return;} // preserve staged flash records/chronology
    rows_[(head_+count_)%CAPACITY]=row;++count_;
    if(urgent||count_>=HIGH_WATER)requestFlush();
  }
  bool due(uint32_t now){
    if(count_&&uint32_t(now-at(0).ms)>=INTERVAL_MS)drain_=true;
    return count_&&drain_;
  }
  void consume(unsigned n){if(n>count_)n=count_;head_=(head_+n)%CAPACITY;count_-=n;if(!count_)drain_=false;}
};
// Converts a bounded queue prefix into existing v1 flash records. Clock
// anchors derive only from a valid received time; cable rows stay sparse
// (roughly 15s) so the 12h capacity at 1 Hz is preserved.
class FlashBatch {
  LogRecord records_[128]{};
  unsigned count_=0, offset_=0, rows_=0;
  uint32_t lastAnchor_=0,lastCable_=0;
  uint64_t lastUtc_=0;
  uint8_t lastCableValid_=0;
  bool haveAnchor_=false,haveCable_=false;
  void add(LogKind kind,uint32_t ms,uint16_t detail=0){
    auto& r=records_[count_++];r=LogRecord{};r.kind=kind;r.uptimeMs=ms;r.values[0]=detail;
  }
  void anchor(uint32_t ms,uint64_t utc){
    add(LOG_TIME_SYNC,ms);auto& r=records_[count_-1];
    for(unsigned i=0;i<4;++i)r.values[i]=uint16_t(utc>>(16*i));
    lastAnchor_=ms;lastUtc_=utc;haveAnchor_=true;
  }
 public:
  bool pending()const{return count_!=0;}
  void reset(){count_=offset_=rows_=0;haveAnchor_=haveCable_=false;lastCableValid_=0;}
  void stage(const RecordingQueue& q){
    if(pending())return;
    // At most three records per input. Leave room before each iteration.
    count_=offset_=rows_=0;
    while(rows_<q.count()&&count_+3<=128){
      const auto& row=q.at(rows_++);
      if(row.kind==LOG_BOOT){haveAnchor_=haveCable_=false;lastCableValid_=0;add(row.kind,row.ms,row.detail);continue;}
      if(row.kind==LOG_TIME_SYNC){if(row.utc)anchor(row.ms,row.utc);continue;}
      // After an SD error, the first unwritten row can already have a valid
      // UTC anchor even though the flash journal has not seen that anchor.
      if(row.utc&&(!haveAnchor_||uint32_t(row.ms-lastAnchor_)>125000u||
                    row.utc<lastUtc_))anchor(row.ms,row.utc);
      if(row.kind!=LOG_SAMPLE){add(row.kind,row.ms,row.detail);continue;}
      add(LOG_SAMPLE,row.ms);auto& r=records_[count_-1];r.valid=row.sample.valid&0x3fu;
      for(unsigned i=0;i<6;++i)r.values[i]=row.sample.values[i];
      const uint8_t valid=(row.sample.valid>>6)&3u;
      if(valid&&(!haveCable_||uint32_t(row.ms-lastCable_)>=15000u||valid!=lastCableValid_)){
        add(LOG_CABLE_SAMPLE,row.ms);auto& c=records_[count_-1];c.valid=valid;
        c.values[0]=row.sample.values[6];c.values[1]=row.sample.values[7];lastCable_=row.ms;haveCable_=true;
      }
      lastCableValid_=valid;
    }
  }
  bool pump(PersistentLog& log,RecordingQueue& queue){
    if(!pending())stage(queue);
    if(!count_){queue.consume(rows_);rows_=0;return true;}
    size_t n=log.appendBatch(records_+offset_,count_-offset_);offset_+=n;
    if(offset_!=count_)return false; // only retry the uncommitted suffix
    queue.consume(rows_);count_=offset_=rows_=0;return true;
  }
};
}
