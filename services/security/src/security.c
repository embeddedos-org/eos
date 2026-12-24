// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/security.h"
#include "eos/crypto.h"
#include <stdio.h>
#include <string.h>

/* ---- Secure Boot ---- */

void eos_secureboot_init(EosSecureBoot *sb) {
    memset(sb, 0, sizeof(*sb));
    strncpy(sb->hash_algo, "sha256", sizeof(sb->hash_algo) - 1);
    sb->status = EOS_BOOT_UNVERIFIED;
}

int eos_secureboot_verify_image(EosSecureBoot *sb, const char *image_path,
                                const char *sig_path, const char *pubkey_path) {
    /* Guard before the copies, not after. The check further down already
     * refuses a missing pubkey_path, which is the author saying NULL is an
     * input this function expects to see -- but the three strncpy() calls
     * below ran first, and strncpy(dst, NULL, n) is undefined behaviour, so
     * the caller got SIGSEGV instead of the EOS_BOOT_FAILED that guard was
     * written to return. */
    if (!sb) return -1;
    if (!image_path || !sig_path || !pubkey_path) {
        fprintf(stderr, "eos-security: secure boot: image, signature and "
                        "public key paths are all required\n");
        sb->status = EOS_BOOT_FAILED;
        return -1;
    }

    strncpy(sb->image_path, image_path, sizeof(sb->image_path) - 1);
    strncpy(sb->sig_path, sig_path, sizeof(sb->sig_path) - 1);
    strncpy(sb->pubkey_path, pubkey_path, sizeof(sb->pubkey_path) - 1);

    /* Hash the image */
    char hex[EOS_SHA256_HEX_SIZE];
    if (eos_sha256_file(image_path, hex) != 0) {
        sb->status = EOS_BOOT_FAILED;
        return -1;
    }
    strncpy(sb->hash, hex, sizeof(sb->hash) - 1);

    /* Read signature file */
    FILE *fp = fopen(sig_path, "rb");
    if (!fp) {
        sb->status = EOS_BOOT_FAILED;
        return -1;
    }
    uint8_t sig_buf[512];
    size_t sig_len = fread(sig_buf, 1, sizeof(sig_buf), fp);
    fclose(fp);

    /* Verify using RSA stub (in production: load public key and verify) */
    uint8_t digest[32];
    EosSha256 ctx;
    eos_sha256_init(&ctx);
    /* Re-hash for binary digest */
    FILE *img = fopen(image_path, "rb");
    if (!img) { sb->status = EOS_BOOT_FAILED; return -1; }
    uint8_t buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), img)) > 0)
        eos_sha256_update(&ctx, buf, n);
    fclose(img);
    eos_sha256_final(&ctx, digest);

    /* Load the public key the caller named. This previously fabricated an
     * all-zero key and never opened pubkey_path at all, so verification ran
     * against no key material whatsoever and a nonexistent key path still
     * produced EOS_BOOT_VERIFIED. Refusing here means a missing or unreadable
     * key fails the boot instead of silently passing it. */
    EosRsaKey pub_key;
    memset(&pub_key, 0, sizeof(pub_key));
    pub_key.key_bits = 2048;

    if (!pubkey_path || !*pubkey_path) {
        fprintf(stderr, "eos-security: secure boot: no public key path supplied\n");
        sb->status = EOS_BOOT_FAILED;
        return -1;
    }
    FILE *kf = fopen(pubkey_path, "rb");
    if (!kf) {
        fprintf(stderr, "eos-security: secure boot: cannot open public key '%s'\n", pubkey_path);
        sb->status = EOS_BOOT_FAILED;
        return -1;
    }
    size_t key_len = fread(pub_key.n, 1, sizeof(pub_key.n), kf);
    fclose(kf);
    if (key_len == 0) {
        fprintf(stderr, "eos-security: secure boot: public key '%s' is empty\n", pubkey_path);
        sb->status = EOS_BOOT_FAILED;
        return -1;
    }

    if (eos_rsa_verify_sha256(&pub_key, digest, sig_buf, sig_len) == 0) {
        sb->status = EOS_BOOT_VERIFIED;
        return 0;
    }

    sb->status = EOS_BOOT_FAILED;
    return -1;
}

void eos_secureboot_dump(const EosSecureBoot *sb) {
    if (!sb) return;

    const char *status_str[] = {"UNVERIFIED", "VERIFIED", "FAILED", "SKIPPED"};
    printf("Secure Boot:\n");
    printf("  Image:  %s\n", sb->image_path);
    printf("  Hash:   %s (%s)\n", sb->hash[0] ? sb->hash : "(none)", sb->hash_algo);
    printf("  Status: %s\n", status_str[sb->status]);
}

