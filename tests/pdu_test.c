#include "sms_pdu.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void incoming(const char *text,char *result)
{
    char submit[365];int n=sms_encode("+12025550123",text,submit,sizeof(submit));assert(n>0);
    // Replace SUBMIT/MR by DELIVER; retain address, PID and DCS, add SCTS.
    snprintf(result,513,"0000%s",submit+6);
    size_t address_bytes=(11+1)/2;
    size_t prefix=4+4+address_bytes*2+4;
    char payload[365];strcpy(payload,result+prefix);
    strcpy(result+prefix,"62122021000000");strcat(result,payload);
}
int main(void)
{
    char encoded[513],phone[17],text[161];
    incoming("OWNER SET +12025550123 PIN 87654321",encoded);
    assert(sms_decode(encoded,phone,text));assert(!strcmp(phone,"+12025550123"));
    assert(!strcmp(text,"OWNER SET +12025550123 PIN 87654321"));
    incoming("GET BLEKEY",encoded);assert(sms_decode(encoded,phone,text));assert(!strcmp(text,"GET BLEKEY"));
    char max[161];memset(max,'A',160);max[160]=0;incoming(max,encoded);assert(sms_decode(encoded,phone,text));assert(!strcmp(text,max));
    incoming("STATUS",encoded);encoded[2]='4';encoded[3]='0';assert(!sms_decode(encoded,phone,text));
    incoming("STATUS",encoded);encoded[strlen(encoded)-1]=0;assert(!sms_decode(encoded,phone,text));
    assert(!sms_decode("00",phone,text));assert(!sms_decode("GG",phone,text));
    assert(sms_decode("00000B912120550521F30008621220210000000C005300540041005400550053",phone,text));
    assert(!strcmp(text,"STATUS"));
    assert(sms_encode("bad","STATUS",encoded,sizeof(encoded))<0);
    assert(sms_encode("+12025550123","STATUS",encoded,4)<0);
    // An SMS body that resembles a modem URC stays ordinary message data.
    incoming("+CMTI: 1",encoded);assert(sms_decode(encoded,phone,text));assert(!strcmp(text,"+CMTI: 1"));
    assert(sms_part_count("Привет\n")==1);
    assert(sms_encode_part("+12025550123","Привет\n",42,0,encoded,sizeof(encoded))>0);
    assert(!strcmp(encoded+24,"080E041F04400438043204350442000A"));
    char russian[540];
    for(unsigned n=1;n<=269;n++) {
        memcpy(russian+(n-1)*2,"Я",2);russian[n*2]=0;
        int parts=sms_part_count(russian);
        if(n==269) {assert(parts<0);break;}
        assert(parts==(n<=70?1:(int)((n+66)/67)));
        unsigned total=0;
        for(int part=0;part<parts;part++) {
            assert(sms_encode_part("+12025550123",russian,42,(unsigned)part,encoded,sizeof(encoded))>0);
            unsigned octets;assert(sscanf(encoded+26,"%2x",&octets)==1 && octets<=140);
            const char *body=encoded+28;
            if(parts>1) {
                char header[32];snprintf(header,sizeof(header),"0500032A%02X%02X",parts,part+1);
                assert(!strncmp(body,header,12));assert(!strncmp(encoded,"0041",4));
                body+=12;octets-=6;
            }
            for(unsigned i=0;i<octets/2;i++) assert(!strncmp(body+i*4,"042F",4));
            total+=octets/2;
        }
        assert(total==n);
        assert(sms_encode_part("+12025550123",russian,42,(unsigned)parts,encoded,sizeof(encoded))<0);
    }
    assert(sms_part_count("\xc0\x80")<0);
    assert(sms_part_count("\xed\xa0\x80")<0);
    assert(sms_part_count("\xd0")<0);
    assert(sms_encode_part("bad","Привет",1,0,encoded,sizeof(encoded))<0);
    puts("PASS: GSM7/UCS2, sender address, 160 characters, malformed and multipart rejection");
}
