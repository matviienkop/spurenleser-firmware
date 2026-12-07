#include "ota_signature.h"
#include "ota_signing_key.h"
#include "psa/crypto.h"
#include <stddef.h>
#include <string.h>

static bool decode_hex(const char *text,unsigned char *out,size_t size)
{
    if(!text || strlen(text)!=size*2 || strspn(text,"0123456789abcdef")!=size*2)return false;
    for(size_t i=0;i<size;i++) {
        unsigned high=text[i*2]<='9'?text[i*2]-'0':text[i*2]-'a'+10;
        unsigned low=text[i*2+1]<='9'?text[i*2+1]-'0':text[i*2+1]-'a'+10;
        out[i]=(unsigned char)((high<<4)|low);
    }
    return true;
}
bool ota_signature_verify(const char *sha256,const char *signature)
{
    unsigned char hash[32],raw[64];
    if(!decode_hex(sha256,hash,sizeof(hash)) || !decode_hex(signature,raw,sizeof(raw)) || psa_crypto_init()!=PSA_SUCCESS)return false;
    psa_key_attributes_t attributes=PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes,PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attributes,256);
    psa_set_key_usage_flags(&attributes,PSA_KEY_USAGE_VERIFY_HASH);
    psa_set_key_algorithm(&attributes,PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    psa_key_id_t key=0;
    psa_status_t status=psa_import_key(&attributes,ota_signing_public_key,sizeof(ota_signing_public_key),&key);
    psa_reset_key_attributes(&attributes);
    if(status!=PSA_SUCCESS)return false;
    status=psa_verify_hash(key,PSA_ALG_ECDSA(PSA_ALG_SHA_256),hash,sizeof(hash),raw,sizeof(raw));
    psa_destroy_key(key);
    return status==PSA_SUCCESS;
}
