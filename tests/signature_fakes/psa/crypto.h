#pragma once
#include <stddef.h>
#include <stdint.h>
#include <assert.h>
typedef int psa_status_t;
typedef unsigned psa_key_id_t;
typedef struct {unsigned type,bits,usage,algorithm;} psa_key_attributes_t;
#define PSA_SUCCESS 0
#define PSA_KEY_ATTRIBUTES_INIT {0}
#define PSA_ECC_FAMILY_SECP_R1 1
#define PSA_KEY_TYPE_ECC_PUBLIC_KEY(family) (0x100u+(family))
#define PSA_KEY_USAGE_VERIFY_HASH 2
#define PSA_ALG_SHA_256 3
#define PSA_ALG_ECDSA(hash) (0x200u+(hash))
static inline int psa_crypto_init(void){return PSA_SUCCESS;}
static inline void psa_set_key_type(psa_key_attributes_t *a,unsigned n){a->type=n;}
static inline void psa_set_key_bits(psa_key_attributes_t *a,unsigned n){a->bits=n;}
static inline void psa_set_key_usage_flags(psa_key_attributes_t *a,unsigned n){a->usage=n;}
static inline void psa_set_key_algorithm(psa_key_attributes_t *a,unsigned n){a->algorithm=n;}
static inline void psa_reset_key_attributes(psa_key_attributes_t *a){*a=(psa_key_attributes_t){0};}
int psa_import_key(const psa_key_attributes_t *attributes,const uint8_t *data,size_t size,psa_key_id_t *key);
int psa_verify_hash(psa_key_id_t key,unsigned algorithm,const uint8_t *hash,size_t hash_size,const uint8_t *signature,size_t signature_size);
int psa_destroy_key(psa_key_id_t key);
