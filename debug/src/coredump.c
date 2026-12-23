// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/coredump.h"
#include <string.h>
#include <stdarg.h>
#include <stdio.h>

/* CRC-32 (IEEE 802.3), reflected: polynomial, initial value, final XOR. */
#define CRC32_POLY_REFLECTED 0xEDB88320u
#define CRC32_INIT           0xFFFFFFFFu
#define CRC32_XOROUT         0xFFFFFFFFu

/* Value written to EosCoreDump.version by eos_coredump_capture(). */
#define COREDUMP_FORMAT_VERSION 1

/* Longest line dump_line() emits, terminator included. */
#define DUMP_LINE_MAX 256

/* eos_coredump_print() shows at most this many stack bytes, in rows of
 * DUMP_STACK_ROW_BYTES. */
#define DUMP_STACK_PRINT_MAX 64
#define DUMP_STACK_ROW_BYTES 16

static EosDumpTarget g_target = EOS_DUMP_TARGET_RAM;
static EosCoreDump g_ram_dump;
static int g_dump_valid = 0;
static uint32_t g_flash_addr = 0;
static uint32_t g_flash_size = 0;
static void (*g_uart_fn)(const char *buf, int len) = NULL;

static uint32_t crc32_byte(uint32_t crc, uint8_t b) {
    crc ^= b;
    for (int i = 0; i < 8; i++)
        crc = (crc >> 1) ^ ((crc & 1) ? CRC32_POLY_REFLECTED : 0);
    return crc;
}

uint32_t eos_coredump_crc32(const EosCoreDump *dump) {
    if (!dump) return 0;
    uint32_t crc = CRC32_INIT;
    const uint8_t *p = (const uint8_t *)dump;
    size_t len = sizeof(*dump) - sizeof(dump->crc32);
    for (size_t i = 0; i < len; i++)
        crc = crc32_byte(crc, p[i]);
    return crc ^ CRC32_XOROUT;
}

int eos_coredump_validate(const EosCoreDump *dump) {
    if (!dump) return 0;
    if (dump->magic != EOS_COREDUMP_MAGIC) return 0;
    return dump->crc32 == eos_coredump_crc32(dump);
}

int eos_coredump_init(EosDumpTarget target) {
    g_target = target;
    g_dump_valid = 0;
    memset(&g_ram_dump, 0, sizeof(g_ram_dump));
    return 0;
}

int eos_coredump_capture(EosCrashReason reason, const EosCrashRegs *regs) {
    EosCoreDump dump;
    memset(&dump, 0, sizeof(dump));
    dump.magic = EOS_COREDUMP_MAGIC;
    dump.version = COREDUMP_FORMAT_VERSION;
    dump.reason = reason;
    if (regs) dump.regs = *regs;

    /* Stack capture is platform-specific; skip raw pointer dereference in
       hosted/test builds to avoid accessing unmapped embedded addresses. */
    dump.stack_size = 0;

    dump.crc32 = eos_coredump_crc32(&dump);
    return eos_coredump_save(&dump);
}

/* Every target keeps the last dump in RAM, which is what
 * eos_coredump_load() and eos_coredump_exists() read back. */
static void store_in_ram(const EosCoreDump *dump) {
    memcpy(&g_ram_dump, dump, sizeof(g_ram_dump));
    g_dump_valid = 1;
}

int eos_coredump_save(const EosCoreDump *dump) {
    if (!dump) return -1;
    switch (g_target) {
    case EOS_DUMP_TARGET_RAM:
        break;
    case EOS_DUMP_TARGET_FLASH:
        if (g_flash_addr == 0) return -1;
        /* Flash write is platform-specific ΓÇö store in RAM as fallback */
        break;
    case EOS_DUMP_TARGET_UART:
        eos_coredump_print(dump);
        break;
    default:
        return -1;
    }
    store_in_ram(dump);
    return 0;
}

int eos_coredump_load(EosCoreDump *dump) {
    if (!dump || !g_dump_valid) return -1;
    memcpy(dump, &g_ram_dump, sizeof(*dump));
    return eos_coredump_validate(dump) ? 0 : -1;
}

