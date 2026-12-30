#pragma once
#include <stdint.h>
#include <stddef.h>
#include <openssl/evp.h>
enum mbedtls_md_type_t{MBEDTLS_MD_SHA256};
inline int mbedtls_pkcs5_pbkdf2_hmac_ext(mbedtls_md_type_t type,const unsigned char* password,size_t plen,const unsigned char* salt,size_t slen,unsigned rounds,uint32_t length,unsigned char* output){
  if(type!=MBEDTLS_MD_SHA256)return -1;
  return PKCS5_PBKDF2_HMAC(reinterpret_cast<const char*>(password),int(plen),salt,int(slen),int(rounds),EVP_sha256(),int(length),output)==1?0:-1;
}
