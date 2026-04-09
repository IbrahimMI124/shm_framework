#include "shm_region.h"
#include "shm_segment.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LINE 512

typedef struct
{
    char name[32];
    size_t payload_size;
    shm_lock_kind_t lock_kind;
    unsigned int lock_count;
    unsigned int stripe_shift;
} segment_spec_t;

static char *ltrim(char *s)
{
    while (*s && isspace((unsigned char)*s))
    {
        s++;
    }
    return s;
}

static void rtrim_inplace(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1]))
    {
        s[n - 1] = '\0';
        n--;
    }
}

static int parse_size(const char *s, size_t *out)
{
    if (!s || !*s)
    {
        return -1;
    }

    errno = 0;
    char *end = NULL;
    unsigned long long v = strtoull(s, &end, 10);
    if (errno != 0 || end == s)
    {
        return -1;
    }

    while (*end && isspace((unsigned char)*end))
    {
        end++;
    }

    /* Optional suffixes: K, M, G (powers of 1024). */
    if (*end == 'K' || *end == 'k')
    {
        v *= 1024ULL;
        end++;
    }
    else if (*end == 'M' || *end == 'm')
    {
        v *= 1024ULL * 1024ULL;
        end++;
    }
    else if (*end == 'G' || *end == 'g')
    {
        v *= 1024ULL * 1024ULL * 1024ULL;
        end++;
    }

    while (*end && isspace((unsigned char)*end))
    {
        end++;
    }

    if (*end != '\0')
    {
        return -1;
    }

    *out = (size_t)v;
    return 0;
}

static int parse_u32(const char *s, unsigned int *out)
{
    if (!s || !*s)
    {
        return -1;
    }

    errno = 0;
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 10);
    if (errno != 0 || end == s)
    {
        return -1;
    }

    while (*end && isspace((unsigned char)*end))
    {
        end++;
    }

    if (*end != '\0')
    {
        return -1;
    }

    *out = (unsigned int)v;
    return 0;
}

static int parse_lock_kind(const char *s, shm_lock_kind_t *out)
{
    if (!s)
    {
        return -1;
    }
    if (strcmp(s, "none") == 0)
    {
        *out = SHM_LOCK_NONE;
        return 0;
    }
    if (strcmp(s, "mutex") == 0)
    {
        *out = SHM_LOCK_MUTEX;
        return 0;
    }
    if (strcmp(s, "rwlock") == 0)
    {
        *out = SHM_LOCK_RWLOCK;
        return 0;
    }
    return -1;
}

