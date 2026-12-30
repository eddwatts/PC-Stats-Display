// All network settings, discovery, LVGL and SD access stay on the loop task.
static const char* modeName(pcstats_net::RecordMode m){
  switch(m){case pcstats_net::RecordMode::Off:return "off";case pcstats_net::RecordMode::Displayed:return "displayed";
    case pcstats_net::RecordMode::Selected:return "selected";case pcstats_net::RecordMode::All:return "all";}
  return "off";
}
static void clearSelectedDisplay(){
  state=pcstats::DisplayState(millis());latest={};identities={};lastCables={};seenCables=false;
  cableGap=pcstats::CableGap{};history.attach(historyStore,pcstats::HISTORY_CAPACITY);graph.hide();
  strcpy(hostTitle,"WAITING FOR PC");if(hostLabel)lv_label_set_text(hostLabel,hostTitle);
  initialPaint=true;
}
static bool chooseHost(unsigned i){
  if(exportState!=ExportState::Idle||modeRestart||i>=sources().count())return false;
  const auto& h=sources().at(i);
  if(int(i)==selectedHost())return true;
  const int previous=selectedHost();if(previous>=0)netRecorder.flush(previous);
  if(!h.identified){legacySelected=int(i);}
  else {
    NetSettings cfg=netSettings;strcpy(cfg.options.selected,h.frame.id);
    if(!cfg.save())return false;
    netSettings=cfg;legacySelected=-1;
  }
  clearSelectedDisplay();
  // Paint the cached view immediately rather than wait until the next packet;
  // do not append a duplicate to the recorder.
  if(h.frame.name[0]){strcpy(hostTitle,h.frame.name);if(hostLabel)lv_label_set_text(hostLabel,hostTitle);}
  return true;
}
static bool setRecordMode(pcstats_net::RecordMode mode,int toggle){
  if(!sdAvailable||!netRecorder.active()||exportState!=ExportState::Idle||modeRestart)return false;
  NetSettings cfg=netSettings;cfg.options.mode=mode;
  if(toggle>=0&&(unsigned(toggle)>=sources().count()||!sources().at(unsigned(toggle)).identified||!cfg.options.toggle(sources().at(unsigned(toggle)).frame.id)))return false;
  if(!cfg.save())return false;
  netRecorder.flush();netSettings=cfg;return true;
}
static bool setFlashRecord(bool enabled){
  if(sdAvailable||exportState!=ExportState::Idle||modeRestart)return false;
  NetSettings cfg=netSettings;cfg.flashRecord=enabled;
  if(!cfg.save())return false;
  if(!enabled)recordingQueue.requestFlush();
  netSettings=cfg;return true;
}
static bool bindSelected(){
  int i=selectedHost();if(i<0||!sources().at(unsigned(i)).identified)return false;
  const auto& h=sources().at(unsigned(i));
  return bindFlash(h.frame.id,true);
}
static bool startModeRestart(const NetSettings& cfg){
  if(modeRestart||exportState!=ExportState::Idle||webTransferActive||!cfg.valid())return false;
  pendingNetSettings=cfg;restartBootloader=false;modeRestart=true;restartStarted=millis();
  strcpy(restartMessage,"Flushing recordings before restart");
  netRecorder.flush();recordingQueue.requestFlush();
  return true;
}
static bool startBootloaderRestart(){
  if(modeRestart||exportState!=ExportState::Idle||webTransferActive||resetDialog||touch.calibrating())return false;
  modeRestart=true;restartBootloader=true;restartStarted=millis();
  strcpy(restartMessage,"Flushing recordings before USB bootloader");
  netRecorder.flush();recordingQueue.requestFlush();
  return true;
}
static void handleModeRestart(){
  if(!modeRestart)return;
  const unsigned pending=netRecorder.pending()+recordingQueue.count();
  const auto decision=pcstats::restartDecision(uint32_t(millis()-restartStarted),pending,restartBootloader);
  if(decision==pcstats::RestartDecision::Wait)return;
  if(decision==pcstats::RestartDecision::Cancel){
    modeRestart=false;restartBootloader=false;
    strcpy(restartMessage,"Restart cancelled: recording flush failed");return;
  }
  if(restartBootloader){
    strcpy(restartMessage,"Entering USB bootloader");
    statsCdc.print("USB bootloader; select the new COM port in Web Flasher\r\n");
    // Draw a short message on every board, including the non-touch model.
    auto* notice=lv_obj_create(lv_layer_top());
    if(notice){
      lv_obj_set_size(notice,480,272);lv_obj_center(notice);
      lv_obj_set_style_bg_color(notice,lv_color_hex(0x162030),0);
      lv_obj_set_style_bg_opa(notice,LV_OPA_COVER,0);
      auto* label=lv_label_create(notice);
      if(label){
        lv_label_set_text(label,"USB firmware update\n\nSelect the new COM port in ESP32 Web Flasher.\nUse Update mode (no erase).");
        lv_obj_set_width(label,440);lv_obj_set_style_text_align(label,LV_TEXT_ALIGN_CENTER,0);lv_obj_center(label);
      }
      setBacklight(true);lv_refr_now(nullptr);
    }
    delay(100);
    // Same Arduino TinyUSB API already used by EmojiPad.
    usb_persist_restart(RESTART_BOOTLOADER);
    // Only reached if the platform fails to restart.
    if(notice)lv_obj_delete(notice);
    modeRestart=false;restartBootloader=false;
    strcpy(restartMessage,"Bootloader entry failed");return;
  }
  modeRestart=false;
  if(!pendingNetSettings.save()){strcpy(restartMessage,"Restart cancelled: settings write failed");return;}
  strcpy(restartMessage,"Restarting");
  delay(100);ESP.restart();
}
static bool printable(const char* s,size_t max){
  if(strlen(s)>max)return false;
  for(;*s;++s)if(uint8_t(*s)<32||uint8_t(*s)>126)return false;
  return true;
}
static bool validPassword(const char* s){
  size_t n=strlen(s);if(!printable(s,64))return false;
  if(n==64){for(;*s;++s)if(!((*s>='0'&&*s<='9')||(*s>='a'&&*s<='f')||(*s>='A'&&*s<='F')))return false;return true;}
  return n==0||n>=8;
}
static bool applyWifi(const char* ssid,const char* pass){
  if(!ssid[0]||!printable(ssid,32)||!validPassword(pass))return false;
  NetSettings cfg=netSettings;strcpy(cfg.ssid,ssid);strcpy(cfg.password,pass);cfg.wifi=1;
  if(exportState!=ExportState::Idle||modeRestart||webTransferActive||!cfg.save())return false;
  network.stop();sources().clearNetwork();netSettings=cfg;wifiMode=true;network.begin(netSettings);
  return true;
}
static bool useSource(bool wifi){
  NetSettings cfg=netSettings;cfg.wifi=wifi;
  if(!cfg.valid()||exportState!=ExportState::Idle||modeRestart||webTransferActive||!cfg.save())return false;
  if(netSettings.wifi!=cfg.wifi){network.stop();sources().clearNetwork();netSettings=cfg;wifiMode=wifi;if(wifi)network.begin(netSettings);}
  return true;
}
static bool parseIndex(const char* s,unsigned count,unsigned& i){
  char* end=nullptr;if(!s[0]||*s<'1'||*s>'9')return false;
  unsigned long n=strtoul(s,&end,10);if(*end||n==0||n>count)return false;
  i=unsigned(n-1);return true;
}
enum class SerialSetup:uint8_t{Idle,Scanning,Ssid,Hidden,Password,Pc};
static SerialSetup serialSetup=SerialSetup::Idle;
static uint32_t serialSetupStarted=0;
static char setupSsid[33]{};
static void promptStage(SerialSetup stage){serialSetup=stage;serialSetupStarted=millis();}
static void listPcs(){
  for(unsigned i=0;i<sources().count();++i){
    const auto& h=sources().at(i);
    statsCdc.printf("%u: %s [%s] %s%s\r\n",i+1,h.frame.name,h.frame.id,
       pcstats_source::name(sources().preferred(i,millis(),netSettings.preferUsb)),int(i)==selectedHost()?" (displayed)":"");
  }
  if(!sources().count())statsCdc.print("No PCs discovered yet. Try pcs again in a few seconds.\r\n");
}
static void networkSerialPoll(){
  network.serviceScan();
  if(!statsCdc){serialSetup=SerialSetup::Idle;memset(setupSsid,0,sizeof(setupSsid));memset(command,0,sizeof(command));return;}
  if(serialSetup==SerialSetup::Idle)return;
  if(uint32_t(millis()-serialSetupStarted)>=90000u){
    promptStage(SerialSetup::Idle);statsCdc.print("Setup expired. Run setup again.\r\n");return;
  }
  if(serialSetup==SerialSetup::Scanning&&!network.scanning()){
    for(unsigned i=0;i<network.apCount;++i){const auto& a=network.aps[i];
      statsCdc.printf("%u: %s (%ld dBm)%s\r\n",i+1,a.ssid,long(a.rssi),a.open?" open":"");
    }
    statsCdc.print("Enter Wi-Fi number or hidden for a manual SSID (cancel to exit):\r\n");
    promptStage(SerialSetup::Ssid);
  }
}
static bool networkCommand(const char* line){
  if(serialSetup!=SerialSetup::Idle){
    if(!strcmp(line,"cancel")){promptStage(SerialSetup::Idle);statsCdc.print("OK CANCEL\r\n");return true;}
    unsigned i=0;
    switch(serialSetup){
      case SerialSetup::Scanning:statsCdc.print("Scanning; wait or cancel\r\n");break;
      case SerialSetup::Ssid:
        if(!strcmp(line,"hidden")){promptStage(SerialSetup::Hidden);statsCdc.print("Enter SSID:\r\n");}
        else if(parseIndex(line,network.apCount,i)){strcpy(setupSsid,network.aps[i].ssid);promptStage(SerialSetup::Password);statsCdc.print("Enter Wi-Fi password (- for open network; disable terminal echo):\r\n");}
        else statsCdc.print("Invalid network number\r\n");
        break;
      case SerialSetup::Hidden:
        if(*line&&printable(line,32)){strcpy(setupSsid,line);promptStage(SerialSetup::Password);statsCdc.print("Enter Wi-Fi password (- for open network; disable terminal echo):\r\n");}
        else statsCdc.print("Invalid SSID\r\n");
        break;
      case SerialSetup::Password:
        if(applyWifi(setupSsid,!strcmp(line,"-")?"":line)){promptStage(SerialSetup::Idle);statsCdc.print("OK Wi-Fi saved; connecting\r\n");}
        else statsCdc.print("Invalid password or device busy. Try again or cancel.\r\n");
        break;
      case SerialSetup::Pc:
        if(parseIndex(line,sources().count(),i)&&chooseHost(i)){pendingAuto=-1;promptStage(SerialSetup::Idle);statsCdc.print("OK PC SELECTED\r\n");}
        else statsCdc.print("Invalid PC number or device busy\r\n");
        break;
      default:break;
    }
    return true;
  }
  if(!strcmp(line,"bootloader")){
    statsCdc.print("Connect USB data cable and close exports. Send bootloader confirm to save recordings and enter ROM download mode.\r\n");return true;
  }
  if(!strcmp(line,"bootloader confirm")){
    const bool ok=!networkUiOpen()&&startBootloaderRestart();
    statsCdc.print(ok?"OK flushing before USB bootloader; choose new COM port\r\n":"ERROR device busy\r\n");return true;
  }
  if(!strcmp(line,"setup")||!strcmp(line,"wifi scan")){
    if(modeRestart||networkUiOpen()){statsCdc.print("ERROR device busy\r\n");return true;}
    network.beginScan();promptStage(SerialSetup::Scanning);statsCdc.print("Scanning Wi-Fi...\r\n");return true;
  }
  if(!strcmp(line,"source usb")||!strcmp(line,"source wifi")||!strcmp(line,"wifi on")||!strcmp(line,"wifi off")){
    statsCdc.print(useSource(!strcmp(line,"source wifi")||!strcmp(line,"wifi on"))?"OK network setting applied\r\n":"ERROR no saved Wi-Fi or busy\r\n");return true;
  }
  if(!strcmp(line,"pcs")){listPcs();if(sources().count()){promptStage(SerialSetup::Pc);statsCdc.print("Enter PC number or cancel:\r\n");}return true;}
  if(!strncmp(line,"pc ",3)){unsigned i;pendingAuto=-1;statsCdc.print(parseIndex(line+3,sources().count(),i)&&chooseHost(i)?"OK PC SELECTED\r\n":"ERROR invalid PC or busy\r\n");return true;}
  if(!strncmp(line,"record ",7)){
    const auto* p=line+7;bool ok=false;
    if(!strcmp(p,"off"))ok=sdAvailable?setRecordMode(pcstats_net::RecordMode::Off):setFlashRecord(false);
    else if(!strcmp(p,"on"))ok=!sdAvailable&&setFlashRecord(true);
    else if(!strcmp(p,"displayed"))ok=setRecordMode(pcstats_net::RecordMode::Displayed);
    else if(!strcmp(p,"all"))ok=setRecordMode(pcstats_net::RecordMode::All);
    else if(!strcmp(p,"selected"))ok=setRecordMode(pcstats_net::RecordMode::Selected);
    else if(!strncmp(p,"toggle ",7)){unsigned i;if(parseIndex(p+7,sources().count(),i))ok=setRecordMode(pcstats_net::RecordMode::Selected,int(i));}
    statsCdc.print(ok?"OK recording selection saved\r\n":"ERROR multi-PC requires SD; flash supports record on/off and flash bind confirm\r\n");return true;
  }
  if(!strcmp(line,"flash bind confirm")){
    statsCdc.print(bindSelected()?"OK FLASH_OWNER (previous generation hidden)\r\n":"ERROR flash binding failed; select an identified PC, no SD, export first\r\n");return true;
  }
  if(!strcmp(line,"flashstatus")){
    statsCdc.printf("FLASH owner=%s generation=%lu bound=%d blank=%d enabled=%d healthy=%d pending=%u\r\n",
      flashOwner.valid()?flashOwner.id:"unassigned",(unsigned long)(flashLog.ready()?flashLog.generation():0),
      int(flashBound()),int(flashBlank),int(netSettings.flashRecord),int(logHealthy),recordingQueue.count());return true;
  }
  if(!strncmp(line,"autousb ",8)||!strncmp(line,"preferusb ",10)||!strncmp(line,"remember ",9)){
    NetSettings cfg=netSettings;const bool autoUsb=!strncmp(line,"autousb ",8),prefer=!strncmp(line,"preferusb ",10);
    const char* v=line+(autoUsb?8:(prefer?10:9));
    bool ok=!strcmp(v,"on")||!strcmp(v,"off");
    if(ok){uint8_t on=!strcmp(v,"on");if(autoUsb)cfg.autoUsb=on;else if(prefer)cfg.preferUsb=on;else cfg.remember=on;
      ok=exportState==ExportState::Idle&&!modeRestart&&cfg.save();if(ok){netSettings=cfg;if(!cfg.autoUsb)pendingAuto=-1;}}
    statsCdc.print(ok?"OK setting saved\r\n":"ERROR use on/off\r\n");return true;
  }
  if(!strncmp(line,"ntp ",4)){
    const char* p=line+4;bool ok=*p&&strlen(p)<sizeof(netSettings.ntp);
    for(const char* c=p;*c;++c)if(!((*c>='0'&&*c<='9')||(*c>='a'&&*c<='z')||(*c>='A'&&*c<='Z')||*c=='.'||*c=='-'))ok=false;
    NetSettings cfg=netSettings;if(ok){strcpy(cfg.ntp,!strcmp(p,"off")?"":p);ok=startModeRestart(cfg);}
    statsCdc.print(ok?"OK NTP setting; flushing and restarting\r\n":"ERROR use ntp hostname or ntp off\r\n");return true;
  }
  if(!strcmp(line,"webstatus")){webPrintStatus();return true;}
  if(!strcmp(line,"netstatus")){
    statsCdc.printf("NET mode=%s wifi_status=%d ip=%s multicast=%d hosts=%u rejected=%lu malformed=%lu oversized=%lu\r\n",
      wifiMode?"hybrid":"usb",wifiMode?int(WiFi.status()):0,wifiMode?WiFi.localIP().toString().c_str():"-",int(network.joined()),sources().count(),
      (unsigned long)network.hosts.rejected,(unsigned long)network.malformed,(unsigned long)network.oversized);
    statsCdc.printf("NET selected=%s sd=%d recording=%s pending=%u dropped=%lu write_failures=%lu allocation_failures=%lu ntp=%s utc_ms=%llu restart=%s\r\n",
      netSettings.options.selected,int(netRecorder.active()),sdAvailable?modeName(netSettings.options.mode):(netSettings.flashRecord?"flash":"off"),netRecorder.pending(),(unsigned long)netRecorder.dropped(),
      (unsigned long)netRecorder.writeFailures,(unsigned long)netRecorder.allocationFailures,netSettings.ntp[0]?netSettings.ntp:"off",
      (unsigned long long)network.utc(netSettings),restartMessage);
    statsCdc.printf("SOURCE displayed=%s usb_slot=%d auto_usb=%d prefer_usb=%d remember=%d fused_rejected=%lu\r\n",
      pcstats_source::name(shownTransport),sources().usbIndex(),int(netSettings.autoUsb),int(netSettings.preferUsb),int(netSettings.remember),(unsigned long)sources().rejected);
    return true;
  }
  if(!strcmp(line,"cablebaseline")||!strcmp(line,"cablebaseline clear")){statsCdc.print("ERROR per-PC cable baseline not yet supported; default threshold in use\r\n");return true;}
  return false;
}

