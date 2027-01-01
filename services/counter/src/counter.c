// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include "eos/counter.h"
#include "eos/crypto.h"
#include "eos/hal_extended.h"

#include <string.h>

/* Record layout, little-endian whatever the CPU, so a sector can be read by a
 * host tool:
 *    0  magic     "EoSc"
 *    4  sequence  1 for the first record, one more for every attempt
 *    8  value     64 bits
 *   16  zero      12 bytes
 *   28  CRC-32    of bytes 0 to 27 */
#define REC      EOS_COUNTER_RECORD_SIZE
#define CRC_AT   28u
#define MAGIC    0x63536F45u

static void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void encode(uint8_t rec[REC], uint32_t seq, uint64_t value)
{
    memset(rec, 0, REC);
    put32(rec, MAGIC);
    put32(rec + 4, seq);
    put32(rec + 8, (uint32_t)value);
    put32(rec + 12, (uint32_t)(value >> 32));
    put32(rec + CRC_AT, eos_crc32(0, rec, CRC_AT));
}

static bool decode(const uint8_t rec[REC], uint32_t *seq, uint64_t *value)
{
    if (get32(rec) != MAGIC || get32(rec + CRC_AT) != eos_crc32(0, rec, CRC_AT))
        return false;
    *seq = get32(rec + 4);
    *value = (uint64_t)get32(rec + 12) << 32 | get32(rec + 8);
    return true;
}

static bool is_erased(const uint8_t rec[REC])
{
    for (uint32_t i = 0; i < REC; i++)
        if (rec[i] != 0xFF) return false;
    return true;
}

static int read_rec(const eos_counter_config_t *cfg, int s, uint32_t off,
                    uint8_t rec[REC])
{
    return eos_flash_read(cfg->flash_id, cfg->sector[s] + off, rec, REC) == 0
               ? EOS_COUNTER_OK : EOS_COUNTER_E_FLASH;
}

static bool config_ok(const eos_counter_config_t *cfg)
{
    uint32_t size = cfg->sector_size;
    uint32_t lo = cfg->sector[0] < cfg->sector[1] ? cfg->sector[0] : cfg->sector[1];
    uint32_t hi = cfg->sector[0] < cfg->sector[1] ? cfg->sector[1] : cfg->sector[0];

    return size >= REC && size % REC == 0 && lo % REC == 0 && hi % REC == 0 &&
           hi - lo >= size && UINT32_MAX - hi >= size - 1;
}

/* Erase a sector and check that it is: a driver that erases another sector, or
 * only part of this one, must not be believed. */
static int erase(const eos_counter_config_t *cfg, int s)
{
    uint8_t rec[REC];

    if (eos_flash_erase_sector(cfg->flash_id, cfg->sector[s]) != 0)
        return EOS_COUNTER_E_FLASH;
    for (uint32_t off = 0; off < cfg->sector_size; off += REC) {
        if (read_rec(cfg, s, off, rec) != EOS_COUNTER_OK || !is_erased(rec))
            return EOS_COUNTER_E_FLASH;
    }
    return EOS_COUNTER_OK;
}

int eos_counter_store(eos_counter_t *c, uint64_t value)
{
    uint8_t rec[REC], back[REC];

    /* The sequence cannot run out before the flash does: 2^32 records are
     * over a million erases of a 128 KiB sector. Refusing is still better
     * than a wrap, after which the oldest record would look newest. */
    if (!c || !c->open || c->seq == UINT32_MAX) return EOS_COUNTER_E_ARG;

    if (c->next >= c->cfg.sector_size) {
        /* Never the sector with the newest record. That is not always the
         * one just filled: every write since the last change of sector may
         * have failed. On failure the next store tries the erase again. */
        int spare = 1 - c->holder;
        int rc = erase(&c->cfg, spare);
        if (rc != EOS_COUNTER_OK) return rc;
        c->active = (uint8_t)spare;
        c->next = 0;
    }

    /* Both move on even if the write fails. The slot may be part-written, and
     * the record may be whole although the driver reported an error: a retry
     * with the same number would leave two records that claim to be newest. */
    c->seq++;
    uint32_t at = c->next;
    c->next += REC;

    encode(rec, c->seq, value);
    if (eos_flash_write(c->cfg.flash_id, c->cfg.sector[c->active] + at, rec, REC) != 0 ||
        read_rec(&c->cfg, c->active, at, back) != EOS_COUNTER_OK ||
        memcmp(rec, back, REC) != 0)
        return EOS_COUNTER_E_FLASH;

    c->value = value;
    c->holder = c->active;
    return EOS_COUNTER_OK;
}

int eos_counter_format(eos_counter_t *c, const eos_counter_config_t *cfg,
                       uint64_t value)
{
    if (!c) return EOS_COUNTER_E_ARG;
    c->open = false;
    if (!cfg || !config_ok(cfg)) return EOS_COUNTER_E_ARG;

    /* Both before the first write, or a cut here could bring back an old
     * total. */
    for (int s = 0; s < 2; s++) {
        int rc = erase(cfg, s);
        if (rc != EOS_COUNTER_OK) return rc;
    }

    *c = (eos_counter_t){ .cfg = *cfg, .open = true };
    int rc = eos_counter_store(c, value);
    if (rc != EOS_COUNTER_OK) c->open = false;
    return rc;
}

int eos_counter_open(eos_counter_t *c, const eos_counter_config_t *cfg)
{
    if (!c) return EOS_COUNTER_E_ARG;
    c->open = false;
    if (!cfg || !config_ok(cfg)) return EOS_COUNTER_E_ARG;

    eos_counter_t found = { .cfg = *cfg };
    uint32_t used[2] = { 0, 0 }; /* end of the last slot that is not erased */

    for (int s = 0; s < 2; s++) {
        for (uint32_t off = 0; off < cfg->sector_size; off += REC) {
            uint8_t rec[REC];
            uint32_t seq;
            uint64_t value;

            /* Do not guess from half the evidence: the slot that cannot be
             * read may hold the newest value. */
            if (read_rec(cfg, s, off, rec) != EOS_COUNTER_OK)
                return EOS_COUNTER_E_FLASH;
            if (is_erased(rec)) continue;
            used[s] = off + REC;
            if (decode(rec, &seq, &value) && seq > found.seq) {
                found.seq = seq;
                found.value = value;
                found.active = (uint8_t)s;
            }
        }
    }
    if (found.seq == 0) return EOS_COUNTER_E_NO_VALUE;

    found.holder = found.active;
    found.next = used[found.active];
    found.open = true;
    *c = found;
    return EOS_COUNTER_OK;
}

int eos_counter_get(const eos_counter_t *c, uint64_t *value)
{
    if (!c || !c->open || !value) return EOS_COUNTER_E_ARG;
    *value = c->value;
    return EOS_COUNTER_OK;
}