static void usage(const char *argv0)
{
    fprintf(stderr,
            "Usage: %s <layout.conf> [--unlink]\n\n"
            "Creates a shared memory region and initializes segments as described\n"
            "by the metadata file. By default the shm object is left in place\n"
            "(so other processes can attach). Use --unlink to shm_unlink() it\n"
            "after initialization.\n",
            argv0);
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        usage(argv[0]);
        return 2;
    }

    const char *path = argv[1];
    int do_unlink = 0;
    if (argc >= 3 && strcmp(argv[2], "--unlink") == 0)
    {
        do_unlink = 1;
    }

    char region_name[128] = {0};
    size_t region_size = 0;

    segment_spec_t segments[MAX_SEGMENTS];
    int segment_count = 0;
    memset(segments, 0, sizeof(segments));

    FILE *fp = fopen(path, "r");
    if (!fp)
    {
        perror("fopen");
        return 2;
    }

    char line[MAX_LINE];
    int line_no = 0;
    while (fgets(line, sizeof(line), fp))
    {
        line_no++;
        rtrim_inplace(line);
        char *p = ltrim(line);
        if (*p == '\0' || *p == '#')
        {
            continue;
        }

        /* Region-level key=value lines */
        if (strncmp(p, "region_name=", 12) == 0)
        {
            snprintf(region_name, sizeof(region_name), "%s", p + 12);
            continue;
        }
        if (strncmp(p, "region_size=", 12) == 0)
        {
            if (parse_size(p + 12, &region_size) != 0)
            {
                fprintf(stderr, "%s:%d: invalid region_size\n", path, line_no);
                fclose(fp);
                return 2;
            }
            continue;
        }

        /* Segment line: segment <name> key=val ... */
        if (strncmp(p, "segment", 7) == 0 && isspace((unsigned char)p[7]))
        {
            if (segment_count >= MAX_SEGMENTS)
            {
                fprintf(stderr, "%s:%d: too many segments (MAX_SEGMENTS=%d)\n", path, line_no, MAX_SEGMENTS);
                fclose(fp);
                return 2;
            }

            segment_spec_t spec;
            memset(&spec, 0, sizeof(spec));
            spec.lock_kind = SHM_LOCK_NONE;

            /* Tokenize the line (in-place). */
            char *save = NULL;
            char *tok = strtok_r(p, " \t", &save); /* "segment" */
            tok = strtok_r(NULL, " \t", &save);   /* name */
            if (!tok)
            {
                fprintf(stderr, "%s:%d: missing segment name\n", path, line_no);
                fclose(fp);
                return 2;
            }
            snprintf(spec.name, sizeof(spec.name), "%s", tok);

            while ((tok = strtok_r(NULL, " \t", &save)) != NULL)
            {
                char *eq = strchr(tok, '=');
                if (!eq)
                {
                    fprintf(stderr, "%s:%d: invalid token '%s' (expected key=value)\n", path, line_no, tok);
                    fclose(fp);
                    return 2;
                }
                *eq = '\0';
                const char *key = tok;
                const char *val = eq + 1;

                if (strcmp(key, "payload") == 0)
                {
                    if (parse_size(val, &spec.payload_size) != 0)
                    {
                        fprintf(stderr, "%s:%d: invalid payload size\n", path, line_no);
                        fclose(fp);
                        return 2;
                    }
                }
                else if (strcmp(key, "lock") == 0)
                {
                    if (parse_lock_kind(val, &spec.lock_kind) != 0)
                    {
                        fprintf(stderr, "%s:%d: invalid lock kind '%s'\n", path, line_no, val);
                        fclose(fp);
                        return 2;
                    }
                }
                else if (strcmp(key, "locks") == 0)
                {
                    if (parse_u32(val, &spec.lock_count) != 0)
                    {
                        fprintf(stderr, "%s:%d: invalid locks count\n", path, line_no);
                        fclose(fp);
                        return 2;
                    }
                }
                else if (strcmp(key, "stripe_shift") == 0)
                {
                    if (parse_u32(val, &spec.stripe_shift) != 0)
                    {
                        fprintf(stderr, "%s:%d: invalid stripe_shift\n", path, line_no);
                        fclose(fp);
                        return 2;
                    }
                }
                else
                {
                    fprintf(stderr, "%s:%d: unknown key '%s'\n", path, line_no, key);
                    fclose(fp);
                    return 2;
                }
            }

            if (spec.payload_size == 0)
            {
                fprintf(stderr, "%s:%d: segment '%s' missing payload=...\n", path, line_no, spec.name);
                fclose(fp);
                return 2;
            }

            segments[segment_count++] = spec;
            continue;
        }

        fprintf(stderr, "%s:%d: unrecognized line '%s'\n", path, line_no, p);
        fclose(fp);
        return 2;
    }

    fclose(fp);

    if (region_name[0] == '\0' || region_size == 0)
    {
        fprintf(stderr, "%s: region_name and region_size are required\n", path);
        return 2;
    }

    if (segment_count == 0)
    {
        fprintf(stderr, "%s: no segments specified\n", path);
        return 2;
    }

    printf("[master] region_name=%s\n", region_name);
    printf("[master] region_size=%zu bytes\n", region_size);
    printf("[master] segments=%d\n", segment_count);

    shm_region_t *region = shm_region_create(region_name, region_size);
    if (!region)
    {
        return 1;
    }

    for (int i = 0; i < segment_count; i++)
    {
        segment_spec_t *s = &segments[i];

        /* If lock kind is none, create_ex will still build a segment header/payload layout. */
        unsigned int lock_count = s->lock_count;
        unsigned int stripe_shift = s->stripe_shift;
        if (s->lock_kind == SHM_LOCK_NONE)
        {
            lock_count = 0;
            stripe_shift = 0;
        }

        if (shm_segment_create_ex(region,
                                 s->name,
                                 s->payload_size,
                                 s->lock_kind,
                                 lock_count,
                                 stripe_shift) != 0)
        {
            fprintf(stderr, "[master] failed to create segment '%s'\n", s->name);
            return 1;
        }

        const char *kind = (s->lock_kind == SHM_LOCK_NONE) ? "none" : (s->lock_kind == SHM_LOCK_MUTEX) ? "mutex" : "rwlock";
        printf("[master] segment '%s': payload=%zu lock=%s locks=%u stripe_shift=%u\n",
               s->name,
               s->payload_size,
               kind,
               lock_count,
               stripe_shift);
    }

    if (do_unlink)
    {
        shm_region_destroy(region_name);
        printf("[master] shm_unlink done (%s)\n", region_name);
    }
    else
    {
        printf("[master] initialization complete (leaving shm object in place)\n");
    }

    return 0;
}
