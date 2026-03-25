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

/* TODO: implement using shm_open + mmap */
shm_region_t *shm_region_create(const char *name, size_t size)
{
    printf("shm_region_create called\n");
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
    if (shm_unlink(name) < 0)
    {
        perror("shm_unlink");
        return -1;
    }
    return 0;
}

void *shm_alloc(shm_region_t *region, size_t size)
{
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
    return (char *)region->base + offset;
}

shm_offset_t shm_offset(shm_region_t *region, void *ptr)
{
    return (char *)ptr - (char *)region->base;
}
