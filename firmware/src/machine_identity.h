#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace pcstats_machine {
constexpr uint8_t TYPE=0xe8,VERSION=1;
struct Tag {char id[33]{};uint32_t connection=0;};
inline bool same(const Tag& a,const Tag& b){return a.connection==b.connection&&!strcmp(a.id,b.id);}
class Assembler {
  uint8_t bytes_[16]{},seq_=0;
  uint32_t connection_=0,started_=0;
  bool partial_=false,complete_=false;
 public:
  void reset(){partial_=complete_=false;}
  bool push(const uint8_t* p,size_t len,uint32_t now){
    if(!p||len!=16||p[0]!=TYPE||p[1]!=VERSION||p[2]>1){reset();return false;}
    uint32_t token=0;for(unsigned i=0;i<4;++i)token|=uint32_t(p[12+i])<<(8*i);
    if(!token){reset();return false;}
    if(p[2]==0){reset();seq_=p[3];connection_=token;started_=now;memcpy(bytes_,p+4,8);partial_=true;return true;}
    if(!partial_||seq_!=p[3]||connection_!=token||uint32_t(now-started_)>=1000u){reset();return false;}
    memcpy(bytes_+8,p+4,8);partial_=false;complete_=true;return true;
  }
  bool consume(uint8_t seq,uint32_t now,Tag& tag){
    tag=Tag{};const bool ok=complete_&&seq_==seq&&uint32_t(now-started_)<1000u;reset();
    if(!ok)return false;
    bool nonzero=false;constexpr char digits[]="0123456789abcdef";
    for(unsigned i=0;i<16;++i){nonzero|=bytes_[i]!=0;tag.id[2*i]=digits[bytes_[i]>>4];tag.id[2*i+1]=digits[bytes_[i]&15];}
    if(!nonzero){tag=Tag{};return false;}tag.connection=connection_;return true;
  }
};
}