/* ---- Signed Firmware ---- */

int eos_firmware_sign(EosSignedFirmware *sf, const char *fw_path,
                      const char *key_path, const char *output_path) {
    memset(sf, 0, sizeof(*sf));
    strncpy(sf->input_path, fw_path, sizeof(sf->input_path) - 1);
    strncpy(sf->key_path, key_path, sizeof(sf->key_path) - 1);
    strncpy(sf->output_path, output_path, sizeof(sf->output_path) - 1);

    /* Hash the firmware */
    uint8_t digest[32];
    EosSha256 ctx;
    eos_sha256_init(&ctx);
    FILE *fp = fopen(fw_path, "rb");
    if (!fp) return -1;
    uint8_t buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0)
        eos_sha256_update(&ctx, buf, n);
    fclose(fp);
    eos_sha256_final(&ctx, digest);

    char hex[EOS_SHA256_HEX_SIZE];
    eos_sha256_hex(digest, hex);
    strncpy(sf->hash, hex, sizeof(sf->hash) - 1);

    /* Sign with RSA stub */
    EosRsaKey priv_key;
    memset(&priv_key, 0, sizeof(priv_key));
    priv_key.key_bits = 2048;
    priv_key.has_private = 1;
    (void)key_path;

    uint8_t sig[512];
    size_t sig_len;
    if (eos_rsa_sign_sha256(&priv_key, digest, sig, &sig_len) != 0)
        return -1;

    /* Write signature to output */
    fp = fopen(output_path, "wb");
    if (!fp) return -1;
    fwrite(sig, 1, sig_len, fp);
    fclose(fp);

    sf->sig_len = sig_len;
    sf->signed_ok = 1;
    return 0;
}

int eos_firmware_verify_sig(const char *fw_path, const char *sig_path,
                            const char *pubkey_path) {
    EosSecureBoot sb;
    eos_secureboot_init(&sb);
    return eos_secureboot_verify_image(&sb, fw_path, sig_path, pubkey_path);
}

/* ---- Key Management ---- */

/* On-disk format (v1, text -- human-auditable, no binary parser):
 *
 *   # EoS KeyStore v1
 *   count: <N>
 *   key:
 *     id: <id>
 *     type: <int>
 *     len: <n>
 *     active: <0|1>
 *     data: <2*n lowercase hex chars>
 *
 * ... one block per key, in order, no blank lines. Load parses this
 * strictly and fails closed: any deviation returns -1 with the store left
 * empty, never half-loaded. A file written by the old save() -- metadata
 * only, no data: line -- is rejected as malformed rather than silently
 * accepted as an empty store, and a torn write is rejected the same way. */

void eos_keystore_init(EosKeyStore *ks, const char *path) {
    memset(ks, 0, sizeof(*ks));
    if (path) strncpy(ks->store_path, path, sizeof(ks->store_path) - 1);
}

int eos_keystore_add(EosKeyStore *ks, const char *id, EosKeyType type,
                     const uint8_t *data, size_t len) {
    if (!ks || !id || (!data && len > 0)) return -1;
    if (ks->count >= EOS_KEY_MAX_KEYS) return -1;
    if (strlen(id) >= EOS_KEY_MAX_ID) return -1;
    if (len > sizeof(ks->keys[0].data)) return -1;

    EosKeyEntry *e = &ks->keys[ks->count];
    strncpy(e->id, id, EOS_KEY_MAX_ID - 1);
    e->type = type;
    memcpy(e->data, data, len);
    e->data_len = len;
    e->active = 1;
    ks->count++;
    return 0;
}

const EosKeyEntry *eos_keystore_find(const EosKeyStore *ks, const char *id) {
    for (int i = 0; i < ks->count; i++) {
        if (strcmp(ks->keys[i].id, id) == 0 && ks->keys[i].active)
            return &ks->keys[i];
    }
    return NULL;
}

static void keystore_hex_encode(const uint8_t *data, size_t len, char *out) {
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) {
        out[2 * i] = digits[data[i] >> 4];
        out[2 * i + 1] = digits[data[i] & 0x0f];
    }
    out[2 * len] = '\0';
}

