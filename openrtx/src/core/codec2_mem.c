/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Memory of the Codec2 library. In the firmware the library is built with its
 * malloc() and free() calls renamed to the functions below.
 *
 * With CONFIG_CODEC2_ARENA, a number of bytes, blocks come from a static
 * buffer as long as they fit and from the heap after that. On the radios with
 * the STM32F405 static data lives in the core coupled memory, which the heap
 * can't use: Codec2 takes about 32kB, more than what an M17 transmission
 * otherwise leaves of the heap.
 *
 * Only the codec thread uses Codec2, one instance at a time: no locking.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include "hwconfig.h"

void *openrtx_codec2Malloc(size_t size);
void openrtx_codec2Free(void *ptr);

#ifdef CONFIG_CODEC2_ARENA

static uint64_t arena[CONFIG_CODEC2_ARENA / sizeof(uint64_t)];
static size_t used = 0;   // Elements of the arena given away
static size_t blocks = 0; // Blocks in the arena not freed yet

void *openrtx_codec2Malloc(size_t size)
{
    const size_t total = sizeof(arena) / sizeof(arena[0]);
    const size_t len = (size + sizeof(uint64_t) - 1) / sizeof(uint64_t);

    if ((len == 0) || (len > (total - used)))
        return malloc(size);

    void *ptr = &arena[used];
    used += len;
    blocks += 1;

    return ptr;
}

void openrtx_codec2Free(void *ptr)
{
    const uintptr_t addr = (uintptr_t)ptr;
    const uintptr_t start = (uintptr_t)arena;

    if ((addr < start) || (addr >= (start + sizeof(arena)))) {
        free(ptr);
        return;
    }

    // The library frees all of its blocks together: start over after the last
    blocks -= 1;
    if (blocks == 0)
        used = 0;
}

#else

void *openrtx_codec2Malloc(size_t size)
{
    return malloc(size);
}

void openrtx_codec2Free(void *ptr)
{
    free(ptr);
}

#endif
