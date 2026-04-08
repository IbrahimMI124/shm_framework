#ifndef SHM_LOCK_GENERIC_H
#define SHM_LOCK_GENERIC_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L
#endif

#include <pthread.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    SHM_LOCK_NONE = 0,
    SHM_LOCK_MUTEX = 1,
    SHM_LOCK_RWLOCK = 2,
} shm_lock_kind_t;

typedef enum
{
    SHM_LOCK_READ = 0,
    SHM_LOCK_WRITE = 1,
} shm_lock_mode_t;

typedef struct
{
    /*
     * GENERIC SHARED-MEMORY LOCK
     *
     * This is a minimal abstraction so a segment can be configured with a
     * single lock "kind" (mutex vs rwlock) while the rest of the framework
     * calls a common API.
     *
     * Critical property:
     * - The lock object itself is stored inside shared memory.
     * - It must be initialized with PTHREAD_PROCESS_SHARED so multiple
     *   processes can lock/unlock it.
     */
    shm_lock_kind_t kind;
    union
    {
        pthread_mutex_t mutex;
        pthread_rwlock_t rwlock;
    } u;
} shm_lock_t;

int shm_lock_init(shm_lock_t *lock, shm_lock_kind_t kind);
void shm_lock_acquire(shm_lock_t *lock, shm_lock_mode_t mode);
void shm_lock_release(shm_lock_t *lock);

#ifdef __cplusplus
}
#endif

#endif
