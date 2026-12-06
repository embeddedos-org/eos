// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file multicore.c
 * @brief EoS Multicore Framework ΓÇö Implementation
 *
 * Provides core management, spinlocks, IPI, shared memory,
 * affinity, remote processor control, and atomic operations.
 */

#include <eos/multicore.h>
#include <string.h>

#if EOS_ENABLE_MULTICORE

/* ---- Internal state ---- */

static bool mc_initialized = false;
static eos_mp_mode_t mc_mode = EOS_MP_SMP;

static eos_core_info_t cores[EOS_MAX_CORES];
static uint8_t num_cores = 1;

typedef struct {
    eos_ipi_handler_t handler;
    void *ctx;
} ipi_slot_t;

static ipi_slot_t ipi_handlers[4]; /* one per eos_ipi_type_t */

#define MAX_SHMEM 8
static eos_shmem_region_t shmem_regions[MAX_SHMEM];
static eos_shmem_config_t shmem_configs[MAX_SHMEM];
static int shmem_count = 0;

#define MAX_RPROC 4
typedef struct {
    eos_rproc_config_t cfg;
    eos_rproc_state_t  state;
    eos_rproc_rx_callback_t rx_cb;
    void *rx_ctx;
    bool configured;
} rproc_slot_t;

static rproc_slot_t rprocs[MAX_RPROC];

/* ---- Core Management ---- */

int eos_multicore_init(eos_mp_mode_t mode)
{
    mc_mode = mode;
    memset(cores, 0, sizeof(cores));
    memset(ipi_handlers, 0, sizeof(ipi_handlers));
    memset(shmem_regions, 0, sizeof(shmem_regions));
    memset(rprocs, 0, sizeof(rprocs));
    shmem_count = 0;

    /* Core 0 is always online (boot core) */
    cores[0].core_id = 0;
    cores[0].state = EOS_CORE_ONLINE;
    cores[0].mode = mode;
    num_cores = 1;

    mc_initialized = true;
    return 0;
}

void eos_multicore_deinit(void)
{
    mc_initialized = false;
}

uint8_t eos_core_count(void)
{
    return num_cores;
}

uint8_t eos_core_id(void)
{
    /* Stub: real implementation reads CPU ID register */
    return 0;
}

int eos_core_start(uint8_t core_id, eos_core_entry_fn entry, void *arg)
{
    if (!mc_initialized || core_id >= EOS_MAX_CORES) return -1;
    if (!entry) return -1;

    cores[core_id].core_id = core_id;
    cores[core_id].state = EOS_CORE_ONLINE;
    cores[core_id].mode = mc_mode;
    if (core_id >= num_cores) num_cores = core_id + 1;

    /* Stub: real implementation powers on core and jumps to entry(arg) */
    (void)entry; (void)arg;
    return 0;
}

int eos_core_stop(uint8_t core_id)
{
    if (!mc_initialized || core_id >= EOS_MAX_CORES) return -1;
    if (core_id == 0) return -1; /* can't stop boot core */
    cores[core_id].state = EOS_CORE_OFFLINE;
    return 0;
}

int eos_core_get_info(uint8_t core_id, eos_core_info_t *info)
{
    if (!mc_initialized || core_id >= EOS_MAX_CORES || !info) return -1;
    memcpy(info, &cores[core_id], sizeof(*info));
    return 0;
}

/* ---- Spinlocks ---- */

/* Atomic primitives. The lock and the eos_atomic_* calls used to be plain
 * read-then-write sequences: two cores (or a task and an ISR) could both see
 * a lock free and both take it, and concurrent adds lost updates. */
#if defined(__GNUC__) || defined(__clang__)
#define MC_XCHG(p, v)      __atomic_exchange_n((p), (v), __ATOMIC_ACQUIRE)
#define MC_RELEASE(p, v)   __atomic_store_n((p), (v), __ATOMIC_RELEASE)
#define MC_PEEK(p)         __atomic_load_n((p), __ATOMIC_RELAXED)
#elif defined(_MSC_VER)
#include <intrin.h>
#define MC_XCHG(p, v)      ((uint32_t)_InterlockedExchange((volatile long *)(p), (long)(v)))
#define MC_RELEASE(p, v)   ((void)_InterlockedExchange((volatile long *)(p), (long)(v)))
#define MC_PEEK(p)         (*(p))
#else
#error "multicore.c: no atomic primitives for this compiler"
#endif

/* Mask interrupts on this CPU only, returning the previous state.
 *
 * Deliberately not eos_port_enter_critical(): on SMP builds that also takes
 * the kernel's cross-CPU lock, so a CPU spinning here while holding it would
 * deadlock against a CPU that holds this spinlock and calls into the kernel. */
