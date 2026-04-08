#include "shm_region.h"
#include "shm_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>

#define SHM_PERMS 0666

/*
 * REGION RUNTIME
 *
 * A region is the fundamental shared memory object:
 * - created/opened with shm_open(name)
 * - resized with ftruncate(fd, size)
 * - mapped into each process with mmap(..., MAP_SHARED, fd, 0)
 *
 * All processes share the same underlying physical pages. Each process gets
 * its own virtual address (region->base), so we store cross-process references
 * as offsets rather than raw pointers.
 */
shm_region_t *shm_region_create(const char *name, size_t size)
{
    printf("shm_region_create called\n");
    /*
     * Create/open the shared memory object and size it.
     * The returned fd behaves like a file descriptor.
     */
    int fd = shm_open(name, O_CREAT | O_RDWR, SHM_PERMS);
    if (fd < 0)
    {
        perror("shm_open");
        return NULL;
    }

    if (ftruncate(fd, size) < 0)
    {
        perror("ftruncate");
        close(fd);
        return NULL;
    }

    /*
     * Map the entire region as shared read/write. MAP_SHARED is what makes
     * writes visible to other processes that map the same shm object.
     */
    void *base = mmap(NULL, size,
                      PROT_READ | PROT_WRITE,
                      MAP_SHARED,
                      fd,
                      0);

    if (base == MAP_FAILED)
    {
        perror("mmap");
        close(fd);
        return NULL;
    }

    close(fd);

    shm_region_t *region = malloc(sizeof(shm_region_t));
    if (!region)
    {
        perror("malloc");
        return NULL;
    }

    region->base = base;
    region->size = size;
    region->header = (shm_header_t *)base;

    /*
     * One-time initialization protocol:
     * The first process that creates the region initializes the region header.
     * Later processes just attach and must NOT reset this state.
     */
    if (region->header->initialized != 1)
    {
        printf("Initializing shared memory region...\n");

        region->header->total_size = size;
        region->header->next_free_offset = sizeof(shm_header_t);
        region->header->segment_count = 0;
        memset(region->header->segments, 0, sizeof(region->header->segments));
        region->header->initialized = 1;
    }

    return region;
}

shm_region_t *shm_region_attach(const char *name)
{
    printf("shm_region_attach called\n");
    /*
     * Attach means: open existing shm object, discover its size, mmap it.
     * We avoid ftruncate here because followers should not resize the region.
     */
    int fd = shm_open(name, O_RDWR, SHM_PERMS);
    if (fd < 0)
    {
        perror("shm_open");
        return NULL;
    }

    struct stat st;
    if (fstat(fd, &st) < 0)
    {
        perror("fstat");
        close(fd);
        return NULL;
    }

    size_t size = (size_t)st.st_size;
    if (size == 0)
    {
        fprintf(stderr, "shared memory region has size 0\n");
        close(fd);
        return NULL;
    }

    /* Map the region into this process. */
    void *base = mmap(NULL, size,
                      PROT_READ | PROT_WRITE,
                      MAP_SHARED,
                      fd,
                      0);

    if (base == MAP_FAILED)
    {
        perror("mmap");
        close(fd);
        return NULL;
    }

    close(fd);

    shm_region_t *region = malloc(sizeof(shm_region_t));
    if (!region)
    {
        perror("malloc");
        munmap(base, size);
        return NULL;
    }

    region->base = base;
    region->size = size;
    region->header = (shm_header_t *)base;

    /* Followers require that the creator already initialized the region header. */
    if (region->header->initialized != 1)
    {
        fprintf(stderr, "shared memory region not initialized\n");
        munmap(base, size);
        free(region);
        return NULL;
    }

    return region;
}

int shm_region_destroy(const char *name)
{
    printf("shm_region_destroy called\n");
    /*
     * Unlink removes the shm object's name. Existing mappings continue to work
     * until processes exit/unmap, but future shm_open(name) will fail.
     */
    if (shm_unlink(name) < 0)
    {
        perror("shm_unlink");
        return -1;
    }
    return 0;
}

void *shm_alloc(shm_region_t *region, size_t size)
{
    /*
     * SIMPLE BUMP ALLOCATOR
     *
     * - Carves out bytes linearly from the region.
     * - Never frees or moves allocations (stable addresses).
     * - Uses the shared region header's next_free_offset so all processes
     *   agree on what is allocated.
     *
     * NOTE: This is NOT concurrency-safe if multiple processes allocate at
     * the same time. The intended use is single-creator initialization.
     */
    size = (size + 7) & ~7; // 8-byte alignment
    size_t offset = region->header->next_free_offset;
    if (offset + size > region->header->total_size)
    {
        printf("Out of shared memory!\n");
        return NULL;
    }
    region->header->next_free_offset += size;
    return (char *)region->base + offset;
}

void *shm_base(shm_region_t *region)
{
    return region->base;
}

void *shm_ptr(shm_region_t *region, shm_offset_t offset)
{
    /* Offset -> pointer reconstruction for the current process mapping. */
    return (char *)region->base + offset;
}

shm_offset_t shm_offset(shm_region_t *region, void *ptr)
{
    /* Pointer -> offset conversion for storing references in shared memory. */
    return (char *)ptr - (char *)region->base;
}
