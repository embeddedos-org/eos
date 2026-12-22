// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "eos/gdb_stub.h"
#include "eos/coredump.h"

static void test_gdb_init(void) {
    EosGdbStub stub;
    (void)stub;
    assert(eos_gdb_init(&stub, EOS_GDB_TRANSPORT_TCP) == 0);
    assert(stub.signal == 5);
    assert(stub.bp_count == 0);
    assert(!eos_gdb_is_connected(&stub));
    assert(eos_gdb_init(NULL, EOS_GDB_TRANSPORT_TCP) == -1);
    printf("[PASS] gdb init\n");
}

static void test_gdb_breakpoints(void) {
    EosGdbStub stub;
    eos_gdb_init(&stub, EOS_GDB_TRANSPORT_TCP);
    assert(eos_gdb_add_breakpoint(&stub, 0x08000100) == 0);
    assert(eos_gdb_add_breakpoint(&stub, 0x08000200) == 0);
    assert(stub.bp_count == 2);
    assert(eos_gdb_add_breakpoint(&stub, 0x08000100) == 0);  /* dup ok */
    assert(stub.bp_count == 2);
    assert(eos_gdb_remove_breakpoint(&stub, 0x08000100) == 0);
    assert(stub.bp_count == 1);
    assert(eos_gdb_remove_breakpoint(&stub, 0xDEAD) == -1);
    eos_gdb_clear_breakpoints(&stub);
    assert(stub.bp_count == 0);
    printf("[PASS] gdb breakpoints\n");
}

static void test_gdb_start_stop(void) {
    EosGdbStub stub;
    eos_gdb_init(&stub, EOS_GDB_TRANSPORT_UART);
    assert(eos_gdb_start(&stub, 115200) == 0);
    assert(stub.running == 1);
    eos_gdb_stop(&stub);
    assert(stub.running == 0);
    printf("[PASS] gdb start/stop\n");
}

/* ---- Scripted GDB transport ----
 *
 * Feeds crafted packets to eos_gdb_handle_exception() and captures the
 * replies, so the remote-protocol parsing can be exercised on the host.
 *
 * These cases deliberately cover only packets the stub must *reject*.
 * eos_gdb_read_mem()/eos_gdb_write_mem() cast a uint32_t straight to a
 * pointer, so any packet the stub accepts would dereference a truncated
 * address on a 64-bit host. The accept path is therefore exercised here
 * only from the refusing side: out-of-range memory access is answered E02
 * without dereferencing (test_gdb_memory_access_out_of_range_is_refused),
 * and the range table itself is unit-tested directly
 * (test_gdb_mem_ranges). The in-range dereference still runs only on
 * target; see the note in the pull request.
 */

#define GDB_RX_CAP 4096
#define GDB_TX_CAP 4096

static char   gdb_rx[GDB_RX_CAP];
static size_t gdb_rx_len;
static size_t gdb_rx_pos;
static char   gdb_tx[GDB_TX_CAP];
static size_t gdb_tx_len;

static int mock_read(void *ctx, uint8_t *buf, int len) {
    (void)ctx;
    int n = 0;
    while (n < len && gdb_rx_pos < gdb_rx_len) {
        buf[n++] = (uint8_t)gdb_rx[gdb_rx_pos++];
    }
    return n;
}

/* Honours the EosGdbIO.write contract: the return value must be the number of
 * bytes actually written. Silently truncating while reporting success would
 * let tx_has() miss a reply the stub really did send, hiding a failure. */
static int mock_write(void *ctx, const uint8_t *buf, int len) {
    (void)ctx;
    assert(len >= 0);
    assert(gdb_tx_len + (size_t)len < GDB_TX_CAP);
    memcpy(gdb_tx + gdb_tx_len, buf, (size_t)len);
    gdb_tx_len += (size_t)len;
    gdb_tx[gdb_tx_len] = '\0';
    return len;
}

static void gdb_reset(void) {
    memset(gdb_rx, 0, sizeof(gdb_rx));
    memset(gdb_tx, 0, sizeof(gdb_tx));
    gdb_rx_len = 0;
    gdb_rx_pos = 0;
    gdb_tx_len = 0;
}

/* Append "$<body>#<checksum>" to the scripted input. */
static void gdb_push(const char *body) {
    uint8_t sum = 0;
    size_t n = strlen(body);
    /* '$' + body + '#' + two checksum digits */
    assert(gdb_rx_len + n + 4 <= GDB_RX_CAP);
    gdb_rx[gdb_rx_len++] = '$';
    for (size_t i = 0; i < n; i++) {
        sum = (uint8_t)(sum + (uint8_t)body[i]);
        gdb_rx[gdb_rx_len++] = body[i];
    }
    gdb_rx[gdb_rx_len++] = '#';
    gdb_rx[gdb_rx_len++] = "0123456789abcdef"[(sum >> 4) & 0x0F];
    gdb_rx[gdb_rx_len++] = "0123456789abcdef"[sum & 0x0F];
}

/* File scope so a test can inspect the breakpoint table the scripted
 * session left behind. A reply is not evidence that the table changed:
 * asserting only on $OK# would pass just as well if the Z/z handlers
 * acknowledged the packet and stored nothing. */
static EosGdbStub gdb_stub;

static void gdb_run(void) {
    EosGdbIO io = { mock_read, mock_write, NULL };
    eos_gdb_init(&gdb_stub, EOS_GDB_TRANSPORT_TCP);
    eos_gdb_set_io(&gdb_stub, &io);
    eos_gdb_start(&gdb_stub, 0);
    eos_gdb_handle_exception(&gdb_stub, 5);
}

