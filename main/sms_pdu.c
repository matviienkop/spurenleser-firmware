#include "sms_pdu.h"
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

static int digit(char c)
{
    if (c >= '0' && c <= '9') return c-'0';
    if (c >= 'A' && c <= 'F') return c-'A'+10;
    if (c >= 'a' && c <= 'f') return c-'a'+10;
    return -1;
}
static int gsm_ascii(unsigned c)
{
    if (c == 0) return '@';
    if (c == 2) return '$';
    if (c == 17) return '_';
    if (c == 10 || c == 13) return ' ';
    if (c >= 32 && c <= 122 && c != 36 && c != 64 && !(c >= 91 && c <= 96)) return (int)c;
    return -1;
}
bool sms_decode(const char *hex, char phone[17], char text[161])
{
    size_t count = strlen(hex);
    if (count % 2 || count > 512 || count < 4) return false;
    uint8_t b[256];
    for (size_t i=0;i<count/2;i++) {
        int hi=digit(hex[2*i]),lo=digit(hex[2*i+1]);
        if (hi<0 || lo<0) return false;
        b[i]=(uint8_t)(hi*16+lo);
    }
    count/=2;
    size_t p=1+b[0];
    if (p+3>count || (b[p]&0x43)) return false; // Only single-part SMS-DELIVER, no UDH.
    ++p;
    unsigned digits=b[p++];
    unsigned toa=b[p++];
    if (digits<7 || digits>15 || toa!=0x91 || p+(digits+1)/2+10>count) return false;
    phone[0]='+';
    for (unsigned i=0;i<digits;i++) {
        unsigned d=(b[p+i/2]>>(4*(i%2)))&15;
        if (d>9) return false;
        phone[i+1]=(char)('0'+d);
    }
    phone[digits+1]=0;
    p+=(digits+1)/2;
    if (b[p++]!=0) return false;
    unsigned dcs=b[p++];
    p+=7;
    unsigned length=b[p++];
    if (dcs==0) {
        if (length>160 || p+(length*7+7)/8!=count) return false;
        for (unsigned i=0;i<length;i++) {
            size_t bit=i*7, pos=p+bit/8;
            unsigned value=b[pos]>>(bit%8);
            if (bit%8>1 && pos+1<count) value|=(unsigned)b[pos+1]<<(8-bit%8);
            int c=gsm_ascii(value&127);
            if (c<0) return false;
            text[i]=(char)c;
        }
        text[length]=0;
    } else if (dcs==8) {
        if (length%2 || length>140 || p+length!=count) return false;
        for (unsigned i=0;i<length/2;i++) {
            if (b[p+2*i] || b[p+2*i+1]<32 || b[p+2*i+1]>126) return false;
            text[i]=(char)b[p+2*i+1];
        }
        text[length/2]=0;
    } else return false;
    return true;
}
int sms_encode(const char *phone,const char *text,char *hex,size_t capacity)
{
    size_t digits=strlen(phone), len=strlen(text);
    if (digits<8 || digits>16 || phone[0]!='+' || len>160) return -1;
    --digits;
    uint8_t b[180]={0,1,0};
    size_t p=3;
    b[p++]=(uint8_t)digits;b[p++]=0x91;
    for(size_t i=0;i<digits;i+=2) {
        if(!isdigit((unsigned char)phone[i+1])) return -1;
        unsigned low=phone[i+1]-'0',high=15;
        if(i+1<digits) {if(!isdigit((unsigned char)phone[i+2])) return -1;high=phone[i+2]-'0';}
        b[p++]=(uint8_t)(low|(high<<4));
    }
    b[p++]=0;b[p++]=0;b[p++]=(uint8_t)len;
    for(size_t i=0;i<len;i++) {
        unsigned c=(unsigned char)text[i];
        if(c=='@') c=0;else if(c=='$') c=2;else if(c=='_') c=17;
        else if(c!=10 && c!=13 && gsm_ascii(c)!=(int)c) return -1;
        size_t bit=i*7,pos=p+bit/8;
        b[pos]|=(uint8_t)(c<<(bit%8));
        if(bit%8>1) b[pos+1]|=(uint8_t)(c>>(8-bit%8));
    }
    p+=(len*7+7)/8;
    if(capacity<p*2+1) return -1;
    for(size_t i=0;i<p;i++) snprintf(hex+2*i,3,"%02X",b[i]);
    return (int)p-1;
}

