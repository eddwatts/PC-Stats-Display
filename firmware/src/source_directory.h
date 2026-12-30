#pragma once
#include "net_protocol.h"
#include "machine_identity.h"
namespace pcstats_source {
enum class Transport:uint8_t{None,USB,Wifi};
constexpr uint32_t USB_GRACE_MS=250;
inline const char* name(Transport t){return t==Transport::USB?"USB":t==Transport::Wifi?"WiFi":"offline";}
struct Host {
  pcstats_net::Frame frame{},net{},usb{};
  uint32_t netAt=0,usbAt=0,netRev=0,usbRev=0,delivered=0;
  Transport source=Transport::None;
  bool netSeen=false,usbSeen=false,identified=true,deliveredOnce=false;
  uint32_t lastDelivered=0;
  bool live(uint32_t now)const{return (usbSeen&&uint32_t(now-usbAt)<pcstats_net::LOST_MS)||(netSeen&&uint32_t(now-netAt)<pcstats_net::LOST_MS);}
};
struct UsbArrival{int index=-1;bool newConnection=false;};
class Directory {
  // Reserve one slot for the USB host (and one for legacy USB view-only).
  // The original packet directory handles network lease/replay validation.
  Host entries_[pcstats_net::MAX_HOSTS]{};
  unsigned count_=0;
  int usbIndex_=-1;
  pcstats_machine::Tag tag_{};
 public:
  uint32_t rejected=0;
  unsigned count()const{return count_;}
  const Host& at(unsigned i)const{return entries_[i];}
  int find(const char* id)const{
    if(!id||!id[0])return -1;
    for(unsigned i=0;i<count_;++i)if(entries_[i].identified&&!strcmp(entries_[i].frame.id,id))return int(i);
    return -1;
  }
  int usbIndex()const{return usbIndex_;}
  Transport preferred(unsigned i,uint32_t now,bool preferUsb=true)const{
    if(i>=count_)return Transport::None;
    const auto& h=entries_[i];
    const bool u=h.usbSeen&&uint32_t(now-h.usbAt)<pcstats_net::LOST_MS;
    const bool n=h.netSeen&&uint32_t(now-h.netAt)<pcstats_net::LOST_MS;
    if(u&&n&&preferUsb){
      // The service emits multicast just before HID. Give its corresponding
      // USB report a short window, rather than waiting the full loss timeout.
      // After fallback, stay on Wi-Fi until a genuinely newer USB sample.
      if(h.source==Transport::Wifi&&h.deliveredOnce&&int32_t(h.usbAt-h.lastDelivered)<=0)return Transport::Wifi;
      if(int32_t(h.netAt-h.usbAt)>int32_t(USB_GRACE_MS)&&uint32_t(now-h.netAt)>=USB_GRACE_MS)return Transport::Wifi;
      return Transport::USB;
    }
    if(n)return Transport::Wifi;
    if(u)return Transport::USB;
    return Transport::None;
  }
  int ensure(const char* id,bool usb){
    int i=find(id);if(i>=0)return i;
    // Keep one slot available for a direct USB host not yet discovered.
    if(count_>=(usb?pcstats_net::MAX_HOSTS:pcstats_net::MAX_HOSTS-1)){++rejected;return -1;}
    if(!pcstats_net::hexId(id,32))return -1;
    i=int(count_++);strcpy(entries_[i].frame.id,id);return i;
  }
  void network(const pcstats_net::Frame& f,uint32_t now){
    int i=ensure(f.id,false);if(i<0)return;auto& h=entries_[i];h.net=f;h.netAt=now;h.netSeen=true;++h.netRev;
    if(!h.frame.name[0])strcpy(h.frame.name,f.name);
  }
  void clearNetwork(){for(unsigned i=0;i<count_;++i)entries_[i].netSeen=false;}
  UsbArrival usb(const pcstats_net::Frame& f,const pcstats_machine::Tag& tag,uint32_t now){
    const bool identified=pcstats_net::hexId(tag.id,32)&&tag.connection;
    // Missing E8 from a currently verified USB connection is not a new host.
    if(!identified&&usbIndex_>=0&&entries_[usbIndex_].identified&&
       entries_[usbIndex_].usbSeen&&uint32_t(now-entries_[usbIndex_].usbAt)<pcstats_net::LOST_MS)return {};
    int index=identified?ensure(tag.id,true):-1;
    if(!identified){
      // Legacy USB is view-only. Never infer flash/SD ownership from a
      // potentially duplicate name or a missing E8 fragment.
      for(unsigned i=0;i<count_;++i)if(!entries_[i].identified){index=int(i);break;}
      if(index<0&&count_<pcstats_net::MAX_HOSTS){index=int(count_++);entries_[index].identified=false;}
    }
    if(index<0)return {};
    auto& h=entries_[index];const bool arrived=index!=usbIndex_||!h.usbSeen||
       (!identified&&uint32_t(now-h.usbAt)>=pcstats_net::LOST_MS)||(identified&&!pcstats_machine::same(tag_,tag));
    if(usbIndex_>=0&&usbIndex_!=index)entries_[usbIndex_].usbSeen=false;
    usbIndex_=index;tag_=tag;h.usb=f;
    if(identified)strcpy(h.usb.id,tag.id);
    if(!h.usb.name[0]&&h.net.name[0])strcpy(h.usb.name,h.net.name);
    if(!h.usb.name[0])strcpy(h.usb.name,identified?"USB-PC":"LEGACY-USB");
    h.usbAt=now;h.usbSeen=true;++h.usbRev;
    if(!h.frame.name[0])strcpy(h.frame.name,h.usb.name);
    return {index,arrived};
  }
  // One chosen stream per PC. The caller only records on true. Network
  // packets received during healthy USB stay cached for immediate fallback.
  bool take(unsigned i,uint32_t now,bool preferUsb,pcstats_net::Frame& result,uint32_t& at){
    auto& h=entries_[i];const auto source=preferred(i,now,preferUsb);
    if(source==Transport::None){h.source=source;return false;}
    const auto rev=source==Transport::USB?h.usbRev:h.netRev;
    if(h.source==source&&h.delivered==rev)return false;
    const bool switched=h.source!=source;
    h.source=source;h.delivered=rev;
    at=source==Transport::USB?h.usbAt:h.netAt;
    // Do not replay an older network cache after switching from USB.
    if(switched&&h.deliveredOnce&&int32_t(at-h.lastDelivered)<=0)return false;
    h.frame=source==Transport::USB?h.usb:h.net;
    h.lastDelivered=at;h.deliveredOnce=true;result=h.frame;return true;
  }
};
}