/* Auth backends for the scripted sessions. */
static int auth_accept_all(void *ctx, const uint8_t *token, int token_len) {
    (void)ctx; (void)token; (void)token_len; return 1;
}

static int auth_refuse_all(void *ctx, const uint8_t *token, int token_len) {
    (void)ctx; (void)token; (void)token_len; return 0;
}

/* A backend that cannot reach its key store. The contract is "1 admits,
 * 0 refuses"; an errno-style negative is neither, and must not admit. */
static int auth_backend_error(void *ctx, const uint8_t *token, int token_len) {
    (void)ctx; (void)token; (void)token_len; return -1;
}

/* Counts how many times the stub asked, so a test can show a
 * retransmitted QAuth is answered without a second question. */
static int auth_calls;
static int auth_accept_counting(void *ctx, const uint8_t *token, int token_len) {
    (void)ctx; (void)token; (void)token_len; auth_calls++; return 1;
}

/* Accepts exactly the 4-byte token deadbeef, nothing else. */
static int auth_expect_deadbeef(void *ctx, const uint8_t *token, int token_len) {
    (void)ctx;
    static const uint8_t want[4] = { 0xde, 0xad, 0xbe, 0xef };
    if (token_len != 4) return 0;
    return memcmp(token, want, sizeof(want)) == 0;
}

/* Run the scripted packets with a chosen auth backend installed. The
 * test pushes its own QAuth packet first when it wants an authenticated
 * session; with fn NULL there is no backend at all, which is the
 * fail-closed default. */
static void gdb_run_backend(eos_gdb_auth_fn fn) {
    EosGdbIO io = { mock_read, mock_write, NULL };
    eos_gdb_init(&gdb_stub, EOS_GDB_TRANSPORT_TCP);
    if (fn) eos_gdb_set_auth(&gdb_stub, fn, NULL);
    eos_gdb_set_io(&gdb_stub, &io);
    eos_gdb_start(&gdb_stub, 0);
    eos_gdb_handle_exception(&gdb_stub, 5);
}

/* gdb_run() leaves the session unauthenticated, which is the default:
 * every packet is refused. The packet-parsing tests below are not auth
 * tests -- they need a session that serves packets -- so they run
 * authenticated: the QAuth packet is prepended to the script the test
 * pushed, and a backend that accepts any token is installed. */
static void gdb_run_authed(void) {
    char script[GDB_RX_CAP];
    size_t script_len = gdb_rx_len;
    memcpy(script, gdb_rx, gdb_rx_len);
    gdb_reset();
    gdb_push("QAuth:00");
    assert(gdb_rx_len + script_len <= GDB_RX_CAP);
    memcpy(gdb_rx + gdb_rx_len, script, script_len);
    gdb_rx_len += script_len;
    gdb_run_backend(auth_accept_all);
}

/* Is addr in the stub's breakpoint table? */
static int gdb_has_bp(uint32_t addr) {
    for (int i = 0; i < gdb_stub.bp_count; i++)
        if (gdb_stub.breakpoints[i] == addr) return 1;
    return 0;
}

static int tx_has(const char *needle) {
    return strstr(gdb_tx, needle) != NULL;
}

/*
 * Regression: handle_write_mem() bounded len to 128 but never checked that
 * the packet carried 2*len hex digits. "M0,80:" with no payload made the
 * decode loop read 256 bytes past the end of the received packet and write
 * them to an address the peer chose.
 */
static void test_gdb_write_mem_truncated_payload(void) {
    gdb_reset();
    gdb_push("M0,80:");     /* declares 128 bytes, supplies none */
    gdb_push("D");
    gdb_run_authed();
    assert(tx_has("E01"));
    printf("[PASS] gdb rejects M packet with truncated payload\n");
}

static void test_gdb_write_mem_short_payload(void) {
    gdb_reset();
    gdb_push("M0,4:aabb");  /* declares 4 bytes = 8 digits, supplies 4 */
    gdb_push("D");
    gdb_run_authed();
    assert(tx_has("E01"));
    printf("[PASS] gdb rejects M packet with short payload\n");
}

/* hex_val() mapped any non-hex byte to 0, so garbage was written as zeros. */
static void test_gdb_write_mem_non_hex_payload(void) {
    gdb_reset();
    gdb_push("M0,2:zzzz");
    gdb_push("D");
    gdb_run_authed();
    assert(tx_has("E01"));
    printf("[PASS] gdb rejects M packet with non-hex payload\n");
}

static void test_gdb_write_mem_oversized_len(void) {
    gdb_reset();
    gdb_push("M0,1000:aabb");
    gdb_push("D");
    gdb_run_authed();
    assert(tx_has("E01"));
    printf("[PASS] gdb rejects M packet with oversized length\n");
}

static void test_gdb_query_roundtrip(void) {
    gdb_reset();
    gdb_push("qSupported");
    gdb_push("D");
    gdb_run_authed();
    assert(tx_has("PacketSize"));
    printf("[PASS] gdb qSupported round-trip\n");
}

/* The stub advertises PacketSize in its qSupported reply, and GDB sends
 * packets up to that size. A packet the stub cannot hold must not desync
 * the stream: it is answered with '-' and the next packet still parses.
 * And a packet exactly as long as advertised must be accepted. */
static unsigned advertised_packet_size(void) {
    gdb_reset();
    gdb_push("qSupported");
    gdb_push("D");
    gdb_run_authed();
    const char *p = strstr(gdb_tx, "PacketSize=");
    assert(p != NULL);
    unsigned size = 0;
    assert(sscanf(p + strlen("PacketSize="), "%x", &size) == 1);
    return size;
}

/* Defined below, next to tx_has(); the recovery tests above it count
 * replies rather than merely finding one. */
