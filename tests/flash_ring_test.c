#include "flash_ring.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
static unsigned char memory[3*RING_SECTOR_SIZE];
static unsigned erases[3];
static int remaining=INT_MAX;
static bool read_bytes(void *ctx,size_t offset,void *data,size_t size)
{
    (void)ctx;assert(offset+size<=sizeof(memory));memcpy(data,memory+offset,size);return true;
}
static bool write_bytes(void *ctx,size_t offset,const void *data,size_t size)
{
    (void)ctx;assert(offset+size<=sizeof(memory));const unsigned char *p=data;
    for(size_t i=0;i<size;i++) {
        if(!remaining) return false;
        remaining--;assert((memory[offset+i]&p[i])==p[i]);memory[offset+i]&=p[i];
    }
    return true;
}
static bool erase_bytes(void *ctx,size_t offset,size_t size)
{
    (void)ctx;assert(offset%4096==0 && size==4096);erases[offset/4096]++;
    for(size_t i=0;i<size;i++) {
        if(!remaining) return false;
        remaining--;memory[offset+i]=255;
    }
    return true;
}
static ring_io_t io={NULL,sizeof(memory),read_bytes,write_bytes,erase_bytes};
static void reset(void)
{
    memset(memory,255,sizeof(memory));memset(erases,0,sizeof(erases));remaining=INT_MAX;
}
static bool append(flash_ring_t *r,unsigned n)
{
    char text[32];int size=snprintf(text,sizeof(text),"record-%u",n);
    return flash_ring_append(r,text,(size_t)size);
}
static unsigned count,last;
static bool collect(void *ctx,const char *data,size_t size)
{
    (void)ctx;char text[497];assert(size<sizeof(text));memcpy(text,data,size);text[size]=0;
    unsigned n;assert(sscanf(text,"record-%u",&n)==1);
    if(count) assert(n>last);
    count++;last=n;return true;
}
static void scan(flash_ring_t *r)
{
    count=0;last=0;assert(flash_ring_visit(r,collect,NULL));
}
int main(void)
{
    flash_ring_t r;
    reset();assert(flash_ring_open(&r,io));scan(&r);assert(!count);
    for(unsigned n=1;n<=210;n++) {
        assert(append(&r,n));assert(flash_ring_open(&r,io));
    }
    scan(&r);assert(count==21 && last==210);
    assert(erases[0]==10 && erases[1]==10 && erases[2]==10);
    assert(append(&r,211));scan(&r);assert(count==15 && last==211);
    char large[497]={0};assert(!flash_ring_append(&r,large,sizeof(large)));
    // Cut power at every byte boundary of a record, including its commit marker.
    for(int cut=0;cut<=512;cut++) {
        reset();assert(flash_ring_open(&r,io));assert(append(&r,1));remaining=cut;
        bool ok=append(&r,2);assert(ok==(cut==512));remaining=INT_MAX;
        assert(flash_ring_open(&r,io));scan(&r);assert(count==(ok?2U:1U));
        assert(append(&r,3));assert(flash_ring_open(&r,io));scan(&r);assert(last==3);
    }
    // Interrupt sector recycling, its header, or the first new record.
    for(int cut=0;cut<=5120;cut+=13) {
        reset();assert(flash_ring_open(&r,io));
        for(unsigned n=1;n<=21;n++) assert(append(&r,n));
        remaining=cut;(void)append(&r,22);remaining=INT_MAX;
        assert(flash_ring_open(&r,io));scan(&r);assert(count>=14 && last>=21);
        assert(append(&r,23));assert(flash_ring_open(&r,io));scan(&r);assert(last==23);
    }
    reset();assert(flash_ring_open(&r,io));assert(append(&r,1));assert(append(&r,2));
    memory[512+10]^=1;scan(&r);assert(count==1 && last==2);
    puts("Flash ring tests passed: wrap, wear distribution, reboot, torn writes/erase, CRC");
}
