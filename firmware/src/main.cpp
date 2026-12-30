// PC Stats Display 0.6.4 - unified USB/Wi-Fi per-PC recording, preview.6.
// Existing USB HID telemetry unchanged. Hybrid identity requires Sensor Service 0.3.12.
#include <Arduino.h>
#include <FS.h> // Arduino USB framework's transitive header dependency.
#include <cstring>
#include <new>
#include <Preferences.h>
#include "temperature_units.h"
#include "cable_gap.h"
#include <Arduino_GFX_Library.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_random.h>
#include <lvgl.h>
#include "USB.h"
#include "esp32-hal-tinyusb.h"
#include "bootloader_restart.h"
#include "USBHID.h"
#include "USBCDC.h"
#include "board.h"
#include "pad_telemetry_hid.h"
#include "display_state.h"
#include "status_dashboard.h"
#include "history.h"
#include "persistent_log.h"
#include "persistent_log_esp.h"
#include "sd_recording.h"
#include "net_wifi.h"
#include "source_directory.h"
#include "flash_owner.h"
#include "net_recording.h"
#include "history_graph.h"
#include "touch_input.h"
#include "web_transport.h"
#include "web_config.h"

static Arduino_DataBus *bus = new Arduino_ESP32QSPI(LCD_CS, LCD_SCK, LCD_D0, LCD_D1, LCD_D2, LCD_D3);
static Arduino_GFX *gfx = new Arduino_NV3041A(bus, GFX_NOT_DEFINED, PCSTATS_ROTATION, true);

// The HID interface constructor must run BEFORE the device registers its
// descriptor. Start USB only after the one-frame receive queue is ready.
static USBHID hid;
static USBCDC statsCdc; // A second USB interface; HID sensor reception is unchanged.
static PadTelemetryHID telemetry;
static pcstats::DisplayState state(0);

static StatusDashboard dashboard;
static StatsTouch touch;
static SPIClass storageSpi(HSPI);
static pcstats::History history;
static EspLogPartition logPartition;
static pcstats::PersistentLog flashLog;
static pcstats::PersistentSnapshot savedCsv;
static pcstats::HistoryEntry* historyStore = nullptr;
static pcstats::RecordingClock recordingClock;
static pcstats::RecordingQueue recordingQueue;
static pcstats::FlashBatch flashBatch;
static SdRecording sdLog,netReader;
static NetWifi network;
static NetSettings netSettings,pendingNetSettings;
static NetRecorder netRecorder;
static pcstats_web::Server web;
static WebConfig webConfig;
static pcstats_web::Trend webTrends[pcstats_net::MAX_HOSTS];
static bool webTransferActive=false;
static uint64_t webCardBytes=0;
static uint32_t webImageBytes=0,webFlashBytes=0;
static uint32_t webLoopMaxMs=0,webWorkMaxUs=0,webLastLoop=0,webLinkCheck=0;
static void webServiceLoop();
static void webSample(unsigned,const pcstats_net::Frame&,uint32_t);
static void webPrintStatus();
static void webAddress(char*,size_t);

static pcstats_source::Directory* sourceStore=nullptr;
static pcstats_source::Directory& sources(){return *sourceStore;}
static int legacySelected=-1,pendingAuto=-1;
static pcstats_source::Transport shownTransport=pcstats_source::Transport::None;
static bool wifiMode=false,sdAvailable=false,modeRestart=false,restartBootloader=false;
static uint32_t netBoot=0,restartStarted=0;
static char restartMessage[80]{};
static bool netUpdated=false,netNamesChanged=false;
static int selectedHost(){return legacySelected>=0?legacySelected:sources().find(netSettings.options.selected);}
static bool chooseHost(unsigned i);
static bool setRecordMode(pcstats_net::RecordMode mode,int toggle=-1);
static bool startModeRestart(const NetSettings& cfg);
static bool startBootloaderRestart();
static bool networkCommand(const char* line);
static void networkSerialPoll();
static void openNetworkMenu(lv_event_t*);
static void networkUiPoll();
static bool networkUiOpen();
static SdRecording& exportReader(){return netReader;}