static int tx_count(const char *needle);

/* The ack ('+' or '-') the stub wrote for the n-th scripted packet
 * (0-based).
 *
 * This walks the transcript as the protocol defines it rather than
 * counting '#' bytes at fixed offsets: a reply packet is "$<body>#<2 hex>"
 * and is skipped whole, and any other '+'/'-' byte is an ack. Counting
 * '#' only worked while exactly one reply packet preceded every ack,
 * which stopped being true once the stop reply moved behind the auth
 * gate (it is now sent after QAuth's OK, so two packets precede the
 * second ack). The parser does not care how many replies a packet draws.
 *
 * Sessions run by gdb_run_authed() prepend a QAuth packet, so the packet
 * the test pushed first is packet 1. */
static char nth_ack(int n) {
    int seen = 0;
    size_t i = 0;
    while (i < gdb_tx_len) {
        char c = gdb_tx[i];
        if (c == '$') {
            /* Step over the whole packet: body, '#', two checksum digits. */
            while (i < gdb_tx_len && gdb_tx[i] != '#') i++;
            i += 3;    /* the '#' and both digits; past the end is fine */
            continue;
        }
        if (c == '+' || c == '-') {
            if (seen == n) return c;
            seen++;
        }
        i++;
    }
    assert(0 && "no ack for that packet");
    return 0;
}

static char packet_ack(int n) { return nth_ack(n); }

/* The ack for the first scripted packet. */
static char first_ack(void) { return nth_ack(0); }

static void test_gdb_packet_of_the_advertised_size_is_accepted(void) {
    unsigned size = advertised_packet_size();
    assert(size >= 64 && size < GDB_RX_CAP - 8);

    char body[GDB_RX_CAP];
    memset(body, 'x', size);
    body[0] = 'q';                /* an unknown query: the reply is empty */
    body[size] = '\0';

    gdb_reset();
    gdb_push(body);
    gdb_push("D");
    gdb_run_authed();
    /* '+' acknowledges the long packet, "$#00" is the empty reply to an
     * unknown query, and D is then handled normally. Packet 1: packet 0
     * is the QAuth gdb_run_authed() prepends. */
    assert(packet_ack(1) == '+');
    assert(tx_has("$#00"));
    /* Two OKs: QAuth's and D's. tx_has() alone would be satisfied by the
     * QAuth OK that gdb_run_authed() provokes, so it would pass even if
     * the session died after the long packet and never reached D --
     * which is the whole point of the test. */
    assert(tx_count("$OK#") == 2);
    printf("[PASS] gdb packet of the advertised size is accepted\n");
}

static void test_gdb_packet_longer_than_advertised_does_not_desync(void) {
    unsigned size = advertised_packet_size();

    char body[GDB_RX_CAP];
    memset(body, 'x', size + 40);
    body[0] = 'q';
    body[size + 40] = '\0';

    gdb_reset();
    gdb_push(body);
    gdb_push("D");
    gdb_run_authed();
    /* The oversized packet is refused with '-', nothing of it is answered,
     * and the D that follows still gets its OK: the stream stayed in sync. */
    assert(packet_ack(1) == '-');   /* packet 1: the long one; packet 0 is QAuth */
    assert(!tx_has("$#00"));
    /* QAuth's OK and D's OK -- counted, because the QAuth OK alone would
     * satisfy tx_has() even if the stream had desynced and D was never
     * reached. */
    assert(tx_count("$OK#") == 2);
    printf("[PASS] gdb packet longer than advertised does not desync\n");
}

static int tx_count(const char *needle) {
    int n = 0;
    for (const char *p = gdb_tx; (p = strstr(p, needle)) != NULL; p++) n++;
    return n;
}

/* Z/z types 2, 3 and 4 are write, read and access watchpoints. The stub
 * implements none of them, but it ignored the type and stored the address
 * as a breakpoint, answering OK: GDB then reported the watchpoint set and
 * it never fired. The protocol's answer for an unsupported type is an empty
 * reply, which makes GDB report that the watchpoint cannot be inserted. */
static void test_gdb_watchpoint_types_are_unsupported(void) {
    static const char *const pkts[] = {
        "Z2,20000000,4", "Z3,20000000,4", "Z4,20000000,4",
        "z2,20000000,4", "z3,20000000,4", "z4,20000000,4",
    };
    for (size_t i = 0; i < sizeof(pkts) / sizeof(pkts[0]); i++) {
        gdb_reset();
        gdb_push(pkts[i]);
        gdb_push("D");
        gdb_run_authed();
        assert(tx_has("$#00"));          /* unsupported */
        assert(tx_count("$OK#") == 2);   /* QAuth's OK, and D's */
        /* The address must not have been stored as a breakpoint: that was
         * the bug, and an empty reply alone would not have caught it. */
        assert(gdb_stub.bp_count == 0);
        assert(!gdb_has_bp(0x20000000));
    }
    printf("[PASS] gdb watchpoint Z/z types answered as unsupported\n");
}

/* The stub cannot single-step: it has no trace bit or step breakpoint to
 * arm. It answered 's' with "S05" anyway, a stop reply that tells GDB one
 * instruction ran when none did -- stepi then reports a step with the PC
 * unchanged, and step/next re-sends 's' forever waiting for the line to
 * change. As for watchpoints, the honest answer is the empty reply. */
static void test_gdb_step_is_unsupported(void) {
    static const char *const pkts[] = { "s", "s08000100" };
    for (size_t i = 0; i < sizeof(pkts) / sizeof(pkts[0]); i++) {
        gdb_reset();
        gdb_push(pkts[i]);
        gdb_push("D");
        gdb_run_authed();
        assert(tx_has("$#00"));             /* unsupported */
        /* The only stop reply is the one sent on authentication. */
        assert(tx_count("$S05#") == 1);
    }
    printf("[PASS] gdb single-step answered as unsupported\n");
}

