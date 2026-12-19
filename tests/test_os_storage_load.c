// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file test_os_storage_load.c
 * @brief A store file eos_storage_load() rejects leaves the store as it was.
 *
 * eos_storage_load() read the file straight into ss->items and, when it then
 * rejected the file, set ss->count to 0: every value already in the store --
 * including ones set since the last save -- was lost, and the items array
 * held a mix of old values and the rejected file's bytes. A missing file, by
 * contrast, returned -1 with the store untouched. A rejected file now leaves
 * the store exactly as a missing one does.
 */

#include "eos/os_services.h"
#include <stdio.h>
#include <string.h>

#define ASSERT(cond)                                                          \
    do {                                                                      \
        if (!(cond)) {                                                        \
            fprintf(stderr, "[FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                         \
        }                                                                     \
    } while (0)

#define GOOD_FILE "eos_storage_load_good.bin"
#define BAD_FILE  "eos_storage_load_bad.bin"

static EosSecureStorage ss;   /* ~74 KB: keep it off the stack */

static int value_is(const char *key, const char *want)
{
    char buf[32] = {0};
    size_t len = sizeof(buf) - 1;
    if (eos_storage_get(&ss, key, buf, &len) != 0) return 0;
    return len == strlen(want) && memcmp(buf, want, len) == 0;
}

int main(void)
{
    static EosStorageItem item;
    int two = 2;
    FILE *f;

    printf("=== eos_storage_load ===\n");

    /* Two items in memory. */
    eos_storage_init(&ss, BAD_FILE);
    ASSERT(eos_storage_set(&ss, "alpha", "one", 3) == 0);
    ASSERT(eos_storage_set(&ss, "beta", "two", 3) == 0);

    /* A file whose count promises two items and whose second item is
     * cut short: the first item reads and validates, then the file is
     * rejected. */
    memset(&item, 0, sizeof(item));
    strcpy(item.key, "intruder");
    memcpy(item.value, "xyz", 3);
    item.value_len = 3;
    f = fopen(BAD_FILE, "wb");
    ASSERT(f != NULL);
    ASSERT(fwrite(&two, sizeof(two), 1, f) == 1);
    ASSERT(fwrite(&item, sizeof(item), 1, f) == 1);
    ASSERT(fwrite(&item, 10, 1, f) == 1);
    fclose(f);

    ASSERT(eos_storage_load(&ss) == -1);
    ASSERT(ss.count == 2);
    ASSERT(value_is("alpha", "one"));
    ASSERT(value_is("beta", "two"));
    ASSERT(!value_is("intruder", "xyz"));
    printf("[PASS] a rejected file leaves the store's items in place\n");

    /* A file that is valid still replaces the store's contents. */
    {
        static EosSecureStorage other;
        eos_storage_init(&other, GOOD_FILE);
        ASSERT(eos_storage_set(&other, "gamma", "three", 5) == 0);
        ASSERT(eos_storage_save(&other) == 0);
    }
    snprintf(ss.store_path, sizeof(ss.store_path), "%s", GOOD_FILE);
    ASSERT(eos_storage_load(&ss) == 0);
    ASSERT(ss.count == 1);
    ASSERT(value_is("gamma", "three"));
    ASSERT(!value_is("alpha", "one"));
    printf("[PASS] a valid file replaces the store's contents\n");

    remove(BAD_FILE);
    remove(GOOD_FILE);
    return 0;
}
