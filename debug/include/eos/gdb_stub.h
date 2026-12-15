// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#ifndef EOS_GDB_STUB_H
#define EOS_GDB_STUB_H

#include <stdint.h>

/**
 * @file gdb_stub.h
 * @brief In-firmware GDB remote-protocol stub.
 *
 * GATE: the stub is compiled only when EOS_ENABLE_GDB_STUB is 1
 * (include/eos/eos_config.h defaults it to 0; no product profile sets
 * it). A build with the flag off contains no stub code at all, and
 * anything that calls these functions fails to link -- loudly, not
 * silently. A test build enables the flag (CMakeLists.txt) so the suite
 * can exercise the stub.
 *
 * AUTHENTICATION: a session serves no packet until it authenticates.
 * The integrator registers an auth backend with eos_gdb_set_auth(); the
 * first packet of a session must be "QAuth:<hex-token>", and the backend
 * decides whether the token admits the peer. Until then every packet gets
 * the empty reply the protocol defines for "not supported", and nothing
 * is read, written, resumed, or reported -- not even qSupported, and not
 * the stop reply saying why the target stopped, which is sent after the
 * QAuth packet's OK instead of at session start (an admitted client can
 * also re-ask at any time with "?"). With no
 * backend registered -- the default -- no session can authenticate: the
 * stub is fail-closed, and a build that enables it without a backend
 * answers every packet with an empty reply. Each exception session
 * re-authenticates; authentication does not carry across sessions, and
 * eos_gdb_is_authenticated() answers about a live session only -- the
 * flag is cleared when the session ends, not when the next one starts.
 * EOS_GDB_REQUIRE_AUTH (include/eos/eos_config.h, default 1) is the
 * escape hatch for a trusted point-to-point link: set it to 0 only on a
 * development image over a link no one else can reach, never in a
 * shipped image. The stub itself verifies no token and invents no
 * crypto: the backend owns the token scheme -- a fixed provisioning-time
 * token compared in constant time, a challenge/response, or whatever the
 * product's trust story already provides -- and the stub only asks it
 * yes-or-no about the bytes the peer sent.
 *
 * MEMORY ACCESS: reads and writes are additionally range-checked. The
 * integrator must register the ranges the stub may touch with
 * eos_gdb_set_mem_ranges(); with no ranges registered -- the default --
 * every access is refused.
 */

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    EOS_GDB_TRANSPORT_UART = 0,
    EOS_GDB_TRANSPORT_TCP  = 1
} EosGdbTransport;

typedef struct {
    int  (*read)(void *ctx, uint8_t *buf, int len);
    int  (*write)(void *ctx, const uint8_t *buf, int len);
    void *ctx;
} EosGdbIO;

typedef struct {
    uint32_t r[16];    /* general registers (ARM: r0-r15) */
    uint32_t cpsr;     /* status register */
    uint32_t pc;       /* program counter */
    uint32_t sp;       /* stack pointer */
    uint32_t lr;       /* link register */
} EosGdbRegs;

/* A token check: return 1 to admit the peer, 0 to refuse it. Only 1
 * admits. Every other value -- including a negative errno-style result
 * from a backend that could not reach its key store -- is a refusal, so
 * a backend that fails fails closed rather than opening the session.
 * The stub
 * passes exactly the bytes the peer sent in its QAuth packet -- no
 * decoding beyond the hex, no comparison of its own -- so the backend
 * decides the scheme and the stub cannot mistake one for the other.
 * A backend that compares a fixed token must do so in constant time;
 * a backend that needs a challenge must obtain it from its own ctx,
 * because the QAuth packet carries a token, not a challenge. */
typedef int (*eos_gdb_auth_fn)(void *ctx, const uint8_t *token, int token_len);

/* Most token bytes one QAuth packet can carry. "QAuth:" is 6 characters
 * and the token is two hex digits per byte, so this is far below what
 * the packet body could hold; a token longer than this is refused as
 * malformed rather than silently truncated. */
#define EOS_GDB_MAX_AUTH_TOKEN 64

