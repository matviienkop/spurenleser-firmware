#pragma once
#include <stddef.h>
#include <stdint.h>
#define PSA_SUCCESS 0
#define PSA_ALG_SHA_256 1
static inline int psa_crypto_init(void){return 0;}
static inline int psa_hash_compute(int algorithm,const uint8_t *input,size_t length,uint8_t *out,size_t capacity,size_t *written){(void)algorithm;(void)input;(void)length;(void)out;(void)capacity;(void)written;return -1;}