/* Software (0) and hardware (1) breakpoints are still set and removed.
 * Asserted on the breakpoint table, not just the replies, so the test
 * fails if the handlers answer OK without touching the table. */
static void test_gdb_breakpoint_types_still_supported(void) {
    /* Set: both addresses land in the table. */
    gdb_reset();
    gdb_push("Z0,08000100,2");
    gdb_push("Z1,08000200,2");
    gdb_push("D");
    gdb_run_authed();
    assert(tx_count("$OK#") == 4);   /* QAuth, Z0, Z1, D */
    assert(!tx_has("$#00"));
    assert(!tx_has("E0"));
    assert(gdb_stub.bp_count == 2);
    assert(gdb_has_bp(0x08000100));
    assert(gdb_has_bp(0x08000200));

    /* Remove: the same packets then take them back out. */
    gdb_reset();
    gdb_push("Z0,08000100,2");
    gdb_push("Z1,08000200,2");
    gdb_push("z0,08000100,2");
    gdb_push("z1,08000200,2");
    gdb_push("D");
    gdb_run_authed();
    assert(tx_count("$OK#") == 6);   /* QAuth, Z0, Z1, z0, z1, D */
    assert(!tx_has("$#00"));
    assert(!tx_has("E0"));
    assert(gdb_stub.bp_count == 0);
    assert(!gdb_has_bp(0x08000100));
    assert(!gdb_has_bp(0x08000200));

    printf("[PASS] gdb Z0/Z1 breakpoints still set and removed\n");
}

/* A packet whose checksum does not match is answered with '-', and GDB
 * resends it. The session must still be there to receive the resend: it
 * used to end on the first corrupt packet, because the dispatch loop read
 * every negative result from recv_packet() as a dead transport. */
static void test_gdb_corrupt_checksum_is_nacked_and_the_session_continues(void) {
    gdb_reset();
    const char *bad = "$qAttached#00";       /* real checksum is not 00 */
    memcpy(gdb_rx, bad, strlen(bad));
    gdb_rx_len = strlen(bad);
    gdb_push("D");
    gdb_run_authed();
    assert(packet_ack(1) == '-');   /* packet 1: the corrupt one; packet 0 is QAuth */
    assert(!tx_has("$1#"));                  /* the refused query got no reply */
    /* QAuth's OK and D's OK. Counting matters: tx_has() would be
     * satisfied by the QAuth OK alone, so the "session continues" claim
     * in this test's name would go unchecked. */
    assert(tx_count("$OK#") == 2);           /* D still handled */
    printf("[PASS] gdb corrupt checksum is NACKed and the session continues\n");
}

/* A peer that keeps sending body bytes and never a '#' must not hold the
 * exception handler forever. The read below hands out 'x' until a cap and
 * only then reports the transport gone; the stub is expected to give up on
 * the body long before that, saying so with a '-'. The unbounded loop this
 * pins against read every byte to the cap and wrote nothing. */
#define ENDLESS_CAP 20000
static size_t endless_reads;
static size_t reads_at_first_write;

static int mock_read_endless(void *ctx, uint8_t *buf, int len) {
    (void)ctx;
    int n = 0;
    while (n < len && endless_reads < ENDLESS_CAP) {
        buf[n++] = (endless_reads == 0) ? '$' : 'x';
        endless_reads++;
    }
    return n;
}

/* With the auth gate on, nothing goes out before the peer authenticates,
 * so the write to time is the first ack byte: the stub's verdict on the
 * body it was fed. */
static int mock_write_first(void *ctx, const uint8_t *buf, int len) {
    if (reads_at_first_write == 0 && len == 1 && (buf[0] == '-' || buf[0] == '+'))
        reads_at_first_write = endless_reads;
    return mock_write(ctx, buf, len);
}

static void test_gdb_body_that_never_ends_is_abandoned(void) {
    gdb_reset();
    endless_reads = 0;
    reads_at_first_write = 0;
    EosGdbStub stub;
    EosGdbIO io = { mock_read_endless, mock_write_first, NULL };
    eos_gdb_init(&stub, EOS_GDB_TRANSPORT_TCP);
    eos_gdb_set_io(&stub, &io);
    eos_gdb_start(&stub, 0);
    eos_gdb_handle_exception(&stub, 5);          /* returns: the cap ends the transport */

    assert(reads_at_first_write > 0);            /* an ack was written before the cap at all */
    char verdict = first_ack();                  /* the stub's verdict on the body */
    unsigned size = advertised_packet_size();    /* separate scripted session */
    assert(reads_at_first_write <= 2u * size + 8u);  /* ... after at most the buffer plus one more body's worth */
    assert(verdict == '-');                      /* and it was a refusal */
    printf("[PASS] gdb body that never ends is abandoned with a NACK\n");
}

/* The advertised PacketSize is what GDB sizes an M transfer from, so the
 * memory cap has to be derived from it (tests/unit/test_gdb_stub_limits.py
 * pins the derivation in the source). The accept path cannot run here --
 * the memory hooks dereference the 32-bit address on a 64-bit host, as the
 * note at the top of this file says -- so this pins the boundary from the
 * refusing side: one byte more than the packet can carry is E01, and the
 * cap is where the packet size says it is, not at the old literal 128. */