typedef struct {
    EosGdbTransport transport;
    EosGdbIO        io;
    EosGdbRegs      regs;
    int             running;
    int             connected;
    uint32_t        breakpoints[16];
    int             bp_count;
    int             signal;
    eos_gdb_auth_fn auth;          /* NULL: no backend, sessions cannot authenticate */
    void           *auth_ctx;
    int             authenticated; /* 1 once this session's QAuth was accepted */
} EosGdbStub;

/* Initialize GDB stub */
int  eos_gdb_init(EosGdbStub *stub, EosGdbTransport transport);

/* Start listening for GDB connections */
int  eos_gdb_start(EosGdbStub *stub, int port_or_baud);

/* Stop GDB stub */
void eos_gdb_stop(EosGdbStub *stub);

/* Handle a debug exception — call from fault handler */
void eos_gdb_handle_exception(EosGdbStub *stub, int signal);

/* Set IO callbacks (UART or TCP) */
void eos_gdb_set_io(EosGdbStub *stub, EosGdbIO *io);

/* Register the auth backend for a stub. Returns 0 on success, -1 for a
 * NULL stub. Pass fn NULL to clear the backend and restore fail-closed:
 * with no backend no session can authenticate. Registering (or clearing)
 * a backend drops the current session's authentication, so a session
 * that is already running must authenticate again.
 *
 * THREADING: call this before eos_gdb_start(), from the same context
 * that owns the stub. The stub is unsynchronized throughout -- it is
 * designed to be entered from a fault handler with the target stopped --
 * so registering a backend from another task while
 * eos_gdb_handle_exception() is running races the dispatch loop's reads
 * of the callback and its ctx. This is a requirement on the caller, not
 * something the stub enforces; see issue #421 for the stub's threading
 * contract, which is otherwise unwritten. */
int  eos_gdb_set_auth(EosGdbStub *stub, eos_gdb_auth_fn fn, void *ctx);

/* 1 if this session has authenticated (its QAuth was accepted), else 0.
 * A NULL stub reports 0. */
int  eos_gdb_is_authenticated(const EosGdbStub *stub);

/* Breakpoint management */
int  eos_gdb_add_breakpoint(EosGdbStub *stub, uint32_t addr);
int  eos_gdb_remove_breakpoint(EosGdbStub *stub, uint32_t addr);
void eos_gdb_clear_breakpoints(EosGdbStub *stub);

/* Memory access for GDB -- range-checked (see eos_gdb_set_mem_ranges). */

/* A contiguous address range the stub may read and write. Ranges are
 * process-wide: they are shared by every EosGdbStub in the image. */
typedef struct {
    uint32_t base;   /* first address in the range */
    uint32_t size;   /* range length in bytes */
} EosGdbMemRange;

/* Most ranges one image needs to expose (RAM, flash, peripherals). */
#define EOS_GDB_MAX_MEM_RANGES 8

/* Register the memory ranges the stub may access. With no ranges
 * registered -- the default -- every read and write is refused.
 * Returns 0 on success, -1 on a bad count or a NULL table. Pass count 0
 * (ranges may be NULL) to clear the table and restore default-deny. A
 * failed call leaves the previously registered ranges untouched. */
int eos_gdb_set_mem_ranges(const EosGdbMemRange *ranges, int count);

/* 1 if [addr, addr+len) lies entirely inside one registered range, else 0.
 * The check is overflow-safe: an end address that wraps past 2^32 is
 * refused. len < 0 is refused. */
int eos_gdb_mem_allowed(uint32_t addr, int len);

int  eos_gdb_read_mem(uint32_t addr, uint8_t *buf, int len);
int  eos_gdb_write_mem(uint32_t addr, const uint8_t *buf, int len);

/* Trigger a breakpoint programmatically */
void eos_gdb_breakpoint(void);

/* Check if debugger is connected */
int  eos_gdb_is_connected(EosGdbStub *stub);

#ifdef __cplusplus
}
#endif

#endif /* EOS_GDB_STUB_H */