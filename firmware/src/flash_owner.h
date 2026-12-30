#pragma once
#include "net_protocol.h"
namespace pcstats_flash {
struct Owner {
  uint32_t magic=0x32464f50u,generation=0;
  char id[33]{};
  bool valid()const{return magic==0x32464f50u&&memchr(id,0,sizeof(id))&&pcstats_net::hexId(id,32);}
  bool matches(uint32_t gen)const{return valid()&&gen==generation;}
  bool allows(uint32_t gen,const char* candidate)const{return matches(gen)&&candidate&&!strcmp(id,candidate);}
};
}
