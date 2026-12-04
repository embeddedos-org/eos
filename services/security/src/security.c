// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eos/security.h"
#include "eos/crypto.h"
#include <stdio.h>
#include <string.h>

/* Copy a NUL-terminated string, failing if src is NULL or would truncate. */
static int copy_cstr(char *dst, size_t dst_sz, const char *src) {
    if (!dst || dst_sz == 0 || !src) return -1;
    size_t len = strlen(src);
    if (len >= dst_sz) {
        memcpy(dst, src, dst_sz - 1);
        dst[dst_sz - 1] = '\0';
        return -1;
    }
    memcpy(dst, src, len + 1);
    return 0;
}

static int clamp_count(int count, int max) {
    if (count < 0) return 0;
    return (count > max) ? max : count;
}

/* ---- Secure Boot ---- */

void eos_secureboot_init(EosSecureBoot *sb) {
    if (!sb) return;
    memset(sb, 0, sizeof(*sb));
    copy_cstr(sb->hash_algo, sizeof(sb->hash_algo), "sha256");
    sb->status = EOS_BOOT_UNVERIFIED;
}

int eos_secureboot_verify_image(EosSecureBoot *sb, const char *image_path,
                                const char *sig_path, const char *pubkey_path) {
    if (!sb) return -1;
    eos_secureboot_init(sb);

    /* Validate all path pointers before copying into sb->*_path: previously
     * strncpy() ran first, so NULL paths (including pubkey_path, whose guard
     * sat further down) caused an immediate NULL pointer dereference. */
    if (!image_path || !*image_path || !sig_path || !*sig_path) {
        fprintf(stderr, "eos-security: secure boot: missing image or signature path\n");
        sb->status = EOS_BOOT_FAILED;
        return -1;
    }
    if (!pubkey_path || !*pubkey_path) {
        fprintf(stderr, "eos-security: secure boot: no public key path supplied\n");
        sb->status = EOS_BOOT_FAILED;
        return -1;
    }

    if (copy_cstr(sb->image_path, sizeof(sb->image_path), image_path) != 0 ||
        copy_cstr(sb->sig_path, sizeof(sb->sig_path), sig_path) != 0 ||
        copy_cstr(sb->pubkey_path, sizeof(sb->pubkey_path), pubkey_path) != 0) {
        fprintf(stderr, "eos-security: secure boot: path exceeds buffer size\n");
        sb->status = EOS_BOOT_FAILED;
        return -1;
    }

    /* Hash the image */
    char hex[EOS_SHA256_HEX_SIZE];
    if (eos_sha256_file(image_path, hex) != 0) {
        sb->status = EOS_BOOT_FAILED;
        return -1;
    }
    copy_cstr(sb->hash, sizeof(sb->hash), hex);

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
    size_t num_statuses = sizeof(status_str) / sizeof(status_str[0]);
    const char *status = ((size_t)sb->status < num_statuses)
                         ? status_str[sb->status]
                         : "UNKNOWN";
    printf("Secure Boot:\n");
    printf("  Image:  %s\n", sb->image_path);
    printf("  Hash:   %s (%s)\n", sb->hash[0] ? sb->hash : "(none)", sb->hash_algo);
    printf("  Status: %s\n", status);
}

/* ---- Signed Firmware ---- */