static void test_gdb_memory_transfer_one_past_the_cap_is_refused(void) {
    unsigned size = advertised_packet_size();
    unsigned cap = (size - 15) / 2;              /* "M<addr>,<len>:" is at most 15 chars */
    assert(cap > 128);                           /* the old literal cap, well below what the packet carries */
    char body[64];
    gdb_reset();
    snprintf(body, sizeof(body), "M0,%x:aabb", cap + 1);
    gdb_push(body);
    gdb_push("D");
    gdb_run_authed();
    assert(packet_ack(1) == '+');            /* well-formed packet ... (packet 1; packet 0 is QAuth) */
    assert(tx_has("E01"));                       /* ... refused by the cap */
    printf("[PASS] gdb memory transfer one past the cap is refused\n");
}

/* With no ranges registered -- the default -- every address is refused,
 * and the hooks refuse without dereferencing, so this is safe on a 64-bit
 * host. The stub's memory access is deny-by-default: an image that
 * enables the stub but registers no ranges cannot be read or written. */
static void test_gdb_mem_allowed_default_deny(void) {
    assert(eos_gdb_set_mem_ranges(NULL, 0) == 0);
    assert(!eos_gdb_mem_allowed(0x00000000u, 4));
    assert(!eos_gdb_mem_allowed(0x20000000u, 4));
    assert(!eos_gdb_mem_allowed(0xFFFFFFFFu, 4));
    assert(!eos_gdb_mem_allowed(0x20000000u, 0));
    uint8_t buf[4] = {0};
    assert(eos_gdb_read_mem(0x20000000u, buf, 4) != 0);
    assert(eos_gdb_write_mem(0x20000000u, buf, 4) != 0);
    assert(eos_gdb_read_mem(0x20000000u, NULL, 4) != 0);
    assert(eos_gdb_write_mem(0x20000000u, NULL, 4) != 0);
    printf("[PASS] gdb memory access is denied with no ranges registered\n");
}

static void test_gdb_mem_ranges(void) {
    EosGdbMemRange ranges[2] = {
        { 0x20000000u, 0x1000u },   /* SRAM */
        { 0x08000000u, 0x8000u },   /* flash */
    };
    assert(eos_gdb_set_mem_ranges(ranges, 2) == 0);
    assert(eos_gdb_mem_allowed(0x20000000u, 4));        /* start of range */
    assert(eos_gdb_mem_allowed(0x20000FFCu, 4));        /* last word */
    assert(!eos_gdb_mem_allowed(0x20001000u, 4));       /* one past the end */
    assert(!eos_gdb_mem_allowed(0x20000FFDu, 4));       /* straddles the end */
    assert(!eos_gdb_mem_allowed(0x1FFFFFFFu, 4));       /* just below the range */
    assert(eos_gdb_mem_allowed(0x08000000u, 0x8000));   /* whole flash range */
    assert(!eos_gdb_mem_allowed(0x08000000u, 0x8001));  /* one byte over */
    assert(!eos_gdb_mem_allowed(0x20000000u, -1));      /* negative length */
    assert(!eos_gdb_mem_allowed(0x10000000u, 4));       /* between the ranges */
    /* A range whose end wraps past 2^32 must not admit the wrapped bytes. */
    EosGdbMemRange wrap = { 0xFFFFFF00u, 0x100u };
    assert(eos_gdb_set_mem_ranges(&wrap, 1) == 0);
    assert(eos_gdb_mem_allowed(0xFFFFFF00u, 0x100));    /* exactly the range */
    assert(!eos_gdb_mem_allowed(0xFFFFFFF0u, 0x20));    /* end wraps to 0x10 */
    assert(!eos_gdb_mem_allowed(0x00000000u, 4));       /* the wrapped address */
    /* Bad registrations are refused and leave the table alone. */
    assert(eos_gdb_set_mem_ranges(NULL, 1) == -1);
    assert(eos_gdb_set_mem_ranges(ranges, EOS_GDB_MAX_MEM_RANGES + 1) == -1);
    assert(eos_gdb_set_mem_ranges(ranges, -1) == -1);
    assert(eos_gdb_mem_allowed(0xFFFFFF00u, 0x100));    /* still the wrap range */
    /* Clearing restores default-deny. */
    assert(eos_gdb_set_mem_ranges(NULL, 0) == 0);
    assert(!eos_gdb_mem_allowed(0x20000000u, 4));
    printf("[PASS] gdb memory ranges\n");
}

/* With no ranges registered, an m/M packet that passes the length and
 * payload checks reaches eos_gdb_read_mem()/eos_gdb_write_mem() and is
 * refused with E02 -- without dereferencing the address, so this runs
 * safely on a 64-bit host. This is the accept path's refusing side: the
 * packet is well-formed, the length fits, and still nothing is read or
 * written. */
static void test_gdb_memory_access_out_of_range_is_refused(void) {
    assert(eos_gdb_set_mem_ranges(NULL, 0) == 0);
    gdb_reset();
    gdb_push("m20000000,4");
    gdb_push("D");
    gdb_run_authed();
    assert(tx_has("E02"));
    gdb_reset();
    gdb_push("M20000000,4:deadbeef");
    gdb_push("D");
    gdb_run_authed();
    assert(tx_has("E02"));
    printf("[PASS] gdb refuses out-of-range memory access\n");
}

/* ---- GDB authentication ----
 *
 * With no backend registered -- the default -- a session serves nothing:
 * every packet gets the empty reply, nothing is read or written, no
 * breakpoint is stored, and execution is never resumed. With a backend,
 * the session's first packet must be QAuth:<hex-token> and the backend
 * decides; authentication is per-session, so a second exception on the
 * same stub starts unauthenticated again. These tests use gdb_run() and
 * gdb_run_backend() directly: gdb_run_authed() would authenticate the
 * session for them, which is the thing under test. */

