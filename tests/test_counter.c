// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/*
 * eos/counter.h against a simulated NOR flash that can lose power at any
 * step. One step is one byte programmed or one byte erased, so the cut tests
 * stop inside every record and inside every erase, not only between calls.
 */

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "eos/counter.h"
#include "eos/crypto.h"
#include "eos/hal_extended.h"

#define FLASH_BASE 0x08080000u
#define SECTOR     (4u * EOS_COUNTER_RECORD_SIZE) /* four records */
#define GAP        64u /* other data between and after the sectors */

static uint8_t flash[2 * (SECTOR + GAP)];

static long steps_left;  /* -1: power stays on */
static bool power_off;
static int  erase_mode;  /* order in which a sector's bytes are erased */
static int  fail_writes; /* this many writes report an error */
static bool fail_writes_keep_data;
static bool fail_writes_do_nothing;
static bool lose_last_byte;  /* a write reports success but one byte did not take */
static int  fail_erases;
static long read_fails_at; /* offset into flash, -1: none */
static int  erases[2];
static bool erase_wrong_sector;

static eos_counter_config_t cfg = {
    .flash_id = 3,
    .sector = { FLASH_BASE, FLASH_BASE + SECTOR + GAP },
    .sector_size = SECTOR,
};

static void flash_reset(uint8_t fill) {
    memset(flash, fill, sizeof(flash));
    steps_left = -1;
    power_off = false;
    erase_mode = 0;
    fail_writes = fail_erases = 0;
    fail_writes_keep_data = false;
    fail_writes_do_nothing = false;
    cfg.sector_size = SECTOR;
    lose_last_byte = false;
    read_fails_at = -1;
    erases[0] = erases[1] = 0;
    erase_wrong_sector = false;
}

static void power_on(void) { power_off = false; steps_left = -1; }

static bool step(void) {
    if (power_off) return false;
    if (steps_left == 0) { power_off = true; return false; }
    if (steps_left > 0) steps_left--;
    return true;
}

static uint8_t *at(uint32_t addr, size_t len) {
    assert(addr >= FLASH_BASE && addr + len <= FLASH_BASE + sizeof(flash));
    return &flash[addr - FLASH_BASE];
}

int eos_flash_read(uint8_t id, uint32_t addr, void *buf, size_t len) {
    assert(id == 3);
    if (power_off) return -1;
    long off = (long)(addr - FLASH_BASE);
    if (read_fails_at >= off && read_fails_at < off + (long)len) return -1;
    memcpy(buf, at(addr, len), len);
    return 0;
}

int eos_flash_write(uint8_t id, uint32_t addr, const void *data, size_t len) {
    const uint8_t *src = data;
    uint8_t *dst = at(addr, len);
    assert(id == 3);
    assert(addr % EOS_COUNTER_RECORD_SIZE == 0 && len == EOS_COUNTER_RECORD_SIZE);
    if (fail_writes > 0 && !fail_writes_keep_data) {
        fail_writes--;
        if (!fail_writes_do_nothing) dst[0] &= src[0]; /* no longer erased */
        return -1;
    }
    for (size_t i = 0; i < len; i++) {
        assert(dst[i] == 0xFF || power_off); /* never program twice */
        if (!step()) {
            if (steps_left == 0) { dst[i] &= (uint8_t)(src[i] | 0x0F); steps_left = -2; }
            return -1;
        }
        dst[i] &= src[i];
    }
    if (lose_last_byte) { lose_last_byte = false; dst[len - 1] = 0xFF; }
    if (fail_writes > 0) { fail_writes--; return -1; }
    return 0;
}

int eos_flash_erase_sector(uint8_t id, uint32_t sector_addr) {
    int s = sector_addr == cfg.sector[1];
    assert(id == 3 && sector_addr == cfg.sector[s]);
    if (fail_erases > 0) { fail_erases--; return -1; }
    erases[s]++;
    uint8_t *p = at(cfg.sector[erase_wrong_sector ? 1 - s : s], SECTOR);
    for (uint32_t i = 0; i < SECTOR; i++) {
        /* An interrupted erase leaves some bytes erased and others not:
         * the first ones, the last ones, or every third one first. */
        uint32_t k = erase_mode == 0 ? i
                   : erase_mode == 1 ? SECTOR - 1 - i
                   : (i * 3) % SECTOR;
        if (!step()) return -1;
        p[k] = 0xFF;
    }
    return 0;
}

