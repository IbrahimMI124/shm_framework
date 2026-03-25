#include "shm_lock.h"

/* ================= MUTEX ================= */

int shm_mutex_init(shm_mutex_t *lock) {
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    return pthread_mutex_init(&lock->mutex, &attr);
}

void shm_mutex_lock(shm_mutex_t *lock) {
    pthread_mutex_lock(&lock->mutex);
}

void shm_mutex_unlock(shm_mutex_t *lock) {
    pthread_mutex_unlock(&lock->mutex);
}

/* ================= RW LOCK ================= */

int shm_rwlock_init(shm_rwlock_t *lock) {
    pthread_rwlockattr_t attr;
    pthread_rwlockattr_init(&attr);
    pthread_rwlockattr_setpshared(&attr, PTHREAD_PROCESS_SHARED);
    return pthread_rwlock_init(&lock->rwlock, &attr);
}

void shm_rwlock_rdlock(shm_rwlock_t *lock) {
    pthread_rwlock_rdlock(&lock->rwlock);
}

void shm_rwlock_wrlock(shm_rwlock_t *lock) {
    pthread_rwlock_wrlock(&lock->rwlock);
}

void shm_rwlock_unlock(shm_rwlock_t *lock) {
    pthread_rwlock_unlock(&lock->rwlock);
}