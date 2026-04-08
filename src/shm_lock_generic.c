#include "shm_lock_generic.h"

int shm_lock_init(shm_lock_t *lock, shm_lock_kind_t kind)
{
    /*
     * Initialize the lock in-place.
     *
     * This runs during segment creation by the creator process and writes
     * the fully initialized pthread lock object into shared memory.
     */
    if (!lock)
    {
        return -1;
    }

    lock->kind = kind;

    if (kind == SHM_LOCK_NONE)
    {
        return 0;
    }

    if (kind == SHM_LOCK_MUTEX)
    {
        /* Process-shared mutex (works across processes when stored in shm). */
        pthread_mutexattr_t attr;
        pthread_mutexattr_init(&attr);
        pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
        return pthread_mutex_init(&lock->u.mutex, &attr);
    }

    if (kind == SHM_LOCK_RWLOCK)
    {
        /* Process-shared rwlock: many readers OR one writer. */
        pthread_rwlockattr_t attr;
        pthread_rwlockattr_init(&attr);
        pthread_rwlockattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
        return pthread_rwlock_init(&lock->u.rwlock, &attr);
    }

    return -1;
}

void shm_lock_acquire(shm_lock_t *lock, shm_lock_mode_t mode)
{
    /*
     * Acquire according to the lock kind.
     *
     * For mutex: mode is ignored (always exclusive).
     * For rwlock: mode selects rdlock vs wrlock.
     */
    if (!lock || lock->kind == SHM_LOCK_NONE)
    {
        return;
    }

    if (lock->kind == SHM_LOCK_MUTEX)
    {
        (void)mode;
        pthread_mutex_lock(&lock->u.mutex);
        return;
    }

    if (lock->kind == SHM_LOCK_RWLOCK)
    {
        if (mode == SHM_LOCK_READ)
        {
            pthread_rwlock_rdlock(&lock->u.rwlock);
        }
        else
        {
            pthread_rwlock_wrlock(&lock->u.rwlock);
        }
        return;
    }
}

void shm_lock_release(shm_lock_t *lock)
{
    /* Release according to the lock kind. */
    if (!lock || lock->kind == SHM_LOCK_NONE)
    {
        return;
    }

    if (lock->kind == SHM_LOCK_MUTEX)
    {
        pthread_mutex_unlock(&lock->u.mutex);
        return;
    }

    if (lock->kind == SHM_LOCK_RWLOCK)
    {
        pthread_rwlock_unlock(&lock->u.rwlock);
        return;
    }
}