static void test_gdb_auth_registration(void) {
    EosGdbStub stub;
    eos_gdb_init(&stub, EOS_GDB_TRANSPORT_TCP);
    assert(!eos_gdb_is_authenticated(&stub));
    assert(eos_gdb_set_auth(NULL, auth_accept_all, NULL) == -1);
    assert(eos_gdb_set_auth(&stub, auth_accept_all, NULL) == 0);
    /* Clearing the backend restores fail-closed. */
    assert(eos_gdb_set_auth(&stub, NULL, NULL) == 0);
    assert(!eos_gdb_is_authenticated(NULL));
    printf("[PASS] gdb auth registration\n");
}

static void test_gdb_auth_default_refuses_every_packet(void) {
    assert(eos_gdb_set_mem_ranges(NULL, 0) == 0);
    gdb_reset();
    gdb_push("qSupported");
    gdb_push("?");
    gdb_push("g");
    gdb_push("m20000000,4");
    gdb_push("M20000000,4:deadbeef");
    gdb_push("Z0,08000100,2");
    gdb_push("c");
    gdb_run();
    assert(!tx_has("PacketSize"));   /* not even qSupported is answered */
    assert(!tx_has("$OK#"));         /* nothing was served at all */
    assert(!tx_has("E0"));           /* ... and nothing was attempted */
    assert(gdb_stub.bp_count == 0);  /* the breakpoint was not stored */
    /* Refused is not the same as ignored. Every one of the seven packets
     * must draw the empty reply the protocol defines for "not supported":
     * a gate that silently dropped them would satisfy every assertion
     * above while leaving a caller waiting for an answer that never
     * comes. */
    assert(tx_count("$#00") == 7);
    /* And the stop reply is not one of the things it learns. */
    assert(!tx_has("$S05#"));
    assert(!eos_gdb_is_authenticated(&gdb_stub));
    printf("[PASS] gdb refuses every packet with no auth backend\n");
}

static void test_gdb_auth_qauth_admits_with_a_backend(void) {
    gdb_reset();
    gdb_push("QAuth:deadbeef");
    gdb_push("qSupported");
    gdb_run_backend(auth_expect_deadbeef);
    assert(tx_count("$OK#") == 1);   /* QAuth's OK, and only that */
    assert(tx_has("PacketSize"));     /* packets after it are served */
    /* The stop reply is the stub's answer to a peer it has admitted, so
     * it arrives with the OK rather than at session start. */
    assert(tx_has("$S05#"));
    printf("[PASS] gdb QAuth admits a session with a backend\n");
}

/* The header's contract is "return 1 to admit the peer, 0 to refuse it".
 * A backend that returns a negative error -- it could not reach its key
 * store, its ctx was not ready -- is not saying yes, and the stub used to
 * read every nonzero result as approval and serve the session. A debug
 * backdoor that opens when its authenticator breaks fails open; this
 * pins that it fails closed. */
static void test_gdb_auth_backend_error_does_not_admit(void) {
    gdb_reset();
    gdb_push("QAuth:deadbeef");
    gdb_push("qSupported");
    gdb_push("g");
    gdb_run_backend(auth_backend_error);
    assert(!tx_has("$OK#"));          /* not admitted */
    assert(!tx_has("PacketSize"));    /* and nothing served afterwards */
    assert(!tx_has("$S05#"));         /* not even why the target stopped */
    assert(!eos_gdb_is_authenticated(&gdb_stub));
    printf("[PASS] gdb a backend error does not admit the peer\n");
}

/* strlen() stops at an embedded NUL, so "QAuth:<valid>\0<junk>" would be
 * parsed as the valid prefix alone and could admit the peer while the
 * trailing bytes went unexamined. The packet the peer sent must be
 * exactly the string the stub parses. */
static void test_gdb_auth_embedded_nul_is_rejected(void) {
    gdb_reset();
    /* gdb_push() takes a C string, so build this body by hand: the
     * checksum covers the NUL and the junk after it. */
    static const char body[] = "QAuth:deadbeef\0zzzz";
    const size_t blen = sizeof(body) - 1;   /* includes the NUL and "zzzz" */
    uint8_t sum = 0;
    gdb_rx[gdb_rx_len++] = '$';
    for (size_t i = 0; i < blen; i++) {
        sum = (uint8_t)(sum + (uint8_t)body[i]);
        gdb_rx[gdb_rx_len++] = (uint8_t)body[i];
    }
    gdb_rx[gdb_rx_len++] = '#';
    gdb_rx[gdb_rx_len++] = "0123456789abcdef"[(sum >> 4) & 0x0F];
    gdb_rx[gdb_rx_len++] = "0123456789abcdef"[sum & 0x0F];
    gdb_push("qSupported");
    gdb_run_backend(auth_expect_deadbeef);   /* would accept the prefix */
    assert(tx_has("E01"));                   /* refused as malformed */
    assert(!tx_has("$OK#"));
    assert(!tx_has("PacketSize"));
    assert(!eos_gdb_is_authenticated(&gdb_stub));
    printf("[PASS] gdb QAuth with an embedded NUL is rejected\n");
}

/* A backend may spend a token when it accepts it (one-shot tokens,
 * challenge/response). If the peer's acknowledgement is lost it
 * retransmits the same QAuth; asking the backend a second time would
 * draw a refusal for a session that is already admitted. The stub
 * answers a retransmission from its own state. */
static void test_gdb_auth_retransmitted_qauth_is_idempotent(void) {
    gdb_reset();
    auth_calls = 0;
    gdb_push("QAuth:deadbeef");
    gdb_push("QAuth:deadbeef");   /* the retransmission */
    gdb_push("qSupported");
    gdb_run_backend(auth_accept_counting);
    assert(auth_calls == 1);          /* asked once, not twice */
    assert(tx_count("$OK#") == 2);    /* both QAuths answered OK */
    assert(tx_has("PacketSize"));     /* the session kept serving */
    printf("[PASS] gdb a retransmitted QAuth is answered from session state\n");
}

