#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define RING_SECTOR_SIZE 4096
#define RING_SLOT_SIZE 512
#define RING_PAYLOAD_SIZE 496

typedef struct {
    void *context;
    size_t size;
    bool (*read)(void *, size_t, void *, size_t);
    bool (*write)(void *, size_t, const void *, size_t);
    bool (*erase)(void *, size_t, size_t);
} ring_io_t;
typedef struct {
    ring_io_t io;
    uint64_t generation;
    size_t sector;
    unsigned slot;
    bool ready;
} flash_ring_t;
typedef bool (*ring_visit_fn)(void *, const char *, size_t);
bool flash_ring_open(flash_ring_t *ring, ring_io_t io);
bool flash_ring_append(flash_ring_t *ring, const char *data, size_t size);
bool flash_ring_visit(flash_ring_t *ring, ring_visit_fn visit, void *context);
typedef bool (*ring_position_fn)(void *,uint64_t,const char *,size_t);
bool flash_ring_visit_after(flash_ring_t *ring,uint64_t after,ring_position_fn visit,void *context);
