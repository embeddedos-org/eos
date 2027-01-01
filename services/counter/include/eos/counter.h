// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file counter.h
 * @brief A 64-bit total that survives a power cut, kept in two flash sectors.
 *
 * For a value that must not be lost or go back unnoticed: the volume through
 * a meter, energy delivered, hours run, doors opened.
 *
 * Every store appends one 32-byte record to the sector in use. When that
 * sector is full the other one is erased and takes over, so the last value
 * stored is never in the sector being erased. Power may fail during any store: the
 * next eos_counter_open() returns the last value whose store returned 0, or a
 * value whose store was interrupted or failed since. eos_counter_format() is
 * the exception, see there.
 *
 * What the board has to provide: eos_flash_read(), eos_flash_write() and
 * eos_flash_erase_sector(), and two different erase sectors that hold nothing
 * else. In them
 *  - a 32-byte write at a 32-byte boundary into erased flash is allowed;
 *  - erased flash reads 0xFF;
 *  - reading a record whose write or erase was cut short succeeds, whatever
 *    it returns. Flash with ECC can report an error there instead; then
 *    open() fails, and keeps failing, although good records exist.
 * hal_extended_stubs.c provides no flash: every call fails. Build the HAL with
 * EOS_ENABLE_FLASH=1, or eos_flash_*() is missing at link time.
 *
 * The CRC finds damage, not tampering: whoever can write the flash can write
 * any total. If the newest record is damaged later, open() returns the one
 * before it; it cannot tell that from a store that was cut short.
 *
 * Open a pair of sectors once. A second eos_counter_t on the same sectors does
 * not see the stores of the first and can destroy them, with a lock or without.
 * Share one between tasks, behind a lock.
 */

#ifndef EOS_COUNTER_H
#define EOS_COUNTER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EOS_COUNTER_OK          0
/** Bad argument, the counter is not open, or no sequence number is left. */
#define EOS_COUNTER_E_ARG      (-1)
/** The flash driver failed, or flash did not read back as written. */
#define EOS_COUNTER_E_FLASH    (-2)
/** Neither sector holds a valid record: never formatted, or damaged. */
#define EOS_COUNTER_E_NO_VALUE (-3)

/** Bytes one store takes. A sector of N bytes is erased once every
 *  2 * N / EOS_COUNTER_RECORD_SIZE stores. */
#define EOS_COUNTER_RECORD_SIZE 32u

typedef struct {
    uint8_t  flash_id;     /**< Passed to eos_flash_*(). */
    uint32_t sector[2];    /**< Start address of each erase sector. */
    uint32_t sector_size;  /**< Bytes used in each: a multiple of 32, at most
                                the size of the smaller sector. */
} eos_counter_config_t;

/** Owned by the caller; the fields are private to counter.c. */
typedef struct {
    eos_counter_config_t cfg;
    uint64_t value;
    uint32_t seq;          /* of the newest record written or attempted */
    uint32_t next;         /* offset of the next free record in the sector */
    uint8_t  active;       /* sector being filled */
    uint8_t  holder;       /* sector that holds the record of `value` */
    bool     open;
} eos_counter_t;

/**
 * Erase both sectors and store a first value. Do this once, when the device
 * is made: it destroys the total. If it does not return EOS_COUNTER_OK, or
 * power fails during it, run it again and do not trust open(): until both
 * sectors are erased, open() can find any value stored before.
 *
 * @return EOS_COUNTER_OK with the counter open, or an EOS_COUNTER_E_* code.
 */
int eos_counter_format(eos_counter_t *c, const eos_counter_config_t *cfg,
                       uint64_t value);

/**
 * Find the newest value. Reads both sectors and writes nothing.
 *
 * A missing value is reported, not replaced by 0: a meter that silently
 * starts again at 0 has lost its total.
 *
 * Example (run by test_counter):
 * @code
 * eos_counter_t total;
 * uint64_t litres;
 * if (eos_counter_open(&total, &cfg) != EOS_COUNTER_OK) {
 *     // tell the user; do not format here
 * }
 * eos_counter_get(&total, &litres);
 * eos_counter_store(&total, litres + 5);
 * @endcode
 *
 * @return EOS_COUNTER_OK, EOS_COUNTER_E_ARG, EOS_COUNTER_E_FLASH when a
 *         sector cannot be read, or EOS_COUNTER_E_NO_VALUE.
 */
int eos_counter_open(eos_counter_t *c, const eos_counter_config_t *cfg);

/** The value last stored or found. Does not touch flash. */
int eos_counter_get(const eos_counter_t *c, uint64_t *value);

/**
 * Store a value and read it back. One store in every sector-full also erases
 * a sector, which can take seconds.
 *
 * After an error eos_counter_get() still gives the previous value, and the
 * store can be tried again. Until one succeeds, a restart can find the
 * previous value or any of those that failed.
 *
 * @return EOS_COUNTER_OK, EOS_COUNTER_E_FLASH, or EOS_COUNTER_E_ARG when the
 *         counter is not open or after 2^32 - 1 stores, failed ones included.
 */
int eos_counter_store(eos_counter_t *c, uint64_t value);

#ifdef __cplusplus
}
#endif

#endif /* EOS_COUNTER_H */