static bool usingSd=false,flashBootWritten=false;
static bool logHealthy=false;
static uint32_t nextLogRetryMs=0;
static uint16_t bootReason=0;
static bool exportMemoryOk=false;
enum class ExportState { Idle, Preparing, Copying, Sending, SdSending, TextSending };
enum class ExportTarget { Auto, Flash, SdLatest, SdDay, List };
static ExportState exportState=ExportState::Idle;
static ExportTarget exportTarget=ExportTarget::Auto;
static uint32_t exportDay=0,exportBytes=0,exportRead=0,exportStarted=0,exportProgress=0;
static bool exportMarker=false;
static uint8_t exportBuffer[4096]{};
static size_t exportFill=0,exportOffset=0;
#include "flash_recording.inc"
static uint32_t csvBoot = 0;
static uint32_t lastGraphRefreshMs = 0;
static lv_obj_t* resetDialog = nullptr;
static bool shownLogHealthy = true,shownSdActive=false;
static uint8_t shownCableFaults=0;
static bool shownCableGapWarning=false;
static size_t csvLineIndex = 0;
static size_t csvLineSize = 0;
static size_t csvLineOffset = 0;
static char csvLine[pcstats::PersistentSnapshot::MAX_LINE];
static char command[128] = {};
static uint8_t commandLength = 0;
static bool commandOverflow = false;
static HistoryGraph graph(history);
static pad_telemetry::Identities identities;
static pad_telemetry::Sample latest{};
static lv_obj_t *statusLabel = nullptr,*hostLabel=nullptr,*webIpLabel=nullptr;
static pcstats_ext::CableSample lastCables{};
static bool seenCables=false;
static pcstats::CableGap cableGap;
static char hostTitle[37]="PC STATUS";
static pcstats_units::TemperatureUnit temperatureUnit=pcstats_units::TemperatureUnit::Celsius;
static void loadTemperatureUnit(){
  Preferences prefs;
  if(prefs.begin("pcstatsui",true)){
    temperatureUnit=prefs.getUChar("unit",0)==1 ? pcstats_units::TemperatureUnit::Fahrenheit
                                                   : pcstats_units::TemperatureUnit::Celsius;
    prefs.end();
  }
  dashboard.setUnit(temperatureUnit);
  graph.setUnit(temperatureUnit);
}
static bool setTemperatureUnit(pcstats_units::TemperatureUnit next){
  if(temperatureUnit==next) return true;
  // Commit preference before altering the display; never change raw telemetry/log values.
  Preferences prefs;
  if(!prefs.begin("pcstatsui",false))return false;
  const bool written=prefs.putUChar("unit",uint8_t(next))==1;
  prefs.end();
  if(!written)return false;
  temperatureUnit=next;
  dashboard.setUnit(next);
  graph.setUnit(next);
  return true;
}
static bool backlight = false;
static bool initialPaint = true;
static pcstats::Phase shownPhase = pcstats::Phase::Waiting;
static bool shownSensors = false;
static bool everHadTelemetry = false;
static void openCalibration();

