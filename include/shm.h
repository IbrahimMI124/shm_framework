#ifndef SHM_H
#define SHM_H

#include <stddef.h>

typedef struct shm_region shm_region_t;

typedef size_t shm_offset_t;

/* Convert offset → pointer */
void *shm_ptr(shm_region_t *region, shm_offset_t offset);

/* Convert pointer → offset */
shm_offset_t shm_offset(shm_region_t *region, void *ptr);

#endif