static uint64_t value_of(const eos_counter_t *c) {
    uint64_t v = 0;
    assert(eos_counter_get(c, &v) == EOS_COUNTER_OK);
    return v;
}

static uint64_t reopened(void) {
    eos_counter_t c;
    assert(eos_counter_open(&c, &cfg) == EOS_COUNTER_OK);
    return value_of(&c);
}

/* A value in which every byte depends on n, so a mix of two records shows. */
static uint64_t val(uint32_t n) { return 0x0101010101010101ull * (n + 1); }

static void test_example_in_header(void) {
    eos_counter_t total;
    uint64_t litres;
    flash_reset(0xFF);
    assert(eos_counter_format(&total, &cfg, 100) == EOS_COUNTER_OK);

    assert(eos_counter_open(&total, &cfg) == EOS_COUNTER_OK);
    assert(eos_counter_get(&total, &litres) == EOS_COUNTER_OK);
    assert(eos_counter_store(&total, litres + 5) == EOS_COUNTER_OK);

    assert(reopened() == 105);
    printf("[PASS] counter example in the header\n");
}

static void test_values_survive_many_sector_changes(void) {
    eos_counter_t c;
    flash_reset(0x00); /* not erased when the device is made */
    assert(eos_counter_format(&c, &cfg, 0) == EOS_COUNTER_OK);
    for (uint32_t n = 0; n < 100; n++) {
        assert(eos_counter_store(&c, val(n)) == EOS_COUNTER_OK);
        assert(value_of(&c) == val(n) && reopened() == val(n));
        if (n % 7 == 0) assert(eos_counter_open(&c, &cfg) == EOS_COUNTER_OK);
    }
    /* 101 records, four to a sector: 26 sectors used, two of them erased by
     * format, which erases both before it writes. */
    assert(erases[0] + erases[1] == 2 + 25);

    assert(eos_counter_store(&c, UINT64_MAX) == EOS_COUNTER_OK);
    assert(reopened() == UINT64_MAX);
    /* What lies next to the sectors is untouched. */
    for (uint32_t i = 0; i < GAP; i++)
        assert(flash[SECTOR + i] == 0 && flash[2 * SECTOR + GAP + i] == 0);
    printf("[PASS] counter values survive sector changes\n");
}

/* The point of the component. Power fails at every single step of a run of
 * stores that crosses several erases; after each, the counter must open at
 * the last value that was reported stored or the one being stored, and must
 * go on working. */
static void test_power_cut_at_every_step(void) {
    long cuts = 0, kept_old = 0, kept_new = 0;
    for (int run = 0; run < 6; run++) { /* three erase orders, two sizes */
        for (long cut = 0; ; cut++) {
            eos_counter_t c;
            uint32_t n = 0;
            flash_reset(0xFF);
            erase_mode = run % 3;
            if (run >= 3) cfg.sector_size = EOS_COUNTER_RECORD_SIZE;
            assert(eos_counter_format(&c, &cfg, val(0)) == EOS_COUNTER_OK);

            steps_left = cut;
            while (n < 14 && eos_counter_store(&c, val(n + 1)) == EOS_COUNTER_OK)
                n++;
            if (n == 14) break; /* the whole run fits before this cut */
            cuts++;

            power_on();
            assert(eos_counter_open(&c, &cfg) == EOS_COUNTER_OK);
            uint64_t got = value_of(&c);
            assert(got == val(n) || got == val(n + 1));
            if (got == val(n)) kept_old++; else kept_new++;

            for (uint32_t m = 100; m < 110; m++) {
                assert(eos_counter_store(&c, val(m)) == EOS_COUNTER_OK);
                assert(reopened() == val(m));
            }
        }
    }
    /* 14 records of 32 bytes, and erases of 128 bytes: three of them with four
     * records to a sector, 14 with one. In each of three orders. */
    assert(cuts == 3 * (14 * 32 + 3 * 128) + 3 * (14 * 32 + 14 * 128));
    assert(kept_old > 0);
    printf("[PASS] counter power cut at %ld steps (%ld old, %ld new)\n",
           cuts, kept_old, kept_new);
}

