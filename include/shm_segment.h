#ifndef SHM_SEGMENT_H
#define SHM_SEGMENT_H

#include "shm.h"

#define MAX_SEGMENTS 16

typedef struct {
    char name[32];
    shm_offset_t offset;
    size_t size;
} shm_segment_desc_t;

/* Create a segment */
int shm_segment_create(shm_region_t *region,
                       const char *name,
                       size_t size,
                       shm_offset_t *out_offset);

/* Lookup segment */
void *shm_segment_get(shm_region_t *region, const char *name);

#endif