/* eos_gdb_is_authenticated() answers about a session. Once the session
 * ends the flag must go with it: a caller asking between sessions was
 * being told a peer is admitted when the transport is gone and the next
 * exception will demand a fresh QAuth. */
static void test_gdb_auth_does_not_outlive_its_session(void) {
    gdb_reset();
    gdb_push("QAuth:deadbeef");
    gdb_push("qSupported");
    gdb_run_backend(auth_expect_deadbeef);
    assert(tx_has("PacketSize"));     /* it really did authenticate ... */
    assert(!eos_gdb_is_authenticated(&gdb_stub));  /* ... and is not still */
    printf("[PASS] gdb authentication does not outlive its session\n");
}

static void test_gdb_auth_wrong_token_is_refused(void) {
    gdb_reset();
    gdb_push("QAuth:00000000");       /* well-formed, but not the token */
    gdb_push("qSupported");
    gdb_run_backend(auth_expect_deadbeef);
    assert(tx_has("$#00"));           /* refused, as if unsupported */
    assert(!tx_has("$OK#"));
    assert(!tx_has("PacketSize"));
    assert(!eos_gdb_is_authenticated(&gdb_stub));
    printf("[PASS] gdb refuses a session with the wrong token\n");
}

static void test_gdb_auth_refusing_backend_blocks(void) {
    gdb_reset();
    gdb_push("QAuth:00");
    gdb_push("qSupported");
    gdb_run_backend(auth_refuse_all);
    assert(!tx_has("$OK#"));
    assert(!tx_has("PacketSize"));
    assert(!eos_gdb_is_authenticated(&gdb_stub));
    printf("[PASS] gdb refuses a session when the backend refuses\n");
}

static void test_gdb_auth_malformed_token_is_rejected(void) {
    /* A QAuth the backend never sees: non-hex, odd-length, and empty
     * tokens are all E01, and the session stays unauthenticated
     * afterwards. The E01 must come from the packet parsing, not the
     * backend, so the backend here accepts anything. */
    static const char *const bad[] = {
        "QAuth:zz", "QAuth:abc", "QAuth:",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        gdb_reset();
        gdb_push(bad[i]);
        gdb_push("qSupported");
        gdb_run_backend(auth_accept_all);
        assert(tx_has("E01"));
        assert(!tx_has("PacketSize"));
        assert(!eos_gdb_is_authenticated(&gdb_stub));
    }
    /* 65 bytes of token: one over EOS_GDB_MAX_AUTH_TOKEN. */
    char overlong[8 + EOS_GDB_MAX_AUTH_TOKEN * 2 + 1];
    strcpy(overlong, "QAuth:");
    memset(overlong + 6, 'a', (size_t)EOS_GDB_MAX_AUTH_TOKEN * 2 + 2);
    overlong[6 + EOS_GDB_MAX_AUTH_TOKEN * 2 + 2] = '\0';
    gdb_reset();
    gdb_push(overlong);
    gdb_push("qSupported");
    gdb_run_backend(auth_accept_all);
    assert(tx_has("E01"));
    assert(!tx_has("PacketSize"));
    assert(!eos_gdb_is_authenticated(&gdb_stub));
    printf("[PASS] gdb rejects a malformed QAuth token\n");
}

static void test_gdb_auth_each_session_reauthenticates(void) {
    /* Authenticate one session, then start a second exception on the
     * same stub object without re-initialising it: the second session
     * must refuse packets until it authenticates again. */
    EosGdbIO io = { mock_read, mock_write, NULL };
    eos_gdb_init(&gdb_stub, EOS_GDB_TRANSPORT_TCP);
    eos_gdb_set_auth(&gdb_stub, auth_accept_all, NULL);
    eos_gdb_set_io(&gdb_stub, &io);
    eos_gdb_start(&gdb_stub, 0);

    gdb_reset();
    gdb_push("QAuth:00");
    gdb_push("qSupported");
    eos_gdb_handle_exception(&gdb_stub, 5);
    assert(tx_has("PacketSize"));   /* the first session was admitted ... */
    /* ... and the admission ended with it, so the flag is already clear
     * here rather than being cleared by the next exception. */
    assert(!eos_gdb_is_authenticated(&gdb_stub));

    gdb_reset();
    gdb_push("qSupported");
    eos_gdb_handle_exception(&gdb_stub, 5);
    assert(!tx_has("PacketSize"));
    assert(!eos_gdb_is_authenticated(&gdb_stub));
    printf("[PASS] gdb requires authentication again for each session\n");
}

static void test_coredump_init(void) {
    assert(eos_coredump_init(EOS_DUMP_TARGET_RAM) == 0);
    assert(!eos_coredump_exists());
    printf("[PASS] coredump init\n");
}

static void test_coredump_capture(void) {
    eos_coredump_init(EOS_DUMP_TARGET_RAM);
    EosCrashRegs regs; memset(&regs, 0, sizeof(regs));
    regs.pc = 0x08001234;
    regs.lr = 0x08001000;
    regs.msp = 0x20001000;
    assert(eos_coredump_capture(EOS_CRASH_HARDFAULT, &regs) == 0);
    assert(eos_coredump_exists());
    EosCoreDump dump;
    (void)dump;
    assert(eos_coredump_load(&dump) == 0);
    assert(dump.magic == EOS_COREDUMP_MAGIC);
    assert(dump.reason == EOS_CRASH_HARDFAULT);
    assert(dump.regs.pc == 0x08001234);
    assert(eos_coredump_validate(&dump));
    printf("[PASS] coredump capture + validate\n");
}