static inline uint32_t mc_local_irq_save(void)
{
#if defined(__arm__) && defined(__ARM_ARCH_PROFILE) && (__ARM_ARCH_PROFILE == 'M')
    uint32_t primask;
    __asm__ volatile ("mrs %0, primask\n\tcpsid i" : "=r" (primask) :: "memory");
    return primask;
#elif defined(__arm__) && !defined(__unix__)
    uint32_t cpsr;
    __asm__ volatile ("mrs %0, cpsr\n\tcpsid i" : "=r" (cpsr) :: "memory");
    return cpsr;
#elif defined(__XTENSA__)
    uint32_t ps;
    /* Only ever raise the level (see the xtensa port): 3 masks every line
     * the port uses, and a caller already above 3 keeps its level. */
    __asm__ volatile ("rsr.ps %0" : "=a" (ps) :: "memory");
    if ((ps & 0xFU) < 3U) {
        __asm__ volatile ("rsil %0, 3" : "=a" (ps) :: "memory");
    }
    return ps;
#elif defined(__unix__) || defined(__APPLE__) || defined(_WIN32)
    return 0; /* hosted build: no interrupts to mask */
#else
#error "multicore.c: no local interrupt mask for this architecture"
#endif
}

static inline void mc_local_irq_restore(uint32_t state)
{
#if defined(__arm__) && defined(__ARM_ARCH_PROFILE) && (__ARM_ARCH_PROFILE == 'M')
    __asm__ volatile ("msr primask, %0" :: "r" (state) : "memory");
#elif defined(__arm__) && !defined(__unix__)
    __asm__ volatile ("msr cpsr_c, %0" :: "r" (state) : "memory");
#elif defined(__XTENSA__)
    __asm__ volatile ("wsr.ps %0\n\trsync" :: "a" (state) : "memory");
#else
    (void)state;
#endif
}

void eos_spin_init(eos_spinlock_t *lock)
{
    if (lock) MC_RELEASE(lock, 0U);
}

bool eos_spin_trylock(eos_spinlock_t *lock)
{
    if (!lock) return false;
    return MC_XCHG(lock, 1U) == 0U;
}

void eos_spin_lock(eos_spinlock_t *lock)
{
    if (!lock) return;
    while (!eos_spin_trylock(lock)) {
        while (MC_PEEK(lock)) { /* spin on a read until it looks free */ }
    }
}

void eos_spin_unlock(eos_spinlock_t *lock)
{
    if (lock) MC_RELEASE(lock, 0U);
}

void eos_spin_lock_irqsave(eos_spinlock_t *lock, uint32_t *flags)
{
    uint32_t state = mc_local_irq_save();
    if (flags) *flags = state;
    eos_spin_lock(lock);
}

void eos_spin_unlock_irqrestore(eos_spinlock_t *lock, uint32_t flags)
{
    eos_spin_unlock(lock);
    mc_local_irq_restore(flags);
}

/* ---- IPI ---- */

int eos_ipi_send(uint8_t target_core, eos_ipi_type_t type, uint32_t data)
{
    if (!mc_initialized || target_core >= EOS_MAX_CORES) return -1;
    if (type > EOS_IPI_USER) return -1;

    ipi_slot_t *slot = &ipi_handlers[type];
    if (slot->handler) {
        slot->handler(eos_core_id(), data, slot->ctx);
    }
    return 0;
}

int eos_ipi_broadcast(eos_ipi_type_t type, uint32_t data)
{
    if (!mc_initialized) return -1;
    for (uint8_t i = 0; i < num_cores; i++) {
        if (i != eos_core_id() && cores[i].state == EOS_CORE_ONLINE) {
            eos_ipi_send(i, type, data);
        }
    }
    return 0;
}

int eos_ipi_register_handler(eos_ipi_type_t type, eos_ipi_handler_t handler,
                              void *ctx)
{
    if (type > EOS_IPI_USER) return -1;
    ipi_handlers[type].handler = handler;
    ipi_handlers[type].ctx = ctx;
    return 0;
}

/* ---- Shared Memory ---- */

int eos_shmem_create(const eos_shmem_config_t *cfg, eos_shmem_region_t *region)
{
    if (!mc_initialized || !cfg || !region) return -1;
    if (shmem_count >= MAX_SHMEM) return -1;

    int id = shmem_count;
    memcpy(&shmem_configs[id], cfg, sizeof(*cfg));
    region->addr = cfg->base;
    region->size = cfg->size;
    region->id = id;
    memcpy(&shmem_regions[id], region, sizeof(*region));
    shmem_count++;
    return 0;
}

int eos_shmem_open(const char *name, eos_shmem_region_t *region)
{
    if (!mc_initialized || !name || !region) return -1;
    for (int i = 0; i < shmem_count; i++) {
        if (shmem_configs[i].name &&
            strcmp(shmem_configs[i].name, name) == 0) {
            memcpy(region, &shmem_regions[i], sizeof(*region));
            return 0;
        }
    }
    return -1;
}

int eos_shmem_close(eos_shmem_region_t *region)
{
    if (!region) return -1;
    region->addr = NULL;
    region->size = 0;
    return 0;
}

void eos_shmem_flush(const eos_shmem_region_t *region)
{
    (void)region; /* stub: real impl flushes cache lines */
}

void eos_shmem_invalidate(const eos_shmem_region_t *region)
{
    (void)region; /* stub: real impl invalidates cache lines */
}

/* ---- Task Core Affinity ---- */

static eos_core_mask_t task_affinities[256];

