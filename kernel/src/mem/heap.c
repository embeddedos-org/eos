// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file heap.c
 * @brief Best-fit heap allocator with O(1) coalescing for EoS kernel
 *
 * Embedded heap allocator using boundary tags (size + prev_size) for O(1)
 * bidirectional coalescing and an explicit free-only doubly-linked list so
 * allocation scans only free blocks rather than allocated ones.
 */

#include "eos/mem.h"
#include <string.h>

/* All block sizes are 8-byte aligned, so the low 3 bits are free for flags. */
#define BLOCK_FREE_BIT   ((size_t)1u)
#define BLOCK_FLAGS_MASK ((size_t)7u)
#define BLOCK_SIZE_MASK  (~BLOCK_FLAGS_MASK)

/* Compact block header (16 bytes on 64-bit, 8 bytes on 32-bit). */
typedef struct block_header {
    size_t size;        /* Block size in bytes (including header) | FREE_BIT */
    size_t prev_size;   /* Size of preceding physical block (0 if first) */
} block_header_t;

/* Intrusive links stored in the payload of free blocks only. */
typedef struct free_node {
    struct free_node *prev;
    struct free_node *next;
} free_node_t;

#define HEADER_SIZE     (sizeof(block_header_t))
#define ALIGN_UP(x, a)  (((x) + (size_t)(a) - 1u) & ~((size_t)(a) - 1u))
#define MIN_BLOCK_SIZE  ALIGN_UP(HEADER_SIZE + sizeof(free_node_t), 8u)

static free_node_t *free_list = NULL;
static void *heap_start = NULL;
static void *heap_end = NULL;

/* Statistics */
static eos_heap_stats_t stats;

static inline uintptr_t align_up_uintptr(uintptr_t x, size_t align)
{
    uintptr_t mask = (uintptr_t)align - 1u;
    return (x + mask) & ~mask;
}

static inline size_t block_size(const block_header_t *b)
{
    return b->size & BLOCK_SIZE_MASK;
}

static inline int block_is_free(const block_header_t *b)
{
    return (b->size & BLOCK_FREE_BIT) != 0u;
}

static inline void block_set(block_header_t *b, size_t sz, int is_free)
{
    b->size = sz | (is_free ? BLOCK_FREE_BIT : 0u);
}

static inline free_node_t *free_node_from_block(block_header_t *b)
{
    return (free_node_t *)((uint8_t *)b + HEADER_SIZE);
}

static inline block_header_t *block_from_free_node(free_node_t *n)
{
    return (block_header_t *)((uint8_t *)n - HEADER_SIZE);
}

static inline block_header_t *next_phys(const block_header_t *b)
{
    uintptr_t addr = (uintptr_t)b + block_size(b);
    return (addr < (uintptr_t)heap_end) ? (block_header_t *)addr : NULL;
}

static inline block_header_t *prev_phys(const block_header_t *b)
{
    if (b->prev_size == 0u) return NULL;
    return (block_header_t *)((uint8_t *)b - b->prev_size);
}

static void free_list_insert(block_header_t *b)
{
    free_node_t *node = free_node_from_block(b);
    node->prev = NULL;
    node->next = free_list;
    if (free_list) free_list->prev = node;
    free_list = node;
}

static void free_list_remove(block_header_t *b)
{
    free_node_t *node = free_node_from_block(b);
    if (node->prev) {
        node->prev->next = node->next;
    } else {
        free_list = node->next;
    }
    if (node->next) {
        node->next->prev = node->prev;
    }
    node->prev = NULL;
    node->next = NULL;
}

/* Split a block of size `total_size` down to `keep_size`, turning the tail
 * into a free block if it is at least MIN_BLOCK_SIZE. Returns actual kept size. */
static size_t split_tail(block_header_t *block, size_t total_size, size_t keep_size)
{
    if (total_size < keep_size + MIN_BLOCK_SIZE) {
        return total_size;
    }

    size_t rem_size = total_size - keep_size;
    block_header_t *split = (block_header_t *)((uint8_t *)block + keep_size);
    block_set(split, rem_size, 1);
    split->prev_size = keep_size;

    block_header_t *after = next_phys(split);
    if (after) after->prev_size = rem_size;

    free_list_insert(split);
    return keep_size;
}

int eos_heap_init(void *heap_base, size_t heap_size)
{
    if (!heap_base || heap_size < MIN_BLOCK_SIZE) return -1;

    /* Align base up and usable size down to 8-byte boundaries */
    uintptr_t aligned = align_up_uintptr((uintptr_t)heap_base, 8u);
    size_t adjustment = (size_t)(aligned - (uintptr_t)heap_base);
    if (adjustment >= heap_size) return -1;
    heap_size = (heap_size - adjustment) & BLOCK_SIZE_MASK;
    if (heap_size < MIN_BLOCK_SIZE) return -1;

    heap_start = (void *)aligned;
    heap_end = (uint8_t *)aligned + heap_size;
    free_list = NULL;

    /* Initialize single free block spanning entire heap */
    block_header_t *initial = (block_header_t *)heap_start;
    block_set(initial, heap_size, 1);
    initial->prev_size = 0;
    free_list_insert(initial);

    memset(&stats, 0, sizeof(stats));
    stats.total_size = heap_size;
    stats.free = heap_size - HEADER_SIZE;
    stats.largest_free_block = heap_size - HEADER_SIZE;

    return 0;
}