static void test_coredump_clear(void) {
    eos_coredump_init(EOS_DUMP_TARGET_RAM);
    EosCrashRegs regs = {0};
    eos_coredump_capture(EOS_CRASH_ASSERT, &regs);
    assert(eos_coredump_exists());
    eos_coredump_clear();
    assert(!eos_coredump_exists());
    printf("[PASS] coredump clear\n");
}

static void test_coredump_crc(void) {
    EosCoreDump dump;
    memset(&dump, 0, sizeof(dump));
    dump.magic = EOS_COREDUMP_MAGIC;
    dump.version = 1;
    dump.crc32 = eos_coredump_crc32(&dump);
    assert(eos_coredump_validate(&dump));
    dump.regs.pc = 1;  /* corrupt */
    assert(!eos_coredump_validate(&dump));
    printf("[PASS] coredump CRC validation\n");
}

/* eos_coredump_exists() is documented as "a valid dump exists", but it
 * checked only the magic: a stored dump whose CRC does not match -- one
 * corrupted in retained RAM, say -- was reported as present, and then
 * eos_coredump_load() refused it. */
static void test_coredump_exists_agrees_with_load(void) {
    EosCoreDump dump;
    eos_coredump_init(EOS_DUMP_TARGET_RAM);
    memset(&dump, 0, sizeof(dump));
    dump.magic = EOS_COREDUMP_MAGIC;
    dump.version = 1;
    dump.crc32 = eos_coredump_crc32(&dump) ^ 1u;   /* does not match */
    assert(eos_coredump_save(&dump) == 0);
    assert(eos_coredump_load(&dump) == -1);
    assert(!eos_coredump_exists());

    dump.crc32 ^= 1u;                               /* now it does */
    assert(eos_coredump_save(&dump) == 0);
    assert(eos_coredump_exists());
    assert(eos_coredump_load(&dump) == 0);
    eos_coredump_clear();
    printf("[PASS] coredump exists agrees with load\n");
}

/* Captures eos_coredump_print() output through the UART hook. */
static char g_dump_out[4096];
static size_t g_dump_out_len;

static void dump_capture(const char *buf, int len) {
    if (len < 0) return;
    if (g_dump_out_len + (size_t)len >= sizeof(g_dump_out)) return;
    memcpy(g_dump_out + g_dump_out_len, buf, (size_t)len);
    g_dump_out_len += (size_t)len;
    g_dump_out[g_dump_out_len] = '\0';
}

/* task_name is a fixed 32-byte field; a dump whose name fills it has no NUL
 * inside the field. Printing it with a bare "%s" ran on into uptime_ms and
 * beyond. The printed name must stop at the field boundary. */
static void test_coredump_print_full_task_name_stays_in_bounds(void) {
    EosCoreDump dump;
    memset(&dump, 0, sizeof(dump));
    dump.magic = EOS_COREDUMP_MAGIC;
    dump.version = 1;
    memset(dump.task_name, 'A', sizeof(dump.task_name));
    dump.uptime_ms = 0x42424242u;  /* "BBBB" if it leaks into the name */
    dump.crc32 = 0;

    g_dump_out_len = 0;
    g_dump_out[0] = '\0';
    eos_coredump_set_uart(dump_capture);
    eos_coredump_print(&dump);
    eos_coredump_set_uart(NULL);

    char expected[64];
    snprintf(expected, sizeof(expected), "Task:      %.*s\n",
             (int)sizeof(dump.task_name), dump.task_name);
    assert(strstr(g_dump_out, expected) != NULL);
    printf("[PASS] coredump print bounds a full-length task name\n");
}

int main(void) {
    printf("=== EoS Debug Tests ===\n");
    test_gdb_init();
    test_gdb_breakpoints();
    test_gdb_start_stop();
    test_gdb_write_mem_truncated_payload();
    test_gdb_write_mem_short_payload();
    test_gdb_write_mem_non_hex_payload();
    test_gdb_write_mem_oversized_len();
    test_gdb_query_roundtrip();
    test_gdb_packet_of_the_advertised_size_is_accepted();
    test_gdb_packet_longer_than_advertised_does_not_desync();
    test_gdb_watchpoint_types_are_unsupported();
    test_gdb_step_is_unsupported();
    test_gdb_breakpoint_types_still_supported();
    test_gdb_corrupt_checksum_is_nacked_and_the_session_continues();
    test_gdb_body_that_never_ends_is_abandoned();
    test_gdb_memory_transfer_one_past_the_cap_is_refused();
    test_gdb_mem_allowed_default_deny();
    test_gdb_mem_ranges();
    test_gdb_memory_access_out_of_range_is_refused();
    test_gdb_auth_registration();
    test_gdb_auth_default_refuses_every_packet();
    test_gdb_auth_qauth_admits_with_a_backend();
    test_gdb_auth_wrong_token_is_refused();
    test_gdb_auth_refusing_backend_blocks();
    test_gdb_auth_malformed_token_is_rejected();
    test_gdb_auth_each_session_reauthenticates();
    test_gdb_auth_backend_error_does_not_admit();
    test_gdb_auth_embedded_nul_is_rejected();
    test_gdb_auth_retransmitted_qauth_is_idempotent();
    test_gdb_auth_does_not_outlive_its_session();
    test_coredump_init();
    test_coredump_capture();
    test_coredump_clear();
    test_coredump_crc();
    test_coredump_exists_agrees_with_load();
    test_coredump_print_full_task_name_stays_in_bounds();
    printf("=== ALL DEBUG TESTS PASSED ===\n");
    return 0;
}