/* Two cuts in a row: the second while the first store after a restart runs. */
static void test_second_power_cut_after_a_restart(void) {
    long pairs = 0;
    for (long first = 0; first < 14 * 32 + 3 * 128; first += 5) {
        for (long second = 0; second < 32 + 128; second += 3) {
            eos_counter_t c;
            uint32_t n = 0;
            flash_reset(0xFF);
            erase_mode = 2;
            assert(eos_counter_format(&c, &cfg, val(0)) == EOS_COUNTER_OK);
            steps_left = first;
            while (eos_counter_store(&c, val(n + 1)) == EOS_COUNTER_OK) n++;

            power_on();
            assert(eos_counter_open(&c, &cfg) == EOS_COUNTER_OK);
            uint64_t before = value_of(&c);
            steps_left = second;
            int rc = eos_counter_store(&c, val(200));
            power_on();
            uint64_t got = reopened();
            assert(got == val(200) || (rc != EOS_COUNTER_OK && got == before));
            pairs++;
        }
    }
    printf("[PASS] counter second power cut (%ld pairs)\n", pairs);
}

/* Afterwards open() may find the new value, none, or one stored before, and
 * that need not be the last: the sector with the newest record can be erased
 * first. So the rule is to run format again, and that always works. */
static void test_format_can_be_repeated_after_a_power_cut(void) {
    bool saw_older = false;
    for (long cut = 0; cut <= 2 * 128 + 32; cut++) {
        eos_counter_t c;
        flash_reset(0xFF);
        assert(eos_counter_format(&c, &cfg, 0) == EOS_COUNTER_OK);
        for (uint64_t i = 1; i <= 9; i++) /* the newest is in sector 0 */
            assert(eos_counter_store(&c, i) == EOS_COUNTER_OK);

        steps_left = cut;
        int rc = eos_counter_format(&c, &cfg, 1000);
        power_on();
        if (rc == EOS_COUNTER_OK) { assert(reopened() == 1000); continue; }

        uint64_t v;
        assert(eos_counter_get(&c, &v) == EOS_COUNTER_E_ARG);
        rc = eos_counter_open(&c, &cfg);
        if (rc == EOS_COUNTER_OK && value_of(&c) < 9) saw_older = true;
        assert(rc == EOS_COUNTER_E_NO_VALUE ||
               (rc == EOS_COUNTER_OK &&
                (value_of(&c) == 1000 || (cut < 2 * 128 && value_of(&c) <= 9))));
        assert(eos_counter_format(&c, &cfg, 1000) == EOS_COUNTER_OK);
        assert(reopened() == 1000);
    }
    assert(saw_older); /* what the header warns about */
    printf("[PASS] counter format can be repeated after a power cut\n");
}

/* A write that fails without touching flash leaves an erased slot before the
 * next record. After a restart the log goes on after that record, not in the
 * hole and then over it. */
static void test_a_failed_write_that_did_nothing_leaves_a_hole(void) {
    eos_counter_t c;
    flash_reset(0xFF);
    assert(eos_counter_format(&c, &cfg, 0) == EOS_COUNTER_OK);
    fail_writes = 1;
    fail_writes_do_nothing = true;
    assert(eos_counter_store(&c, 1) == EOS_COUNTER_E_FLASH);
    assert(eos_counter_store(&c, 2) == EOS_COUNTER_OK);
    assert(eos_counter_open(&c, &cfg) == EOS_COUNTER_OK && value_of(&c) == 2);
    for (uint64_t v = 3; v < 12; v++) /* the flash refuses a second program */
        assert(eos_counter_store(&c, v) == EOS_COUNTER_OK && reopened() == v);
    printf("[PASS] counter failed write that did nothing\n");
}

/* Put a record with a correct CRC into the first slot. */
static void plant(uint8_t magic0, uint8_t seq_byte) {
    flash_reset(0xFF);
    memset(flash, 0, EOS_COUNTER_RECORD_SIZE);
    memcpy(flash, "EoSc", 4);
    flash[0] = magic0;
    memset(flash + 4, seq_byte, 4);
    uint32_t crc = eos_crc32(0, flash, 28);
    for (int i = 0; i < 4; i++) flash[28 + i] = (uint8_t)(crc >> (8 * i));
}

static void test_records_open_must_refuse(void) {
    eos_counter_t c;
    plant('E', 1);
    assert(eos_counter_open(&c, &cfg) == EOS_COUNTER_OK);
    plant('X', 1); /* some other component's data */
    assert(eos_counter_open(&c, &cfg) == EOS_COUNTER_E_NO_VALUE);

    plant('E', 0xFF); /* the last sequence number: readable, not extendable */
    assert(eos_counter_open(&c, &cfg) == EOS_COUNTER_OK);
    assert(eos_counter_store(&c, 1) == EOS_COUNTER_E_ARG);
    assert(reopened() == 0);
    printf("[PASS] counter foreign record and last sequence number\n");
}

