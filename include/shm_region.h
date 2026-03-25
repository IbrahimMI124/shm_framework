#ifndef SHM_REGION_H
#define SHM_REGION_H

#include "shm.h"

/* Create new shared memory region */
shm_region_t *shm_region_create(const char *name, size_t size);

/* Attach to existing region */
shm_region_t *shm_region_attach(const char *name);

/* Destroy region */
int shm_region_destroy(const char *name);

/* Allocate memory inside region */
void *shm_alloc(shm_region_t *region, size_t size);

/* Get base pointer */
void *shm_base(shm_region_t *region);

#endif