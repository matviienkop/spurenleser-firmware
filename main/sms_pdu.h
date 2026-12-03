#pragma once
#include <stdbool.h>
#include <stddef.h>
bool sms_decode(const char *hex, char phone[17], char text[161]);
int sms_encode(const char *phone, const char *text, char *hex, size_t capacity);
int sms_part_count(const char *text);
int sms_encode_part(const char *phone, const char *text, unsigned reference, unsigned part,
                    char *hex, size_t capacity);