// Non-touch models retain exactly the same serial wizard and dispatcher.
// Touch models get a full-screen overlay and the LVGL built-in keyboard.
#if defined(PCSTATS_TOUCH_RESISTIVE)||defined(PCSTATS_TOUCH_CAPACITIVE)
enum class MenuPage:uint8_t{Home,Scan,Networks,Pcs,Recording,RecordPcs,Hidden,Password,Message,FlashConfirm,Preferences,Web,BootConfirm};
static MenuPage menuPage=MenuPage::Home;
static lv_obj_t* menuRoot=nullptr;
static lv_obj_t* menuBody=nullptr;
static lv_obj_t* entry=nullptr;
static char uiSsid[33]{};
static char menuMessage[80]{};
static unsigned displayedCount=0;
static void showMenu(MenuPage page);
static void closeMenu(){if(menuRoot){lv_obj_delete_async(menuRoot);menuRoot=nullptr;menuBody=nullptr;entry=nullptr;}}
static void messageMenu(const char* s){snprintf(menuMessage,sizeof(menuMessage),"%s",s);showMenu(MenuPage::Message);}
static void onMenu(lv_event_t* e){
  const uintptr_t action=reinterpret_cast<uintptr_t>(lv_event_get_user_data(e));
  if(modeRestart)return;
  if(action==1){closeMenu();return;}
  if(action==2){showMenu(MenuPage::Home);return;}
  if(action==3){network.beginScan();showMenu(MenuPage::Scan);return;}
  if(action==4){if(useSource(false))messageMenu("Wi-Fi off; USB telemetry stays active");else messageMenu("Unable to disable Wi-Fi");return;}
  if(action==5){showMenu(MenuPage::Pcs);return;}
  if(action==6){showMenu(MenuPage::Recording);return;}
  if(action==7){showMenu(MenuPage::Hidden);return;}
  if(action==8){if(useSource(true))messageMenu("Wi-Fi enabled; USB remains available");else messageMenu("No saved Wi-Fi or busy");return;}
  if(action==9){NetSettings cfg=netSettings;strcpy(cfg.ntp,cfg.ntp[0]?"":"pool.ntp.org");if(startModeRestart(cfg))messageMenu(restartMessage);else messageMenu("Unable to change NTP");return;}
  if(action>=10&&action<=13){if(setRecordMode(pcstats_net::RecordMode(action-10)))showMenu(MenuPage::Recording);else messageMenu("Recording change failed");return;}
  if(action==15){showMenu(MenuPage::FlashConfirm);return;}
  if(action==16){if(bindSelected())messageMenu("Flash owner saved; old generation hidden");else messageMenu("Select an identified PC; export first");return;}
  if(action==17){if(setFlashRecord(!netSettings.flashRecord))showMenu(MenuPage::Recording);else messageMenu("Setting failed");return;}
  if(action==18){showMenu(MenuPage::Preferences);return;}
  if(action==22){showMenu(MenuPage::Web);return;}
  if(action==23){showMenu(MenuPage::BootConfirm);return;}
  if(action==25){
    const auto next=temperatureUnit==pcstats_units::TemperatureUnit::Celsius?pcstats_units::TemperatureUnit::Fahrenheit:pcstats_units::TemperatureUnit::Celsius;
    if(exportState==ExportState::Idle&&!webTransferActive&&setTemperatureUnit(next))showMenu(MenuPage::Preferences);
    else messageMenu("Temperature setting could not be saved");
    return;
  }
  if(action==24){
    if(serialSetup==SerialSetup::Idle&&startBootloaderRestart())messageMenu(restartMessage);
    else messageMenu("Display busy; try again");return;
  }
  if(action>=19&&action<=21){NetSettings cfg=netSettings;if(action==19)cfg.autoUsb=!cfg.autoUsb;else if(action==20)cfg.preferUsb=!cfg.preferUsb;else cfg.remember=!cfg.remember;
    if(exportState==ExportState::Idle&&!modeRestart&&cfg.save()){netSettings=cfg;if(!cfg.autoUsb)pendingAuto=-1;showMenu(MenuPage::Preferences);}else messageMenu("Setting failed");return;}
  if(action==14){if(sdAvailable&&netRecorder.active())showMenu(MenuPage::RecordPcs);return;}
  if(action>=100&&action<116){unsigned i=action-100;if(i<network.apCount){strcpy(uiSsid,network.aps[i].ssid);showMenu(MenuPage::Password);}return;}
  if(action>=200&&action<216){pendingAuto=-1;if(chooseHost(action-200))closeMenu();else messageMenu("PC selection failed");return;}
  if(action>=300&&action<316){if(setRecordMode(pcstats_net::RecordMode::Selected,int(action-300)))showMenu(MenuPage::RecordPcs);else messageMenu("Cannot change selection (maximum 8 PCs)");return;}
}
static void menuLabel(lv_obj_t* parent,const char* text,int x,int y,int w){
  auto* l=lv_label_create(parent);lv_label_set_text(l,text);lv_obj_set_pos(l,x,y);lv_obj_set_width(l,w);
}
static void menuButton(const char* text,int x,int y,int w,int h,uintptr_t action){
  auto* b=lv_button_create(menuBody);lv_obj_set_pos(b,x,y);lv_obj_set_size(b,w,h);
  auto* l=lv_label_create(b);lv_label_set_text(l,text);lv_obj_set_width(l,w-8);
  lv_label_set_long_mode(l,LV_LABEL_LONG_DOT);lv_obj_set_style_text_align(l,LV_TEXT_ALIGN_CENTER,0);lv_obj_center(l);
  lv_obj_add_event_cb(b,onMenu,LV_EVENT_CLICKED,reinterpret_cast<void*>(action));
}
static void menuKeyboardEvent(lv_event_t* e){
  if(lv_event_get_code(e)==LV_EVENT_CANCEL){showMenu(MenuPage::Home);return;}
  if(lv_event_get_code(e)!=LV_EVENT_READY||!entry)return;
  const char* text=lv_textarea_get_text(entry);
  if(menuPage==MenuPage::Hidden){if(*text&&printable(text,32)){strcpy(uiSsid,text);showMenu(MenuPage::Password);}else messageMenu("Invalid SSID");}
  else if(applyWifi(uiSsid,text)){lv_textarea_set_text(entry,"");messageMenu("Wi-Fi saved; connecting");}
  else {lv_textarea_set_text(entry,"");messageMenu("Invalid Wi-Fi password or device busy");}
}
static void showMenu(MenuPage page){
  closeMenu();menuPage=page;
  menuRoot=lv_obj_create(lv_screen_active());lv_obj_set_size(menuRoot,480,272);lv_obj_align(menuRoot,LV_ALIGN_TOP_LEFT,0,0);
  // Full-screen content area: the theme's default border must not shrink it.
  lv_obj_set_style_pad_all(menuRoot,0,0);lv_obj_set_style_border_width(menuRoot,0,0);
  lv_obj_set_style_radius(menuRoot,0,0);lv_obj_set_scrollable(menuRoot,false);
  lv_obj_set_style_bg_color(menuRoot,lv_color_hex(0x162030),0);lv_obj_move_foreground(menuRoot);
  menuBody=menuRoot;
  const char* title="Network and recordings";
  switch(page){case MenuPage::Scan:title="Scanning Wi-Fi";break;case MenuPage::Networks:title="Select Wi-Fi network";break;case MenuPage::Pcs:title="Select computer";break;case MenuPage::Recording:title="Recording selection";break;case MenuPage::RecordPcs:title="Select PCs to record";break;case MenuPage::Hidden:title="Enter network name";break;case MenuPage::Password:title="Enter password (blank for open Wi-Fi)";break;case MenuPage::Message:title="Network setup";break;case MenuPage::FlashConfirm:title="Change flash recording owner?";break;case MenuPage::Preferences:title="Display preferences";break;case MenuPage::Web:title="Web dashboard";break;case MenuPage::BootConfirm:title="Enter USB bootloader?";break;default:break;}
  menuLabel(menuRoot,title,10,10,365);menuButton("Back",397,3,79,29,page==MenuPage::Home?1:2);
  if(page==MenuPage::Home){
    char line[80];snprintf(line,sizeof(line),"%s | %s",wifiMode?"USB + Wi-Fi":"USB only",wifiMode?(network.joined()?"Receiving multicast":"Connecting / discovering"):"USB telemetry");
    menuLabel(menuRoot,line,10,34,458);
    char url[80];webAddress(url,sizeof(url));menuLabel(menuRoot,url,10,53,458);
    menuButton("Wi-Fi setup",10,76,222,46,3);menuButton("Wi-Fi off",245,76,222,46,4);
    menuButton("Select computer",10,132,222,46,5);menuButton("Wi-Fi on",245,132,222,46,8);
    menuButton("Recording",10,188,222,38,6);
    menuButton("Preferences",245,188,222,38,18);
    menuButton("Web dashboard / code",10,230,222,34,22);
    if(wifiMode)menuButton(netSettings.ntp[0]?"Disable NTP":"Enable NTP",245,230,222,34,9);
  }else if(page==MenuPage::Web){
    char url[80];webAddress(url,sizeof(url));menuLabel(menuRoot,url,10,48,460);
    snprintf(url,sizeof(url),"http://%s.local/",web.hostname());menuLabel(menuRoot,url,10,91,460);
    snprintf(url,sizeof(url),"Access code: %s",web.key());menuLabel(menuRoot,url,10,140,460);
    menuLabel(menuRoot,"Local trusted Wi-Fi only. Recovery code changes on reboot.\nSet an optional password in web Settings.",10,189,460);
  }else if(page==MenuPage::Scan)menuLabel(menuRoot,"Please wait...",10,60,450);
  else if(page==MenuPage::Networks||page==MenuPage::Pcs||page==MenuPage::RecordPcs){
    menuBody=lv_obj_create(menuRoot);lv_obj_set_pos(menuBody,5,39);lv_obj_set_size(menuBody,470,225);lv_obj_set_style_pad_all(menuBody,0,0);
    lv_obj_set_scroll_dir(menuBody,LV_DIR_VER);
    unsigned count=page==MenuPage::Networks?network.apCount:sources().count();
    displayedCount=count;
    if(!count)menuLabel(menuBody,page==MenuPage::Networks?"No networks found":"No computers discovered yet",10,10,430);
    for(unsigned i=0;i<count;++i){
      char name[85];if(page==MenuPage::Networks)snprintf(name,sizeof(name),"%s%s",network.aps[i].ssid,network.aps[i].open?" (open)":"");
      else {const auto& h=sources().at(i);auto selected=netSettings.options;selected.mode=pcstats_net::RecordMode::Selected;snprintf(name,sizeof(name),"%s %s [%s]",page==MenuPage::RecordPcs&&selected.wanted(h.frame.id,true)?"*":"",h.frame.name,pcstats_source::name(sources().preferred(i,millis(),netSettings.preferUsb)));}
      menuButton(name,5+int(i%2)*225,5+int(i/2)*46,220,42,(page==MenuPage::Networks?100:(page==MenuPage::Pcs?200:300))+i);
    }
    if(page==MenuPage::Networks)menuButton("Hidden / manual",5,5+int((count+1)/2)*46,440,42,7);
  }else if(page==MenuPage::Recording){
    if(sdAvailable&&netRecorder.active()){
      char line[64];snprintf(line,sizeof(line),"Current: %s",modeName(netSettings.options.mode));menuLabel(menuRoot,line,12,45,450);
      menuButton("Off",10,82,220,48,10);menuButton("Displayed PC",245,82,220,48,11);
      menuButton("Selected PCs",10,141,220,48,14);menuButton("All discovered PCs",245,141,220,48,13);
    }else if(!sdAvailable){
      menuLabel(menuRoot,flashBound()?"Flash: one saved PC owner":(flashBlank?"Flash: will bind first selected PC":"Flash: old archive protected"),10,43,450);
      if(flashBound())menuLabel(menuRoot,flashOwner.id,10,67,450);
      menuButton(netSettings.flashRecord?"Recording on (toggle)":"Recording off (toggle)",10,100,460,48,17);
      menuButton("Assign displayed PC / new archive",10,164,460,48,15);
    }else menuLabel(menuRoot,"SD recording unavailable",10,52,450);
  }else if(page==MenuPage::FlashConfirm){
    const int i=selectedHost();
    menuLabel(menuRoot,i>=0?sources().at(unsigned(i)).frame.name:"No selected PC",10,47,450);
    menuLabel(menuRoot,"Old flash generation will be hidden. Export first.\nOnly this PC will be recorded to flash.",10,80,450);
    menuButton("Cancel",10,176,220,48,2);menuButton("Confirm new owner",245,176,220,48,16);
  }else if(page==MenuPage::Preferences){
    menuButton(netSettings.autoUsb?"Auto-select USB: ON":"Auto-select USB: OFF",10,39,460,38,19);
    menuButton(netSettings.preferUsb?"Prefer USB: ON":"Prefer USB: OFF",10,84,460,38,20);
    menuButton(netSettings.remember?"Remember PC: ON":"Remember PC: OFF",10,129,460,38,21);
    menuButton(temperatureUnit==pcstats_units::TemperatureUnit::Celsius?"Temperature: Celsius (C)":"Temperature: Fahrenheit (F)",10,174,460,38,25);
    menuButton("USB firmware update",10,219,460,40,23);
  }else if(page==MenuPage::BootConfirm){
    menuLabel(menuRoot,"Connect the USB data cable to your PC.\nRecordings will be saved; the display will stop.\nSelect the new COM port in ESP32 Web Flasher.\nUse Update mode to keep settings and recordings.",10,49,460);
    menuButton("Cancel",10,195,220,52,18);menuButton("Enter bootloader",245,195,222,52,24);
  }else if(page==MenuPage::Hidden||page==MenuPage::Password){
    entry=lv_textarea_create(menuRoot);lv_obj_set_pos(entry,5,36);lv_obj_set_size(entry,470,44);
    lv_textarea_set_one_line(entry,true);lv_textarea_set_max_length(entry,page==MenuPage::Hidden?32:64);
    if(page==MenuPage::Password)lv_textarea_set_password_mode(entry,true);
    // LVGL keyboards start bottom-aligned. Setting y=84 would move the
    // bottom edge 84 px off-screen. Anchor the whole 188 px keyboard at
    // the bottom (y=84..271), leaving the 44 px entry above it.
    auto* kb=lv_keyboard_create(menuRoot);lv_obj_set_size(kb,480,188);
    lv_obj_align(kb,LV_ALIGN_BOTTOM_MID,0,0);
    lv_keyboard_set_textarea(kb,entry);
    lv_obj_add_event_cb(kb,menuKeyboardEvent,LV_EVENT_READY,nullptr);lv_obj_add_event_cb(kb,menuKeyboardEvent,LV_EVENT_CANCEL,nullptr);
  }else if(page==MenuPage::Message)menuLabel(menuRoot,menuMessage,10,70,450);
  menuBody=menuRoot;
}
static void openNetworkMenu(lv_event_t*){
  if(exportState==ExportState::Idle&&!modeRestart&&serialSetup==SerialSetup::Idle&&!touch.calibrating())showMenu(MenuPage::Home);
}
static bool networkUiOpen(){return menuRoot!=nullptr;}
static void networkUiPoll(){
  if(!menuRoot)return;
  if(menuPage==MenuPage::Scan&&!network.scanning())showMenu(MenuPage::Networks);
  // Refresh the PC list only for newly discovered machines; don't reset scroll on every packet.
  else if((menuPage==MenuPage::Pcs||menuPage==MenuPage::RecordPcs)&&displayedCount!=sources().count())showMenu(menuPage);
  else if(menuPage==MenuPage::Message&&strstr(menuMessage,"Flushing")&&!modeRestart)messageMenu(restartMessage);
}
#else
static void openNetworkMenu(lv_event_t*){}
static bool networkUiOpen(){return false;}
static void networkUiPoll(){}
#endif
// Cache USB-only metadata with its connection tag. A stale optional report
// from a different plugged-in PC can never label the fresh E3 measurements.
struct UsbCache {
  pcstats_machine::Tag tag{};
  char hostname[37]{};
  pad_telemetry::Identities ids{};
  pcstats::RecordingClock clock{};
  pcstats_ext::CableSample cables{};
  bool haveCables=false,seen=false;
  uint32_t last=0;
};
static UsbCache usbCache;
static void drainUsb(uint32_t now){
  PadTelemetryHID::Frame raw{};
  bool sample=telemetry.take(raw);
  if(sample){
    if(!raw.tag.id[0]&&usbCache.tag.id[0]&&usbCache.seen&&uint32_t(now-usbCache.last)<pcstats_net::LOST_MS)sample=false;
    else if(!usbCache.seen||!pcstats_machine::same(raw.tag,usbCache.tag)){
      usbCache=UsbCache{};usbCache.tag=raw.tag;usbCache.seen=true;
    }
  }
  PadTelemetryHID::HostFrame host{};
  if(telemetry.takeHost(host)&&usbCache.seen&&pcstats_machine::same(host.tag,usbCache.tag)){
    unsigned n=0;
    for(const char* c=host.hostname.text;*c&&n<36;++c)
      if((*c>='a'&&*c<='z')||(*c>='A'&&*c<='Z')||(*c>='0'&&*c<='9')||*c=='-'||*c=='_')usbCache.hostname[n++]=*c;
    usbCache.hostname[n]=0;
  }
  PadTelemetryHID::ClockFrame clock{};
  if(telemetry.takeClock(clock)&&usbCache.seen&&pcstats_machine::same(clock.tag,usbCache.tag))usbCache.clock.receive(clock);
  PadTelemetryHID::CableFrame cable{};
  if(telemetry.takeCables(cable)&&usbCache.seen&&pcstats_machine::same(cable.tag,usbCache.tag)){
    usbCache.cables=cable;usbCache.haveCables=true;
  }
  for(unsigned i=0;i<2;++i){
    PadTelemetryHID::IdentityFrame name{};
    if(telemetry.takeIdentity(i,name)&&usbCache.seen&&pcstats_machine::same(name.tag,usbCache.tag))usbCache.ids.receive(i,name.identity,name.received);
  }
  usbCache.ids.expire(now);
  if(!sample)return;
  usbCache.last=raw.received;
  pcstats_net::Frame f{};strcpy(f.id,raw.tag.id);strcpy(f.name,usbCache.hostname);
  f.cpu=usbCache.ids.get(0);f.gpu=usbCache.ids.get(1);f.sample=raw.sample;
  f.utc=usbCache.clock.at(raw.received);
  const int existing=sources().find(f.id);
  if(existing>=0){
    const auto& h=sources().at(unsigned(existing));
    if(!f.cpu.name[0])f.cpu=h.net.cpu;
    if(!f.gpu.name[0])f.gpu=h.net.gpu;
  }
  if(usbCache.haveCables&&pcstats_ext::fresh(now,usbCache.cables.received)){
    f.faults=usbCache.cables.faults;
    for(unsigned i=0;i<2;++i)if(usbCache.cables.valid&(1u<<i)){f.sample.valid|=1u<<(6+i);f.sample.values[6+i]=usbCache.cables.values[i];}
  }
  const auto arrival=sources().usb(f,raw.tag,raw.received);
  if(arrival.index>=0&&arrival.newConnection&&(netSettings.autoUsb||selectedHost()<0)){
    pendingAuto=arrival.index;
  }
}
// A single selected-host display, but independent recording and source
// arbitration for each PC. No reboot/clear on a USB <-> Wi-Fi transition.
static void unifiedLoop(){
  uint32_t now=millis();
  const bool wasJoined=network.joined();
  network.poll(netSettings,now,[](unsigned,const pcstats_net::Frame& f,uint32_t at){sources().network(f,at);});
  if(wasJoined&&!network.joined())sources().clearNetwork();
  now=millis();drainUsb(now);now=millis();
  if(pendingAuto>=0&&exportState==ExportState::Idle&&!modeRestart&&!resetDialog&&!networkUiOpen()){
    const unsigned requested=unsigned(pendingAuto);pendingAuto=-1;chooseHost(requested);
  }
  const int displayed=selectedHost();
  auto recordOptions=netSettings.options;if(legacySelected>=0)recordOptions.selected[0]=0;
  for(unsigned i=0;i<sources().count();++i){
    pcstats_net::Frame f{};uint32_t at=0;
    if(!sources().take(i,now,netSettings.preferUsb,f,at))continue;
    const auto& h=sources().at(i);
    if(!modeRestart&&h.identified){
      if(sdAvailable)netRecorder.sample(i,f,at,recordOptions.wanted(f.id,netRecorder.active()),network.utc(netSettings));
      else {
        // Blank flash may automatically bind ONLY the first chosen PC.
        // Existing anonymous or differently-owned archive stays read-only.
        if(int(i)==displayed&&flashBlank&&netSettings.flashRecord)bindFlash(f.id,false,at);
        sampleFlash(f,at);
      }
    }
    if(h.identified)webSample(i,f,at);
    if(int(i)!=displayed)continue;
    if(strcmp(hostTitle,f.name)){strcpy(hostTitle,f.name);if(hostLabel)lv_label_set_text(hostLabel,hostTitle);}
    netNamesChanged=identities.receive(0,f.cpu,at)||netNamesChanged;
    netNamesChanged=identities.receive(1,f.gpu,at)||netNamesChanged;
    latest=f.sample;lastCables={};lastCables.received=at;lastCables.valid=(f.sample.valid>>6)&3;lastCables.faults=f.faults;
    lastCables.values[0]=f.sample.values[6];lastCables.values[1]=f.sample.values[7];seenCables=true;
    auto core=f.sample;core.valid&=0x3f;state.receive(core,at);
    history.record(latest,at);netUpdated=true;everHadTelemetry=true;
  }
  const auto transport=displayed>=0?sources().preferred(unsigned(displayed),now,netSettings.preferUsb):pcstats_source::Transport::None;
  if(transport!=shownTransport){shownTransport=transport;initialPaint=true;}
  const uint32_t failures=netRecorder.writeFailures;
  const bool priorLogHealth=logHealthy;
  netRecorder.poll(sources(),recordOptions,now,network.utc(netSettings),exportState==ExportState::Idle&&!webTransferActive&&!modeRestart);
  pollFlash(now);
  if(failures!=netRecorder.writeFailures||priorLogHealth!=logHealthy)initialPaint=true;
  handleModeRestart();
  const auto phase=state.poll(now);
  if(phase!=pcstats::Phase::Live){seenCables=false;latest.valid&=0x3f;}
  cableGap.update(latest,phase==pcstats::Phase::Live&&seenCables,now);
  history.expire(now);netNamesChanged=identities.expire(now)||netNamesChanged;
  touch.pollCalibration();
  bool standby=!wifiMode&&phase==pcstats::Phase::Asleep&&!touch.calibrating()&&!networkUiOpen();
#if defined(PCSTATS_TOUCH_RESISTIVE)||defined(PCSTATS_TOUCH_CAPACITIVE)
  if(standby){lv_timer_handler();standby=everHadTelemetry&&!touch.recentlyTouched(now)&&!networkUiOpen();}
#endif
  if(standby)setBacklight(false);
  else {
    render(phase);
    if(graph.visible()&&(netNamesChanged||(netUpdated&&uint32_t(now-lastGraphRefreshMs)>=5000u))){graph.refresh(identities,now);lastGraphRefreshMs=now;}
    lv_timer_handler();setBacklight(true);
  }
  netNamesChanged=netUpdated=false;
  sendCsvChunk();webServiceLoop();delay(exportState!=ExportState::Idle?5:30);
}