void *eos_malloc(size_t size)
{
    if (size == 0 || !heap_start || !free_list) return NULL;

    /* Both alignment and header addition must be representable. Without
     * these guards, a request close to SIZE_MAX wraps to a small value and
     * can return an undersized allocation to the caller. */
    if (size > SIZE_MAX - 7u) return NULL;
    size = ALIGN_UP(size, 8u);
    if (size > SIZE_MAX - HEADER_SIZE) return NULL;

    size_t total_needed = size + HEADER_SIZE;
    if (total_needed < MIN_BLOCK_SIZE) total_needed = MIN_BLOCK_SIZE;

    /* Best-fit search over free blocks only */
    block_header_t *best = NULL;
    size_t best_size = 0;
    free_node_t *cur = free_list;

    while (cur) {
        block_header_t *blk = block_from_free_node(cur);
        size_t blk_sz = block_size(blk);
        if (blk_sz >= total_needed) {
            if (!best || blk_sz < best_size) {
                best = blk;
                best_size = blk_sz;
                if (best_size == total_needed) break;  /* Perfect fit */
            }
        }
        cur = cur->next;
    }

    if (!best) return NULL;  /* Out of memory */

    free_list_remove(best);
    size_t alloc_size = split_tail(best, best_size, total_needed);
    block_set(best, alloc_size, 0);

    stats.used += alloc_size;
    stats.free = stats.total_size - stats.used;
    stats.alloc_count++;

    return (void *)((uint8_t *)best + HEADER_SIZE);
}

/**
 * @brief Recover the block header for a pointer returned by eos_malloc().
 *
 * @return The header, or NULL if @p ptr did not come from this heap or its
 *         header is not self-consistent.
 */
static block_header_t *block_from_ptr(const void *ptr)
{
    if (!ptr || !heap_start) return NULL;

    uintptr_t base = (uintptr_t)heap_start;
    uintptr_t end = (uintptr_t)heap_end;
    uintptr_t addr = (uintptr_t)ptr;

    if (addr < base + HEADER_SIZE || addr >= end) return NULL;

    uintptr_t header = addr - HEADER_SIZE;
    if ((header - base) % 8u != 0u) return NULL;

    block_header_t *block = (block_header_t *)header;

    /* Reserved alignment bits (1..2) must be 0, size must hold at least
     * MIN_BLOCK_SIZE, and the block must stay inside the heap. */
    if ((block->size & (BLOCK_FLAGS_MASK ^ BLOCK_FREE_BIT)) != 0u) return NULL;
    size_t bsize = block_size(block);
    if (bsize < MIN_BLOCK_SIZE || bsize > (size_t)(end - header)) return NULL;

    if (block->prev_size != 0u) {
        if ((block->prev_size & BLOCK_FLAGS_MASK) != 0u ||
            block->prev_size < MIN_BLOCK_SIZE ||
            block->prev_size > (size_t)(header - base)) {
            return NULL;
        }
    }

    return block;
}

void eos_free(void *ptr)
{
    if (!ptr) return;

    block_header_t *block = block_from_ptr(ptr);
    if (!block) return;              /* Not ours, or header is invalid */
    if (block_is_free(block)) return; /* Double-free protection */

    size_t bsize = block_size(block);
    stats.used -= bsize;
    stats.free = stats.total_size - stats.used;
    stats.free_count++;

    /* O(1) forward coalesce */
    block_header_t *next = next_phys(block);
    if (next && block_is_free(next)) {
        free_list_remove(next);
        bsize += block_size(next);
    }

    /* O(1) backward coalesce */
    block_header_t *prev = prev_phys(block);
    if (prev && block_is_free(prev)) {
        free_list_remove(prev);
        bsize += block_size(prev);
        block = prev;
    }

    block_set(block, bsize, 1);

    block_header_t *after = next_phys(block);
    if (after) after->prev_size = bsize;

    free_list_insert(block);
}

void *eos_realloc(void *ptr, size_t new_size)
{
    if (!ptr) return eos_malloc(new_size);
    if (new_size == 0) { eos_free(ptr); return NULL; }

    block_header_t *block = block_from_ptr(ptr);
    if (!block || block_is_free(block)) return NULL;

    size_t bsize = block_size(block);
    size_t current_usable = bsize - HEADER_SIZE;

    if (new_size <= current_usable) return ptr;  /* Fits in current block */

    /* Try in-place expansion into a free right neighbor before copying */
    if (new_size <= SIZE_MAX - 7u) {
        size_t aligned = ALIGN_UP(new_size, 8u);
        if (aligned <= SIZE_MAX - HEADER_SIZE) {
            size_t needed = aligned + HEADER_SIZE;
            if (needed < MIN_BLOCK_SIZE) needed = MIN_BLOCK_SIZE;

            block_header_t *next = next_phys(block);
            if (next && block_is_free(next)) {
                size_t combined = bsize + block_size(next);
                if (combined >= needed) {
                    free_list_remove(next);
                    size_t final_size = split_tail(block, combined, needed);
                    block_set(block, final_size, 0);
                    if (final_size == combined) {
                        block_header_t *after = next_phys(block);
                        if (after) after->prev_size = final_size;
                    }
                    stats.used += (final_size - bsize);
                    stats.free = stats.total_size - stats.used;
                    return ptr;
                }
            }
        }
    }

    /* Allocate new block, copy, free old */
    void *new_ptr = eos_malloc(new_size);
    if (!new_ptr) return NULL;

    memcpy(new_ptr, ptr, current_usable);
    eos_free(ptr);
    return new_ptr;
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

    /* Walk free blocks only to find largest free block */
    size_t largest = 0;
    free_node_t *current = free_list;
    while (current) {
        size_t sz = block_size(block_from_free_node(current));
        if (sz > largest) largest = sz;
        current = current->next;
    }
    stats.largest_free_block = largest > HEADER_SIZE ? largest - HEADER_SIZE : 0;

    memcpy(out, &stats, sizeof(stats));
}
