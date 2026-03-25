#ifndef SHM_INTERNAL_H
#define SHM_INTERNAL_H

#include <stddef.h>

#include "shm.h"
#include "shm_segment.h"

/*
 * Shared header stored at the beginning of the mapped shared-memory region.
 * This is internal (not part of the public API) but is used by region + segment code.
 */
typedef struct
{
    size_t total_size;
    size_t next_free_offset;
    int initialized;

    int segment_count;
    shm_segment_desc_t segments[MAX_SEGMENTS];
} shm_header_t;

struct shm_region
{
    void *base; /* mmap base */
    size_t size;
    shm_header_t *header; /* points into shared memory */
};

#endif