// Do not write unsolicited text to the CDC port: getcsv returns pure CSV.
// Other commands are acknowledged explicitly only when requested.
static bool newRecording() {
  if(exportState!=ExportState::Idle||modeRestart||webTransferActive)return false;
  const int i=selectedHost();
  if(sdAvailable&&i>=0)netRecorder.newRun(unsigned(i),millis(),network.utc(netSettings));
  else if(flashBound()&&i>=0&&flashAllows(sources().at(unsigned(i)).frame.id)){
    // Explicit new run only applies to the owner; displaying another PC
    // cannot clear or change the existing flash recorder.
    char id[33];strcpy(id,flashOwner.id);if(!bindFlash(id,true))return false;
  }
  history.attach(historyStore,pcstats::HISTORY_CAPACITY);
  return true;
}
static void requestExport(ExportTarget target,uint32_t day=0){
  if(webTransferActive){statsCdc.print("ERROR web CSV or listing busy; retry\r\n");return;}
  if(modeRestart){statsCdc.print("ERROR restart pending\r\n");return;}
  exportTarget=target;exportDay=day;exportStarted=exportProgress=millis();
  if(sdAvailable&&target!=ExportTarget::Flash){int i=selectedHost();if(i>=0)netRecorder.flush(i);}
  else recordingQueue.requestFlush();
  exportState=ExportState::Preparing;
}
static void exportError(const char* text){
  statsCdc.print("ERROR ");statsCdc.print(text);statsCdc.print("\r\n");
  exportState=ExportState::Idle;
}
static void prepareExport(){
  const bool flash=exportTarget==ExportTarget::Flash||(exportTarget==ExportTarget::Auto&&!sdAvailable);
  const int selected=selectedHost();
  if(flash&&exportTarget==ExportTarget::Auto&&(!flashBound()||legacySelected>=0||
       !flashAllows(netSettings.options.selected))){exportError("selected PC does not own flash; use getcsv flash for previous archive");return;}
  const unsigned pending=flash?recordingQueue.count():(selected>=0?netRecorder.pending(selected):0);
  if(pending){
    if(uint32_t(millis()-exportStarted)>=15000u)exportError("recording buffer could not be flushed; retry");
    return;
  }
  if(!flash){
    char dir[80];
    if(!sdAvailable||legacySelected>=0||!NetRecorder::path(netSettings.options.selected,dir,sizeof(dir))||
       !netReader.useDirectory(dir,netBoot,false)){exportError("selected PC has no SD recordings");return;}
  }
  if(flash){
    // When logging to SD, inspect an existing journal without creating or
    // writing a new one. Its previous recordings remain accessible.
    if(!flashLog.ready()&&!(logPartition.begin()&&flashLog.begin(logPartition,false))){
      exportError("no readable flash history");return;
    }
    if(exportMemoryOk&&savedCsv.begin(flashLog)){
      exportState=ExportState::Copying;exportProgress=millis();return;
    }
    exportError("flash log or CSV memory unavailable");return;
  }
  if(exportTarget==ExportTarget::List){
    uint32_t days[64];size_t count=0;
    if(exportReader().mounted()&&!exportReader().list(days,64,count)){exportError("SD listing unavailable");return;}
    exportFill=0;exportOffset=0;
    for(size_t i=0;i<count;++i){
      char name[16];pcstats_daily::date(days[i],name,sizeof(name));
      int n=snprintf(reinterpret_cast<char*>(exportBuffer)+exportFill,sizeof(exportBuffer)-exportFill,"DAY %s\r\n",name);
      if(n<=0||size_t(n)>=sizeof(exportBuffer)-exportFill){exportError("too many dates");return;}
      exportFill+=size_t(n);
    }
    constexpr char end[]="DAYS_END\r\n";
    memcpy(exportBuffer+exportFill,end,sizeof(end)-1);exportFill+=sizeof(end)-1;
    exportState=ExportState::TextSending;exportProgress=millis();return;
  }
  if(exportTarget!=ExportTarget::SdDay){
    uint32_t days[64];size_t count=0;
    if(!exportReader().list(days,64,count)||!count){exportError("no daily SD recordings");return;}
    exportDay=days[0];
  }
  if(!exportReader().size(exportDay,exportBytes)){exportError("SD recording unavailable or incomplete");return;}
  exportRead=0;exportOffset=exportFill=0;exportMarker=false;
  exportState=ExportState::SdSending;exportProgress=millis();
}
static void checkCsvCommand() {
  if(!statsCdc) {
    exportState=ExportState::Idle;
    commandLength=0;
    memset(command,0,sizeof(command));
    commandOverflow=false;
    return;
  }
  uint8_t budget=64;
  while(budget-- && statsCdc.available()>0) {
    const int incoming=statsCdc.read();
    if(incoming<0) break;
    const char ch=static_cast<char>(incoming);
    if(ch=='\r' || ch=='\n') {
      if(!commandOverflow && commandLength) {
        command[commandLength]='\0';
        if(modeRestart){statsCdc.print("ERROR restart pending\r\n");}
        else if(exportState==ExportState::Idle&&networkCommand(command)){
          // includes private, case-preserving wizard entry
        }else{
        for(unsigned i=0;i<commandLength;++i)if(command[i]>='A'&&command[i]<='Z')command[i]=char(command[i]+('a'-'A'));
        if(strcmp(command,"getcsv")==0&&exportState==ExportState::Idle){
          requestExport(ExportTarget::Auto);
        }else if(strcmp(command,"getcsv flash")==0&&exportState==ExportState::Idle){
          requestExport(ExportTarget::Flash);
        }else if(strcmp(command,"getcsv sd")==0&&exportState==ExportState::Idle){
          requestExport(ExportTarget::SdLatest);
        }else if(strncmp(command,"getcsv ",7)==0&&exportState==ExportState::Idle){
          uint32_t day;
          if(pcstats_daily::parseDate(command+7,day))requestExport(ExportTarget::SdDay,day);
          else statsCdc.print("ERROR use getcsv YYYY-MM-DD, unsynced, sd or flash\r\n");
        }else if(strcmp(command,"listdays")==0&&exportState==ExportState::Idle){
          requestExport(ExportTarget::List);
        }else if(strcmp(command,"logstatus")==0&&exportState==ExportState::Idle){
          statsCdc.printf("LOG backend=%s healthy=%d sd_mounted=%d sd_failed=%d pending=%u gaps=%lu interval_ms=60000 loss_ms=6000\r\n",
             sdAvailable?"SD":(flashBound()?"FLASH":"NONE"),int(sdAvailable?netRecorder.active()&&netRecorder.writeFailures==0:flashBound()&&logHealthy),int(sdAvailable),int(sdAvailable&&(!netRecorder.active()||netRecorder.writeFailures!=0)),sdAvailable?netRecorder.pending():recordingQueue.count(),(unsigned long)(sdAvailable?netRecorder.dropped():recordingQueue.dropped()));
        } else if((strcmp(command,"fahrenheit")==0 || strcmp(command,"celsius")==0) &&
                  exportState==ExportState::Idle) {
          const auto requested=strcmp(command,"fahrenheit")==0 ?
              pcstats_units::TemperatureUnit::Fahrenheit : pcstats_units::TemperatureUnit::Celsius;
          statsCdc.print(setTemperatureUnit(requested) ?
              (requested==pcstats_units::TemperatureUnit::Fahrenheit?"OK FAHRENHEIT\r\n":"OK CELSIUS\r\n") :
              "ERROR unable to save temperature unit\r\n");
        } else if(strcmp(command,"units")==0 && exportState==ExportState::Idle) {
          statsCdc.print(temperatureUnit==pcstats_units::TemperatureUnit::Fahrenheit?
                        "UNITS FAHRENHEIT\r\n":"UNITS CELSIUS\r\n");
        } else if((strcmp(command,"cablebaseline")==0||strcmp(command,"cablebaseline clear")==0)&&exportState==ExportState::Idle){
          statsCdc.print("ERROR per-PC cable baseline not yet supported\r\n");
        } else if(strcmp(command,"cablestatus")==0 && exportState==ExportState::Idle){
          statsCdc.printf("CABLE GAP current=%.1fC baseline=%s limit=%.1fC warning=%d\r\n",
                  double(cableGap.gap())/10.0,
                  cableGap.baseline()==0xffff?"unset":"set",
                  double(cableGap.threshold())/10.0,int(cableGap.warning()));
        } else if(strcmp(command,"newrun confirm")==0 && exportState==ExportState::Idle) {
          if(newRecording()) statsCdc.print("OK NEW_RUN\r\n");
          else statsCdc.print("ERROR unable to start new run\r\n");
        } else if(strcmp(command,"calibrate")==0 && exportState==ExportState::Idle) {
          openCalibration();
          statsCdc.print(touch.calibrating()?"OK CALIBRATE (touch 4 targets)\r\n":
                         "ERROR resistive touch calibration unavailable\r\n");
        } else if(strcmp(command,"cancelcal")==0 && exportState==ExportState::Idle) {
          touch.cancelCalibration();
          statsCdc.print("OK CANCEL_CAL\r\n");
        } else if(strcmp(command,"touchinfo")==0 && exportState==ExportState::Idle) {
          const auto raw=touch.lastRaw();
          const auto xy=touch.lastMapped();
          statsCdc.printf("TOUCH calibrated=%d calibrating=%d raw=%ld,%ld screen=%d,%d\r\n",
             int(touch.calibrated()),int(touch.calibrating()),long(raw.x),long(raw.y),
             int(xy.x),int(xy.y));
        } else if(strcmp(command,"touchreset confirm")==0 && exportState==ExportState::Idle) {
          statsCdc.print(touch.clearCalibration()?"OK TOUCH_RESET\r\n":
                         "ERROR touch calibration not reset\r\n");
        }
        }
      }
      memset(command,0,sizeof(command));
      commandLength=0;
      commandOverflow=false;
    } else if(!commandOverflow) {
      if(commandLength<sizeof(command)-1)
        command[commandLength++]=ch;
      else commandOverflow=true;
    }
  }
}

