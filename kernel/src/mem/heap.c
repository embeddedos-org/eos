// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file heap.c
 * @brief Best-fit heap allocator with coalescing for EoS kernel
 *
 * Simple embedded heap allocator using a free-list with best-fit strategy
 * and immediate coalescing of adjacent free blocks.
 */

#include "eos/mem.h"
#include "eos/arch.h"
#include <string.h>

/* Block header — prepended to every allocation.
 * Padded to 8-byte boundary so returned pointers are always 8-byte aligned. */
typedef struct block_header {
    size_t size;                    /* Block size (including header) */
    struct block_header *next;      /* Next free block (only valid when free) */
    uint8_t free;                   /* 1 = free, 0 = allocated */
    uint8_t _pad[7]; /* Pad header to 16 bytes for 8-byte aligned returns */
} block_header_t;

#define HEADER_SIZE     (sizeof(block_header_t))
#define MIN_BLOCK_SIZE  (HEADER_SIZE + 8)  /* Minimum usable allocation */
#define ALIGN_UP(x, a)  (((x) + (a) - 1) & ~((a) - 1))

static block_header_t *free_list = NULL;
static void *heap_start = NULL;
static size_t heap_total = 0;

/* Statistics */
static eos_heap_stats_t stats;

/* Every public entry point runs inside the port's critical section. The free
 * list is shared by every task (and any ISR that allocates); unlocked, two
 * concurrent calls could relink it at the same time and hand one block to
 * two callers or leave the list cyclic. The *_unlocked helpers assume the
 * caller holds it. */

static int heap_init_unlocked(void *heap_base, size_t heap_size)
{
    if (!heap_base || heap_size < MIN_BLOCK_SIZE) return -1;

    /* Align base */
    uintptr_t aligned = ALIGN_UP((uintptr_t)heap_base, 8);
    size_t adjustment = aligned - (uintptr_t)heap_base;
    if (adjustment >= heap_size) return -1;
    heap_size -= adjustment;

    heap_start = (void *)aligned;
    heap_total = heap_size;

    /* Initialize single free block spanning entire heap */
    free_list = (block_header_t *)heap_start;
    free_list->size = heap_size;
    free_list->next = NULL;
    free_list->free = 1;

    memset(&stats, 0, sizeof(stats));
    stats.total_size = heap_size;
    stats.free = heap_size - HEADER_SIZE;
    stats.largest_free_block = heap_size - HEADER_SIZE;

    return 0;
}

int eos_heap_init(void *heap_base, size_t heap_size)
{
    uint32_t crit = eos_port_enter_critical();
    int rc = heap_init_unlocked(heap_base, heap_size);
    eos_port_exit_critical(crit);
    return rc;
}

static void *malloc_unlocked(size_t size)
{
    if (size == 0 || !free_list) return NULL;

    /* Both alignment and header addition must be representable.  Without
     * these guards, a request close to SIZE_MAX wraps to a small value and
     * can return an undersized allocation to the caller. */
    if (size > SIZE_MAX - 7) return NULL;

    /* Align allocation size to 8 bytes */
    size = ALIGN_UP(size, 8);
    if (size > SIZE_MAX - HEADER_SIZE) return NULL;
    size_t total_needed = size + HEADER_SIZE;

    /* Best-fit search */
    block_header_t *best = NULL;
    block_header_t *current = free_list;

    while (current) {
        if (current->free && current->size >= total_needed) {
            if (!best || current->size < best->size) {
                best = current;
                if (best->size == total_needed) break;  /* Perfect fit */
            }
        }
        current = current->next;
    }

    if (!best) return NULL;  /* Out of memory */

    /* Split block if remainder is large enough */
    if (best->size >= total_needed + MIN_BLOCK_SIZE) {
        block_header_t *split = (block_header_t *)((uint8_t *)best + total_needed);
        split->size = best->size - total_needed;
        split->next = best->next;
        split->free = 1;
        best->size = total_needed;
        best->next = split;
    }

    best->free = 0;

    stats.used += best->size;
    stats.free = stats.total_size - stats.used;
    stats.alloc_count++;

    return (void *)((uint8_t *)best + HEADER_SIZE);
}

void *eos_malloc(size_t size)
{
    uint32_t crit = eos_port_enter_critical();
    void *p = malloc_unlocked(size);
    eos_port_exit_critical(crit);
    return p;
}

