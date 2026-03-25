#include "shm_region.h"
#include "shm_segment.h"
#include "shm_lock.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h> /* fork */

typedef struct
{
    int counter;
} nolock_counter_t;

typedef struct
{
    int initialized;
    shm_mutex_t lock;
    int counter;
} mutex_counter_t;

static void child_work(const char *name, int iters)
{
    shm_region_t *r = shm_region_attach(name);
    if (!r)
    {
        _exit(2);
    }

    nolock_counter_t *nl = (nolock_counter_t *)shm_segment_get(r, "counter_nolock");
    mutex_counter_t *mx = (mutex_counter_t *)shm_segment_get(r, "counter_mutex");
    if (!nl || !mx)
    {
        _exit(3);
    }

    for (int i = 0; i < iters; i++)
    {
        nl->counter++; /* intentionally unsafe */

        shm_mutex_lock(&mx->lock);
        mx->counter++;
        shm_mutex_unlock(&mx->lock);
    }

    _exit(0);
}

int main(void)
{
    const char *shm_name = "/myshm";
    const int children = 8;
    const int iters = 200000;

    shm_region_t *region = shm_region_create(shm_name, 1024 * 1024);
    if (!region)
    {
        return 1;
    }

    /* Creator initializes named segments once */
    shm_offset_t off;
    if (shm_segment_create(region, "counter_nolock", sizeof(nolock_counter_t), &off) != 0)
    {
        return 1;
    }
    if (shm_segment_create(region, "counter_mutex", sizeof(mutex_counter_t), &off) != 0)
    {
        return 1;
    }

    nolock_counter_t *nl = (nolock_counter_t *)shm_segment_get(region, "counter_nolock");
    mutex_counter_t *mx = (mutex_counter_t *)shm_segment_get(region, "counter_mutex");
    if (!nl || !mx)
    {
        return 1;
    }

    nl->counter = 0;
    mx->counter = 0;
    if (!mx->initialized)
    {
        if (shm_mutex_init(&mx->lock) != 0)
        {
            perror("shm_mutex_init");
            return 1;
        }
        mx->initialized = 1;
    }

    for (int i = 0; i < children; i++)
    {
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
    printf("Expected increments: %ld\n", expected);
    printf("No-lock counter:    %d\n", nl->counter);
    printf("Mutex counter:      %d\n", mx->counter);

    /* Remove the named shared-memory object (mappings disappear on process exit). */
    shm_region_destroy(shm_name);
    return 0;
}