static void test_no_value_is_reported_not_replaced(void) {
    eos_counter_t c;
    uint64_t v = 42;
    for (int fill = 0; fill < 256; fill += 51) {
        flash_reset((uint8_t)fill);
        assert(eos_counter_open(&c, &cfg) == EOS_COUNTER_E_NO_VALUE);
        assert(eos_counter_get(&c, &v) == EOS_COUNTER_E_ARG && v == 42);
        assert(eos_counter_store(&c, 1) == EOS_COUNTER_E_ARG);
    }
    printf("[PASS] counter reports a missing value\n");
}

static void test_damaged_record_falls_back(void) {
    eos_counter_t c;
    for (uint32_t byte = 0; byte < EOS_COUNTER_RECORD_SIZE; byte++) {
        flash_reset(0xFF);
        assert(eos_counter_format(&c, &cfg, val(0)) == EOS_COUNTER_OK);
        assert(eos_counter_store(&c, val(1)) == EOS_COUNTER_OK);
        flash[EOS_COUNTER_RECORD_SIZE + byte] ^= 0x10;
        assert(eos_counter_open(&c, &cfg) == EOS_COUNTER_OK);
        assert(value_of(&c) == val(0));
        /* The damaged slot is not used again. */
        assert(eos_counter_store(&c, val(2)) == EOS_COUNTER_OK);
        assert(reopened() == val(2));
    }
    printf("[PASS] counter falls back from a damaged record\n");
}

static void test_failed_writes_never_cost_the_value(void) {
    /* More failures than two sectors have slots, with and without the data
     * reaching flash. The sector with the good record must not be erased. */
    for (int keep = 0; keep < 2; keep++) {
        for (uint32_t used = 0; used < 9; used++) {
            eos_counter_t c;
            flash_reset(0xFF);
            assert(eos_counter_format(&c, &cfg, val(0)) == EOS_COUNTER_OK);
            for (uint32_t n = 1; n <= used; n++)
                assert(eos_counter_store(&c, val(n)) == EOS_COUNTER_OK);

            fail_writes = 11;
            fail_writes_keep_data = keep;
            for (uint32_t i = 0; i < 11; i++) {
                assert(eos_counter_store(&c, val(50 + i)) == EOS_COUNTER_E_FLASH);
                assert(value_of(&c) == val(used));
                uint64_t got = reopened();
                assert(got == (keep ? val(50 + i) : val(used)));
            }
            assert(eos_counter_store(&c, val(99)) == EOS_COUNTER_OK);
            assert(reopened() == val(99));
        }
    }
    printf("[PASS] counter failed writes never cost the value\n");
}

/* A driver that reports success for a write that did not take. */
static void test_a_write_that_did_not_take_is_noticed(void) {
    eos_counter_t c;
    flash_reset(0xFF);
    assert(eos_counter_format(&c, &cfg, 1) == EOS_COUNTER_OK);
    lose_last_byte = true;
    assert(eos_counter_store(&c, 2) == EOS_COUNTER_E_FLASH);
    assert(value_of(&c) == 1 && reopened() == 1);
    assert(eos_counter_store(&c, 2) == EOS_COUNTER_OK && reopened() == 2);
    printf("[PASS] counter notices a write that did not take\n");
}

static void test_failed_erase_can_be_tried_again(void) {
    eos_counter_t c;
    flash_reset(0xFF);
    assert(eos_counter_format(&c, &cfg, 0) == EOS_COUNTER_OK);
    for (uint32_t n = 1; n < 4; n++)
        assert(eos_counter_store(&c, n) == EOS_COUNTER_OK);
    fail_erases = 2;
    assert(eos_counter_store(&c, 4) == EOS_COUNTER_E_FLASH);
    assert(eos_counter_store(&c, 4) == EOS_COUNTER_E_FLASH);
    assert(value_of(&c) == 3 && reopened() == 3);
    assert(eos_counter_store(&c, 4) == EOS_COUNTER_OK);
    assert(reopened() == 4);

    fail_erases = 1;
    assert(eos_counter_format(&c, &cfg, 0) == EOS_COUNTER_E_FLASH);
    assert(eos_counter_store(&c, 5) == EOS_COUNTER_E_ARG);
    printf("[PASS] counter failed erase can be tried again\n");
}