/**
 * @brief Recover the block header for a pointer returned by eos_malloc().
 *
 * eos_free() range-checked its argument; eos_realloc() did not, so the same
 * pointer was trusted in one path and validated in the other. Both go through
 * this now.
 *
 * The size check matters as much as the range check: eos_realloc() computed
 * `block->size - HEADER_SIZE`, so a header whose size field is below
 * HEADER_SIZE underflowed that to nearly SIZE_MAX and made every growth
 * request look already satisfied. A single corrupted header byte then turned
 * into an unbounded overflow in the caller's buffer.
 *
 * @return The header, or NULL if @p ptr did not come from this heap or its
 *         header is not self-consistent.
 */
static block_header_t *block_from_ptr(const void *ptr)
{
    if (!ptr || !heap_start) return NULL;

    uintptr_t base = (uintptr_t)heap_start;
    uintptr_t end = base + heap_total;
    uintptr_t addr = (uintptr_t)ptr;

    if (addr < base + HEADER_SIZE || addr >= end) return NULL;

    uintptr_t header = addr - HEADER_SIZE;
    if ((header - base) % 8u != 0) return NULL;

    block_header_t *block = (block_header_t *)header;

    /* The block must be big enough to hold its own header and must not claim
     * to extend past the end of the heap. */
    if (block->size < MIN_BLOCK_SIZE) return NULL;
    if (block->size > (size_t)(end - header)) return NULL;

    return block;
}

/**
 * @brief Coalesce adjacent free blocks starting from the given block.
 */
static void coalesce(block_header_t *block)
{
    while (block->next && block->next->free) {
        block->size += block->next->size;
        block->next = block->next->next;
    }
}

static void free_unlocked(void *ptr)
{
    if (!ptr) return;

    block_header_t *block = block_from_ptr(ptr);
    if (!block) return;       /* Not ours, or the header is not believable */

    if (block->free) return;  /* Double-free protection */

    block->free = 1;

    stats.used -= block->size;
    stats.free = stats.total_size - stats.used;
    stats.free_count++;

    /* Coalesce forward */
    coalesce(block);

    /* Coalesce backward — find predecessor */
    block_header_t *prev = free_list;
    if (prev != block) {
        while (prev && prev->next != block) {
            prev = prev->next;
        }
        if (prev && prev->free) {
            coalesce(prev);
        }
    }
}

void eos_free(void *ptr)
{
    uint32_t crit = eos_port_enter_critical();
    free_unlocked(ptr);
    eos_port_exit_critical(crit);
}

/* One critical section for the whole move, so the old block cannot be freed
 * or reused between reading its size and copying out of it. */
static void *realloc_unlocked(void *ptr, size_t new_size)
{
    if (!ptr) return malloc_unlocked(new_size);
    if (new_size == 0) { free_unlocked(ptr); return NULL; }

    block_header_t *block = block_from_ptr(ptr);
    if (!block) return NULL;  /* Not ours, or the header is not believable */

    size_t current_usable = block->size - HEADER_SIZE;

    if (new_size <= current_usable) return ptr;  /* Fits in current block */

    /* Allocate new block, copy, free old */
    void *new_ptr = malloc_unlocked(new_size);
    if (!new_ptr) return NULL;

    memcpy(new_ptr, ptr, current_usable);
    free_unlocked(ptr);
    return new_ptr;
}

void *eos_realloc(void *ptr, size_t new_size)
{
    uint32_t crit = eos_port_enter_critical();
    void *p = realloc_unlocked(ptr, new_size);
    eos_port_exit_critical(crit);
    return p;
}

void *eos_calloc(size_t nmemb, size_t size)
{
    size_t total = nmemb * size;
    if (nmemb != 0 && total / nmemb != size) return NULL;  /* Overflow */
    void *ptr = eos_malloc(total);
    if (ptr) memset(ptr, 0, total);
    return ptr;
}

void eos_heap_stats(eos_heap_stats_t *out)
{
    if (!out) return;
    uint32_t crit = eos_port_enter_critical();

    /* Recalculate largest free block */
    size_t largest = 0;
    block_header_t *current = free_list;
    while (current) {
        if (current->free && current->size > largest) {
            largest = current->size;
        }
        current = current->next;
    }
    stats.largest_free_block = largest > HEADER_SIZE ? largest - HEADER_SIZE : 0;

    memcpy(out, &stats, sizeof(stats));
    eos_port_exit_critical(crit);
}
