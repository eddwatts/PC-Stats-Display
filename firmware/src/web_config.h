#pragma once
#include <Preferences.h>
#include "web_model.h"
struct WebConfig {
  uint8_t interval=1,retention=30;
  bool valid()const{return pcstats_web::intervalValid(interval)&&pcstats_web::retentionValid(retention);}
  void load(){Preferences p;if(!p.begin("pcstatsweb",true))return;
    WebConfig x{};if(p.getBytesLength("log")==sizeof(x)&&p.getBytes("log",&x,sizeof(x))==sizeof(x)&&x.valid())*this=x;p.end();}
  bool save()const{if(!valid())return false;Preferences p;if(!p.begin("pcstatsweb",false))return false;
    bool ok=p.putBytes("log",this,sizeof(*this))==sizeof(*this);p.end();return ok;}
};

#include "web_auth.h"
inline pcstats_web::PasswordRecord loadWebPassword(){
  pcstats_web::PasswordRecord record{};
  Preferences p;if(!p.begin("pcstatsweb",true))return record;
  if(p.getBytesLength("auth-v1")!=sizeof(record)||
     p.getBytes("auth-v1",&record,sizeof(record))!=sizeof(record)||!record.valid())record={};
  p.end();return record;
}
inline bool saveWebPassword(const pcstats_web::PasswordRecord& record){
  // A zeroed record explicitly disables password login. Keeping the same
  // blob key avoids ambiguous absent-key errors and preserves other settings.
  Preferences p;if(!p.begin("pcstatsweb",false))return false;
  const bool ok=p.putBytes("auth-v1",&record,sizeof(record))==sizeof(record);
  p.end();return ok;
}