static void sendCsvChunk() {
  if(exportState==ExportState::Idle || !statsCdc) return;
  if(exportState==ExportState::Preparing){prepareExport();return;}
  // Never hold an SD file open across loop passes. If the PC abandons the
  // stream, release snapshot protection; no partial export marker is emitted.
  if(uint32_t(millis()-exportProgress)>15000u){exportState=ExportState::Idle;return;}
  if(exportState==ExportState::SdSending||exportState==ExportState::TextSending){
    if(exportOffset==exportFill){
      if(exportState==ExportState::TextSending||exportMarker){exportState=ExportState::Idle;return;}
      exportOffset=0;
      if(exportRead<exportBytes){
        exportFill=exportBytes-exportRead;
        if(exportFill>sizeof(exportBuffer))exportFill=sizeof(exportBuffer);
        if(!exportReader().read(exportDay,exportRead,exportBuffer,exportFill,exportBytes)){
          exportError("SD read failed");return;
        }
        exportRead+=exportFill;
      }else{
        exportFill=pcstats_daily::end(exportDay,exportBytes,reinterpret_cast<char*>(exportBuffer),sizeof(exportBuffer));
        exportMarker=true;
        if(!exportFill){exportError("SD export marker failed");return;}
      }
    }
    const int available=statsCdc.availableForWrite();if(available<=0)return;
    size_t n=exportFill-exportOffset;if(n>512)n=512;if(n>size_t(available))n=available;
    const size_t wrote=statsCdc.write(exportBuffer+exportOffset,n);
    if(wrote){exportOffset+=wrote;exportProgress=millis();}
    return;
  }
  if(exportState==ExportState::Copying) {
    // Snapshot two 4 KB flash sectors per pass, allowing HID/display to run.
    savedCsv.pump(2);exportProgress=millis();
    if(savedCsv.failed()) {
      statsCdc.print("ERROR snapshot failed or sector overwritten\r\n");
      exportState=ExportState::Idle;
    } else if(savedCsv.ready()) {
      exportState=ExportState::Sending;
      csvLineIndex=csvLineSize=csvLineOffset=0;
      csvBoot=0;
    }
    return;
  }
  size_t budget=512;
  while(budget) {
    if(csvLineOffset==csvLineSize) {
      if(csvLineIndex>=savedCsv.lineCount()) {
        exportState=ExportState::Idle;
        return;
      }
      csvLineSize=savedCsv.formatLine(csvLineIndex++,csvBoot,csvLine,sizeof(csvLine));
      csvLineOffset=0;
      if(!csvLineSize) { exportState=ExportState::Idle; return; }
    }
    const int available=statsCdc.availableForWrite();
    if(available<=0) return;
    size_t chunk=csvLineSize-csvLineOffset;
    if(chunk>size_t(available)) chunk=size_t(available);
    if(chunk>budget) chunk=budget;
    const size_t wrote=statsCdc.write(
        reinterpret_cast<const uint8_t*>(csvLine+csvLineOffset),chunk);
    if(!wrote) return;
    csvLineOffset+=wrote;
    budget-=wrote;exportProgress=millis();
  }
}

