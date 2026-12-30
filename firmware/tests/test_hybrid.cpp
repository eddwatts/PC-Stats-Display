#include <cassert>
#include <cstdio>
#include <string>
#include "machine_identity.h"
#include "source_directory.h"
#include "flash_owner.h"
using namespace pcstats_source;
using pcstats_net::Frame;
static const char* A="0123456789abcdef0123456789abcdef";
static const char* B="22222222222222222222222222222222";
static Frame frame(const char* id,const char* name,uint16_t temp){
  Frame f{};strcpy(f.id,id);strcpy(f.name,name);f.sample.valid=1;f.sample.values[0]=temp;return f;
}
int main(){
 // Same byte fixture as the Windows service test (without report ID).
 uint8_t one[]={232,1,0,7,1,35,69,103,137,171,205,239,120,86,52,18};
 uint8_t two[]={232,1,1,7,1,35,69,103,137,171,205,239,120,86,52,18};
 pcstats_machine::Assembler assembler;pcstats_machine::Tag tag{};
 assert(assembler.push(one,16,100));assert(!assembler.consume(7,101,tag));
 assert(!assembler.push(two,16,102));assert(assembler.push(one,16,103));assert(assembler.push(two,16,104));
 assert(!assembler.consume(8,105,tag));assert(assembler.push(one,16,106));assert(assembler.push(two,16,107));
 assert(assembler.consume(7,108,tag)&&!strcmp(tag.id,A)&&tag.connection==0x12345678);
 auto aTag=tag;assert(!assembler.consume(7,109,tag));
 assert(assembler.push(one,16,110));two[12]^=1;assert(!assembler.push(two,16,111));two[12]^=1;
 assert(assembler.push(one,16,112));assert(!assembler.push(two,16,1112));
 // Per-PC transports: one slot per stable identity, equal hostname is not a merge.
 Directory d;auto a=frame(A,"PC",520),b=frame(B,"PC",630),aUsb=frame(A,"PC",521);
 d.network(a,1000);d.network(b,1000);
 auto x=d.usb(aUsb,aTag,1001);assert(x.index==0&&x.newConnection&&d.count()==2);
 Frame got{};uint32_t at;
 assert(d.take(0,1002,true,got,at)&&got.sample.values[0]==521&&d.at(0).source==Transport::USB);
 assert(d.take(1,1002,true,got,at)&&got.sample.values[0]==630&&d.at(1).source==Transport::Wifi);
 d.network(a,2000);assert(!d.take(0,2000,true,got,at)); // no duplicate network sample
 x=d.usb(aUsb,aTag,2001);assert(x.index==0&&!x.newConnection);
 assert(d.take(0,2001,true,got,at));
 // No ID fragment: never migrate fresh USB measurements to an anonymous slot.
 pcstats_machine::Tag empty{};assert(d.usb(aUsb,empty,2002).index<0&&d.count()==2);
 d.network(a,7000);assert(!d.take(0,7000,true,got,at)); // USB still < 6 s old
 assert(d.take(0,8001,true,got,at)&&got.sample.values[0]==520&&d.at(0).source==Transport::Wifi);
 // New cable/handle, same ID: one auto-select event, transport changes but slot doesn't.
 aTag.connection++;x=d.usb(aUsb,aTag,8100);assert(x.index==0&&x.newConnection);
 assert(d.take(0,8100,true,got,at)&&d.at(0).source==Transport::USB);
 x=d.usb(aUsb,aTag,8150);assert(!x.newConnection);
 pcstats_machine::Tag bTag{};strcpy(bTag.id,B);bTag.connection=42;
 x=d.usb(b,bTag,8200);assert(x.index==1&&x.newConnection&&d.count()==2);
 assert(d.preferred(0,8200)==Transport::Wifi&&d.preferred(1,8200)==Transport::USB);
 d.clearNetwork();assert(d.preferred(0,8200)==Transport::None&&d.preferred(1,8200)==Transport::USB);
 // Legacy USB is view-only and never becomes an identified recorder.
 x=d.usb(frame("","LEGACY",400),empty,15000);assert(x.index==2&&x.newConnection&&!d.at(2).identified);
 // Owner generation must match and a different PC can never append to flash.
 pcstats_flash::Owner owner{};assert(!owner.allows(1,A));strcpy(owner.id,A);owner.generation=7;
 assert(owner.allows(7,A)&&!owner.allows(7,B)&&!owner.allows(8,A)&&!owner.allows(7,""));
 puts("PASS E8 atomic identity / USB connection edges / per-PC preference / Wi-Fi fallback / flash generation ownership");
}