static int unicode_text(const char *text,uint16_t out[268])
{
    const unsigned char *p=(const unsigned char *)text;
    unsigned n=0;
    while(*p) {
        uint32_t c=*p++;
        if(c>=0xc2 && c<=0xdf) {
            if((*p&0xc0)!=0x80) return -1;
            c=((c&31)<<6)|(*p++&63);
        } else if(c>=0xe0 && c<=0xef) {
            unsigned lead=c;
            if((*p&0xc0)!=0x80) return -1;
            c=((c&15)<<6)|(*p++&63);
            if((*p&0xc0)!=0x80) return -1;
            c=(c<<6)|(*p++&63);
            if((lead==0xe0 && c<0x800) || (c>=0xd800 && c<=0xdfff)) return -1;
        } else if(c>=128) return -1;
        if(n==268) return -1;
        out[n++]=(uint16_t)c;
    }
    return (int)n;
}
static bool gsm_text(const char *text)
{
    for(const unsigned char *p=(const unsigned char *)text;*p;p++) {
        if(*p=='\n' || *p=='\r' || *p=='@' || *p=='$' || *p=='_') continue;
        if(gsm_ascii(*p)!=*p) return false;
    }
    return strlen(text)<=160;
}
int sms_part_count(const char *text)
{
    if(gsm_text(text)) return 1;
    uint16_t chars[268];int n=unicode_text(text,chars);
    if(n<0) return -1;
    return n<=70 ? 1 : (n+66)/67;
}
int sms_encode_part(const char *phone,const char *text,unsigned reference,unsigned part,char *hex,size_t capacity)
{
    int parts=sms_part_count(text);
    if(parts<1 || part>=(unsigned)parts) return -1;
    if(gsm_text(text)) return sms_encode(phone,text,hex,capacity);
    uint16_t chars[268];int count=unicode_text(text,chars);
    size_t digits=strlen(phone);
    if(digits<8 || digits>16 || phone[0]!='+') return -1;
    digits--;
    uint8_t bytes[180]={0,parts>1?0x41:0x01,0};size_t p=3;
    bytes[p++]=(uint8_t)digits;bytes[p++]=0x91;
    for(size_t i=0;i<digits;i+=2) {
        if(!isdigit((unsigned char)phone[i+1])) return -1;
        unsigned lo=phone[i+1]-'0',hi=15;
        if(i+1<digits) {if(!isdigit((unsigned char)phone[i+2])) return -1;hi=phone[i+2]-'0';}
        bytes[p++]=(uint8_t)(lo|(hi<<4));
    }
    bytes[p++]=0;bytes[p++]=8;
    unsigned start=parts>1?part*67:0;
    unsigned length=(unsigned)count-start;
    if(parts>1 && length>67) length=67;
    bytes[p++]=(uint8_t)(length*2+(parts>1?6:0));
    if(parts>1) {
        bytes[p++]=5;bytes[p++]=0;bytes[p++]=3;bytes[p++]=(uint8_t)reference;
        bytes[p++]=(uint8_t)parts;bytes[p++]=(uint8_t)(part+1);
    }
    for(unsigned i=0;i<length;i++) {
        bytes[p++]=(uint8_t)(chars[start+i]>>8);bytes[p++]=(uint8_t)chars[start+i];
    }
    if(capacity<p*2+1) return -1;
    for(size_t i=0;i<p;i++) snprintf(hex+2*i,3,"%02X",bytes[i]);
    return (int)p-1;
}