static void closeResetDialog() {
  if(resetDialog) {
    lv_obj_delete_async(resetDialog);
    resetDialog=nullptr;
  }
}
static void cancelReset(lv_event_t*) { closeResetDialog(); }
static void confirmReset(lv_event_t*) {
  const bool ok=newRecording();
  closeResetDialog();
  (void)ok; // The log state is updated inside newRecording on write failure.
}
static void showResetDialog(lv_event_t*) {
  if(resetDialog) return;
  auto* root=lv_screen_active();
  resetDialog=lv_obj_create(root);
  lv_obj_set_pos(resetDialog,40,73);
  lv_obj_set_size(resetDialog,400,135);
  lv_obj_set_scrollable(resetDialog,false);
  lv_obj_set_style_bg_color(resetDialog,lv_color_hex(0x2A3446),0);
  auto* title=lv_label_create(resetDialog);
  lv_label_set_text(title,"START NEW RECORDING?");
  lv_obj_align(title,LV_ALIGN_TOP_MID,0,-4);
  auto* warning=lv_label_create(resetDialog);
  lv_label_set_text(warning,usingSd?"SD archive kept. Clear graphs/new run?":(flashAllows(netSettings.options.selected)&&legacySelected<0?"Old run hidden from CSV. Export first!":"Only clear displayed graphs."));
  lv_obj_align(warning,LV_ALIGN_TOP_MID,0,25);
  auto* cancel=lv_button_create(resetDialog);
  lv_obj_set_pos(cancel,24,71); lv_obj_set_size(cancel,145,35);
  auto* cancelText=lv_label_create(cancel);
  lv_label_set_text(cancelText,"CANCEL"); lv_obj_center(cancelText);
  lv_obj_add_event_cb(cancel,cancelReset,LV_EVENT_CLICKED,nullptr);
  auto* confirm=lv_button_create(resetDialog);
  lv_obj_set_pos(confirm,207,71); lv_obj_set_size(confirm,145,35);
  lv_obj_set_style_bg_color(confirm,lv_color_hex(0xB94848),0);
  auto* confirmText=lv_label_create(confirm);
  lv_label_set_text(confirmText,"NEW RUN"); lv_obj_center(confirmText);
  lv_obj_add_event_cb(confirm,confirmReset,LV_EVENT_CLICKED,nullptr);
  lv_obj_move_foreground(resetDialog);
}

