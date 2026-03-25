#include "shm_segment.h"
#include "shm_region.h"
#include "shm_internal.h"
#include <string.h>
#include <stdio.h>

static shm_segment_desc_t *find_desc(shm_header_t *header, const char *name)
{
    for (int i = 0; i < header->segment_count; i++)
    {
        if (strncmp(header->segments[i].name, name, sizeof(header->segments[i].name)) == 0)
        {
            return &header->segments[i];
        }
    }
    return NULL;
}

int shm_segment_create(shm_region_t *region,
                       const char *name,
                      size_t size,
                       shm_offset_t *out_offset) {
    if (!region || !name || !out_offset)
    {
        return -1;
    }

    shm_header_t *header = region->header;
    shm_segment_desc_t *existing = find_desc(header, name);
    if (existing)
    {
        *out_offset = existing->offset;
        return 0;
    }

    if (header->segment_count >= MAX_SEGMENTS)
    {
        fprintf(stderr, "segment table full (MAX_SEGMENTS=%d)\n", MAX_SEGMENTS);
        return -1;
    }

    void *ptr = shm_alloc(region, size);
    if (!ptr)
    {
        return -1;
    }
    memset(ptr, 0, size);

    shm_offset_t offset = shm_offset(region, ptr);
    shm_segment_desc_t *desc = &header->segments[header->segment_count];
    memset(desc, 0, sizeof(*desc));
    strncpy(desc->name, name, sizeof(desc->name) - 1);
    desc->name[sizeof(desc->name) - 1] = '\0';
    desc->offset = offset;
    desc->size = size;
    header->segment_count++;

    *out_offset = offset;
    return 0;
}

void *shm_segment_get(shm_region_t *region, const char *name) {
    if (!region || !name)
    {
        return NULL;
    }

    shm_segment_desc_t *desc = find_desc(region->header, name);
    if (!desc)
    {
        return NULL;
    }
    return shm_ptr(region, desc->offset);
}