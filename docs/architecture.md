# shm_framework — Architecture Figure

This document provides a single, end-to-end figure of the system: how processes interact, and how bytes are laid out inside the shared-memory mapping.

## Figure 1 — End-to-end system (master + clients)

```mermaid
flowchart LR
  %% Processes
  M[Master process\n`./master examples/layout.conf`]
  C1[Client/worker process A\n`./demo` (forked child)]
  C2[Client/worker process B\n`./demo` (forked child)]

  %% Artifacts
  CONF[(Metadata file\n`examples/layout.conf`)]
  SHM[(POSIX shared memory object\n`shm_open(region_name)`)]
  MAP[[mmap(MAP_SHARED)\nRegion mapping]]

  %% Region internals
  HDR[Shared region header @ offset 0\n- initialized flag\n- total_size\n- next_free_offset (bump allocator)\n- segment table: name→{offset,size}]

  %% Segments
  S0[Segment: arr_nolock\nlock_kind=none]
  S1[Segment: arr_mutex_striped\nlock_kind=mutex\nlock_count=64\nstripe_shift=4]
  S2[Segment: arr_rwlock_striped\nlock_kind=rwlock\nlock_count=64\nstripe_shift=4]

  %% Locks
  L1[Per-segment lock array\n`shm_lock_t locks[lock_count]`\nPTHREAD_PROCESS_SHARED]
  PAY[Payload bytes\n(e.g., array of counters)]

  %% Edges
  M -->|reads| CONF
  M -->|creates/initializes| SHM
  SHM --> MAP
  MAP --> HDR

  HDR -->|segment table entries| S0
  HDR -->|segment table entries| S1
  HDR -->|segment table entries| S2

  S1 --> L1 --> PAY
  S2 --> L1 --> PAY

  C1 -->|shm_region_attach| SHM
  C2 -->|shm_region_attach| SHM
  C1 -->|shm_segment_open + lock_index/stripe| S1
  C2 -->|shm_segment_open + lock_index/stripe| S2
```

## Figure 2 — Memory layout inside the mapping

### 2A) Region mapping layout

```text
mmap base
+-------------------------------+
| Region header (shared)        |  offset = 0
|  - initialized                |
|  - total_size                 |
|  - next_free_offset           |  (bump allocator cursor)
|  - segment_count              |
|  - segments[MAX_SEGMENTS]     |  (name -> offset/size)
+-------------------------------+
| Segment 0 bytes...            |  offset = segments[0].offset
+-------------------------------+
| Segment 1 bytes...            |  offset = segments[1].offset
+-------------------------------+
| ...                           |
+-------------------------------+
| Free space (future allocs)    |  offset = next_free_offset
+-------------------------------+
```

### 2B) Segment-local layout (what `shm_segment_create_ex` builds)

```text
segment base address ( = shm_ptr(region, segment_offset) )
+-------------------------------+
| shm_segment_header_t          |
|  - magic/version/initialized  |
|  - payload_size               |
|  - lock_kind                  |
|  - lock_count                 |
|  - stripe_shift               |
|  - locks_offset               |
|  - payload_offset             |
+-------------------------------+
| shm_lock_t locks[lock_count]  |  (0 if lock_kind==none)
|  - mutex or rwlock            |  (PTHREAD_PROCESS_SHARED)
+-------------------------------+
| Payload bytes                 |  (application-owned)
+-------------------------------+
```

### 2C) Lock striping rule (fine-grained locking)

When client code wants to protect a specific “location” (e.g., array element `i` inside the segment payload), it maps that index to a stripe:

$$
stripe(i) = (i \gg stripe\_shift) \bmod lock\_count
$$

Then it locks `locks[stripe(i)]` (mutex or rwlock) before touching that location.

## Legend / Why this works

- Offsets are used (not raw pointers) so different processes can map the region at different virtual addresses.
- The region header is the stable “directory” for discovering segments by name.
- Each segment is self-describing (segment-local header). This is what makes lock-kind fixed *per segment* and allows lock striping.
- `./master` is the one-time initializer; clients attach and only read metadata + lock as needed.
