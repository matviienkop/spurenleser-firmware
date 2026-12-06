#pragma once
#include <stdbool.h>
#define OTA_SIGNATURE_ALGORITHM "ecdsa-p256-sha256"
#define OTA_SIGNING_KEY_ID "spurtrak-ota-p256-v1"
bool ota_signature_verify(const char *sha256,const char *signature);
