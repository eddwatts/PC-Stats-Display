// Main-task side of the bounded web bridge. This is the only place where a
// web request can touch sources, display state, NVS, SD or flash.
using pcstats_web::Json;
using pcstats_web::Job;
enum class WebWork:uint8_t{None,Archives,Days,Sd,Flash};
static WebWork webWork=WebWork::None;
static File webDir;
static uint32_t webWorkStarted=0,webLastRequest=0,webDay=0,webSize=0,webRead=0,webBoot=0;
static size_t webLine=0,webScanLen=0;static unsigned webScanCount=0,webScanSeen=0;
static bool webScanTruncated=false;
static char webId[33]{};

static void webAddress(char* out,size_t cap){
  if(wifiMode&&WiFi.status()==WL_CONNECTED){
    auto ip=WiFi.localIP();snprintf(out,cap,"http://%u.%u.%u.%u/%s",ip[0],ip[1],ip[2],ip[3],web.ready()?"":" (starting)");
  }else snprintf(out,cap,"Web: connect Wi-Fi first");
}
static void webPrintStatus(){
  char addr[80];webAddress(addr,sizeof(addr));
  statsCdc.printf("WEB ready=%d %s host=%s.local key=%s password_configured=%d requests=%lu errors=%lu loop_max_ms=%lu web_max_us=%lu\r\n",
    int(web.ready()),addr,web.hostname(),web.key(),int(web.passwordConfigured()),(unsigned long)web.requests(),(unsigned long)web.errors(),
    (unsigned long)webLoopMaxMs,(unsigned long)webWorkMaxUs);
  statsCdc.printf("WEB logging_interval_s=%u sd_retention_days=%u transfer=%d internal_free=%u psram_free=%u\r\n",
    unsigned(webConfig.interval),unsigned(webConfig.retention),int(webTransferActive),
    unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),unsigned(ESP.getFreePsram()));
}
static void webSample(unsigned i,const pcstats_net::Frame& f,uint32_t at){
  if(!wifiMode||i>=pcstats_net::MAX_HOSTS)return;
  auto& t=webTrends[i];
  if(!t.ready()){
    static bool attempted[pcstats_net::MAX_HOSTS]{};
    if(attempted[i])return;
    attempted[i]=true;
    constexpr size_t bytes=sizeof(pcstats_web::Point)*pcstats_web::BINS;
    // Optional graphs must leave room for the lazy per-PC recorder queues.
    if(heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)<bytes+384*1024u)return;
    auto* points=static_cast<pcstats_web::Point*>(heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));
    if(!points)return;
    t.attach(points);
  }
  t.sample(f.sample,at);
}
static void webRelease(){
  if(webDir)webDir.close();
  webDir=File{};webWork=WebWork::None;webTransferActive=false;
}
static void webReply(size_t n,unsigned code=200,bool done=false){
  web.reply.length=n;web.reply.code=code;web.reply.done=done;web.complete();
}
static void webJson(Json& j){
  if(!j.ok){
    const char* e="{\"error\":\"Response limit exceeded\"}";memcpy(web.buffer,e,strlen(e));webReply(strlen(e),503);return;
  }
  webReply(j.len);
}
static void webError(unsigned code,const char* message){
  Json j(web.buffer,pcstats_web::BUFFER_BYTES);j.raw("{\"error\":");j.str(message);j.raw("}");
  webReply(j.len,code);
}
static void webOk(const char* message){
  Json j(web.buffer,pcstats_web::BUFFER_BYTES);j.raw("{\"message\":");j.str(message);j.raw("}");webJson(j);
}
static bool webStorageAllowed(){return exportState==ExportState::Idle&&!modeRestart&&!webTransferActive;}
static void webStart(WebWork work){
  webWork=work;webTransferActive=true;webWorkStarted=webLastRequest=millis();
}
static bool webHighWater(){return recordingQueue.count()>160||netRecorder.highWater();}
static void webStatus(){
  const uint32_t now=millis();
  Json j(web.buffer,pcstats_web::BUFFER_BYTES);
  j.raw("{\"version\":\"0.6.4-preview.6\",\"hostname\":");j.str(web.hostname());
  const String ip=WiFi.localIP().toString();
  j.raw(",\"ip\":");j.str(ip.c_str());
  j.raw(",\"ssid\":");j.str(netSettings.ssid);
  j.raw(",\"temperature_unit\":\"%c\",\"password_configured\":%s",
    pcstats_units::symbol(temperatureUnit),web.passwordConfigured()?"true":"false");
  j.raw(",\"restart_pending\":%s,\"restart_message\":",modeRestart?"true":"false");j.str(restartMessage);
  j.raw(",\"rssi\":%ld,\"uptime_ms\":%lu,\"utc_ms\":%llu,\"multicast\":%s,\"ntp\":",long(WiFi.RSSI()),(unsigned long)now,(unsigned long long)network.utc(netSettings),network.joined()?"true":"false");
  j.str(netSettings.ntp);
  j.raw(",\"sd\":%s,\"sd_bytes\":%llu,\"flash_available\":%s,\"flash_owner\":",sdAvailable?"true":"false",(unsigned long long)webCardBytes,flashLog.ready()?"true":"false");
  j.str(flashBound()?flashOwner.id:"");
  j.raw(",\"flash_generation\":%lu,\"flash_capacity_records\":%u,\"record_mode\":",(unsigned long)(flashLog.ready()?flashLog.generation():0),unsigned(flashLog.ready()?flashLog.maximumRecords():0));
  j.str(sdAvailable?modeName(netSettings.options.mode):(netSettings.flashRecord?"on":"off"));
  j.raw(",\"record_interval\":%u,\"retention_days\":%u,\"pending\":%u,\"dropped\":%lu,\"write_failures\":%lu,\"log_healthy\":%s",
    unsigned(webConfig.interval),unsigned(webConfig.retention),sdAvailable?netRecorder.pending():recordingQueue.count(),
    (unsigned long)(sdAvailable?netRecorder.dropped():recordingQueue.dropped()),(unsigned long)netRecorder.writeFailures,
    (sdAvailable?(netRecorder.active()&&!netRecorder.writeFailures):(flashBound()&&logHealthy))?"true":"false");
  j.raw(",\"internal_free\":%u,\"internal_min\":%u,\"internal_largest\":%u,\"psram_total\":%u,\"psram_free\":%u,\"flash_bytes\":%u,\"image_bytes\":%u",
    unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)),unsigned(ESP.getPsramSize()),unsigned(ESP.getFreePsram()),unsigned(webFlashBytes),unsigned(webImageBytes));
  j.raw(",\"requests\":%lu,\"web_errors\":%lu,\"loop_max_ms\":%lu,\"web_max_us\":%lu,\"malformed\":%lu,\"rejected\":%lu,\"oversized\":%lu,\"displayed\":%d,\"auto_usb\":%s,\"prefer_usb\":%s,\"remember\":%s,\"hosts\":[",
    (unsigned long)web.requests(),(unsigned long)web.errors(),(unsigned long)webLoopMaxMs,(unsigned long)webWorkMaxUs,(unsigned long)network.malformed,(unsigned long)(network.hosts.rejected+sources().rejected),(unsigned long)network.oversized,selectedHost(),
    netSettings.autoUsb?"true":"false",netSettings.preferUsb?"true":"false",netSettings.remember?"true":"false");
  auto selectedOptions=netSettings.options;selectedOptions.mode=pcstats_net::RecordMode::Selected;
  for(unsigned i=0;i<sources().count();++i){
    const auto& h=sources().at(i);const auto& f=h.frame;const bool live=h.live(now)&&h.deliveredOnce;
    if(i)j.raw(",");
    j.raw("{\"slot\":%u,\"id\":",i);j.str(h.identified?f.id:"");j.raw(",\"name\":");j.str(f.name);
    j.raw(",\"cpu\":");j.str(f.cpu.name);j.raw(",\"gpu\":");j.str(f.gpu.name);
    j.raw(",\"source\":");j.str(pcstats_source::name(sources().preferred(i,now,netSettings.preferUsb)));
    j.raw(",\"live\":%s,\"trend\":%s,\"recording\":%s,\"selected_record\":%s,\"record_error\":%s,\"faults\":%u,\"values\":[",
      live?"true":"false",webTrends[i].ready()?"true":"false",
      (h.identified&&(sdAvailable?netSettings.options.wanted(f.id,netRecorder.active()):netSettings.flashRecord&&flashAllows(f.id)))?"true":"false",
      (h.identified&&selectedOptions.wanted(f.id,true))?"true":"false",
      (sdAvailable?netRecorder.failed(i):(flashBound()&&flashAllows(f.id)&&!logHealthy))?"true":"false",
      live?f.faults:0);
    for(unsigned k=0;k<8;++k){if(k)j.raw(",");j.value(live&&(f.sample.valid&(1u<<k)),f.sample.values[k]);}
    j.raw("],\"down_kib_s\":");if(live&&f.downValid)j.raw("%lu",(unsigned long)f.down);else j.raw("null");
    j.raw(",\"up_kib_s\":");if(live&&f.upValid)j.raw("%lu",(unsigned long)f.up);else j.raw("null");
    j.raw("}");
  }
  j.raw("]}");webJson(j);
}
static const char* webBase(const char* name){const char* p=strrchr(name,'/');return p?p+1:name;}
static bool webReadMachineName(const char* id,char* out,size_t cap){
  if(!pcstats_net::hexId(id,32))return false;
  char path[110];snprintf(path,sizeof(path),"%s/%s/machine.json",NetRecorder::ROOT,id);
  File f=SD.open(path,FILE_READ);if(!f)return false;
  char text[160]{};const size_t n=f.size();
  bool ok=n>0&&n<sizeof(text)&&f.read(reinterpret_cast<uint8_t*>(text),n)==n;f.close();
  if(!ok)return false;
  char actual[33]{},name[37]{};int used=0;
  if(sscanf(text,"{\"id\":\"%32[0-9a-f]\",\"name\":\"%36[A-Za-z0-9_-]\"}%n",actual,name,&used)!=2||strcmp(id,actual)||used<=0||strlen(name)>=cap)return false;
  strcpy(out,name);return true;
}
static bool webValidDayFile(File& f,uint32_t& day){
  if(f.isDirectory()||!pcstats_daily::parseName(f.name(),day)||f.size()<sizeof(pcstats_daily::HEADER)-1||f.size()>pcstats_daily::MAX_BYTES)return false;
  char h[sizeof(pcstats_daily::HEADER)-1];
  return f.seek(0)&&f.read(reinterpret_cast<uint8_t*>(h),sizeof(h))==sizeof(h)&&!memcmp(h,pcstats_daily::HEADER,sizeof(h))&&f.seek(f.size()-1)&&f.read()=='\n';
}
static void webScanStart(WebWork type,const char* id=nullptr){
  if(!webStorageAllowed()||!sdAvailable||webHighWater()){webError(409,"SD unavailable or another export is active.");return;}
  char path[80];
  if(type==WebWork::Archives)strcpy(path,NetRecorder::ROOT);
  else if(!id||!NetRecorder::path(id,path,sizeof(path))){webError(400,"Invalid machine ID.");return;}
  webDir=SD.open(path,FILE_READ);
  if(!webDir||!webDir.isDirectory()){webRelease();webError(404,"No recordings in this directory.");return;}
  webStart(type);webScanCount=webScanSeen=0;webScanTruncated=false;
  Json j(web.buffer,pcstats_web::BUFFER_BYTES);j.raw(type==WebWork::Archives?"{\"archives\":[":"{\"days\":[");webScanLen=j.len;
}
static void webScanPump(){
  Json j(web.buffer,pcstats_web::BUFFER_BYTES,webScanLen);
  // At most one directory entry on a pass. File handles never cross tasks,
  // and no SPI transaction is held between passes, so resistive touch is safe.
  File f=webDir.openNextFile();
  if(!f||webScanSeen++>=128||webScanCount>=64){
    if(f){webScanTruncated=true;f.close();}
    j.raw("],\"truncated\":%s}",webScanTruncated?"true":"false");
    webRelease();webJson(j);return;
  }
  if(webWork==WebWork::Archives){
    const char* id=webBase(f.name());char copy[33]{};
    if(f.isDirectory()&&strlen(id)==32&&pcstats_net::hexId(id,32))strcpy(copy,id);
    f.close();
    if(copy[0]){
      char name[37]{};int i=sources().find(copy);
      if(i>=0)snprintf(name,sizeof(name),"%s",sources().at(unsigned(i)).frame.name);
      if(!name[0]&&!webReadMachineName(copy,name,sizeof(name)))snprintf(name,sizeof(name),"%s",copy);
      if(webScanCount++)j.raw(",");
      j.raw("{\"id\":");j.str(copy);j.raw(",\"name\":");j.str(name);j.raw("}");
    }
  }else{
    uint32_t day=0;
    if(webValidDayFile(f,day)){char date[16];pcstats_daily::date(day,date,sizeof(date));if(webScanCount++)j.raw(",");j.raw("{\"date\":");j.str(date);j.raw(",\"bytes\":%u}",unsigned(f.size()));}
    f.close();
  }
  if(!j.ok){webRelease();webError(503,"Directory result exceeded limit.");return;}
  webScanLen=j.len;
}
static void webCsvStart(const char* id,uint32_t day){
  if(!webStorageAllowed()||!sdAvailable||webHighWater()){webError(409,"SD unavailable or export busy.");return;}
  char path[80];
  if(!NetRecorder::path(id,path,sizeof(path))||!netReader.useDirectory(path,netBoot,false)||!netReader.size(day,webSize)){webError(404,"Recording not found or incomplete.");return;}
  strcpy(webId,id);webDay=day;webRead=0;webStart(WebWork::Sd);
  char date[16];pcstats_daily::date(day,date,sizeof(date));
  snprintf(web.reply.filename,sizeof(web.reply.filename),"PCStats-%s-%s.csv",id,date);
  web.reply.stream=true;webReply(0);
}
static void webFlashStart(){
  if(!webStorageAllowed()){webError(409,"Another export or restart is active.");return;}
  // Read the already inspected journal only. Never initialize a blank log.
  if(!flashLog.ready()||!exportMemoryOk||!savedCsv.beginIncremental(flashLog)){webError(404,"No readable flash archive or snapshot memory.");return;}
  webBoot=0;webLine=0;webStart(WebWork::Flash);
  snprintf(web.reply.filename,sizeof(web.reply.filename),"PCStats-flash-%s.csv",flashBound()?flashOwner.id:"unassigned");
  web.reply.stream=true;webReply(0);
}
static void webCsvNext(){
  webLastRequest=millis();
  if(webWork==WebWork::Sd){
    size_t n=webSize-webRead;if(n>4096)n=4096;
    if(n&&!netReader.read(webDay,webRead,reinterpret_cast<uint8_t*>(web.buffer),n,webSize)){
      webRelease();webError(503,"SD read failed; download incomplete.");return;
    }
    webRead+=n;webReply(n,200,webRead==webSize);return;
  }
  if(webWork==WebWork::Flash){
    if(savedCsv.loading()){
      savedCsv.pump(2); // at most two header reads or two sector reads
      if(savedCsv.failed()){webRelease();webError(503,"Flash snapshot changed; retry.");return;}
      webReply(0);return;
    }
    if(!savedCsv.ready()){webRelease();webError(503,"Flash snapshot not ready.");return;}
    // Limit both work and bytes; CSV rows never split across buffer boundaries.
    size_t used=0;unsigned rows=0;
    while(webLine<savedCsv.lineCount()&&rows<40&&used+pcstats::PersistentSnapshot::MAX_LINE<=4096){
      size_t n=savedCsv.formatLine(webLine++,webBoot,web.buffer+used,pcstats::PersistentSnapshot::MAX_LINE);
      if(!n){webRelease();webError(503,"Flash CSV formatting failed.");return;}used+=n;++rows;
    }
    webReply(used,200,webLine==savedCsv.lineCount());return;
  }
  webError(409,"Export expired; retry.");
}
static bool webUnsigned(const char* s,unsigned& n){
  if(!*s||strlen(s)>3)return false;
  n=0;
  for(;*s;++s){if(*s<'0'||*s>'9')return false;n=n*10+unsigned(*s-'0');}return true;
}
static bool webNtpValid(const char* p){
  if(strlen(p)>=sizeof(netSettings.ntp))return false;
  for(const char* c=p;*c;++c)if(!((*c>='0'&&*c<='9')||(*c>='a'&&*c<='z')||(*c>='A'&&*c<='Z')||*c=='.'||*c=='-'))return false;
  return true;
}
static void webSettings(const char* cmd){
  if(modeRestart||exportState!=ExportState::Idle||webTransferActive||serialSetup!=SerialSetup::Idle||networkUiOpen()||touch.calibrating()){webError(409,"Display busy; try again.");return;}
  bool ok=false;
  if(!strcmp(cmd,"bootloader=confirm")){
    if(startBootloaderRestart()){webOk("Saving recordings. USB bootloader COM port will appear shortly. Open Web Flasher and select Update.");return;}
    webError(409,"Display busy; bootloader not queued.");return;
  }else if(!strcmp(cmd,"temperature=C")||!strcmp(cmd,"temperature=F")){
    ok=setTemperatureUnit(cmd[12]=='F'?pcstats_units::TemperatureUnit::Fahrenheit:pcstats_units::TemperatureUnit::Celsius);
  }else if(!strncmp(cmd,"show=",5)){
    int i=pcstats_net::hexId(cmd+5,32)?sources().find(cmd+5):-1;
    if(i>=0&&chooseHost(unsigned(i))){pendingAuto=-1;ok=true;}
  }else if(!strncmp(cmd,"interval=",9)||!strncmp(cmd,"retention=",10)){
    const bool interval=cmd[0]=='i';unsigned n=0;WebConfig cfg=webConfig;
    if(webUnsigned(cmd+(interval?9:10),n)&&(interval?pcstats_web::intervalValid(n):sdAvailable&&pcstats_web::retentionValid(n))){
      if(interval)cfg.interval=uint8_t(n);else cfg.retention=uint8_t(n);
      if(cfg.save()){webConfig=cfg;netRecorder.configure(cfg.interval,cfg.retention);ok=true;}
    }
  }else if(!strncmp(cmd,"record=",7)){
    const char* p=cmd+7;
    if(!strcmp(p,"off"))ok=sdAvailable?setRecordMode(pcstats_net::RecordMode::Off):setFlashRecord(false);
    else if(!strcmp(p,"on")&&!sdAvailable)ok=setFlashRecord(true);
    else if(sdAvailable&&!strcmp(p,"displayed"))ok=setRecordMode(pcstats_net::RecordMode::Displayed);
    else if(sdAvailable&&!strcmp(p,"all"))ok=setRecordMode(pcstats_net::RecordMode::All);
    else if(sdAvailable&&!strcmp(p,"selected"))ok=setRecordMode(pcstats_net::RecordMode::Selected);
  }else if(!strncmp(cmd,"toggle=",7)){
    int i=pcstats_net::hexId(cmd+7,32)?sources().find(cmd+7):-1;
    if(sdAvailable&&i>=0)ok=setRecordMode(pcstats_net::RecordMode::Selected,i);
  }else if(!strncmp(cmd,"ntp=",4)&&webNtpValid(cmd+4)){
    NetSettings cfg=netSettings;strcpy(cfg.ntp,cmd+4);
    if(startModeRestart(cfg)){webOk("NTP change queued after flushing; display will reboot. Re-enter its new access code.");return;}
  }else if(!strncmp(cmd,"wifi\n",5)){
    const char* ssid=cmd+5;const char* split=strchr(ssid,'\n');
    if(split&&split-ssid>0&&split-ssid<=32){
      char name[33]{};memcpy(name,ssid,size_t(split-ssid));const char* password=split+1;
      if(printable(name,32)&&validPassword(password)){
        NetSettings cfg=netSettings;strcpy(cfg.ssid,name);strcpy(cfg.password,password);cfg.wifi=1;
        if(startModeRestart(cfg)){webOk("Wi-Fi change queued after flushing. Reconnect using the IP and new access code on the display.");return;}
      }
    }
  }else if(!strcmp(cmd,"wifi=off")){
    NetSettings cfg=netSettings;cfg.wifi=0;
    if(startModeRestart(cfg)){webOk("Wi-Fi off after flushing. Re-enable using the display or USB serial.");return;}
  }else if(!strncmp(cmd,"auto_usb=",9)||!strncmp(cmd,"prefer_usb=",11)||!strncmp(cmd,"remember=",9)){
    const bool a=cmd[0]=='a',p=cmd[0]=='p';const char* value=cmd+(p?11:9);
    if(!strcmp(value,"0")||!strcmp(value,"1")){
      NetSettings cfg=netSettings;uint8_t on=*value=='1';
      if(a)cfg.autoUsb=on;else if(p)cfg.preferUsb=on;else cfg.remember=on;
      if(cfg.save()){netSettings=cfg;if(!cfg.autoUsb)pendingAuto=-1;ok=true;}
    }
  }
  if(ok)webOk("Saved");else webError(400,"Invalid or unavailable setting; multi-PC recording requires SD.");
}
static void webPasswordSetting(){
  if(modeRestart||exportState!=ExportState::Idle||webTransferActive||serialSetup!=SerialSetup::Idle||networkUiOpen()||touch.calibrating()){webError(409,"Display busy; try again.");return;}
  const auto action=web.request.passwordAction;
  const pcstats_web::PasswordRecord next=action==pcstats_web::PasswordAction::Clear?pcstats_web::PasswordRecord{}:web.request.password;
  if(action==pcstats_web::PasswordAction::None||(action==pcstats_web::PasswordAction::Set&&!next.valid())){webError(400,"Invalid password request.");return;}
  if(!saveWebPassword(next)){webError(503,"Could not save password; previous access remains valid.");return;}
  web.setPassword(next);
  webOk(action==pcstats_web::PasswordAction::Set?"Password saved. Sign in using your new password or the recovery code.":"Password removed. Sign in using the recovery code.");
}
static void webRoute(){
  const auto& r=web.request;const char* path=r.path;
  if(r.post){if(!strcmp(path,"/api/settings"))webSettings(r.body);else if(!strcmp(path,"/api/password"))webPasswordSetting();else webError(404,"Unknown command.");return;}
  if(!strcmp(path,"/api/status")){webStatus();return;}
  if(!strcmp(path,"/api/archives")){webScanStart(WebWork::Archives);return;}
  if(!strcmp(path,"/api/flash.csv")){webFlashStart();return;}
  if(!strncmp(path,"/api/days/",10)){webScanStart(WebWork::Days,path+10);return;}
  if(!strncmp(path,"/api/csv/",9)){
    char id[33]{},date[16]{};int consumed=0;uint32_t day=0;
    if(sscanf(path+9,"%32[0-9a-f]/%15[a-z0-9-]%n",id,date,&consumed)==2&&consumed>0&&!path[9+consumed]&&pcstats_net::hexId(id,32)&&pcstats_daily::parseDate(date,day)){webCsvStart(id,day);return;}
    webError(400,"Invalid machine or date.");return;
  }
  if(!strncmp(path,"/api/trend/",11)){
    char id[33]{};unsigned metric=0,minutes=0;int consumed=0;
    if(sscanf(path+11,"%32[0-9a-f]/%u/%u%n",id,&metric,&minutes,&consumed)==3&&consumed>0&&!path[11+consumed]&&metric<8&&(minutes==10||minutes==30||minutes==60||minutes==180||minutes==360||minutes==720)){
      int i=pcstats_net::hexId(id,32)?sources().find(id):-1;
      if(i>=0){Json j(web.buffer,pcstats_web::BUFFER_BYTES);webTrends[i].json(j,metric,minutes*60000u,millis());webJson(j);return;}
    }
    webError(404,"No graph for this PC.");return;
  }
  webError(404,"Unknown endpoint.");
}
static void webServiceLoop(){
  const uint32_t now=millis();
  if(uint32_t(now-webLinkCheck)>=1000u){
    webLinkCheck=now;const bool connected=wifiMode&&WiFi.status()==WL_CONNECTED;
    web.link(connected?uint32_t(WiFi.localIP()):0);
    if(webIpLabel){
      char addr[24]{};if(connected){auto ip=WiFi.localIP();snprintf(addr,sizeof(addr),"%u.%u.%u.%u",ip[0],ip[1],ip[2],ip[3]);}
      if(strcmp(lv_label_get_text(webIpLabel),addr))lv_label_set_text(webIpLabel,addr);
    }
  }
  if(webTransferActive&&uint32_t(now-webLastRequest)>15000u&&!web.pending())webRelease();
  if(!web.pending())return;
  // A directory scan is one mailbox request spanning multiple passes.
  const uint32_t start=micros();
  if(webWork==WebWork::Archives||webWork==WebWork::Days){
    if(uint32_t(now-webWorkStarted)>15000u){webRelease();webError(503,"Directory listing timed out.");}
    else if(!webHighWater())webScanPump();
  }else{
    web.reply={};
    if(web.request.job==Job::End){webRelease();webReply(0);}
    else if(web.request.job==Job::Next){
      if(webHighWater()){webRelease();webError(503,"Recorder backlog: retry download later.");}
      else webCsvNext();
    }else{
      // If a disconnected client stranded a transfer, release it before an
      // unrelated request. No reader or snapshot crosses between sessions.
      if(webTransferActive)webRelease();
      webRoute();
    }
  }
  const uint32_t elapsed=micros()-start;
  if(elapsed>webWorkMaxUs)webWorkMaxUs=elapsed;
}
