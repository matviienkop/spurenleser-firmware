#include "ota_signature.h"
#include "psa/crypto.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <openssl/evp.h>
#include <openssl/ecdsa.h>
#include <openssl/core_names.h>
#include <openssl/params.h>

static EVP_PKEY *active_key;
static bool fail_import;
int psa_import_key(const psa_key_attributes_t *a,const uint8_t *data,size_t size,psa_key_id_t *key)
{
    assert(a->type==PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
    assert(a->bits==256 && a->usage==PSA_KEY_USAGE_VERIFY_HASH && a->algorithm==PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    assert(size==65 && data[0]==4 && !active_key);
    if(fail_import)return -1;
    char group[]="prime256v1";
    OSSL_PARAM parameters[]={OSSL_PARAM_construct_utf8_string(OSSL_PKEY_PARAM_GROUP_NAME,group,0),
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY,(void *)data,size),OSSL_PARAM_construct_end()};
    EVP_PKEY_CTX *context=EVP_PKEY_CTX_new_from_name(NULL,"EC",NULL);assert(context);
    assert(EVP_PKEY_fromdata_init(context)==1);
    int ok=EVP_PKEY_fromdata(context,&active_key,EVP_PKEY_PUBLIC_KEY,parameters);
    EVP_PKEY_CTX_free(context);*key=1;
    return ok==1?PSA_SUCCESS:-1;
}
int psa_verify_hash(psa_key_id_t key,unsigned algorithm,const uint8_t *hash,size_t hash_size,const uint8_t *signature,size_t signature_size)
{
    assert(key==1 && active_key && algorithm==PSA_ALG_ECDSA(PSA_ALG_SHA_256) && hash_size==32 && signature_size==64);
    ECDSA_SIG *ecdsa=ECDSA_SIG_new();assert(ecdsa);
    assert(ECDSA_SIG_set0(ecdsa,BN_bin2bn(signature,32,NULL),BN_bin2bn(signature+32,32,NULL))==1);
    unsigned char der[80],*cursor=der;int length=i2d_ECDSA_SIG(ecdsa,&cursor);assert(length>0 && length<80);
    ECDSA_SIG_free(ecdsa);
    EVP_PKEY_CTX *context=EVP_PKEY_CTX_new(active_key,NULL);assert(context);
    assert(EVP_PKEY_verify_init(context)==1 && EVP_PKEY_CTX_set_signature_md(context,EVP_sha256())==1);
    int result=EVP_PKEY_verify(context,der,(size_t)length,hash,hash_size);
    EVP_PKEY_CTX_free(context);return result==1?PSA_SUCCESS:-1;
}
int psa_destroy_key(psa_key_id_t key)
{
    assert(key==1 && active_key);EVP_PKEY_free(active_key);active_key=NULL;return PSA_SUCCESS;
}
int main(void)
{
    const char *digest="ac14ad03321dafdd8f7ce7b0053675d0ca8766dea5cc4b47d7e971d2661261ed";
    const char *signature="58802f4b43cb86bb3c1d1b072dbdb8277ac0835a7368949f326be3ba677d5e4a95eba789e492f787120ee77cb931d58363f8bfa48458dd91638f193c2f256b14";
    assert(ota_signature_verify(digest,signature));assert(!active_key);
    char changed[129];strcpy(changed,signature);changed[0]=changed[0]=='0'?'1':'0';
    assert(!ota_signature_verify(digest,changed));assert(!active_key);
    char hash[65];strcpy(hash,digest);hash[0]=hash[0]=='0'?'1':'0';
    assert(!ota_signature_verify(hash,signature));assert(!active_key);
    assert(!ota_signature_verify(digest,"") && !ota_signature_verify("",signature));
    assert(!ota_signature_verify(NULL,signature) && !ota_signature_verify(digest,NULL));
    memset(changed,'0',128);changed[128]=0;assert(!ota_signature_verify(digest,changed));
    changed[0]='Z';assert(!ota_signature_verify(digest,changed));
    fail_import=true;assert(!ota_signature_verify(digest,signature));assert(!active_key);
    puts("PASS: pinned ECDSA key, image digest binding, tampered signatures, malformed input and crypto failure");
}
