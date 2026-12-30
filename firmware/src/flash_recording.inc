// The legacy journal has no PC identity. Keep it readable, but never append
// a remote or direct stream until its generation is bound to a known ID.
static pcstats_flash::Owner flashOwner{};
static bool flashPartitionOk=false,flashBlank=false,flashOnline=false,flashSampled=false;
static uint32_t flashLast=0,flashLastSample=0,flashAnchor=0;
static uint8_t flashFaults=0;
static pcstats::CableGap flashGap{};
static bool flashGapWarning=false;
static bool flashBound(){return flashLog.ready()&&flashOwner.matches(flashLog.generation());}
static bool flashAllows(const char* id){return flashLog.ready()&&flashOwner.allows(flashLog.generation(),id);}
static bool storeOwner(const char* id){
  if(!flashLog.ready()||!pcstats_net::hexId(id,32))return false;
  pcstats_flash::Owner next{};next.generation=flashLog.generation();strcpy(next.id,id);
  Preferences p;if(!p.begin("pcstatsflash",false))return false;
  const bool ok=p.putBytes("owner", &next,sizeof(next))==sizeof(next);p.end();
  if(ok)flashOwner=next;
  return ok;
}
static void inspectFlash(){
  flashPartitionOk=logPartition.begin();if(!flashPartitionOk)return;
  if(flashLog.begin(logPartition,false)){
    Preferences p;if(p.begin("pcstatsflash",true)){
      pcstats_flash::Owner old{};
      if(p.getBytesLength("owner")==sizeof(old)&&p.getBytes("owner",&old,sizeof(old))==sizeof(old)&&old.valid())flashOwner=old;
      p.end();
    }
    logHealthy=flashBound();return;
  }
  // Only truly blank flash gets automatic ownership without confirmation.
  // Read the whole partition in bounded blocks so a corrupt nonblank journal
  // remains protected, even if its headers were all damaged.
  uint8_t block[512];
  flashBlank=true;
  for(size_t at=0;at<logPartition.bytes();at+=sizeof(block)){
    if(!logPartition.read(at,block,sizeof(block))||!pcstats::logBlank(block,sizeof(block))){flashBlank=false;break;}
    if((at&0x7fff)==0)delay(1);
  }
}
static void flashEvent(pcstats::LogKind kind,uint32_t ms,uint16_t detail=0){
  recordingQueue.push({ms,recordingClock.at(ms),{},kind,detail});
}
static void serviceFlash(uint32_t now){
  if(sdAvailable||!flashBound())return;
  if(!logHealthy&&int32_t(now-nextLogRetryMs)>=0){
    logHealthy=flashLog.recover();nextLogRetryMs=now+5000u;
  }
  if(logHealthy&&recordingQueue.due(now)&&!flashBatch.pump(flashLog,recordingQueue)){
    logHealthy=false;nextLogRetryMs=now+5000u;
  }
}
static void resetFlashStream(uint32_t now){
  flashBatch.reset();recordingClock={};flashOnline=flashSampled=false;flashFaults=0;flashAnchor=0;
  flashGap=pcstats::CableGap{};flashGapWarning=false;
  flashEvent(pcstats::LOG_BOOT,now,bootReason);
  flashBootWritten=true;
}
static bool bindFlash(const char* id,bool confirmed,uint32_t when=millis()){
  if(sdAvailable||!flashPartitionOk||!pcstats_net::hexId(id,32)||exportState!=ExportState::Idle||modeRestart||webTransferActive)return false;
  if(!confirmed&&!flashBlank)return false;
  recordingQueue.requestFlush();
  for(unsigned i=0;i<16&&recordingQueue.count();++i)serviceFlash(millis());
  if(recordingQueue.count())return false;
  // Retain old owner until a fresh journal generation has committed. Should
  // power fail before NVS commit, generation mismatch locks all future writes.
  if(!flashLog.ready()){
    // No valid journal: invalidate any stale NVS owner before creating a
    // new generation, including a partition erased independently of NVS.
    Preferences p;if(!p.begin("pcstatsflash",false))return false;
    const bool cleared=!p.isKey("owner")||p.remove("owner");p.end();if(!cleared)return false;
    flashOwner={};
    if(!flashLog.begin(logPartition,true))return false;
    if(confirmed&&!flashBlank&&!flashLog.newRun(millis()))return false;
  }else if(!flashLog.newRun(millis())){logHealthy=false;return false;}
  flashBlank=false;
  if(!storeOwner(id)){logHealthy=false;return false;}
  logHealthy=true;resetFlashStream(when);return true;
}
static void sampleFlash(const pcstats_net::Frame& f,uint32_t when){
  if(sdAvailable||!netSettings.flashRecord||!flashAllows(f.id))return;
  if(!flashBootWritten)resetFlashStream(when);
  if(f.utc)recordingClock.receive({f.utc,when});
  else {const uint64_t utc=network.utc(netSettings);if(utc)recordingClock.receive({utc,when});}
  if(!flashOnline&&flashSampled)flashEvent(pcstats::LOG_TELEMETRY_RESUMED,when);
  if(recordingClock.known&&(!flashAnchor||uint32_t(when-flashAnchor)>=60000u)){
    flashEvent(pcstats::LOG_TIME_SYNC,when);flashAnchor=when;
  }
  const uint8_t faults=uint8_t(f.faults&~flashFaults);
  if(faults)flashEvent(pcstats::LOG_CABLE_FAULT,when,faults);
  if(f.faults!=flashFaults)recordingQueue.requestFlush();
  flashFaults=f.faults;
  flashGap.update(f.sample,true,when);
  if(flashGap.warning()&&!flashGapWarning)flashEvent(pcstats::LOG_CABLE_GAP,when,flashGap.gap());
  if(flashGap.warning()!=flashGapWarning)recordingQueue.requestFlush();
  flashGapWarning=flashGap.warning();
  flashOnline=true;flashLast=when;
  if(!flashSampled||faults||uint32_t(when-flashLastSample)>=(uint32_t(webConfig.interval)*1000u-100u)){
    recordingQueue.push({when,recordingClock.at(when),f.sample,pcstats::LOG_SAMPLE,0});
    flashLastSample=when;flashSampled=true;
  }
}
static void pollFlash(uint32_t now){
  if(!sdAvailable&&flashBound()){
    if(flashOnline&&!netSettings.flashRecord){recordingQueue.requestFlush();flashOnline=false;}
    else if(flashOnline&&uint32_t(now-flashLast)>=pcstats_net::LOST_MS){
      flashEvent(pcstats::LOG_TELEMETRY_LOST,now);flashOnline=false;
    }
    serviceFlash(now);
  }
}
