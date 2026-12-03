#include "flash_ring.h"
#include <string.h>
#define SECTOR_MAGIC UINT32_C(0x31475254)
#define RECORD_MAGIC UINT32_C(0x31525254)
#define COMMIT UINT32_C(0x74696d63)

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static void put32(uint8_t *p, uint32_t n)
{
    for (unsigned i=0;i<4;i++) p[i]=(uint8_t)(n>>(8*i));
}
static uint32_t crc(const uint8_t *p, size_t n)
{
    uint32_t c=UINT32_MAX;
    for(size_t i=0;i<n;i++) {
        c^=p[i];
        for(unsigned b=0;b<8;b++) c=(c>>1)^((0U-(c&1))&UINT32_C(0xedb88320));
    }
    return ~c;
}
static bool valid(const uint8_t *p, uint32_t magic)
{
    return get32(p)==magic && get32(p+508)==COMMIT && get32(p+504)==crc(p,504);
}
static uint64_t generation(const uint8_t *p)
{
    return (uint64_t)get32(p+8) | (uint64_t)get32(p+12)<<32;
}
static bool blank(const uint8_t *p)
{
    for(unsigned i=0;i<RING_SLOT_SIZE;i++) if(p[i]!=255) return false;
    return true;
}
static bool write_slot(flash_ring_t *r, size_t offset, uint8_t *p)
{
    put32(p+504,crc(p,504));
    put32(p+508,COMMIT);
    // Commit is programmed only after the complete body and checksum.
    return r->io.write(r->io.context,offset,p,508) && r->io.write(r->io.context,offset+508,p+508,4);
}
bool flash_ring_open(flash_ring_t *r, ring_io_t io)
{
    *r=(flash_ring_t){.io=io,.slot=8};
    if(io.size<2*RING_SECTOR_SIZE || io.size%RING_SECTOR_SIZE || !io.read || !io.write || !io.erase) return false;
    uint8_t p[RING_SLOT_SIZE];
    for(size_t s=0;s<io.size/RING_SECTOR_SIZE;s++) {
        if(!io.read(io.context,s*RING_SECTOR_SIZE,p,sizeof(p))) return false;
        if(valid(p,SECTOR_MAGIC) && generation(p)>r->generation) {
            r->generation=generation(p);r->sector=s;
        }
    }
    if(r->generation) {
        r->slot=1;
        for(unsigned slot=1;slot<8;slot++) {
            if(!io.read(io.context,r->sector*RING_SECTOR_SIZE+slot*RING_SLOT_SIZE,p,sizeof(p))) return false;
            // A torn record consumes its slot; never program over its partial contents.
            if(!blank(p)) r->slot=slot+1;
        }
    }
    r->ready=true;
    return true;
}
bool flash_ring_append(flash_ring_t *r, const char *data, size_t size)
{
    if(!r->ready || !size || size>RING_PAYLOAD_SIZE) return false;
    uint8_t p[RING_SLOT_SIZE];
    if(r->slot==8) {
        size_t next=r->generation ? (r->sector+1)%(r->io.size/RING_SECTOR_SIZE) : 0;
        if(r->generation==UINT64_MAX) return false;
        memset(p,255,sizeof(p));put32(p,SECTOR_MAGIC);
        uint64_t gen=r->generation+1;
        put32(p+8,(uint32_t)gen);put32(p+12,(uint32_t)(gen>>32));
        if(!r->io.erase(r->io.context,next*RING_SECTOR_SIZE,RING_SECTOR_SIZE) ||
           !write_slot(r,next*RING_SECTOR_SIZE,p)) {r->ready=false;return false;}
        r->sector=next;r->generation=gen;r->slot=1;
    }
    memset(p,255,sizeof(p));put32(p,RECORD_MAGIC);put32(p+4,(uint32_t)size);memcpy(p+8,data,size);
    size_t offset=r->sector*RING_SECTOR_SIZE+r->slot++*RING_SLOT_SIZE;
    if(!write_slot(r,offset,p)) {r->ready=false;return false;}
    return true;
}
bool flash_ring_visit(flash_ring_t *r, ring_visit_fn visit, void *context)
{
    if(!r->ready || !visit) return false;
    if(!r->generation) return true;
    uint8_t p[RING_SLOT_SIZE];
    size_t sectors=r->io.size/RING_SECTOR_SIZE;
    for(size_t i=1;i<=sectors;i++) {
        size_t s=(r->sector+i)%sectors;
        if(!r->io.read(r->io.context,s*RING_SECTOR_SIZE,p,sizeof(p))) return false;
        if(!valid(p,SECTOR_MAGIC)) continue;
        uint64_t gen=generation(p);
        if(!gen || gen>r->generation || r->generation-gen>=sectors) continue;
        for(unsigned slot=1;slot<8;slot++) {
            if(!r->io.read(r->io.context,s*RING_SECTOR_SIZE+slot*RING_SLOT_SIZE,p,sizeof(p))) return false;
            uint32_t n=get32(p+4);
            if(valid(p,RECORD_MAGIC) && n && n<=RING_PAYLOAD_SIZE && !visit(context,(const char *)p+8,n)) return false;
        }
    }
    return true;
}

bool flash_ring_visit_after(flash_ring_t *r,uint64_t after,ring_position_fn visit,void *context)
{
    if(!r->ready || !visit) return false;
    if(!r->generation) return true;
    uint8_t p[RING_SLOT_SIZE];
    size_t sectors=r->io.size/RING_SECTOR_SIZE;
    for(size_t i=1;i<=sectors;i++) {
        size_t s=(r->sector+i)%sectors;
        if(!r->io.read(r->io.context,s*RING_SECTOR_SIZE,p,sizeof(p))) return false;
        if(!valid(p,SECTOR_MAGIC)) continue;
        uint64_t gen=generation(p);
        if(!gen || gen>r->generation || r->generation-gen>=sectors) continue;
        for(unsigned slot=1;slot<8;slot++) {
            if(!r->io.read(r->io.context,s*RING_SECTOR_SIZE+slot*RING_SLOT_SIZE,p,sizeof(p))) return false;
            uint32_t n=get32(p+4);
            if(gen<=UINT64_MAX/8 && gen*8+slot>after && valid(p,RECORD_MAGIC) && n && n<=RING_PAYLOAD_SIZE && !visit(context,gen*8+slot,(const char *)p+8,n)) return false;
        }
    }
    return true;
}