static void dump_line(const char *fmt, ...) {
    char buf[DUMP_LINE_MAX];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (n < 0) return;
    /* vsnprintf() returns the length the output would have had;
     * for a line longer than the buffer that exceeds what was
     * actually written, so clamp it before handing it to the
     * UART callback. */
    if (n >= (int)sizeof(buf)) n = (int)sizeof(buf) - 1;
    if (g_uart_fn) {
        g_uart_fn(buf, n);
        g_uart_fn("\n", 1);
    }
    fprintf(stderr, "%s\n", buf);
}

static const char *reason_str(EosCrashReason r) {
    switch (r) {
    case EOS_CRASH_HARDFAULT:  return "HardFault";
    case EOS_CRASH_MEMFAULT:   return "MemManage";
    case EOS_CRASH_BUSFAULT:   return "BusFault";
    case EOS_CRASH_USAGEFAULT: return "UsageFault";
    case EOS_CRASH_ASSERT:     return "Assert";
    case EOS_CRASH_WATCHDOG:   return "Watchdog";
    case EOS_CRASH_STACK_OVF:  return "StackOverflow";
    default:                   return "Unknown";
    }
}

/* Hex dump of the first DUMP_STACK_PRINT_MAX captured stack bytes, one row
 * of DUMP_STACK_ROW_BYTES per line, each byte as "XX ". */
static void dump_print_stack(const EosCoreDump *dump) {
    dump_line("--- Stack (%u bytes) ---", dump->stack_size);
    for (uint32_t i = 0; i < dump->stack_size && i < DUMP_STACK_PRINT_MAX;
         i += DUMP_STACK_ROW_BYTES) {
        char hex[64] = {0};
        for (uint32_t j = 0;
             j < DUMP_STACK_ROW_BYTES && (i + j) < dump->stack_size; j++)
            snprintf(hex + j * 3, 4, "%02X ", dump->stack[i + j]);
        dump_line("  +%03X: %s", i, hex);
    }
}

void eos_coredump_print(const EosCoreDump *dump) {
    if (!dump) return;
    dump_line("========== EoS CORE DUMP ==========");
    dump_line("Reason:    %s (0x%02X)", reason_str(dump->reason), dump->reason);
    dump_line("Version:   %u", dump->version);
    dump_line("Uptime:    %u ms", dump->uptime_ms);
    if (dump->task_name[0])
        dump_line("Task:      %.*s", (int)sizeof(dump->task_name),
                  dump->task_name);
    dump_line("--- Registers ---");
    dump_line("PC:   0x%08X   LR:  0x%08X", dump->regs.pc, dump->regs.lr);
    dump_line("SP:   0x%08X   MSP: 0x%08X", dump->regs.r[13], dump->regs.msp);
    dump_line("PSP:  0x%08X   xPSR:0x%08X", dump->regs.psp, dump->regs.xpsr);
    dump_line("CFSR: 0x%08X   HFSR:0x%08X", dump->regs.cfsr, dump->regs.hfsr);
    dump_line("MMFAR:0x%08X   BFAR:0x%08X", dump->regs.mmfar, dump->regs.bfar);
    for (int i = 0; i < 13; i += 4) {
        dump_line("R%-2d: 0x%08X  R%-2d: 0x%08X  R%-2d: 0x%08X  R%-2d: 0x%08X",
                  i, dump->regs.r[i], i+1, dump->regs.r[i+1],
                  i+2, dump->regs.r[i+2], i+3, dump->regs.r[i+3]);
    }
    if (dump->stack_size > 0)
        dump_print_stack(dump);
    dump_line("CRC32: 0x%08X  Valid: %s", dump->crc32,
              eos_coredump_validate(dump) ? "YES" : "NO");
    dump_line("===================================");
}

int eos_coredump_exists(void) {
    /* "Valid" as eos_coredump_load() means it: magic and CRC both. */
    return g_dump_valid && eos_coredump_validate(&g_ram_dump);
}

void eos_coredump_clear(void) {
    g_dump_valid = 0;
    memset(&g_ram_dump, 0, sizeof(g_ram_dump));
}

void eos_coredump_set_flash_addr(uint32_t addr, uint32_t size) {
    g_flash_addr = addr;
    g_flash_size = size;
}

void eos_coredump_set_uart(void (*write_fn)(const char *buf, int len)) {
    g_uart_fn = write_fn;
}
