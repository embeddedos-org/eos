#ifndef ED25519_LOAD_H
#define ED25519_LOAD_H

#include "fixedint.h"

/*
    Little-endian loads of 3 and 4 bytes, shared by the field element
    (ed25519_fe.c) and scalar (ed25519_sc.c) code to unpack 32- and
    64-byte strings into limbs.
*/

static inline uint64_t load_3(const unsigned char *in) {
    uint64_t result;

    result = (uint64_t) in[0];
    result |= ((uint64_t) in[1]) << 8;
    result |= ((uint64_t) in[2]) << 16;

    return result;
}

static inline uint64_t load_4(const unsigned char *in) {
    uint64_t result;

    result = (uint64_t) in[0];
    result |= ((uint64_t) in[1]) << 8;
    result |= ((uint64_t) in[2]) << 16;
    result |= ((uint64_t) in[3]) << 24;

    return result;
}

#endif
