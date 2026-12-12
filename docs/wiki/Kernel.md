# Kernel

The kernel is a small priority-based preemptive scheduler with synchronisation primitives, message queues, software timers, a heap and optional multicore support. It builds as `libeos_kernel.a` from `kernel/src/`. The public header is [`kernel/include/eos/kernel.h`](https://github.com/embeddedos-org/eos/blob/master/kernel/include/eos/kernel.h).

| | |
|---|---|
| **Maturity** | Experimental |
| **Evidence** | `test_kernel`, `test_priority_inherit`, `test_heap`, `test_multicore`, `test_stress` pass on the host; scheduler and context-switch tests pass in QEMU (Cortex-M3, Cortex-M33, ESP32) and on one ESP32 board |
| **Not measured** | Preemption latency, interrupt latency, any real-time bound |

## Where it runs

The scheduler needs an architecture port that provides stack setup, the first-task start, yield and critical sections (`kernel/include/eos/arch.h`).

| Port | Location | Tick | Context switch | Exercised by |
|---|---|---|---|---|
| Arm Cortex-M | `kernel/src/arch/arm_cm/` | SysTick | PendSV, with lazy FPU save of `s16`–`s31` | `sim/qemu_cortex_m3`, `sim/qemu_cortex_m33` |
| Xtensa LX6 (ESP32) | `kernel/src/arch/xtensa_lx6/` | `CCOMPARE0` | Software interrupt, windowed ABI | `sim/qemu_esp32`, ESP-WROOM-32 DevKit |

There is **no host port**. The root build compiles the portable kernel sources only, so a host executable that links `eos_kernel` fails with undefined `eos_port_*` symbols unless it supplies them, as the unit tests do. Use [Simulation](Simulation) to run kernel code.

## Scheduling model

- **Priorities:** `uint8_t`, where **0 is the highest**.
- **Preemptive:** creating or unblocking a higher-priority task switches to it immediately.
- **Idle task:** handle 0 is permanent and can be neither deleted nor suspended. On SMP there is one idle task per CPU (handles `0 … EOS_SMP_CORES-1`).
- **Time:** a 64-bit tick counter with overflow-safe deadline comparison.
- **Stack safety:** a canary word (`0xDEADBEEF`) at the bottom of each task stack.
- **Mutexes:** priority inheritance, transitive across chains of mutexes.
- **SMP:** with `EOS_SMP_CORES > 1` each CPU runs the same scheduler and picks the best ready task it is allowed to run. The critical section doubles as the kernel lock. Only the Xtensa port implements the SMP hooks.

## Compile-time limits

Each is a `#define` you can override at build time.

| Macro | Default | Meaning |
|---|---|---|
| `EOS_MAX_TASKS` | 16 | Task slots, including idle |
| `EOS_MIN_STACK_SIZE` | 128 | Smallest stack `eos_task_create()` accepts, in bytes |
| `EOS_MAX_MUTEXES` | 8 | Mutex slots |
| `EOS_MAX_SEMAPHORES` | 8 | Semaphore slots |
| `EOS_MAX_QUEUES` | 8 | Queue slots |
| `EOS_MAX_TIMERS` | 8 | Software timer slots |
| `EOS_SMP_CORES` | 1 | CPUs the scheduler runs on |

## Return codes and timeouts

| Code | Value | | Timeout constant | Value |
|---|---|---|---|---|
| `EOS_KERN_OK` | 0 | | `EOS_NO_WAIT` | `0U` |
| `EOS_KERN_ERR` | -1 | | `EOS_WAIT_FOREVER` | `0xFFFFFFFFU` |
| `EOS_KERN_TIMEOUT` | -2 | | | |
| `EOS_KERN_FULL` | -3 | | | |
| `EOS_KERN_EMPTY` | -4 | | | |
| `EOS_KERN_INVALID` | -5 | | | |
| `EOS_KERN_NO_MEMORY` | -6 | | | |

## API

### Lifecycle

```c
int  eos_kernel_init(void);
void eos_kernel_start(void);          /* does not return on a real port */
bool eos_kernel_is_running(void);
void eos_kernel_tick(void);           /* called by the port's tick interrupt */
```

### Tasks

```c
int  eos_task_create(const char *name, eos_task_func_t entry, void *arg,
                     uint8_t priority, uint32_t stack_size);
int  eos_task_delete(eos_task_handle_t handle);
int  eos_task_suspend(eos_task_handle_t handle);
int  eos_task_resume(eos_task_handle_t handle);
void eos_task_yield(void);
void eos_task_delay_ms(uint32_t ms);
eos_task_handle_t eos_task_get_current(void);
eos_task_state_t  eos_task_get_state(eos_task_handle_t handle);
const char       *eos_task_get_name(eos_task_handle_t handle);
int  eos_task_set_core_mask(eos_task_handle_t handle, uint32_t mask);   /* SMP */
int  eos_task_get_cpu(eos_task_handle_t handle);                        /* SMP */
```

A `stack_size` of 0 selects 1024 bytes; any other value below `EOS_MIN_STACK_SIZE` returns `EOS_KERN_INVALID`. Task states are `READY`, `RUNNING`, `BLOCKED`, `SUSPENDED` and `DELETED`.

### Runtime statistics

```c
int eos_task_get_stats(eos_task_handle_t handle, eos_task_stats_t *out);
int eos_task_get_all_stats(eos_task_stats_t *out, int max_entries, int *count);
```

`eos_task_stats_t` reports priority, state, run count, estimated stack bytes used and total stack size.

### Mutexes and semaphores

```c
int eos_mutex_create(eos_mutex_handle_t *out);
int eos_mutex_lock(eos_mutex_handle_t handle, uint32_t timeout_ms);
int eos_mutex_unlock(eos_mutex_handle_t handle);
int eos_mutex_delete(eos_mutex_handle_t handle);

int eos_sem_create(eos_sem_handle_t *out, uint32_t initial, uint32_t max);
int eos_sem_wait(eos_sem_handle_t handle, uint32_t timeout_ms);
int eos_sem_post(eos_sem_handle_t handle);
int eos_sem_delete(eos_sem_handle_t handle);
```

### Message queues

```c
int  eos_queue_create(eos_queue_handle_t *out, size_t item_size, uint32_t capacity);
int  eos_queue_send(eos_queue_handle_t handle, const void *item, uint32_t timeout_ms);
int  eos_queue_receive(eos_queue_handle_t handle, void *item, uint32_t timeout_ms);
int  eos_queue_peek(eos_queue_handle_t handle, void *item);
int  eos_queue_delete(eos_queue_handle_t handle);
bool eos_queue_is_full(eos_queue_handle_t handle);
bool eos_queue_is_empty(eos_queue_handle_t handle);
```

### Software timers

```c
int eos_swtimer_create(eos_swtimer_handle_t *out, const char *name,
                       uint32_t period_ms, bool auto_reload,
                       eos_swtimer_callback_t callback, void *ctx);
int eos_swtimer_start(eos_swtimer_handle_t handle);
int eos_swtimer_stop(eos_swtimer_handle_t handle);
int eos_swtimer_reset(eos_swtimer_handle_t handle);
int eos_swtimer_delete(eos_swtimer_handle_t handle);
```

### Heap and MPU (`eos/mem.h`)

```c
int   eos_heap_init(void *heap_base, size_t heap_size);
void *eos_malloc(size_t size);
void *eos_calloc(size_t nmemb, size_t size);
void *eos_realloc(void *ptr, size_t new_size);
void  eos_free(void *ptr);
void  eos_heap_stats(eos_heap_stats_t *stats);

int eos_mpu_set_stack_guard(uint32_t stack_bottom, uint32_t guard_size);
int eos_mpu_configure_task(uint8_t task_id, uint32_t stack_base, uint32_t stack_size,
                           uint32_t code_base, uint32_t code_size);
int eos_mpu_enable(void);
int eos_mpu_disable(void);
```

### Multicore (`eos/multicore.h`, gated by `EOS_ENABLE_MULTICORE`)

| Group | Functions |
|---|---|
| Cores | `eos_multicore_init`, `eos_core_count`, `eos_core_id`, `eos_core_start`, `eos_core_stop`, `eos_core_get_info` |
| Spinlocks | `eos_spin_init`, `eos_spin_lock`, `eos_spin_trylock`, `eos_spin_unlock`, `eos_spin_lock_irqsave`, `eos_spin_unlock_irqrestore` |
| Inter-processor interrupts | `eos_ipi_send`, `eos_ipi_broadcast`, `eos_ipi_register_handler` |
| Shared memory | `eos_shmem_create`, `eos_shmem_open`, `eos_shmem_close`, `eos_shmem_flush`, `eos_shmem_invalidate` |
| Affinity | `eos_task_set_affinity`, `eos_task_get_affinity`, `eos_task_migrate` |
| Remote processor (AMP) | `eos_rproc_init`, `eos_rproc_start`, `eos_rproc_stop`, `eos_rproc_send`, `eos_rproc_set_rx_callback` |
| Atomics and barriers | `eos_atomic_add`/`sub`/`cas`/`load`/`store`, `eos_dmb`, `eos_dsb`, `eos_isb` |

## Example: producer and consumer

Condensed from [`examples/multitask-rtos/main.c`](https://github.com/embeddedos-org/eos/blob/master/examples/multitask-rtos/main.c):

```c
#include <eos/hal.h>
#include <eos/kernel.h>

static eos_queue_handle_t q;
static eos_mutex_handle_t m;
static volatile uint32_t  shared;

static void producer(void *arg)
{
    (void)arg;
    uint32_t seq = 0;
    for (;;) {
        eos_queue_send(q, &seq, EOS_WAIT_FOREVER);
        seq++;
        eos_mutex_lock(m, EOS_WAIT_FOREVER);
        shared++;
        eos_mutex_unlock(m);
        eos_task_delay_ms(500);
    }
}

static void consumer(void *arg)
{
    (void)arg;
    uint32_t v;
    for (;;) {
        if (eos_queue_receive(q, &v, EOS_WAIT_FOREVER) == EOS_KERN_OK) {
            /* use v */
        }
    }
}

int main(void)
{
    eos_hal_init();
    eos_kernel_init();
    eos_mutex_create(&m);
    eos_queue_create(&q, sizeof(uint32_t), 8);
    eos_task_create("producer", producer, NULL, 2, 1024);
    eos_task_create("consumer", consumer, NULL, 3, 1024);
    eos_kernel_start();
}
```

## Design notes worth knowing

- `eos_task_create()` switches to a new task of higher priority **before it returns**.
- A task whose entry function returns is a fatal error on the Xtensa port (`EOS FATAL code=7`).
- The Xtensa port runs with the FPU off, so floating-point use in a task faults instead of corrupting another task's state.
- The compatibility services (POSIX, VxWorks and others) do not all share the kernel's timeout conventions. Check the service header before assuming `0` means "no wait".