int eos_task_set_affinity(uint32_t task_id, eos_core_mask_t mask)
{
    if (task_id >= 256) return -1;
    task_affinities[task_id] = mask;
    return 0;
}

int eos_task_get_affinity(uint32_t task_id, eos_core_mask_t *mask)
{
    if (!mask) return -1;
    if (task_id >= 256) return -1;
    *mask = task_affinities[task_id];
    return 0;
}

int eos_task_migrate(uint32_t task_id, uint8_t target_core)
{
    if (target_core >= EOS_MAX_CORES) return -1;
    (void)task_id;
    return 0;
}

/* ---- Remote Processor ---- */

int eos_rproc_init(const eos_rproc_config_t *cfg)
{
    if (!cfg || cfg->id >= MAX_RPROC) return -1;
    rproc_slot_t *r = &rprocs[cfg->id];
    memcpy(&r->cfg, cfg, sizeof(*cfg));
    r->state = EOS_RPROC_OFFLINE;
    r->rx_cb = NULL;
    r->rx_ctx = NULL;
    r->configured = true;
    return 0;
}

int eos_rproc_start(uint8_t rproc_id)
{
    if (rproc_id >= MAX_RPROC || !rprocs[rproc_id].configured) return -1;
    rprocs[rproc_id].state = EOS_RPROC_RUNNING;
    return 0;
}

int eos_rproc_stop(uint8_t rproc_id)
{
    if (rproc_id >= MAX_RPROC || !rprocs[rproc_id].configured) return -1;
    rprocs[rproc_id].state = EOS_RPROC_OFFLINE;
    return 0;
}

eos_rproc_state_t eos_rproc_get_state(uint8_t rproc_id)
{
    if (rproc_id >= MAX_RPROC) return EOS_RPROC_OFFLINE;
    return rprocs[rproc_id].state;
}

int eos_rproc_send(uint8_t rproc_id, const void *data, size_t len)
{
    (void)rproc_id; (void)data; (void)len;
    return -1; /* stub */
}

int eos_rproc_set_rx_callback(uint8_t rproc_id,
                               eos_rproc_rx_callback_t cb, void *ctx)
{
    if (rproc_id >= MAX_RPROC) return -1;
    rprocs[rproc_id].rx_cb = cb;
    rprocs[rproc_id].rx_ctx = ctx;
    return 0;
}

/* ---- Memory Barriers ---- */

void eos_dmb(void)
{
#if defined(__GNUC__) || defined(__clang__)
    /* A hardware fence (dmb on ARM), not only a compiler barrier: the other
     * core observes memory through its own pipeline. */
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#elif defined(_MSC_VER)
    _ReadWriteBarrier();
#endif
}

void eos_dsb(void) { eos_dmb(); }
void eos_isb(void) { eos_dmb(); }

/* ---- Atomics ---- */

#if defined(__GNUC__) || defined(__clang__)

int32_t eos_atomic_add(volatile int32_t *ptr, int32_t val)
{
    return ptr ? __atomic_fetch_add(ptr, val, __ATOMIC_SEQ_CST) : 0;
}

int32_t eos_atomic_sub(volatile int32_t *ptr, int32_t val)
{
    return ptr ? __atomic_fetch_sub(ptr, val, __ATOMIC_SEQ_CST) : 0;
}

int32_t eos_atomic_cas(volatile int32_t *ptr, int32_t expected, int32_t desired)
{
    if (!ptr) return 0;
    /* On failure the builtin writes the current value into `expected`, so
     * either way it holds the value that was there: the old-value contract. */
    __atomic_compare_exchange_n(ptr, &expected, desired, false,
                                __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}

int32_t eos_atomic_load(volatile const int32_t *ptr)
{
    return ptr ? __atomic_load_n(ptr, __ATOMIC_SEQ_CST) : 0;
}

void eos_atomic_store(volatile int32_t *ptr, int32_t val)
{
    if (ptr) __atomic_store_n(ptr, val, __ATOMIC_SEQ_CST);
}

#else /* _MSC_VER: the #error above rules out anything else */

int32_t eos_atomic_add(volatile int32_t *ptr, int32_t val)
{
    return ptr ? (int32_t)_InterlockedExchangeAdd((volatile long *)ptr, (long)val) : 0;
}

int32_t eos_atomic_sub(volatile int32_t *ptr, int32_t val)
{
    return ptr ? (int32_t)_InterlockedExchangeAdd((volatile long *)ptr,
                                                  -(long)val) : 0;
}

int32_t eos_atomic_cas(volatile int32_t *ptr, int32_t expected, int32_t desired)
{
    return ptr ? (int32_t)_InterlockedCompareExchange((volatile long *)ptr,
                                                      (long)desired,
                                                      (long)expected) : 0;
}

int32_t eos_atomic_load(volatile const int32_t *ptr)
{
    return ptr ? (int32_t)_InterlockedCompareExchange((volatile long *)ptr, 0, 0) : 0;
}

void eos_atomic_store(volatile int32_t *ptr, int32_t val)
{
    if (ptr) (void)_InterlockedExchange((volatile long *)ptr, (long)val);
}

#endif

#endif /* EOS_ENABLE_MULTICORE */