/* A driver that reports success but erases another sector. */
static void test_an_erase_that_did_not_happen_is_noticed(void) {
    eos_counter_t c;
    flash_reset(0x00);
    erase_wrong_sector = true;
    assert(eos_counter_format(&c, &cfg, 0) == EOS_COUNTER_E_FLASH);
    printf("[PASS] counter notices an erase that did not happen\n");
}

static void test_unreadable_slot_is_an_error_not_a_guess(void) {
    eos_counter_t c;
    flash_reset(0xFF);
    assert(eos_counter_format(&c, &cfg, 1) == EOS_COUNTER_OK);
    for (long off = 0; off < (long)sizeof(flash); off++) {
        read_fails_at = off;
        bool inside = off < (long)SECTOR ||
                      (off >= (long)(SECTOR + GAP) && off < (long)(2 * SECTOR + GAP));
        assert(eos_counter_open(&c, &cfg) ==
               (inside ? EOS_COUNTER_E_FLASH : EOS_COUNTER_OK));
    }
    printf("[PASS] counter unreadable slot is an error\n");
}

static void test_bad_arguments(void) {
    eos_counter_t c;
    uint64_t v;
    flash_reset(0xFF);
    assert(eos_counter_open(NULL, &cfg) == EOS_COUNTER_E_ARG);
    assert(eos_counter_open(&c, NULL) == EOS_COUNTER_E_ARG);
    assert(eos_counter_format(NULL, &cfg, 0) == EOS_COUNTER_E_ARG);
    assert(eos_counter_format(&c, NULL, 0) == EOS_COUNTER_E_ARG);
    assert(eos_counter_store(NULL, 0) == EOS_COUNTER_E_ARG);
    assert(eos_counter_get(NULL, &v) == EOS_COUNTER_E_ARG);

    eos_counter_config_t bad[] = { cfg, cfg, cfg, cfg, cfg, cfg };
    bad[0].sector_size = 0;
    bad[1].sector_size = SECTOR + 1;
    bad[2].sector[1] = bad[2].sector[0];
    bad[3].sector[1] = bad[3].sector[0] + SECTOR - 32; /* overlap */
    bad[4].sector[0] += 4;
    bad[5].sector[1] = 0xFFFFFFE0u;                    /* wraps */
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        assert(eos_counter_format(&c, &bad[i], 0) == EOS_COUNTER_E_ARG);
        assert(eos_counter_open(&c, &bad[i]) == EOS_COUNTER_E_ARG);
    }
    assert(erases[0] + erases[1] == 0);

    assert(eos_counter_format(&c, &cfg, 0) == EOS_COUNTER_OK);
    assert(eos_counter_get(&c, NULL) == EOS_COUNTER_E_ARG);
    printf("[PASS] counter bad arguments\n");
}

/* The layout on flash is read by later firmware and by host tools. */
static void test_record_layout(void) {
    static const uint8_t want[28] = {
        'E', 'o', 'S', 'c', 1, 0, 0, 0,
        0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
    };
    eos_counter_t c;
    flash_reset(0xFF);
    assert(eos_counter_format(&c, &cfg, 0x1122334455667788ull) == EOS_COUNTER_OK);
    assert(memcmp(flash, want, sizeof(want)) == 0);
    /* zlib.crc32(bytes 0..27), computed outside this tree. */
    static const uint8_t crc[4] = { 0x4D, 0xE9, 0xBE, 0x36 };
    assert(memcmp(flash + 28, crc, 4) == 0);
    printf("[PASS] counter record layout\n");
}

int main(void) {
    test_example_in_header();
    test_values_survive_many_sector_changes();
    test_power_cut_at_every_step();
    test_second_power_cut_after_a_restart();
    test_format_can_be_repeated_after_a_power_cut();
    test_a_failed_write_that_did_nothing_leaves_a_hole();
    test_records_open_must_refuse();
    test_no_value_is_reported_not_replaced();
    test_damaged_record_falls_back();
    test_failed_writes_never_cost_the_value();
    test_a_write_that_did_not_take_is_noticed();
    test_failed_erase_can_be_tried_again();
    test_an_erase_that_did_not_happen_is_noticed();
    test_unreadable_slot_is_an_error_not_a_guess();
    test_bad_arguments();
    test_record_layout();
    printf("All counter tests passed.\n");
    return 0;
}