static void setBacklight(bool on) {
  if (backlight != on) {
    digitalWrite(LCD_BL, on ? HIGH : LOW);
    backlight = on;
  }
}

static void fatalDisplay(const char *message) {
  gfx->fillScreen(0x0000);
  gfx->setTextSize(2);
  gfx->setTextColor(0xFFFF);
  gfx->setCursor(12, 90);
  gfx->println("PC Stats startup failed");
  gfx->setCursor(12, 125);
  gfx->println(message);
  setBacklight(true);
  while (true) delay(1000); // Physical ROM recovery remains available.
}

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
  gfx->draw16bitRGBBitmap(a->x1, a->y1, (uint16_t *)px,
                        lv_area_get_width(a), lv_area_get_height(a));
  lv_display_flush_ready(d);
}

static void roundArea(lv_event_t *e) {
  auto *a = static_cast<lv_area_t *>(lv_event_get_param(e));
  a->x1 &= ~1;
  a->x2 |= 1; // Tested even-column windows for the NV3041A.
}

static void openGauge(uint8_t sensor) {
  if(!touch.calibrating()) graph.show(sensor,identities,millis());
}
static void openCalibration() {
  graph.hide();
  touch.startCalibration(lv_screen_active());
}
static void showCalibration(lv_event_t*) { openCalibration(); }

static void buildDashboard() {
  auto *scr = lv_screen_active();
  lv_obj_remove_style_all(scr);
  lv_obj_set_scrollable(scr, false);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(scr, lv_color_hex(0x151923), 0);
  lv_obj_set_style_text_font(scr, &lv_font_montserrat_14, 0);

  auto *title = lv_label_create(scr);
  lv_label_set_text(title, hostTitle);
  hostLabel=title;
  lv_obj_set_width(title,246);
  lv_label_set_long_mode(title,LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_color(title, lv_color_hex(0xC6D0DF), 0);
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 9, 5);
#if defined(PCSTATS_TOUCH_RESISTIVE) || defined(PCSTATS_TOUCH_CAPACITIVE)
  lv_obj_set_width(title,195);lv_obj_set_pos(title,55,5);
  auto* home=lv_button_create(scr);lv_obj_set_pos(home,2,1);lv_obj_set_size(home,50,23);
  auto* homeText=lv_label_create(home);lv_label_set_text(homeText,LV_SYMBOL_HOME);lv_obj_center(homeText);
  lv_obj_add_event_cb(home,openNetworkMenu,LV_EVENT_CLICKED,nullptr);
#endif

  // Deliberately small, in the top bar: no accidental reset by tapping gauges.
#if defined(PCSTATS_TOUCH_RESISTIVE) || defined(PCSTATS_TOUCH_CAPACITIVE)
  auto* newRun=lv_button_create(scr);
  lv_obj_set_pos(newRun,328,1); lv_obj_set_size(newRun,92,23);
  lv_obj_set_style_radius(newRun,5,0);
  lv_obj_set_style_bg_color(newRun,lv_color_hex(0x394355),0);
  auto* newRunText=lv_label_create(newRun);
  lv_label_set_text(newRunText,"NEW RUN");
  lv_obj_set_style_text_font(newRunText,&lv_font_montserrat_14,0);
  lv_obj_center(newRunText);
  lv_obj_add_event_cb(newRun,showResetDialog,LV_EVENT_CLICKED,nullptr);
#endif

#if defined(PCSTATS_TOUCH_RESISTIVE)
  // Manual four-corner alignment is essential when a board has a mirrored or
  // swapped XPT2046 touch coordinate system. Stored in NVS after calibration.
  auto* calibrate=lv_button_create(scr);
  lv_obj_set_pos(calibrate,425,1); lv_obj_set_size(calibrate,48,23);
  lv_obj_set_style_radius(calibrate,5,0);
  lv_obj_set_style_bg_color(calibrate,lv_color_hex(0x394355),0);
  auto* calText=lv_label_create(calibrate);
  lv_label_set_text(calText,"CAL");
  lv_obj_set_style_text_font(calText,&lv_font_montserrat_14,0);
  lv_obj_center(calText);
  lv_obj_add_event_cb(calibrate,showCalibration,LV_EVENT_CLICKED,nullptr);
#endif

  statusLabel = lv_label_create(scr);
  lv_label_set_text(statusLabel, "WAIT");
  lv_obj_set_style_text_color(statusLabel, lv_color_hex(0xE9B65B), 0);
  lv_obj_set_pos(statusLabel, 260, 5);
  lv_obj_set_width(statusLabel,65);

#if !defined(PCSTATS_TOUCH_RESISTIVE) && !defined(PCSTATS_TOUCH_CAPACITIVE)
  webIpLabel=lv_label_create(scr);lv_obj_set_pos(webIpLabel,328,5);lv_obj_set_width(webIpLabel,150);
  lv_label_set_long_mode(webIpLabel,LV_LABEL_LONG_DOT);lv_label_set_text(webIpLabel,"");
#endif
  dashboard.setTapCallback(openGauge);
  dashboard.build(scr,25,LCD_W,LCD_H-25);
  graph.build(scr);
}