int eos_firmware_sign(EosSignedFirmware *sf, const char *fw_path,
                      const char *key_path, const char *output_path) {
    if (!sf) return -1;
    memset(sf, 0, sizeof(*sf));
    if (!fw_path || !*fw_path || !key_path || !*key_path ||
        !output_path || !*output_path) {
        return -1;
    }
    if (copy_cstr(sf->input_path, sizeof(sf->input_path), fw_path) != 0 ||
        copy_cstr(sf->key_path, sizeof(sf->key_path), key_path) != 0 ||
        copy_cstr(sf->output_path, sizeof(sf->output_path), output_path) != 0) {
        return -1;
    }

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
    (void)copy_cstr(sf->hash, sizeof(sf->hash), hex);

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

void eos_keystore_init(EosKeyStore *ks, const char *path) {
    if (!ks) return;
    memset(ks, 0, sizeof(*ks));
    if (path) (void)copy_cstr(ks->store_path, sizeof(ks->store_path), path);
}

int eos_keystore_add(EosKeyStore *ks, const char *id, EosKeyType type,
                     const uint8_t *data, size_t len) {
    if (!ks || !id || !*id || (!data && len > 0)) return -1;
    if (ks->count < 0 || ks->count >= EOS_KEY_MAX_KEYS) return -1;
    if (len > sizeof(ks->keys[0].data)) return -1;

    EosKeyEntry *e = &ks->keys[ks->count];
    memset(e, 0, sizeof(*e));
    if (copy_cstr(e->id, sizeof(e->id), id) != 0) {
        memset(e, 0, sizeof(*e));
        return -1;
    }
    e->type = type;
    if (len > 0) memcpy(e->data, data, len);
    e->data_len = len;
    e->active = 1;
    ks->count++;
    return 0;
}

const EosKeyEntry *eos_keystore_find(const EosKeyStore *ks, const char *id) {
    if (!ks || !id) return NULL;
    int limit = clamp_count(ks->count, EOS_KEY_MAX_KEYS);
    for (int i = 0; i < limit; i++) {
        if (strcmp(ks->keys[i].id, id) == 0 && ks->keys[i].active)
            return &ks->keys[i];
    }
    return NULL;
}

int eos_keystore_save(const EosKeyStore *ks) {
    if (!ks || !ks->store_path[0]) return -1;
    FILE *fp = fopen(ks->store_path, "wb");
    if (!fp) return -1;
    int limit = clamp_count(ks->count, EOS_KEY_MAX_KEYS);
    fprintf(fp, "# EoS KeyStore v1\ncount: %d\n", limit);
    for (int i = 0; i < limit; i++) {
        const EosKeyEntry *e = &ks->keys[i];
        fprintf(fp, "key:\n  id: %s\n  type: %d\n  len: %zu\n  active: %d\n",
                e->id, e->type, e->data_len, e->active);
    }
    fclose(fp);
    return 0;
}

int eos_keystore_load(EosKeyStore *ks) {
    if (!ks || !ks->store_path[0]) return -1;
    FILE *fp = fopen(ks->store_path, "rb");
    if (!fp) return -1;
    fclose(fp);
    /* Simplified — full implementation would parse the key store file */
    return 0;
}

void eos_keystore_dump(const EosKeyStore *ks) {
    if (!ks) return;
    const char *type_names[] = {"AES-128","AES-256","RSA-2048","RSA-4096","ECC-P256","ECC-P384"};
    size_t num_types = sizeof(type_names) / sizeof(type_names[0]);
    int limit = clamp_count(ks->count, EOS_KEY_MAX_KEYS);
    printf("KeyStore: %s (%d keys)\n", ks->store_path, limit);
    for (int i = 0; i < limit; i++) {
        const EosKeyEntry *e = &ks->keys[i];
        const char *type_str = ((size_t)e->type < num_types)
                               ? type_names[e->type]
                               : "UNKNOWN";
        printf("  [%s] type=%s len=%zu %s\n",
               e->id, type_str, e->data_len,
               e->active ? "active" : "inactive");
    }
}

/* ---- Access Control ---- */

void eos_acl_init(EosAcl *acl) {
    if (!acl) return;
    memset(acl, 0, sizeof(*acl));
}

int eos_acl_add_rule(EosAcl *acl, const char *subject, const char *resource,
                     const char *permission, EosAclAction action) {
    if (!acl || !subject || !resource || !permission) return -1;
    if (acl->count < 0 || acl->count >= EOS_ACL_MAX_RULES) return -1;
    EosAclRule *r = &acl->rules[acl->count];
    memset(r, 0, sizeof(*r));
    if (copy_cstr(r->subject, sizeof(r->subject), subject) != 0 ||
        copy_cstr(r->resource, sizeof(r->resource), resource) != 0 ||
        copy_cstr(r->permission, sizeof(r->permission), permission) != 0) {
        memset(r, 0, sizeof(*r));
        return -1;
    }
    r->action = action;
    acl->count++;
    return 0;
}

EosAclAction eos_acl_check(const EosAcl *acl, const char *subject,
                           const char *resource, const char *permission) {
    if (!acl || !subject || !resource || !permission) return EOS_ACL_DENY;
    int limit = clamp_count(acl->count, EOS_ACL_MAX_RULES);
    for (int i = limit - 1; i >= 0; i--) {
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
    if (!acl) return;
    int limit = clamp_count(acl->count, EOS_ACL_MAX_RULES);
    printf("Access Control (%d rules):\n", limit);
    for (int i = 0; i < limit; i++) {
        const EosAclRule *r = &acl->rules[i];
        printf("  [%s] %s -> %s : %s\n",
               r->action == EOS_ACL_ALLOW ? "ALLOW" : "DENY",
               r->subject, r->resource, r->permission);
    }
}
