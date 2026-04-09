#include "shm_region.h"
#include "shm_segment.h"
#include "shm_lock_generic.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h> /* fork */

/*
 * DEMO PURPOSE
 *
 * This program demonstrates the framework's intended usage:
 * 1) A single creator process creates the shared region and initializes named
 *    segments (fixed-size blocks) inside it.
 * 2) Multiple worker processes (children) attach to the same region, open the
 *    segments by name via the shared segment table, and update shared data.
 * 3) One segment is intentionally left unlocked to show lost updates (data races).
 * 4) Another segment uses striped locks so multiple processes can lock different
 *    locations (indices) concurrently while still being correct.
 * 5) A third segment uses striped RW locks (read/write locks). Writers take a
 *    write lock; readers can take a read lock. This demonstrates correctness
 *    of the RW-lock path as well.
 */

typedef struct
{
    int values[1024];
} int_array_1024_t;

/*
 * CHILD WORKER
 *
 * - Attaches to the already-created shared memory region.
 * - Resolves two segments by name:
 *   - "arr_nolock": raw payload with no locking (unsafe)
 *   - "arr_mutex_striped": segment with a segment-local header + an array of
 *     locks + payload. We open it as a handle so we always use its configured
 *     lock kind.
 * - For each iteration, we pick a random index and increment it in both arrays.
 *   The locked segment uses shm_segment_lock_index(), which maps index -> stripe
 *   and acquires only that stripe lock.
 */

static void child_work(const char *name, int iters)
{
    shm_region_t *r = shm_region_attach(name);
    if (!r)
    {
        _exit(2);
    }

    int_array_1024_t *nl = (int_array_1024_t *)shm_segment_get(r, "arr_nolock");
    shm_segment_t *seg = shm_segment_open(r, "arr_mutex_striped");
    int_array_1024_t *mx = (int_array_1024_t *)shm_segment_payload(seg);
    shm_segment_t *seg_rw = shm_segment_open(r, "arr_rwlock_striped");
    int_array_1024_t *rw = (int_array_1024_t *)shm_segment_payload(seg_rw);
    if (!nl || !seg || !mx || !seg_rw || !rw)
    {
        _exit(3);
    }

    unsigned int seed = (unsigned int)getpid();

    for (int i = 0; i < iters; i++)
    {
        size_t idx = (size_t)(rand_r(&seed) % 1024);
        /*
         * This increment is intentionally unsafe:
         * ++ is a read-modify-write sequence and concurrent processes can lose
         * updates when they interleave.
         */
        nl->values[idx]++;

        /*
         * This increment is protected by the segment's striped locks.
         * Different indices usually map to different stripes, allowing parallel
         * updates to different parts of the array.
         */
        shm_segment_lock_index(seg, SHM_LOCK_WRITE, idx);
        mx->values[idx]++;
        shm_segment_unlock_index(seg, idx);

        /* RW-lock segment: writers use a write lock for updates. */
        shm_segment_lock_index(seg_rw, SHM_LOCK_WRITE, idx);
        rw->values[idx]++;
        shm_segment_unlock_index(seg_rw, idx);

        /* Occasionally perform a read under a read lock (demonstration). */
        if ((i & 0x3FFF) == 0)
        {
            shm_segment_lock_index(seg_rw, SHM_LOCK_READ, idx);
            (void)rw->values[idx];
            shm_segment_unlock_index(seg_rw, idx);
        }
    }

    shm_segment_close(seg);
    shm_segment_close(seg_rw);
    _exit(0);
}

int main(void)
{
    /*
     * CREATOR PROCESS
     *
     * Creates a shared memory region and initializes segments.
     * Re-running the demo is safe because segment creation is idempotent
     * (existing segments are reused if configuration matches).
     */
    const char *shm_name = "/myshm";
    const int children = 8;
    const int iters = 200000;

    shm_region_t *region = shm_region_create(shm_name, 1024 * 1024);
    if (!region)
    {
        return 1;
    }

    /*
     * Segment 1: plain shared array with NO locking.
     * This is here only to show what goes wrong without synchronization.
     */
    shm_offset_t off;
    if (shm_segment_create(region, "arr_nolock", sizeof(int_array_1024_t), &off) != 0)
    {
        return 1;
    }

    /*
     * Segment 2: same array payload, but protected by striped locks.
     *
     * Configuration:
     * - lock kind: mutex (exclusive)
     * - lock_count: 64 stripes
     * - stripe_shift: 4  => stripe size is 16 indices per lock
     *
     * This allows multiple processes to lock different parts of the array
     * concurrently (different stripes) while still being correct.
     */
    if (shm_segment_create_ex(region,
                             "arr_mutex_striped",
                             sizeof(int_array_1024_t),
                             SHM_LOCK_MUTEX,
                             64,
                             4) != 0)
    {
        return 1;
    }

    /*
     * Segment 3: striped RW locks.
     * Same stripe geometry as the mutex segment, but with RW-lock semantics.
     */
    if (shm_segment_create_ex(region,
                             "arr_rwlock_striped",
                             sizeof(int_array_1024_t),
                             SHM_LOCK_RWLOCK,
                             64,
                             4) != 0)
    {
        return 1;
    }

    int_array_1024_t *nl = (int_array_1024_t *)shm_segment_get(region, "arr_nolock");
    shm_segment_t *seg = shm_segment_open(region, "arr_mutex_striped");
    int_array_1024_t *mx = (int_array_1024_t *)shm_segment_payload(seg);
    shm_segment_t *seg_rw = shm_segment_open(region, "arr_rwlock_striped");
    int_array_1024_t *rw = (int_array_1024_t *)shm_segment_payload(seg_rw);
    if (!nl || !seg || !mx || !seg_rw || !rw)
    {
        return 1;
    }

    for (int i = 0; i < 1024; i++)
    {
        nl->values[i] = 0;
        mx->values[i] = 0;
        rw->values[i] = 0;
    }

    for (int i = 0; i < children; i++)
    {
        /* Fork N worker processes that attach/open and then update shared data. */
        pid_t pid = fork();
        if (pid == 0)
        {
            child_work(shm_name, iters);
        }
        if (pid < 0)
        {
            perror("fork");
            return 1;
        }
    }

    int status = 0;
    for (int i = 0; i < children; i++)
    {
        wait(&status);
    }

    long expected = (long)children * (long)iters;
    long sum_nl = 0;
    long sum_mx = 0;
    long sum_rw = 0;
    for (int i = 0; i < 1024; i++)
    {
        sum_nl += nl->values[i];
        sum_mx += mx->values[i];
        sum_rw += rw->values[i];
    }

    printf("Expected increments: %ld\n", expected);
    printf("No-lock array sum:   %ld\n", sum_nl);
    printf("Mutex-striped sum:   %ld\n", sum_mx);
    printf("RW-striped sum:      %ld\n", sum_rw);

    /*
     * Expected output meaning:
     * - Mutex-striped sum should equal expected.
    * - RW-striped sum should equal expected.
     * - No-lock sum is typically less due to lost updates (data races).
     */

    shm_segment_close(seg);
    shm_segment_close(seg_rw);

    /* Remove the named shared-memory object (mappings disappear on process exit). */
    shm_region_destroy(shm_name);
    return 0;
}