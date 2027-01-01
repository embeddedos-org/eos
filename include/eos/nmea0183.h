// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file nmea0183.h
 * @brief NMEA 0183 sentence framing shared by the driver and service tiers.
 *
 * NMEA 0183 has no integrity check other than the two hex digits after '*',
 * and the two characters after '$' (the talker) say which system is speaking,
 * not what the sentence means. eos_nmea_frame() is the one place that checks
 * both, so every parser in the tree agrees on which sentences it may trust.
 *
 * Header-only for the same reason as gps_data.h: eos_drivers and eos_gps both
 * need it and neither links the other.
 */

#ifndef EOS_NMEA0183_H
#define EOS_NMEA0183_H

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The sentence is framed correctly and its checksum matches. */
#define EOS_NMEA_OK               0
/** Not the requested sentence; other sentences are normal traffic. */
#define EOS_NMEA_OTHER_SENTENCE   1
/** Requested sentence, but damaged: the checksum is missing or wrong, or the
 *  sentence does not fit the caller's buffer. */
#define EOS_NMEA_BAD_FRAME        2

/** Value of one hex digit, either case; -1 if @p c is not one. */
static inline int eos_nmea_hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/** True if @p c may stand in a talker: 'A' to 'Z' or '0' to '9'. */
static inline bool eos_nmea_talker_char(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

/**
 * Check one sentence's address and checksum and copy out what lies between
 * '$' and '*'.
 *
 * Any two-character talker is accepted ("GP", "GN", "GL", "GA", ...), except
 * one that starts with 'P': that letter introduces a proprietary sentence,
 * which has no talker. The talker stays readable as body[0] and body[1].
 *
 * The checksum is mandatory. A sentence without one is refused, because a
 * line cut off on the wire looks exactly the same.
 *
 * Example (run by test_gps_nmea_unified):
 * @code
 * char body[12];
 * if (eos_nmea_frame("$GNGGA,12345*55\r\n", "GGA", body, sizeof(body))
 *     == EOS_NMEA_OK) {
 *     // body is "GNGGA,12345"
 * }
 * @endcode
 *
 * @param nmea      NUL-terminated text that starts at '$'. The sentence ends
 *                  after the checksum, at the end of the text or at CR or LF;
 *                  anything after the line end is ignored.
 * @param formatter Three-character sentence formatter, e.g. "GGA".
 * @param body      Output: the text between '$' and '*', NUL-terminated.
 *                  Its contents are unspecified unless EOS_NMEA_OK is
 *                  returned.
 * @param body_size Size of @p body, including the terminator.
 * @return EOS_NMEA_OK, EOS_NMEA_OTHER_SENTENCE or EOS_NMEA_BAD_FRAME.
 */
static inline int eos_nmea_frame(const char *nmea, const char *formatter,
                                 char *body, size_t body_size) {
    if (nmea[0] != '$' || nmea[1] == 'P' ||
        !eos_nmea_talker_char(nmea[1]) || !eos_nmea_talker_char(nmea[2]) ||
        strncmp(nmea + 3, formatter, 3) != 0 || nmea[6] != ',') {
        return EOS_NMEA_OTHER_SENTENCE;
    }

    const char *p = nmea + 1;
    unsigned char sum = 0;
    size_t len = 0;
    while (*p != '*') {
        if (*p == '\0' || *p == '\r' || *p == '\n') return EOS_NMEA_BAD_FRAME;
        if (len + 1 >= body_size) return EOS_NMEA_BAD_FRAME;
        sum = (unsigned char)(sum ^ (unsigned char)*p);
        body[len++] = *p++;
    }
    body[len] = '\0';

    /* p[2] is read only when p[1] is a digit, so never past the NUL. */
    int hi = eos_nmea_hex_digit(p[1]);
    if (hi < 0) return EOS_NMEA_BAD_FRAME;
    int lo = eos_nmea_hex_digit(p[2]);
    if (lo < 0) return EOS_NMEA_BAD_FRAME;
    if (p[3] != '\0' && p[3] != '\r' && p[3] != '\n') return EOS_NMEA_BAD_FRAME;

    return (sum == (unsigned char)(hi * 16 + lo)) ? EOS_NMEA_OK
                                                  : EOS_NMEA_BAD_FRAME;
}

#ifdef __cplusplus
}
#endif

#endif /* EOS_NMEA0183_H */
