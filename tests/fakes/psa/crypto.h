#pragma once
#include <stddef.h>
#include <stdint.h>
#include <openssl/sha.h>
#define PSA_SUCCESS 0
#define PSA_ALG_SHA_256 1
static inline int psa_crypto_init(void){return PSA_SUCCESS;}
static inline int psa_hash_compute(int algorithm,const uint8_t *input,size_t length,uint8_t *out,size_t capacity,size_t *written)
{
    if(algorithm!=PSA_ALG_SHA_256 || capacity<SHA256_DIGEST_LENGTH)return -1;
    if(!SHA256(input,length,out))return -1;
    *written=SHA256_DIGEST_LENGTH;return PSA_SUCCESS;
}
