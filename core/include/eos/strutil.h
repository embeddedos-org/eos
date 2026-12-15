// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file strutil.h
 * @brief Small string helpers shared by the EoS line-oriented text loaders.
 *
 * eos_config_load(), eos_lockfile_load() and eos_toolchain_load() each read a
 * file line by line, strip the line ending, trim whitespace and copy values
 * into fixed-size struct fields. These helpers are that common code, kept
 * byte-for-byte equivalent to the private copies they replaced.
 */

#ifndef EOS_STRUTIL_H
#define EOS_STRUTIL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Trim leading and trailing whitespace from a string, in place.
 *
 * Trailing whitespace is removed by writing NUL bytes into @p s; leading
 * whitespace is skipped by returning a pointer past it. Whitespace is
 * whatever isspace() accepts.
 *
 * @param s  NUL-terminated, writable string. Must not be NULL.
 * @return   Pointer into @p s at its first non-whitespace character (or at
 *           its terminator if the string is empty or all whitespace).
 *
 * @code
 * char buf[] = "  name: eos \t";
 * char *t = eos_str_trim(buf);   // t -> "name: eos"
 * @endcode
 */
char *eos_str_trim(char *s);

/**
 * @brief Cut a line at its first CR or LF, in place.
 *
 * Handles LF, CRLF and bare-CR line endings as read by fgets().
 *
 * @param line  NUL-terminated, writable string. Must not be NULL.
 *
 * @code
 * char buf[] = "target: arm-none-eabi\r\n";
 * eos_str_strip_eol(buf);        // buf == "target: arm-none-eabi"
 * @endcode
 */
void eos_str_strip_eol(char *line);

/**
 * @brief Copy a string into a fixed-size buffer, truncating to fit.
 *
 * Copies at most @p dst_size - 1 bytes of @p src, zero-fills the rest of the
 * buffer as strncpy() does, and always NUL-terminates. An over-long @p src is
 * truncated silently: use this only where truncation is the intended
 * behaviour, never where a cut-short value (a path, a URL) would be acted on.
 * Does nothing when @p dst_size is 0.
 *
 * @param dst       Destination buffer of @p dst_size bytes.
 * @param dst_size  Size of @p dst in bytes.
 * @param src       NUL-terminated source string. Must not be NULL.
 *
 * @code
 * char name[8];
 * eos_str_copy(name, sizeof(name), "toolchain");   // name == "toolcha"
 * @endcode
 */
void eos_str_copy(char *dst, size_t dst_size, const char *src);

/**
 * @brief eos_str_copy() into a char array, sized by the array itself.
 *
 * Taking the size from sizeof(dst) keeps the bound in step with the field's
 * declaration, so a field resized in a header cannot drift from a size typed
 * at every copy site. @p dst must be an array, not a pointer: on GCC and
 * Clang passing a pointer is a compile error.
 *
 * @code
 * EOS_STR_COPY(cfg->project.name, val);
 * @endcode
 */
#define EOS_STR_COPY(dst, src) \
    eos_str_copy((dst), sizeof(dst) + EOS_STR_ASSERT_ARRAY_(dst), (src))

/* Evaluates to 0, or fails to compile when @p x is a pointer, not an array. */
#if (defined(__GNUC__) || defined(__clang__)) && !defined(__cplusplus)
#define EOS_STR_ASSERT_ARRAY_(x) \
    (0 * sizeof(char[1 - 2 * __builtin_types_compatible_p(__typeof__(x), __typeof__(&(x)[0]))]))
#else
#define EOS_STR_ASSERT_ARRAY_(x) 0
#endif

#ifdef __cplusplus
}
#endif

#endif /* EOS_STRUTIL_H */
