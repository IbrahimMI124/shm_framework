#ifndef SHM_LOCK_H
#define SHM_LOCK_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L
#endif

#include <pthread.h>

/* ================= MUTEX ================= */

typedef struct {
    pthread_mutex_t mutex;
} shm_mutex_t;

int shm_mutex_init(shm_mutex_t *lock);
void shm_mutex_lock(shm_mutex_t *lock);
void shm_mutex_unlock(shm_mutex_t *lock);

/* ================= RW LOCK ================= */

typedef struct {
    pthread_rwlock_t rwlock;
} shm_rwlock_t;

int shm_rwlock_init(shm_rwlock_t *lock);
void shm_rwlock_rdlock(shm_rwlock_t *lock);
void shm_rwlock_wrlock(shm_rwlock_t *lock);
void shm_rwlock_unlock(shm_rwlock_t *lock);

#endif