static bool render(pcstats::Phase phase) {
  bool dirty = initialPaint;
  const bool sensors = state.hasSensors();
  const uint8_t cableFaults=(phase==pcstats::Phase::Live && seenCables &&
     pcstats_ext::fresh(millis(),lastCables.received))?lastCables.faults:0;
  const bool cableGapWarning=cableGap.warning();
  if (initialPaint || phase != shownPhase || sensors != shownSensors || logHealthy != shownLogHealthy || usingSd!=shownSdActive ||
      cableFaults!=shownCableFaults || cableGapWarning!=shownCableGapWarning) {
    const char *message = "WAIT";
    uint32_t color = 0xE9B65B;
    if (phase == pcstats::Phase::Live) {
      message = sensors ? (shownTransport==pcstats_source::Transport::USB?
#ifdef LV_SYMBOL_USB
        LV_SYMBOL_USB " USB"
#else
        "USB"
#endif
        :
#ifdef LV_SYMBOL_WIFI
        LV_SYMBOL_WIFI " WiFi"
#else
        "WiFi"
#endif
        ) : "NO DATA";
      color = sensors ? 0x5BD47A : 0xE9B65B;
    } else if (phase == pcstats::Phase::Lost || phase == pcstats::Phase::Asleep) {
      message = "LOST";
      color = 0xEC6464;
    }
    if((!sdAvailable&&flashBound()&&!logHealthy)||(sdAvailable&&selectedHost()>=0&&netRecorder.failed(unsigned(selectedHost())))) { message="LOG ERR"; color=0xEC6464; }
    if(cableFaults) {message=(cableFaults==3)?"AB FAULT":((cableFaults&1)?"A FAULT":"B FAULT");color=0xFF5555;}
    else if(cableGapWarning){message="GAP!";color=0xFF8855;}
    lv_label_set_text(statusLabel, message);
    lv_obj_set_style_text_color(statusLabel, lv_color_hex(color), 0);
      lv_obj_set_pos(statusLabel, 260, 5);
    lv_obj_set_width(statusLabel,65);
    shownPhase = phase;
    shownSensors = sensors;
    shownLogHealthy=logHealthy;shownSdActive=usingSd;
    shownCableFaults=cableFaults;
    shownCableGapWarning=cableGapWarning;
    dirty = true;
  }
  dirty=dashboard.render(latest,identities,phase==pcstats::Phase::Live,
                         cableFaults,cableGapWarning)||dirty;
  initialPaint = false;
  return dirty;
}

#include "net_ui.inc"
#include "web_app.inc"

