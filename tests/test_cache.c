// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

#include "eos/cache.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define REMOVE_DIR(path) _rmdir(path)
#else
#include <unistd.h>
#define REMOVE_DIR(path) rmdir(path)
#endif

/* The digest is written into lockfiles that are committed and checked on
 * other machines, so it must not depend on the host's integer widths. It
 * was computed in unsigned long, which is 64 bits on Linux and macOS and
 * 32 bits on Windows; the words built from the high bits differed. These
 * vectors are the 64-bit-long results, which every host now reproduces. */
static int check_hash(const char *input, const char *expected) {
    char out[EOS_HASH_LEN];
    eos_cache_compute_hash(input, strlen(input), out, sizeof(out));
    if (strcmp(out, expected) != 0) {
        fprintf(stderr, "hash(\"%s\")\n  got      %s\n  expected %s\n",
                input, out, expected);
        return 1;
    }
    return 0;
}

int main(void) {
    if (check_hash("a",
            "0002b5c4b9f4565800002b5cfb9f4565b9f6e39cb9f454edb9f70c1cccce5360") ||
        check_hash("zlib:1.3:https://zlib.net/zlib-1.3.tar.gz:cmake",
            "19ea005b0aa17107b19ea00520aa1710134b715cb1b89b07248b7162c6c92d7d"))
        return 1;

    EosCache cache;
    const char *cache_dir = "test_cache_tmp";
    const char *key = "package-key";
    const char *bad_marker = "corrupt";
    char input[128];
    char marker[EOS_HASH_LEN];
    char marker_path[EOS_MAX_PATH];
    int hit = 1;

    eos_cache_init(&cache, cache_dir);
    assert(eos_cache_store(&cache, key, bad_marker) == EOS_OK);
    assert(eos_cache_check(&cache, key, &hit) == EOS_OK);
    assert(!hit);

    snprintf(input, sizeof(input), "%s:built", key);
    eos_cache_compute_hash(input, strlen(input), marker, sizeof(marker));
    assert(eos_cache_store(&cache, key, marker) == EOS_OK);
    assert(eos_cache_check(&cache, key, &hit) == EOS_OK);
    assert(hit);

    snprintf(marker_path, sizeof(marker_path), "%s/%s.hash", cache_dir, key);
    FILE *fp = fopen(marker_path, "a");
    assert(fp != NULL);
    assert(fputs("trailing", fp) >= 0);
    assert(fclose(fp) == 0);
    assert(eos_cache_check(&cache, key, &hit) == EOS_OK);
    assert(!hit);

    assert(eos_cache_invalidate(&cache, key) == EOS_OK);
    remove(marker_path);
    REMOVE_DIR(cache_dir);
    return 0;
}