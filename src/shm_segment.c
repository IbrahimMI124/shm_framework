#include "shm_segment.h"
#include "shm_region.h"
#include "shm_internal.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/*
 * SEGMENT TABLE
 *
 * The region header maintains a small fixed-size table of segments.
 * Each entry stores:
 *   name -> offset -> size
 *
 * This allows any process that maps the region to discover the location
 * of a named segment, then interpret the bytes at that offset.
 */
static shm_segment_desc_t *find_desc(shm_header_t *header, const char *name)
{
    for (int i = 0; i < header->segment_count; i++)
    {
        if (strncmp(header->segments[i].name, name, sizeof(header->segments[i].name)) == 0)
        {
            return &header->segments[i];
        }
    }
    return NULL;
}

struct shm_segment
{
    shm_region_t *region;
    shm_segment_header_t *hdr;
    shm_lock_t *locks;
    void *payload;
};

static size_t align_up(size_t value, size_t align)
{
    return (value + (align - 1)) & ~(align - 1);
}

int shm_segment_create(shm_region_t *region,
                       const char *name,
                      size_t size,
                       shm_offset_t *out_offset) {
    if (!region || !name || !out_offset)
    {
        return -1;
    }

    shm_header_t *header = region->header;
    shm_segment_desc_t *existing = find_desc(header, name);
    if (existing)
    {
        *out_offset = existing->offset;
        return 0;
    }

    if (header->segment_count >= MAX_SEGMENTS)
    {
        fprintf(stderr, "segment table full (MAX_SEGMENTS=%d)\n", MAX_SEGMENTS);
        return -1;
    }

    void *ptr = shm_alloc(region, size);
    if (!ptr)
    {
        return -1;
    }
    memset(ptr, 0, size);

    shm_offset_t offset = shm_offset(region, ptr);
    shm_segment_desc_t *desc = &header->segments[header->segment_count];
    memset(desc, 0, sizeof(*desc));
    strncpy(desc->name, name, sizeof(desc->name) - 1);
    desc->name[sizeof(desc->name) - 1] = '\0';
    desc->offset = offset;
    desc->size = size;
    header->segment_count++;

    *out_offset = offset;
    return 0;
}

void *shm_segment_get(shm_region_t *region, const char *name) {
    if (!region || !name)
    {
        return NULL;
    }

    shm_segment_desc_t *desc = find_desc(region->header, name);
    if (!desc)
    {
        return NULL;
    }
    return shm_ptr(region, desc->offset);
}

int shm_segment_create_ex(shm_region_t *region,
                          const char *name,
                          size_t payload_size,
                          shm_lock_kind_t lock_kind,
                          uint32_t lock_count,
                          uint32_t stripe_shift)
{
    /*
     * SEGMENT-LOCAL INITIALIZATION
     *
     * We allocate one fixed-size block for the segment and lay it out as:
     *   [shm_segment_header_t][shm_lock_t locks[lock_count]][payload bytes]
     *
     * The header encodes the lock kind/count and offsets to locks/payload so
     * every process can open the segment and use the correct lock type.
     */
    if (!region || !name)
    {
        return -1;
    }

    if (lock_kind == SHM_LOCK_NONE)
    {
        lock_count = 0;
        stripe_shift = 0;
    }

    if (lock_kind != SHM_LOCK_NONE && lock_count == 0)
    {
        fprintf(stderr, "lock_count must be > 0 for locked segments\n");
        return -1;
    }

    size_t header_size = align_up(sizeof(shm_segment_header_t), 8);
    size_t locks_size = (size_t)lock_count * sizeof(shm_lock_t);
    locks_size = align_up(locks_size, 8);
    size_t total_size = header_size + locks_size + align_up(payload_size, 8);

    shm_offset_t seg_offset;
    if (shm_segment_create(region, name, total_size, &seg_offset) != 0)
    {
        return -1;
    }

    void *seg_base = shm_ptr(region, seg_offset);
    shm_segment_header_t *hdr = (shm_segment_header_t *)seg_base;

    /* If already initialized, verify it matches expected config. */
    if (hdr->magic == SHM_SEGMENT_MAGIC && hdr->initialized)
    {
        /*
         * If the segment already exists (e.g., re-running the creator), we
         * treat create_ex as idempotent but we must ensure the configuration
         * matches. Otherwise we'd have two processes disagreeing on layout.
         */
        if (hdr->lock_kind != lock_kind || hdr->lock_count != lock_count || hdr->stripe_shift != stripe_shift || hdr->payload_size != payload_size)
        {
            fprintf(stderr, "segment '%s' exists with different configuration\n", name);
            return -1;
        }
        return 0;
    }

    /* Creator initializes segment-local header + locks + payload layout. */
    memset(seg_base, 0, total_size);

    hdr->magic = SHM_SEGMENT_MAGIC;
    hdr->version = 1;
    hdr->initialized = 0;
    hdr->lock_kind = lock_kind;
    hdr->lock_count = lock_count;
    hdr->stripe_shift = stripe_shift;
    hdr->payload_size = payload_size;

    char *p = (char *)seg_base;
    shm_lock_t *locks = (shm_lock_t *)(p + header_size);
    void *payload = (void *)(p + header_size + locks_size);

    hdr->locks_offset = shm_offset(region, locks);
    hdr->payload_offset = shm_offset(region, payload);

    /* Initialize each lock in shared memory with PTHREAD_PROCESS_SHARED. */
    for (uint32_t i = 0; i < lock_count; i++)
    {
        if (shm_lock_init(&locks[i], lock_kind) != 0)
        {
            fprintf(stderr, "failed to init lock %u for segment '%s'\n", i, name);
            return -1;
        }
    }

    hdr->initialized = 1;
    return 0;
}