void setup() {
  pinMode(LCD_BL, OUTPUT);
  digitalWrite(LCD_BL, LOW);
  // Do not start USB if there is nowhere to receive reports.
  const bool queueOk = telemetry.begin();
  if (queueOk) {
    // Both interfaces must register before the composite USB device starts.
    hid.begin();
    statsCdc.setTxTimeoutMs(0); // Do not stall the display when PC stops reading.
    statsCdc.enableReboot(false); // Opening the COM port must not reset the device.
    statsCdc.begin(115200);     // CDC baud is informational, not the USB bitrate.
    USB.begin();
  }
  if (!gfx->begin(LCD_QSPI_HZ)) {
    while (true) delay(1000); // LCD init failed; keep backlight off.
  }
  gfx->fillScreen(0x0000);
  if (!queueOk) fatalDisplay("USB queue failed");
  if (!psramFound()) fatalDisplay("N4R8 PSRAM required");
  void* sourceMem=heap_caps_malloc(sizeof(pcstats_source::Directory),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  if(!sourceMem)fatalDisplay("PC directory allocation failed");
  sourceStore=new(sourceMem) pcstats_source::Directory{};

  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return millis(); });
  auto *disp = lv_display_create(LCD_W, LCD_H);
  if (!disp) fatalDisplay("LCD allocation failed");
  // Same DMA buffer dimensions as the proven full EmojiPad firmware.
  constexpr size_t bytes = LCD_W * 40 * sizeof(uint16_t);
  void *buf1 = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  void *buf2 = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  if (!buf1 || !buf2) fatalDisplay("Draw buffers failed");
  lv_display_set_buffers(disp, buf1, buf2, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, flush);
  lv_display_add_event_cb(disp, roundArea, LV_EVENT_INVALIDATE_AREA, nullptr);
  auto *theme = lv_theme_default_init(disp, lv_color_hex(0x1F6FD1),
                                     lv_palette_main(LV_PALETTE_RED), true, LV_FONT_DEFAULT);
  lv_display_set_theme(disp, theme);
  // 43,201 samples x 24 bytes = 1,036,824 bytes in 8 MB PSRAM.
  historyStore=static_cast<pcstats::HistoryEntry*>(
      heap_caps_calloc(pcstats::HISTORY_CAPACITY,sizeof(pcstats::HistoryEntry),
                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if(!historyStore) fatalDisplay("History PSRAM allocation failed");
  history.attach(historyStore,pcstats::HISTORY_CAPACITY);
  // About 952 KiB extra PSRAM for fixed 20-byte flash-record CSV snapshots.
  auto* csvStore=static_cast<pcstats::LogRecord*>(
      heap_caps_malloc(pcstats::LOG_MAX_RECORDS*sizeof(pcstats::LogRecord),
                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if(csvStore) {
    savedCsv.attach(csvStore,pcstats::LOG_MAX_RECORDS);
    exportMemoryOk=true;
  }
  buildDashboard();
  loadTemperatureUnit();
  pinMode(SDCARD_CS,OUTPUT);digitalWrite(SDCARD_CS,HIGH);
  if(!touch.begin(disp,storageSpi)) fatalDisplay("Touch controller failed");
#if !defined(PCSTATS_TOUCH_RESISTIVE)
  const bool spiReady=storageSpi.begin(SDCARD_SCK,SDCARD_MISO,SDCARD_MOSI,SDCARD_CS);
#else
  const bool spiReady=true; // StatsTouch initialised the same SPI object.
  digitalWrite(TOUCH_SPI_CS,HIGH);
#endif
  bootReason=static_cast<uint16_t>(esp_reset_reason());
  netSettings.load();webConfig.load();wifiMode=netSettings.wifi!=0;
  netBoot=esp_random();
  sdAvailable=spiReady&&sdLog.begin(storageSpi,SDCARD_CS,netBoot);
  usingSd=sdAvailable;
  cableGap=pcstats::CableGap{}; // never apply another PC's USB baseline.
  inspectFlash();netRecorder.begin(sdAvailable,netBoot);netRecorder.configure(webConfig.interval,webConfig.retention);
  if(sdAvailable)webCardBytes=SD.cardSize();
  webImageBytes=ESP.getSketchSize();webFlashBytes=ESP.getFlashChipSize();
  web.identity();web.setPassword(loadWebPassword());network.begin(netSettings);
  if(netSettings.options.selected[0])strcpy(hostTitle,"WAITING FOR PC");
  else strcpy(hostTitle,"SELECT PC");
  if(hostLabel)lv_label_set_text(hostLabel,hostTitle);
  state = pcstats::DisplayState(millis()); // Waiting grace begins at first paint.
}

void loop() {
  const uint32_t now=millis();if(webLastLoop&&uint32_t(now-webLastLoop)>webLoopMaxMs)webLoopMaxMs=now-webLastLoop;webLastLoop=now;
  checkCsvCommand();networkSerialPoll();networkUiPoll();
  unifiedLoop();
}