static int keystore_hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Decode exactly 2*len hex chars into out; anything else is corrupt. */
static int keystore_hex_decode(const char *hex, uint8_t *out, size_t len) {
    for (size_t i = 0; i < len; i++) {
        int hi = keystore_hex_val(hex[2 * i]);
        int lo = keystore_hex_val(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) return -1;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return (hex[2 * len] == '\0') ? 0 : -1;
}

int eos_keystore_save(const EosKeyStore *ks) {
    if (!ks || !ks->store_path[0]) return -1;
    FILE *fp = fopen(ks->store_path, "wb");
    if (!fp) return -1;
    /* Write errors used to be ignored, so a full disk or a bad path
     * reported success and the next load found a truncated store. A
     * failed save now reports -1; a torn file is rejected by load. */
    int failed = 0;
    if (fprintf(fp, "# EoS KeyStore v1\ncount: %d\n", ks->count) < 0)
        failed = 1;
    for (int i = 0; !failed && i < ks->count; i++) {
        const EosKeyEntry *e = &ks->keys[i];
        char hex[2 * sizeof(e->data) + 1];
        keystore_hex_encode(e->data, e->data_len, hex);
        if (fprintf(fp, "key:\n  id: %s\n  type: %d\n  len: %zu\n  active: %d\n  data: %s\n",
                    e->id, (int)e->type, e->data_len, e->active ? 1 : 0,
                    hex) < 0)
            failed = 1;
    }
    if (fclose(fp) != 0) failed = 1;
    return failed ? -1 : 0;
}

/* Longest possible line is the data line: "  data: " + 2*512 hex + "\n". */
#define EOS_KEYSTORE_LINE_MAX 2048

/* Read one line, stripped of its trailing newline. Returns -1 on EOF, on a
 * read error, or on a line longer than the buffer (a truncated read must
 * never parse as a short line). A final line without a newline is accepted;
 * a carriage return anywhere is not -- this format is LF-only. */
static int keystore_read_line(FILE *fp, char *buf, size_t cap) {
    if (!fgets(buf, (int)cap, fp)) return -1;
    size_t n = strlen(buf);
    if (n > 0 && buf[n - 1] == '\n') {
        buf[--n] = '\0';
    } else if (!feof(fp)) {
        return -1;
    }
    return (strchr(buf, '\r') == NULL) ? 0 : -1;
}

/* Parse "<prefix><unsigned decimal>" with nothing else on the line.
 * sscanf() would accept trailing junk ("count: 2x" parses as 2), so the
 * digits are walked by hand and the value range-checked by the caller. */
static int keystore_parse_uint(const char *line, const char *prefix,
                               long *out) {
    size_t plen = strlen(prefix);
    if (strncmp(line, prefix, plen) != 0) return -1;
    const char *p = line + plen;
    if (!*p) return -1;
    long v = 0;
    for (; *p; p++) {
        if (*p < '0' || *p > '9') return -1;
        v = v * 10 + (*p - '0');
        if (v > 1000000) return -1;
    }
    *out = v;
    return 0;
}

int eos_keystore_load(EosKeyStore *ks) {
    if (!ks || !ks->store_path[0]) return -1;
    FILE *fp = fopen(ks->store_path, "rb");
    if (!fp) return -1;

    /* Parse into a scratch store and commit only on a fully clean read.
     * On any failure the caller's store is left EMPTY -- never half-loaded,
     * and never holding the keys it had before a failed reload. */
    EosKeyStore tmp;
    memset(&tmp, 0, sizeof(tmp));
    char line[EOS_KEYSTORE_LINE_MAX];
    int rc = -1;

    if (keystore_read_line(fp, line, sizeof(line)) != 0) goto out;
    if (strcmp(line, "# EoS KeyStore v1") != 0) goto out;

    long count = -1;
    if (keystore_read_line(fp, line, sizeof(line)) != 0) goto out;
    if (keystore_parse_uint(line, "count: ", &count) != 0) goto out;
    if (count < 0 || count > EOS_KEY_MAX_KEYS) goto out;

    for (long i = 0; i < count; i++) {
        EosKeyEntry *e = &tmp.keys[i];

        if (keystore_read_line(fp, line, sizeof(line)) != 0) goto out;
        if (strcmp(line, "key:") != 0) goto out;

        if (keystore_read_line(fp, line, sizeof(line)) != 0) goto out;
        if (strncmp(line, "  id: ", 6) != 0) goto out;
        if (line[6] == '\0' || strlen(line + 6) >= EOS_KEY_MAX_ID) goto out;
        strncpy(e->id, line + 6, EOS_KEY_MAX_ID - 1);
        for (long j = 0; j < i; j++)
            if (strcmp(tmp.keys[j].id, e->id) == 0) goto out;

        long v = -1;
        if (keystore_read_line(fp, line, sizeof(line)) != 0) goto out;
        if (keystore_parse_uint(line, "  type: ", &v) != 0) goto out;
        if (v < EOS_KEY_AES128 || v > EOS_KEY_ECC_P384) goto out;
        e->type = (EosKeyType)v;

        if (keystore_read_line(fp, line, sizeof(line)) != 0) goto out;
        if (keystore_parse_uint(line, "  len: ", &v) != 0) goto out;
        if (v < 0 || v > (long)sizeof(e->data)) goto out;
        e->data_len = (size_t)v;

        if (keystore_read_line(fp, line, sizeof(line)) != 0) goto out;
        if (keystore_parse_uint(line, "  active: ", &v) != 0) goto out;
        if (v != 0 && v != 1) goto out;
        e->active = (int)v;

        if (keystore_read_line(fp, line, sizeof(line)) != 0) goto out;
        if (strncmp(line, "  data: ", 8) != 0) goto out;
        if (keystore_hex_decode(line + 8, e->data, e->data_len) != 0) goto out;

        tmp.count++;
    }

    /* Nothing may follow the last key -- not even a blank line. */
    if (fgets(line, sizeof(line), fp) != NULL) goto out;
    if (ferror(fp)) goto out;

    memcpy(ks->keys, tmp.keys, sizeof(ks->keys));
    ks->count = tmp.count;
    rc = 0;

out:
    if (fclose(fp) != 0) rc = -1;
    if (rc != 0) {
        memset(ks->keys, 0, sizeof(ks->keys));
        ks->count = 0;
    }
    return rc;
}

void eos_keystore_dump(const EosKeyStore *ks) {
    const char *type_names[] = {"AES-128","AES-256","RSA-2048","RSA-4096","ECC-P256","ECC-P384"};
    printf("KeyStore: %s (%d keys)\n", ks->store_path, ks->count);
    for (int i = 0; i < ks->count; i++) {
        const EosKeyEntry *e = &ks->keys[i];
        printf("  [%s] type=%s len=%zu %s\n",
               e->id, type_names[e->type], e->data_len,
               e->active ? "active" : "inactive");
    }
}

/* ---- Access Control ---- */

void eos_acl_init(EosAcl *acl) {
    memset(acl, 0, sizeof(*acl));
}

/* Does s terminate within cap bytes? A bounded strlen(): an ACL field may
 * come from untrusted input, and strlen() would walk a caller-sized string
 * to its terminator only to reject it. This stops at the destination's
 * capacity. Plain C11 -- strnlen() is POSIX, and this tree uses none. */
static int acl_field_fits(const char *s, size_t cap) {
    for (size_t i = 0; i < cap; i++)
        if (s[i] == '\0') return 1;
    return 0;
}

int eos_acl_add_rule(EosAcl *acl, const char *subject, const char *resource,
                     const char *permission, EosAclAction action) {
    if (!acl || !subject || !resource || !permission) return -1;
    if (acl->count >= EOS_ACL_MAX_RULES) return -1;
    EosAclRule *r = &acl->rules[acl->count];
    /* Refuse, never truncate: eos_acl_check() compares whole strings, so a
     * shortened field would name a different subject, resource or permission
     * than the caller asked for -- a DENY that never matches, or an ALLOW for
     * whatever the truncated prefix spells. */
    if (!acl_field_fits(subject, sizeof(r->subject)) ||
        !acl_field_fits(resource, sizeof(r->resource)) ||
        !acl_field_fits(permission, sizeof(r->permission)))
        return -1;
    strncpy(r->subject, subject, sizeof(r->subject) - 1);
    strncpy(r->resource, resource, sizeof(r->resource) - 1);
    strncpy(r->permission, permission, sizeof(r->permission) - 1);
    r->action = action;
    acl->count++;
    return 0;
}

EosAclAction eos_acl_check(const EosAcl *acl, const char *subject,
                           const char *resource, const char *permission) {
    for (int i = acl->count - 1; i >= 0; i--) {
        const EosAclRule *r = &acl->rules[i];
        int subj_match = (strcmp(r->subject, "*") == 0 || strcmp(r->subject, subject) == 0);
        int res_match = (strcmp(r->resource, "*") == 0 || strcmp(r->resource, resource) == 0);
        int perm_match = (strcmp(r->permission, "*") == 0 || strcmp(r->permission, permission) == 0);
        if (subj_match && res_match && perm_match)
            return r->action;
    }
    return EOS_ACL_DENY;
}

void eos_acl_dump(const EosAcl *acl) {
    printf("Access Control (%d rules):\n", acl->count);
    for (int i = 0; i < acl->count; i++) {
        const EosAclRule *r = &acl->rules[i];
        printf("  [%s] %s -> %s : %s\n",
               r->action == EOS_ACL_ALLOW ? "ALLOW" : "DENY",
               r->subject, r->resource, r->permission);
    }
}
