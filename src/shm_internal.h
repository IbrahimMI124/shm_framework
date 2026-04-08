#ifndef SHM_INTERNAL_H
#define SHM_INTERNAL_H

#include <stddef.h>

#include "shm.h"
#include "shm_segment.h"

/*
 * INTERNAL LAYOUT (REGION HEADER)
 *
 * The shared memory region is one contiguous mmap()'d block. The very first bytes
 * of that block are reserved for this header, which is shared by all processes.
 *
 * - Provides a stable, discoverable metadata area for the whole region.
 * - Stores allocator state (bump-pointer) so allocations are consistent.
 * - Stores the segment table so any process can find segments by name.
 *
 * Placement:
 *   region->base points to the start of mmap() and header == (shm_header_t*)base.
 */
typedef struct
{
    size_t total_size;
    size_t next_free_offset;
    int initialized;

    int segment_count;
    shm_segment_desc_t segments[MAX_SEGMENTS];
} shm_header_t;

/*
 * INTERNAL REGION HANDLE
 *
 * This is the in-process bookkeeping for a mapped region. The pointer fields
 * (base/header) are process-local addresses, but they refer to shared pages.
 */
struct shm_region
{
    void *base; /* mmap base */
    size_t size;
    shm_header_t *header; /* points into shared memory */
};

#endif