shm_segment_t *shm_segment_open(shm_region_t *region, const char *name)
{
    /*
     * OPEN SEGMENT HANDLE
     *
     * - resolves name -> segment base via the region's segment table
     * - validates segment-local header
     * - computes process-local pointers to locks and payload using offsets
     */
    if (!region || !name)
    {
        return NULL;
    }

    void *seg_base = shm_segment_get(region, name);
    if (!seg_base)
    {
        return NULL;
    }

    shm_segment_header_t *hdr = (shm_segment_header_t *)seg_base;
    if (hdr->magic != SHM_SEGMENT_MAGIC || !hdr->initialized)
    {
        fprintf(stderr, "segment '%s' not initialized\n", name);
        return NULL;
    }

    shm_segment_t *seg = (shm_segment_t *)calloc(1, sizeof(*seg));
    if (!seg)
    {
        return NULL;
    }

    seg->region = region;
    seg->hdr = hdr;
    seg->locks = (shm_lock_t *)shm_ptr(region, hdr->locks_offset);
    seg->payload = shm_ptr(region, hdr->payload_offset);
    return seg;
}

void *shm_segment_payload(shm_segment_t *seg)
{
    return seg ? seg->payload : NULL;
}

size_t shm_segment_payload_size(shm_segment_t *seg)
{
    return seg ? seg->hdr->payload_size : 0;
}

shm_lock_kind_t shm_segment_lock_kind(shm_segment_t *seg)
{
    return seg ? seg->hdr->lock_kind : SHM_LOCK_NONE;
}

uint32_t shm_segment_lock_count(shm_segment_t *seg)
{
    return seg ? seg->hdr->lock_count : 0;
}

uint32_t shm_segment_stripe_for_index(shm_segment_t *seg, size_t index)
{
    /*
     * INDEX -> STRIPE MAPPING
     *
     * stripe_shift groups adjacent indices together. For example:
     * - lock_count=64, stripe_shift=4 => each lock covers 16 indices.
     *
     * Different indices can map to different stripes, allowing multiple
     * processes to lock different locations concurrently.
     */
    if (!seg || seg->hdr->lock_count == 0)
    {
        return 0;
    }
    size_t stripe = index;
    if (seg->hdr->stripe_shift < (8U * sizeof(size_t)))
    {
        stripe = index >> seg->hdr->stripe_shift;
    }
    return (uint32_t)(stripe % seg->hdr->lock_count);
}

void shm_segment_lock_stripe(shm_segment_t *seg, shm_lock_mode_t mode, uint32_t stripe)
{
    if (!seg || seg->hdr->lock_kind == SHM_LOCK_NONE)
    {
        return;
    }
    if (seg->hdr->lock_count == 0)
    {
        return;
    }
    stripe %= seg->hdr->lock_count;
    shm_lock_acquire(&seg->locks[stripe], mode);
}

void shm_segment_unlock_stripe(shm_segment_t *seg, uint32_t stripe)
{
    if (!seg || seg->hdr->lock_kind == SHM_LOCK_NONE)
    {
        return;
    }
    if (seg->hdr->lock_count == 0)
    {
        return;
    }
    stripe %= seg->hdr->lock_count;
    shm_lock_release(&seg->locks[stripe]);
}

void shm_segment_lock_index(shm_segment_t *seg, shm_lock_mode_t mode, size_t index)
{
    shm_segment_lock_stripe(seg, mode, shm_segment_stripe_for_index(seg, index));
}

void shm_segment_unlock_index(shm_segment_t *seg, size_t index)
{
    shm_segment_unlock_stripe(seg, shm_segment_stripe_for_index(seg, index));
}

void shm_segment_close(shm_segment_t *seg)
{
    free(seg);
}