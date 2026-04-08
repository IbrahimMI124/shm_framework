#ifndef SHM_SEGMENT_H
#define SHM_SEGMENT_H

#include "shm.h"
#include "shm_lock_generic.h"
#include <stdint.h>

#define MAX_SEGMENTS 16

typedef struct {
    char name[32];
    shm_offset_t offset;
    size_t size;
} shm_segment_desc_t;

/* ================= Segment-local layout =================
 *
 * A segment is a fixed-size block inside the shared region.
 * The block begins with a small header, then an array of locks
 * (lock striping), then the payload bytes.
 *
 * Why this exists:
 * - The region header stores only the segment table (name -> offset -> size).
 * - Each segment stores its own lock configuration + payload layout so that:
 *   - every process can open the segment and learn how to lock it
 *   - the lock kind for a segment is fixed (enforced by metadata)
 *   - multiple locks inside the same segment allow fine-grained locking
 *
 * Lock striping:
 * - A segment can contain lock_count locks.
 * - Callers choose which "location" they are accessing (often an array index).
 * - The framework maps that index to a lock stripe and acquires just that lock.
 */

#define SHM_SEGMENT_MAGIC 0x53454731u /* "SEG1" */

typedef struct
{
    uint32_t magic;
    uint16_t version;
    uint16_t reserved;

    uint32_t initialized;

    shm_lock_kind_t lock_kind;
    uint32_t lock_count;
    uint32_t stripe_shift; /* stripe size = 1<<stripe_shift indices */

    shm_offset_t locks_offset;   /* offset (from region base) to shm_lock_t[lock_count] */
    shm_offset_t payload_offset; /* offset (from region base) to payload bytes */
    size_t payload_size;
} shm_segment_header_t;

typedef struct shm_segment shm_segment_t;

/* Create a segment */
int shm_segment_create(shm_region_t *region,
                       const char *name,
                       size_t size,
                       shm_offset_t *out_offset);

/* Lookup segment */
void *shm_segment_get(shm_region_t *region, const char *name);


/*
 * DESIGN NOTE (USAGE DISCIPLINE)
 *
 * The legacy API `shm_segment_get()` returns a raw pointer to the segment base.
 * For segments that use locking, prefer:
 *   - shm_segment_open()  -> returns a local handle
 *   - shm_segment_lock_*() / shm_segment_unlock_*() -> acquires the segment's
 *     configured lock kind
 *   - shm_segment_payload() -> returns payload pointer
 *
 * This keeps the lock kind fixed per segment and makes it harder to use the
 * wrong lock implementation.
 */

/* Create or open a segment with a fixed lock kind and striped locks.
 * payload_size is the size available to the client (not including header/locks).
 */
int shm_segment_create_ex(shm_region_t *region,
                          const char *name,
                          size_t payload_size,
                          shm_lock_kind_t lock_kind,
                          uint32_t lock_count,
                          uint32_t stripe_shift);

/* Open an existing segment and return a local handle for lock/payload access. */
shm_segment_t *shm_segment_open(shm_region_t *region, const char *name);

void *shm_segment_payload(shm_segment_t *seg);
size_t shm_segment_payload_size(shm_segment_t *seg);
shm_lock_kind_t shm_segment_lock_kind(shm_segment_t *seg);
uint32_t shm_segment_lock_count(shm_segment_t *seg);

/* Locking helpers.
 * - lock/unlock by stripe allows multiple locks at once (caller controls order).
 * - lock/unlock by index maps the index to a stripe using stripe_shift.
 */
uint32_t shm_segment_stripe_for_index(shm_segment_t *seg, size_t index);
void shm_segment_lock_stripe(shm_segment_t *seg, shm_lock_mode_t mode, uint32_t stripe);
void shm_segment_unlock_stripe(shm_segment_t *seg, uint32_t stripe);
void shm_segment_lock_index(shm_segment_t *seg, shm_lock_mode_t mode, size_t index);
void shm_segment_unlock_index(shm_segment_t *seg, size_t index);

/* Free only the local handle (does not destroy shared memory). */
void shm_segment_close(shm_segment_t *seg);

#endif