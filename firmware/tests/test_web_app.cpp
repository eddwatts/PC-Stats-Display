#include <cassert>
#include <string>
#include "web_transport.h"
#include "web_config.h"
#include "temperature_units.h"
#include "net_recording.h"
#include "source_directory.h"
#include "flash_owner.h"
using String=std::string;
static pcstats_web::Server web;
static WebConfig webConfig;
static pcstats_web::Trend webTrends[pcstats_net::MAX_HOSTS];
static NetRecorder netRecorder;
static SdRecording netReader;
static pcstats::PersistentLog flashLog;
static pcstats::PersistentSnapshot savedCsv;
static pcstats::RecordingQueue recordingQueue;
static pcstats_flash::Owner flashOwner{};
static bool webTransferActive=false,sdAvailable=true,wifiMode=true,logHealthy=true,modeRestart=false,exportMemoryOk=false;
static char restartMessage[80]{};
static unsigned bootRequests=0;
static uint64_t webCardBytes=12345678;
static uint32_t webImageBytes=1,webFlashBytes=2,webLoopMaxMs=42,webWorkMaxUs=0,webLinkCheck=0,netBoot=111;
static int pendingAuto=-1,displayed=0;
static pcstats_source::Directory directory;
static pcstats_source::Directory& sources(){return directory;}
enum class ExportState {Idle,Preparing};static ExportState exportState=ExportState::Idle;
enum class SerialSetup {Idle,Scanning};static SerialSetup serialSetup=SerialSetup::Idle;
struct NetSettings{char ssid[33]="test",password[65]{},ntp[64]{};uint8_t wifi=1,autoUsb=1,preferUsb=1,remember=1,flashRecord=1;pcstats_net::Options options{};bool save()const{return true;}};
static NetSettings netSettings;
static struct Clock{pcstats_net::Directory hosts;uint32_t malformed=0,oversized=0;bool joined(){return true;}uint64_t utc(const NetSettings&){return 1798502400000ULL;}}network;
#define WL_CONNECTED 3
struct Ip{unsigned operator[](unsigned i)const{return i+1;}String toString()const{return "1.2.3.4";}explicit operator uint32_t()const{return 0x04030201;}};
static struct Wifi{int status(){return WL_CONNECTED;} Ip localIP(){return {};} int32_t RSSI(){return -45;}}WiFi;
static struct CDC{template<class... T>void printf(const char*,T...){}}statsCdc;
static struct Touch{bool calibrating(){return false;}}touch;
using lv_obj_t=int;static lv_obj_t* webIpLabel=nullptr;
static const char* lv_label_get_text(lv_obj_t*){return "";}static void lv_label_set_text(lv_obj_t*,const char*){}
static bool flashBound(){return false;}static bool flashAllows(const char*){return false;}
static int selectedHost(){return displayed;}
static bool chooseHost(unsigned i){displayed=int(i);return true;}
static bool networkUiOpen(){return false;}
static bool setRecordMode(pcstats_net::RecordMode m,int i=-1){if(!sdAvailable||!netRecorder.active())return false;netSettings.options.mode=m;if(i>=0)return netSettings.options.toggle(sources().at(unsigned(i)).frame.id);return true;}
static bool setFlashRecord(bool yes){netSettings.flashRecord=yes;return true;}
static bool startModeRestart(const NetSettings& cfg){netSettings=cfg;modeRestart=true;return true;}
static bool startBootloaderRestart(){++bootRequests;modeRestart=true;strcpy(restartMessage,"Flushing recordings");return true;}
static pcstats_units::TemperatureUnit temperatureUnit=pcstats_units::TemperatureUnit::Celsius;
static bool setTemperatureUnit(pcstats_units::TemperatureUnit unit){temperatureUnit=unit;return true;}
static bool printable(const char* s,size_t max){return strlen(s)<=max;}
static bool validPassword(const char* s){return strlen(s)==0||strlen(s)>=8;}
static const char* modeName(pcstats_net::RecordMode m){switch(m){case pcstats_net::RecordMode::Off:return "off";case pcstats_net::RecordMode::All:return "all";case pcstats_net::RecordMode::Selected:return "selected";default:return "displayed";}}
#include "web_app.inc"
static void route(const char* path,const char* body=nullptr){
  web.reply={};web.request={};strcpy(web.request.path,path);
  if(body){web.request.post=true;strcpy(web.request.body,body);}
  webRoute();
}
static std::string response(){return std::string(web.buffer,web.reply.length);}
int main(){
  char buffer[pcstats_web::BUFFER_BYTES];web.buffer=buffer;web.identity();
  char addr[80];webAddress(addr,sizeof(addr));assert(strstr(addr,"1.2.3.4"));
  webPrintStatus();webServiceLoop();
  const char* id="0123456789abcdef0123456789abcdef";
  const char* old="22222222222222222222222222222222";
  pcstats_net::Frame a{};strcpy(a.id,id);strcpy(a.name,"PC_A");strcpy(a.cpu.name,"Test \"CPU\"");a.sample.valid=1;a.sample.values[0]=421;
  uint32_t now=millis();directory.network(a,now);pcstats_net::Frame delivered;uint32_t at=0;assert(directory.take(0,now,true,delivered,at));
  webSample(0,a,now);
  route("/api/status");assert(web.reply.code==200&&response().find("Test \\\"CPU\\\"")!=std::string::npos&&response().find("42.1,null")!=std::string::npos);
  char path[100];snprintf(path,sizeof(path),"/api/trend/%s/0/10",id);route(path);assert(web.reply.code==200&&response().find("42.1")!=std::string::npos);
  route("/api/settings","temperature=F");assert(web.reply.code==200&&temperatureUnit==pcstats_units::TemperatureUnit::Fahrenheit);
  route("/api/status");assert(response().find("\"temperature_unit\":\"F\"")!=std::string::npos&&response().find("42.1,null")!=std::string::npos);
  route("/api/settings","temperature=X");assert(web.reply.code==400&&temperatureUnit==pcstats_units::TemperatureUnit::Fahrenheit);
  route("/api/settings","temperature=C");assert(web.reply.code==200&&temperatureUnit==pcstats_units::TemperatureUnit::Celsius);
  route("/api/password","set\ninvalid");assert(web.reply.code==400&&!web.passwordConfigured());
  web.reply={};web.request={};web.request.post=true;strcpy(web.request.path,"/api/password");
  web.request.passwordAction=pcstats_web::PasswordAction::Set;
  assert(pcstats_web::makePassword("VeryGood TestPassword",web.request.password));
  webRoute();assert(web.reply.code==200&&web.passwordConfigured()&&loadWebPassword().valid());
  route("/api/status");assert(response().find("\"password_configured\":true")!=std::string::npos&&response().find("VeryGood")==std::string::npos);
  web.reply={};web.request={};web.request.post=true;strcpy(web.request.path,"/api/password");
  web.request.passwordAction=pcstats_web::PasswordAction::Clear;
  Preferences::failWrites=true;webRoute();assert(web.reply.code==503&&web.passwordConfigured()&&loadWebPassword().valid());
  Preferences::failWrites=false;webRoute();assert(web.reply.code==200&&!web.passwordConfigured()&&!loadWebPassword().valid());
  route("/api/settings","interval=5");assert(webConfig.interval==5&&web.reply.code==200);
  route("/api/settings","interval=3");assert(webConfig.interval==5&&web.reply.code==400);
  route("/api/settings","retention=14");assert(webConfig.retention==14);
  assert(netRecorder.begin(true,netBoot));
  route("/api/settings","record=all");assert(netSettings.options.mode==pcstats_net::RecordMode::All);
  char dir[80];assert(NetRecorder::path(old,dir,sizeof(dir)));SD.mkdir(dir);
  std::string fn=std::string(dir)+"/machine.json";SD.files[fn]=std::string("{\"id\":\"")+old+"\",\"name\":\"Offline-PC\"}\n";
  uint32_t day=pcstats_daily::dayOf(1798502400000ULL);char date[16];pcstats_daily::date(day,date,sizeof(date));
  snprintf(path,sizeof(path),"%s/day%05u.csv",dir,day);
  std::string recording=std::string(pcstats_daily::HEADER)+"1,00000001,1000,1798502401000,45.0,,,,,,,,sample,0\r\n";SD.files[path]=recording;
  auto writes=fakeSdWrites;
  route("/api/archives");assert(webTransferActive);for(unsigned i=0;webTransferActive&&i<20;++i)webScanPump();
  assert(!webTransferActive&&response().find("Offline-PC")!=std::string::npos&&response().find(old)!=std::string::npos);
  char req[120];snprintf(req,sizeof(req),"/api/days/%s",old);route(req);
  for(unsigned i=0;webTransferActive&&i<20;++i)webScanPump();
  assert(!webTransferActive&&response().find(date)!=std::string::npos);
  snprintf(req,sizeof(req),"/api/csv/%s/%s",old,date);route(req);
  assert(webTransferActive&&web.reply.stream);
  // New append while streaming is not included in the fixed committed prefix.
  SD.files[path]+="later\r\n";web.reply={};webCsvNext();
  assert(web.reply.done&&response()==recording&&fakeSdWrites==writes);webRelease();
  route("/api/csv/../../private/unsynced");assert(web.reply.code==400&&!webTransferActive);
  exportState=ExportState::Preparing;route(req);assert(web.reply.code==409&&!webTransferActive);
  exportState=ExportState::Idle;sdAvailable=false;route("/api/settings","record=all");assert(web.reply.code==400);
  route("/api/settings","record=off");assert(web.reply.code==200&&!netSettings.flashRecord);
  route("/api/settings","retention=5");assert(web.reply.code==400);
  route("/api/settings");assert(web.reply.code==404&&bootRequests==0);
  route("/api/settings","bootloader");assert(web.reply.code==400&&bootRequests==0);
  route("/api/settings","bootloader=1");assert(web.reply.code==400&&bootRequests==0);
  exportState=ExportState::Preparing;route("/api/settings","bootloader=confirm");assert(web.reply.code==409&&bootRequests==0);
  exportState=ExportState::Idle;route("/api/settings","bootloader=confirm");assert(web.reply.code==200&&bootRequests==1&&modeRestart);
  route("/api/settings","bootloader=confirm");assert(web.reply.code==409&&bootRequests==1);
  route("/api/status");assert(web.reply.code==200&&response().find("\"restart_pending\":true")!=std::string::npos&&response().find("Flushing recordings")!=std::string::npos);
  puts("PASS web app: independent source view, settings validation, offline archive listing, fixed-length SD prefix during append, traversal refusal and USB export exclusion");
}
