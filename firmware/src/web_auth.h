#pragma once
// Password verification only occurs on the HTTP worker, never the display loop.
// NVS holds only a versioned salted PBKDF2 verifier. Session tokens are RAM only.
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <mutex>
#include <esp_random.h>
#include <mbedtls/pkcs5.h>

namespace pcstats_web {
constexpr size_t PASSWORD_MIN=12,PASSWORD_MAX=64;
constexpr uint32_t PASSWORD_MAGIC=0x31575043u;
constexpr unsigned PASSWORD_ROUNDS=20000;
struct PasswordRecord {
  uint32_t magic=0;
  uint8_t salt[16]{},digest[32]{};
  bool valid()const{return magic==PASSWORD_MAGIC;}
};
static_assert(sizeof(PasswordRecord)==52,"NVS password format changed");
inline void forget(void* data,size_t size){
  volatile uint8_t* p=static_cast<volatile uint8_t*>(data);
  while(size--)*p++=0;
}
inline bool passwordValid(const char* text){
  if(!text)return false;
  size_t n=strlen(text);
  if(n<PASSWORD_MIN||n>PASSWORD_MAX||*text==' '||text[n-1]==' ')return false;
  for(size_t i=0;i<n;++i)if(uint8_t(text[i])<32||uint8_t(text[i])>126)return false;
  return true;
}
inline bool sameBytes(const uint8_t* a,const uint8_t* b,size_t n){
  unsigned difference=0;for(size_t i=0;i<n;++i)difference|=a[i]^b[i];return difference==0;
}
inline bool sameHex(const char* a,const char* b,size_t n){
  if(!a||!b||strlen(a)!=n||strlen(b)!=n)return false;
  unsigned difference=0;
  for(size_t i=0;i<n;++i){
    uint8_t c=uint8_t(a[i]);if(c>='A'&&c<='F')c+=('a'-'A');
    difference|=c^uint8_t(b[i]);
  }
  return difference==0;
}
inline bool derivePassword(const char* text,const uint8_t* salt,uint8_t* digest){
  return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,
    reinterpret_cast<const unsigned char*>(text),strlen(text),salt,16,PASSWORD_ROUNDS,32,digest)==0;
}
inline bool makePassword(const char* text,PasswordRecord& out){
  if(!passwordValid(text))return false;
  PasswordRecord record{};
  for(size_t i=0;i<sizeof(record.salt);i+=4){
    const uint32_t random=esp_random();memcpy(record.salt+i,&random,4);
  }
  if(!derivePassword(text,record.salt,record.digest)){forget(&record,sizeof(record));return false;}
  record.magic=PASSWORD_MAGIC;out=record;forget(&record,sizeof(record));return true;
}
class WebAuth {
  // Only bounded copies under the mutex. PBKDF2 is outside the mutex on
  // the worker. NVS commits belong to the loop and invalidate old tokens.
  mutable std::mutex lock_;
  PasswordRecord password_{};
  char session_[33]{};
  uint32_t lastFailure_=0;bool failed_=false; // HTTP worker only
  bool matchSessionLocked(const char* candidate)const{
    return session_[0]&&sameHex(candidate,session_,32);
  }
  unsigned issueSessionLocked(char (&token)[33]){
    failed_=false;
    if(!session_[0]){
      // Called only on a live network connection, with Wi-Fi running.
      for(unsigned i=0;i<4;++i)snprintf(session_+8*i,9,"%08lx",(unsigned long)esp_random());
    }
    memcpy(token,session_,sizeof(session_));
    return 200;
  }
 public:
  bool configured()const{std::lock_guard<std::mutex> lock(lock_);return password_.valid();}
  void replace(const PasswordRecord& p){
    std::lock_guard<std::mutex> lock(lock_);password_=p;forget(session_,sizeof(session_));
  }
  bool authorized(const char* candidate,const char* recovery)const{
    if(sameHex(candidate,recovery,16))return true;
    std::lock_guard<std::mutex> lock(lock_);return matchSessionLocked(candidate);
  }
  // Return 429 only for password guesses. The physical recovery code and
  // valid session are not throttled. Never hold a mutex during PBKDF2.
  unsigned login(const char* candidate,const char* recovery,uint32_t now,char (&token)[33]){
    PasswordRecord record;
    {
      std::lock_guard<std::mutex> lock(lock_);
      if(sameHex(candidate,recovery,16)||matchSessionLocked(candidate))return issueSessionLocked(token);
      record=password_;
    }
    if(!record.valid()||!passwordValid(candidate))return 401;
    if(failed_&&uint32_t(now-lastFailure_)<2000u)return 429;
    uint8_t digest[32]{};
    const bool ok=derivePassword(candidate,record.salt,digest)&&sameBytes(record.digest,digest,32);
    forget(digest,sizeof(digest));
    std::lock_guard<std::mutex> lock(lock_);
    const bool unchanged=sameBytes(reinterpret_cast<const uint8_t*>(&record),reinterpret_cast<const uint8_t*>(&password_),sizeof(record));
    forget(&record,sizeof(record));
    if(!unchanged)return 401;
    if(!ok){lastFailure_=now;failed_=true;return 401;}
    return issueSessionLocked(token);
  }
};
} // namespace pcstats_web
