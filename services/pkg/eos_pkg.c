/*
 * eos_pkg.c — EoS Package Manager (.eapp) Implementation
 *
 * Runtime installer for .eapp packages on EoS devices.
 * Handles install, remove, update, verify, run, stop, enable, disable.
 *
 * Copyright (c) 2024-2026 EmbeddedOS Project. MIT License.
 */

#include "eos_pkg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <limits.h>
#include <time.h>
#include <sys/stat.h>

#ifdef _WIN32
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #include <direct.h>
  #include <fcntl.h>
  #include <io.h>
  #include <process.h>
  #define EOS_PATH_SEP   '\\'
  #define eos_mkdir(p)   _mkdir(p)
  #define eos_access(p,m) _access(p, m)
  #ifndef F_OK
    #define F_OK 0
  #endif
  #ifndef R_OK
    #define R_OK 4
  #endif
  #ifndef W_OK
    #define W_OK 2
  #endif
  #ifndef X_OK
    #define X_OK 0
  #endif
#else
  #include <unistd.h>
  #include <sys/types.h>
  #include <sys/wait.h>
  #include <signal.h>
  #include <dirent.h>
  #include <errno.h>
  #include <fcntl.h>
#ifdef __APPLE__
  #include <sys/sysctl.h>
#endif
  #define EOS_PATH_SEP   '/'
  #define eos_mkdir(p)   mkdir(p, 0755)
  #define eos_access(p,m) access(p, m)
#endif

/* --------------------------------------------------------------------------
 * Internal helpers
 * -------------------------------------------------------------------------- */

static int eos_mkdir_recursive(const char *path)
{
    char tmp[EAPP_MAX_PATH];
    size_t len;

    snprintf(tmp, sizeof(tmp), "%s", path);
    len = strlen(tmp);

    if (len > 0 && (tmp[len - 1] == '/' || tmp[len - 1] == '\\')) {
        tmp[len - 1] = '\0';
    }

    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/' || *p == '\\') {
            *p = '\0';
            eos_mkdir(tmp);
            *p = EOS_PATH_SEP;
        }
    }
    return eos_mkdir(tmp);
}

/* Remove a directory tree. This used to be `rm -rf "%s"` / `rmdir /s /q "%s"`
 * through system(), which turned a quote in the path into a shell escape --
 * and the path came from a db record, so a record written by an earlier
 * version of this tool ran commands on removal. A walk in C interprets
 * nothing. Symlinks are unlinked, not followed. */
#ifdef _WIN32
static int eos_rmdir_recursive(const char *path)
{
    char pattern[EAPP_MAX_PATH + 4];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    int rc = 0;

    snprintf(pattern, sizeof(pattern), "%s\\*", path);
    h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return RemoveDirectoryA(path) ? 0 : -1;
    }
    do {
        char child[EAPP_MAX_PATH + 4];
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        snprintf(child, sizeof(child), "%s\\%s", path, fd.cFileName);
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
            !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            if (eos_rmdir_recursive(child) != 0) rc = -1;
        } else {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                SetFileAttributesA(child, fd.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                    ? !RemoveDirectoryA(child) : !DeleteFileA(child))
                rc = -1;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    if (!RemoveDirectoryA(path)) rc = -1;
    return rc;
}
#else
/* Remove everything under an open directory descriptor, then the
 * descriptor's own entry is removed by the caller. Every entry is acted
 * on relative to the descriptor, never through a path that was checked
 * a moment earlier: unlinkat() first, which removes a file or a symlink
 * (never following it); only when the kernel says the entry is a
 * directory is it opened with O_NOFOLLOW and descended into. Nothing is
 * stat'ed and then trusted. Consumes dfd. */
static int rm_tree_fd(int dfd)
{
    DIR *d = fdopendir(dfd);
    struct dirent *e;
    int rc = 0;

    if (!d) { close(dfd); return -1; }
    while ((e = readdir(d)) != NULL) {
        int cfd;
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        if (unlinkat(dfd, e->d_name, 0) == 0) continue;
        if (errno != EISDIR && errno != EPERM) { rc = -1; continue; } /* Linux says EISDIR, BSDs EPERM */
        cfd = openat(dfd, e->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (cfd < 0) { rc = -1; continue; }
        if (rm_tree_fd(cfd) != 0) rc = -1;
        if (unlinkat(dfd, e->d_name, AT_REMOVEDIR) != 0) rc = -1;
    }
    closedir(d);
    return rc;
}

static int eos_rmdir_recursive(const char *path)
{
    int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    if (rm_tree_fd(fd) != 0) return -1;
    return rmdir(path);
}
#endif

#include <eos/crypto.h>
#include <ed25519.h>

/* Trust anchor: moved to eos_pkg_anchor.c, which builds for every
 * target (#133). This TU keeps the package-manager operations. */

/* --------------------------------------------------------------------------
 * Header fields that become paths
 *
 * hdr.package_id names the install directory under apps_dir and hdr.name
 * names the binary inside it. Both come straight from the package file, and
 * the signature covers the binary alone, so both are attacker-chosen even
 * for a genuinely signed package: "../../.." in package_id put a 0755 binary
 * outside apps_dir, and a 64-byte field with no terminator was printed and
 * joined into paths past the end of the struct. install_path used to be
 * handed to `rm -rf "..."` through system(), so a quote in package_id
 * reached a shell as well; removal is a walk in C now and stop() kills
 * the PID run() recorded, so no field reaches a shell -- or a
 * name-pattern process killer -- at all.
 *
 * Each field is a single path component: terminated, non-empty, made of
 * [A-Za-z0-9._-] only, not "." or "..", and not starting with '-'. A
 * leading '-' is refused with the rest of the rule: names are path
 * components, and a name that could be read as an option must never
 * reach an argv. Nothing else is a name. The rule is applied where a
 * header is read (verify, install, update) and where a db record is read
 * (load_db), so a record an earlier version wrote from an unvalidated
 * header is dropped rather than acted on.
 * -------------------------------------------------------------------------- */
static bool eos_pkg_field_is_component(const char *field, size_t field_sz)
{
    size_t n = 0;
    while (n < field_sz && field[n] != '\0') n++;
    if (n == 0 || n == field_sz) return false;            /* empty, or unterminated */
    if (field[0] == '.' && (n == 1 || (n == 2 && field[1] == '.'))) return false;
    if (field[0] == '-') return false;                    /* would parse as an option */
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)field[i];
        bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                  (c >= 'A' && c <= 'Z') || c == '.' || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

/* Refuse a header whose name or package_id is not a usable path component.
 * Called before either field is printed, looked up, or joined into a path. */
static int eos_pkg_check_header_names(const eapp_header_t *hdr)
{
    if (!eos_pkg_field_is_component(hdr->package_id, sizeof(hdr->package_id))) {
        fprintf(stderr, "eos-pkg: package_id is not a valid name "
                        "(one path component of [A-Za-z0-9._-], terminated)\n");
        return -1;
    }
    if (!eos_pkg_field_is_component(hdr->name, sizeof(hdr->name))) {
        fprintf(stderr, "eos-pkg: name is not a valid name "
                        "(one path component of [A-Za-z0-9._-], terminated)\n");
        return -1;
    }
    return 0;
}

/* Trust-anchor state lives in eos_pkg_anchor.c (#133). */

/* --------------------------------------------------------------------------
 * The v2 signature envelope (#162).
 *
 * Version 1 signed the binary payload alone, so every other header field --
 * capabilities, the version triple, name, package_id, the arch list, the
 * resources offset/size -- and the resources blob itself were unsigned and
 * rewritable on a genuinely signed package. A re-labelled old binary could
 * present as an upgrade; a signed binary could be installed as another
 * package's id and replace it through update.
 *
 * Version 2 signs one digest over the whole envelope: the header with the
 * signature field zeroed, then the binary, then the resources blob. The
 * producer computes the same digest and signs it with Ed25519. Signing the
 * digest rather than the raw concatenation keeps the signed message at 32
 * bytes and lets the digest stream, so large payloads never need a second
 * in-memory copy.
 * -------------------------------------------------------------------------- */
void eos_pkg_envelope_digest(const eapp_header_t *hdr,
                             const uint8_t *binary_data, uint32_t binary_size,
                             const uint8_t *res_data, uint32_t res_size,
                             uint8_t digest[EAPP_HASH_LEN])
{
    eapp_header_t h;
    EosSha256 sha;

    memcpy(&h, hdr, sizeof(h));
    memset(h.signature, 0, EAPP_SIGNATURE_LEN);

    eos_sha256_init(&sha);
    eos_sha256_update(&sha, (const uint8_t *)&h, sizeof(h));
    if (binary_data && binary_size > 0)
        eos_sha256_update(&sha, binary_data, binary_size);
    if (res_data && res_size > 0)
        eos_sha256_update(&sha, res_data, res_size);
    eos_sha256_final(&sha, digest);
}

/* Read a blob from the package file for the signature check. Returns the
 * malloc'd blob, or NULL when the blob is absent (size or offset 0) or
 * unreadable. The caller frees a non-NULL return. A declared-but-unreadable
 * blob yields NULL, which the envelope digest treats as absent -- and the
 * signature then fails to match, so verification stays fail-closed. */
static uint8_t *eos_pkg_read_blob(FILE *f, uint32_t offset, uint32_t size)
{
    uint8_t *data;

    if (size == 0 || offset == 0) return NULL;
    if (fseek(f, (long)offset, SEEK_SET) != 0) return NULL;
    data = (uint8_t *)malloc(size);
    if (!data) return NULL;
    if (fread(data, 1, size, f) != size) {
        free(data);
        return NULL;
    }
    return data;
}

/* Check a package signature against the configured anchor.
 *
 * Returns 0 when the signature is good, -1 otherwise. The three failures are
 * reported apart because they call for different actions: fix the
 * provisioning, fix the build, or reject the package.
 *
 * The signature is Ed25519 over the v2 envelope digest
 * (eos_pkg_envelope_digest): the header with the signature field zeroed,
 * then the binary, then the resources blob.
 */
static int eos_pkg_check_signature(const eapp_header_t *hdr,
                                   const uint8_t *binary_data,
                                   uint32_t binary_size,
                                   const uint8_t *res_data,
                                   uint32_t res_size)
{
    const uint8_t *anchor = eos_pkg_trust_anchor();
    uint8_t digest[EAPP_HASH_LEN];

    if (!anchor) {
#ifdef EOS_ALLOW_UNSIGNED_PKG
        fprintf(stderr,
                "eos-pkg: WARNING: no trust anchor configured and this build "
                "defines EOS_ALLOW_UNSIGNED_PKG; the package is NOT "
                "authenticated\n");
        (void)hdr; (void)binary_data; (void)binary_size;
        (void)res_data; (void)res_size;
        return 0;
#else
        fprintf(stderr,
                "eos-pkg: refusing to verify: no trust anchor is configured. "
                "The SHA-256 in the header travels with the package and says "
                "nothing about its origin. Install a key with "
                "eos_pkg_set_trust_anchor(), build with "
                "EOS_PKG_TRUST_ANCHOR_HEX, or -- for tests only -- with "
                "EOS_ALLOW_UNSIGNED_PKG.\n");
        return -1;
#endif
    }

    eos_pkg_envelope_digest(hdr, binary_data, binary_size,
                            res_data, res_size, digest);
    if (!ed25519_verify(hdr->signature, digest, EAPP_HASH_LEN, anchor)) {
        fprintf(stderr, "eos-pkg: signature verification failed\n");
        return -1;
    }
    return 0;
}

static void eos_print_capabilities(uint32_t caps)
{
    const char *names[] = {
        "display", "network", "storage", "audio",
        "camera", "bluetooth", "gpio", "usb"
    };
    bool first = true;
    for (int i = 0; i < 8; i++) {
        if (caps & (1u << i)) {
            printf("%s%s", first ? "" : ", ", names[i]);
            first = false;
        }
    }
    if (first) printf("none");
}

static void eos_format_size(uint32_t bytes, char *out, size_t out_len)
{
    if (bytes >= 1048576)
        snprintf(out, out_len, "%.1f MB", (double)bytes / 1048576.0);
    else if (bytes >= 1024)
        snprintf(out, out_len, "%.1f KB", (double)bytes / 1024.0);
    else
        snprintf(out, out_len, "%u B", bytes);
}

/* --------------------------------------------------------------------------
 * eos_pkg_detect_arch
 * -------------------------------------------------------------------------- */
eapp_arch_t eos_pkg_detect_arch(void)
{
#if defined(__aarch64__) || defined(_M_ARM64)
    return EAPP_ARCH_ARM64;
#elif defined(__arm__) || defined(_M_ARM)
    return EAPP_ARCH_ARMV7;
#elif defined(__x86_64__) || defined(_M_X64) || defined(__amd64__)
    return EAPP_ARCH_X86_64;
#elif defined(__riscv) && (__riscv_xlen == 64)
    return EAPP_ARCH_RISCV64;
#elif defined(__XTENSA__)
    return EAPP_ARCH_XTENSA;
#elif defined(__wasm__)
    return EAPP_ARCH_WASM;
#else
    return EAPP_ARCH_X86_64;
#endif
}

/* --------------------------------------------------------------------------
 * eos_pkg_arch_name
 * -------------------------------------------------------------------------- */
/* One name per eapp_arch_t value, spelled as boards/<board>.yaml spells
 * `arch:`. Every enumerator is listed: a value missing here printed as
 * "unknown" in list, info and the install message. */
const char* eos_pkg_arch_name(eapp_arch_t arch)
{
    switch (arch) {
        case EAPP_ARCH_ARM64:      return "arm64";
        case EAPP_ARCH_ARMV7:      return "armv7";
        case EAPP_ARCH_X86_64:     return "x86_64";
        case EAPP_ARCH_RISCV64:    return "riscv64";
        case EAPP_ARCH_RISCV32:    return "riscv32";
        case EAPP_ARCH_WASM:       return "wasm";
        case EAPP_ARCH_JVM:        return "jvm";
        case EAPP_ARCH_MIPS:       return "mips";
        case EAPP_ARCH_MIPS64:     return "mips64";
        case EAPP_ARCH_POWERPC:    return "powerpc";
        case EAPP_ARCH_PPC64:      return "ppc64";
        case EAPP_ARCH_SPARC:      return "sparc";
        case EAPP_ARCH_SPARC64:    return "sparc64";
        case EAPP_ARCH_M68K:       return "m68k";
        case EAPP_ARCH_SH:         return "sh";
        case EAPP_ARCH_AVR:        return "avr";
        case EAPP_ARCH_AVR32:      return "avr32";
        case EAPP_ARCH_PIC16:      return "pic16";
        case EAPP_ARCH_PIC18:      return "pic18";
        case EAPP_ARCH_PIC24:      return "pic24";
        case EAPP_ARCH_DSPIC:      return "dspic";
        case EAPP_ARCH_PIC32:      return "pic32";
        case EAPP_ARCH_MSP430:     return "msp430";
        case EAPP_ARCH_C28X:       return "c28x";
        case EAPP_ARCH_C6000:      return "c6000";
        case EAPP_ARCH_PRU:        return "pru";
        case EAPP_ARCH_RL78:       return "rl78";
        case EAPP_ARCH_RX:         return "rx";
        case EAPP_ARCH_TRICORE:    return "tricore";
        case EAPP_ARCH_C166:       return "c166";
        case EAPP_ARCH_MICROBLAZE: return "microblaze";
        case EAPP_ARCH_NIOS2:      return "nios2";
        case EAPP_ARCH_OPENRISC:   return "openrisc";
        case EAPP_ARCH_LM32:       return "lm32";
        case EAPP_ARCH_BLACKFIN:   return "blackfin";
        case EAPP_ARCH_SHARC:      return "sharc";
        case EAPP_ARCH_HEXAGON:    return "hexagon";
        case EAPP_ARCH_CEVA:       return "ceva";
        case EAPP_ARCH_ARC:        return "arc";
        case EAPP_ARCH_8051:       return "8051";
        case EAPP_ARCH_LOONGARCH:  return "loongarch";
        case EAPP_ARCH_PARISC:     return "parisc";
        case EAPP_ARCH_IA64:       return "ia64";
        case EAPP_ARCH_ALPHA:      return "alpha";
        case EAPP_ARCH_S390:       return "s390";
        case EAPP_ARCH_CRIS:       return "cris";
        case EAPP_ARCH_KALIMBA:    return "kalimba";
        case EAPP_ARCH_XTENSA:     return "xtensa";
        case EAPP_ARCH_COUNT:
        default:                   return "unknown";
    }
}

/* --------------------------------------------------------------------------
 * eos_pkg_state_name
 * -------------------------------------------------------------------------- */
const char* eos_pkg_state_name(eapp_state_t state)
{
    switch (state) {
        case EAPP_STATE_NOT_INSTALLED: return "not_installed";
        case EAPP_STATE_INSTALLED:     return "installed";
        case EAPP_STATE_RUNNING:       return "running";
        case EAPP_STATE_DISABLED:      return "disabled";
        case EAPP_STATE_UPDATING:      return "updating";
        case EAPP_STATE_ERROR:         return "error";
        default:                       return "unknown";
    }
}

/* --------------------------------------------------------------------------
 * eos_pkg_find — linear search by package_id
 * -------------------------------------------------------------------------- */
eapp_package_t* eos_pkg_find(const eapp_db_t *db, const char *package_id)
{
    if (!db || !package_id) return NULL;

    for (uint32_t i = 0; i < db->count; i++) {
        if (strncmp(db->packages[i].package_id, package_id, EAPP_MAX_NAME) == 0) {
            return (eapp_package_t *)&db->packages[i];
        }
    }
    return NULL;
}

/* --------------------------------------------------------------------------
 * eos_pkg_save_db — write DB struct to binary file
 * -------------------------------------------------------------------------- */
int eos_pkg_save_db(const eapp_db_t *db)
{
    if (!db) return -1;

    FILE *f = fopen(db->db_path, "wb");
    if (!f) {
        fprintf(stderr, "eos-pkg: cannot write database '%s'\n", db->db_path);
        return -1;
    }

    uint32_t db_magic = 0x45444200; /* "EDB\0" */
    uint32_t db_version = 1;
    fwrite(&db_magic, sizeof(db_magic), 1, f);
    fwrite(&db_version, sizeof(db_version), 1, f);
    fwrite(&db->count, sizeof(db->count), 1, f);

    for (uint32_t i = 0; i < db->count; i++) {
        fwrite(&db->packages[i], sizeof(eapp_package_t), 1, f);
    }

    fclose(f);
    return 0;
}

/* --------------------------------------------------------------------------
 * eos_pkg_load_db — read DB struct from binary file
 * -------------------------------------------------------------------------- */
int eos_pkg_load_db(eapp_db_t *db)
{
    if (!db) return -1;

    FILE *f = fopen(db->db_path, "rb");
    if (!f) {
        db->count = 0;
        return 0;
    }

    uint32_t db_magic = 0, db_version = 0;
    if (fread(&db_magic, sizeof(db_magic), 1, f) != 1 ||
        fread(&db_version, sizeof(db_version), 1, f) != 1) {
        fprintf(stderr, "eos-pkg: corrupt database header\n");
        fclose(f);
        db->count = 0;
        return -1;
    }

    if (db_magic != 0x45444200 || db_version != 1) {
        fprintf(stderr, "eos-pkg: invalid database (magic=0x%08X ver=%u)\n",
                db_magic, db_version);
        fclose(f);
        db->count = 0;
        return -1;
    }

    if (fread(&db->count, sizeof(db->count), 1, f) != 1) {
        fprintf(stderr, "eos-pkg: cannot read package count\n");
        fclose(f);
        db->count = 0;
        return -1;
    }

    if (db->count > EAPP_MAX_PACKAGES) {
        fprintf(stderr, "eos-pkg: database has %u packages (max %d)\n",
                db->count, EAPP_MAX_PACKAGES);
        fclose(f);
        db->count = 0;
        return -1;
    }

    /* Every record is held to the rules install enforces on a header: name
     * and package_id are single path components, and install_path is the
     * one install would have built from them. A record that fails is a
     * record an earlier version of this tool wrote from an unvalidated
     * header, and remove() and stop() must not act on it; it is dropped
     * here, with a message, and the next save writes the db without it. */
    uint32_t kept = 0;
    for (uint32_t i = 0; i < db->count; i++) {
        eapp_package_t *rec = &db->packages[kept];
        char expected[EAPP_MAX_PATH];
        if (fread(rec, sizeof(eapp_package_t), 1, f) != 1) {
            fprintf(stderr, "eos-pkg: truncated database at package %u\n", i);
            db->count = kept;
            fclose(f);
            return -1;
        }
        if (!eos_pkg_field_is_component(rec->name, sizeof(rec->name)) ||
            !eos_pkg_field_is_component(rec->package_id, sizeof(rec->package_id))) {
            fprintf(stderr, "eos-pkg: dropping database record %u: its name fields are "
                            "not valid names\n", i);
            memset(rec, 0, sizeof(*rec));
            continue;
        }
        snprintf(expected, sizeof(expected), "%s%c%s",
                 db->apps_dir, EOS_PATH_SEP, rec->package_id);
        if (strncmp(rec->install_path, expected, sizeof(rec->install_path)) != 0) {
            fprintf(stderr, "eos-pkg: dropping database record '%s': its install path is "
                            "not %s\n", rec->package_id, expected);
            memset(rec, 0, sizeof(*rec));
            continue;
        }
        kept++;
    }
    db->count = kept;

    fclose(f);
    return 0;
}

/* --------------------------------------------------------------------------
 * eos_pkg_init — initialize package database
 * -------------------------------------------------------------------------- */
int eos_pkg_init(eapp_db_t *db, const char *apps_dir)
{
    if (!db || !apps_dir) return -1;

    memset(db, 0, sizeof(eapp_db_t));
    snprintf(db->apps_dir, EAPP_MAX_PATH, "%s", apps_dir);
    snprintf(db->db_path, EAPP_MAX_PATH, "%s%c.eapp_db", apps_dir, EOS_PATH_SEP);

    struct stat st;
    if (stat(apps_dir, &st) != 0) {
        if (eos_mkdir_recursive(apps_dir) != 0) {
            if (stat(apps_dir, &st) != 0) {
                fprintf(stderr, "eos-pkg: cannot create apps directory '%s'\n", apps_dir);
                return -1;
            }
        }
    }

    return eos_pkg_load_db(db);
}

/* --------------------------------------------------------------------------
 * eos_pkg_verify — validate .eapp file header, hash, and signature
 * -------------------------------------------------------------------------- */
/* Pre-authentication allocation bound (S-04). The binary and the resources
 * blob are both read into memory before the envelope signature is checked,
 * so this runs on the header's declared sizes, before any allocation.
 * The bound is on the combined size: both blobs are live at once while the
 * signature is checked. The sum is 64-bit, so two near-4 GiB declarations
 * cannot wrap past the bound. */
int eos_pkg_check_payload_sizes(uint32_t binary_size, uint32_t resources_size)
{
    uint64_t total = (uint64_t)binary_size + (uint64_t)resources_size;
    return total <= (uint64_t)EOS_PKG_MAX_PAYLOAD_BYTES ? 0 : -1;
}

int eos_pkg_verify(const char *eapp_path)
{
    if (!eapp_path) return -1;

    FILE *f = fopen(eapp_path, "rb");
    if (!f) {
        fprintf(stderr, "eos-pkg: cannot open '%s'\n", eapp_path);
        return -1;
    }

    eapp_header_t hdr;
    if (fread(&hdr, sizeof(hdr), 1, f) != 1) {
        fprintf(stderr, "eos-pkg: cannot read header from '%s'\n", eapp_path);
        fclose(f);
        return -1;
    }

    if (hdr.magic != EAPP_MAGIC) {
        fprintf(stderr, "eos-pkg: invalid magic 0x%08X (expected 0x%08X)\n",
                hdr.magic, EAPP_MAGIC);
        fclose(f);
        return -1;
    }

    if (hdr.version != EAPP_VERSION) {
        fprintf(stderr, "eos-pkg: unsupported version %u (expected %u)\n",
                hdr.version, EAPP_VERSION);
        fclose(f);
        return -1;
    }

    if (hdr.binary_size == 0) {
        fprintf(stderr, "eos-pkg: package has no binary data\n");
        fclose(f);
        return -1;
    }

    /* Before the allocation below, and before the signature: the sizes are
     * still unauthenticated claims at this point. */
    if (eos_pkg_check_payload_sizes(hdr.binary_size, hdr.resources_size) != 0) {
        fprintf(stderr, "eos-pkg: package payload (%u binary + %u resources bytes) "
                        "exceeds the pre-authentication limit (%u bytes)\n",
                hdr.binary_size, hdr.resources_size,
                (unsigned)EOS_PKG_MAX_PAYLOAD_BYTES);
        fclose(f);
        return -1;
    }

    if (fseek(f, hdr.binary_offset, SEEK_SET) != 0) {
        fprintf(stderr, "eos-pkg: cannot seek to binary at offset %u\n", hdr.binary_offset);
        fclose(f);
        return -1;
    }

    uint8_t *binary_data = (uint8_t *)malloc(hdr.binary_size);
    if (!binary_data) {
        fprintf(stderr, "eos-pkg: out of memory (%u bytes)\n", hdr.binary_size);
        fclose(f);
        return -1;
    }

    if (fread(binary_data, 1, hdr.binary_size, f) != hdr.binary_size) {
        fprintf(stderr, "eos-pkg: cannot read binary data (%u bytes)\n", hdr.binary_size);
        free(binary_data);
        fclose(f);
        return -1;
    }

    uint8_t computed_hash[EAPP_HASH_LEN];
    EosSha256 sha_ctx;
    eos_sha256_init(&sha_ctx);
    eos_sha256_update(&sha_ctx, binary_data, hdr.binary_size);
    eos_sha256_final(&sha_ctx, computed_hash);

    if (memcmp(computed_hash, hdr.hash, EAPP_HASH_LEN) != 0) {
        fprintf(stderr, "eos-pkg: hash mismatch — package may be corrupted\n");
        free(binary_data);
        fclose(f);
        return -1;
    }

    /* The signature covers the envelope, so the resources blob must be read
     * for the check even though verify prints nothing about it. */
    uint8_t *res_data = eos_pkg_read_blob(f, hdr.resources_offset,
                                          hdr.resources_size);

    if (eos_pkg_check_signature(&hdr, binary_data, hdr.binary_size,
                                res_data, hdr.resources_size) != 0) {
        free(res_data);
        free(binary_data);
        fclose(f);
        return -1;
    }

    free(res_data);

    /* After the signature, so an unsigned package is reported as unsigned.
     * Before anything prints or joins the fields. */
    if (eos_pkg_check_header_names(&hdr) != 0) {
        free(binary_data);
        fclose(f);
        return -1;
    }

    free(binary_data);
    fclose(f);

    printf("eos-pkg: '%s' verified OK\n", eapp_path);
    printf("  Name:    %s\n", hdr.name);
    printf("  ID:      %s\n", hdr.package_id);
    printf("  Version: %u.%u.%u\n", hdr.ver_major, hdr.ver_minor, hdr.ver_patch);
    printf("  Archs:   %u\n", hdr.arch_count);
    printf("  Binary:  %u bytes at offset %u\n", hdr.binary_size, hdr.binary_offset);
    printf("  Hash:    OK (SHA-256)\n");
    printf("  Sig:     OK (Ed25519 over v2 envelope)\n");

    return 0;
}

/* --------------------------------------------------------------------------
 * eos_pkg_install — install a .eapp package
 * -------------------------------------------------------------------------- */
int eos_pkg_install(eapp_db_t *db, const char *eapp_path)
{
    if (!db || !eapp_path) return -1;

    FILE *f = fopen(eapp_path, "rb");
    if (!f) {
        fprintf(stderr, "eos-pkg: cannot open '%s'\n", eapp_path);
        return -1;
    }

    eapp_header_t hdr;
    if (fread(&hdr, sizeof(hdr), 1, f) != 1) {
        fprintf(stderr, "eos-pkg: cannot read header from '%s'\n", eapp_path);
        fclose(f);
        return -1;
    }

    if (hdr.magic != EAPP_MAGIC) {
        fprintf(stderr, "eos-pkg: invalid package (bad magic)\n");
        fclose(f);
        return -1;
    }

    if (hdr.version != EAPP_VERSION) {
        fprintf(stderr, "eos-pkg: unsupported package version %u\n", hdr.version);
        fclose(f);
        return -1;
    }

    /* Before the fields are printed or looked up. verify() checks them after
     * the signature because there the message is the product; here nothing
     * is said about the package before the signature except the line below,
     * so the check goes first and covers it. */
    if (eos_pkg_check_header_names(&hdr) != 0) {
        fclose(f);
        return -1;
    }

    if (eos_pkg_find(db, hdr.package_id) != NULL) {
        fprintf(stderr, "eos-pkg: '%s' is already installed (use 'update' to upgrade)\n",
                hdr.package_id);
        fclose(f);
        return -1;
    }

    if (db->count >= EAPP_MAX_PACKAGES) {
        fprintf(stderr, "eos-pkg: package limit reached (%d)\n", EAPP_MAX_PACKAGES);
        fclose(f);
        return -1;
    }

    eapp_arch_t host_arch = eos_pkg_detect_arch();
    if (host_arch < EAPP_ARCH_COUNT && !hdr.supported_archs[host_arch]) {
        fprintf(stderr, "eos-pkg: package does not support host architecture '%s'\n",
                eos_pkg_arch_name(host_arch));
        fclose(f);
        return -1;
    }

    if (hdr.binary_size == 0 || hdr.binary_offset == 0) {
        fprintf(stderr, "eos-pkg: package has no binary payload\n");
        fclose(f);
        return -1;
    }

    /* Before the allocation below, and before the signature: the sizes are
     * still unauthenticated claims at this point. */
    if (eos_pkg_check_payload_sizes(hdr.binary_size, hdr.resources_size) != 0) {
        fprintf(stderr, "eos-pkg: package payload (%u binary + %u resources bytes) "
                        "exceeds the pre-authentication limit (%u bytes)\n",
                hdr.binary_size, hdr.resources_size,
                (unsigned)EOS_PKG_MAX_PAYLOAD_BYTES);
        fclose(f);
        return -1;
    }

    if (fseek(f, hdr.binary_offset, SEEK_SET) != 0) {
        fprintf(stderr, "eos-pkg: cannot seek to binary data\n");
        fclose(f);
        return -1;
    }

    uint8_t *binary_data = (uint8_t *)malloc(hdr.binary_size);
    if (!binary_data) {
        fprintf(stderr, "eos-pkg: out of memory\n");
        fclose(f);
        return -1;
    }

    if (fread(binary_data, 1, hdr.binary_size, f) != hdr.binary_size) {
        fprintf(stderr, "eos-pkg: truncated binary data\n");
        free(binary_data);
        fclose(f);
        return -1;
    }

    uint8_t computed_hash[EAPP_HASH_LEN];
    EosSha256 sha_ctx;
    eos_sha256_init(&sha_ctx);
    eos_sha256_update(&sha_ctx, binary_data, hdr.binary_size);
    eos_sha256_final(&sha_ctx, computed_hash);
    if (memcmp(computed_hash, hdr.hash, EAPP_HASH_LEN) != 0) {
        fprintf(stderr, "eos-pkg: hash verification failed\n");
        free(binary_data);
        fclose(f);
        return -1;
    }

    /* The signature covers the envelope: header (signature zeroed), binary,
     * resources. Read the resources now; a declared-but-unreadable blob
     * yields NULL, which the digest treats as absent and the signature then
     * fails to match -- fail-closed. The package file is not needed after
     * this point. */
    uint8_t *res_data = eos_pkg_read_blob(f, hdr.resources_offset,
                                          hdr.resources_size);
    fclose(f);

    if (eos_pkg_check_signature(&hdr, binary_data, hdr.binary_size,
                                res_data, hdr.resources_size) != 0) {
        free(res_data);
        free(binary_data);
        return -1;
    }

    char install_dir[EAPP_MAX_PATH];
    snprintf(install_dir, EAPP_MAX_PATH, "%s%c%s",
             db->apps_dir, EOS_PATH_SEP, hdr.package_id);

    if (eos_mkdir_recursive(install_dir) != 0) {
        struct stat st;
        if (stat(install_dir, &st) != 0) {
            fprintf(stderr, "eos-pkg: cannot create '%s'\n", install_dir);
            free(res_data);
            free(binary_data);
            return -1;
        }
    }

    char binary_path[EAPP_MAX_PATH];
    snprintf(binary_path, EAPP_MAX_PATH, "%s%c%s",
             install_dir, EOS_PATH_SEP, hdr.name);

    FILE *fbin = fopen(binary_path, "wb");
    if (!fbin) {
        fprintf(stderr, "eos-pkg: cannot create binary '%s'\n", binary_path);
        free(res_data);
        free(binary_data);
        return -1;
    }

    if (fwrite(binary_data, 1, hdr.binary_size, fbin) != hdr.binary_size) {
        fprintf(stderr, "eos-pkg: failed to write binary\n");
        fclose(fbin);
        free(res_data);
        free(binary_data);
        return -1;
    }
    fclose(fbin);

#ifndef _WIN32
    chmod(binary_path, 0755);
#endif

    /* res_data was read (and signature-checked) above; reuse it instead of
     * re-reading from the package file. */
    if (res_data) {
        char res_path[EAPP_MAX_PATH];
        snprintf(res_path, EAPP_MAX_PATH, "%s%cresources", install_dir, EOS_PATH_SEP);
        eos_mkdir_recursive(res_path);

        char res_file[EAPP_MAX_PATH];
        snprintf(res_file, EAPP_MAX_PATH, "%s%cdata.bin",
                 res_path, EOS_PATH_SEP);
        FILE *fres = fopen(res_file, "wb");
        if (fres) {
            if (fwrite(res_data, 1, hdr.resources_size, fres) != hdr.resources_size)
                fprintf(stderr, "eos-pkg: warning -- short write on resources\n");
            fclose(fres);
        }
    }

    free(res_data);
    free(binary_data);

    eapp_package_t *pkg = &db->packages[db->count];
    memset(pkg, 0, sizeof(eapp_package_t));
    strncpy(pkg->name, hdr.name, EAPP_MAX_NAME - 1);
    strncpy(pkg->package_id, hdr.package_id, EAPP_MAX_NAME - 1);
    strncpy(pkg->install_path, install_dir, EAPP_MAX_PATH - 1);
    pkg->ver_major = hdr.ver_major;
    pkg->ver_minor = hdr.ver_minor;
    pkg->ver_patch = hdr.ver_patch;
    pkg->capabilities = hdr.capabilities;
    pkg->arch = host_arch;
    pkg->state = EAPP_STATE_INSTALLED;
    pkg->installed_size = hdr.binary_size + hdr.resources_size;
    pkg->install_time = (uint32_t)time(NULL);
    pkg->has_gui = hdr.has_gui;
    pkg->has_cli = hdr.has_cli;
    db->count++;

    if (eos_pkg_save_db(db) != 0) {
        fprintf(stderr, "eos-pkg: warning — failed to save database\n");
    }

    printf("eos-pkg: installed '%s' v%u.%u.%u (%s)\n",
           pkg->name, pkg->ver_major, pkg->ver_minor, pkg->ver_patch,
           eos_pkg_arch_name(pkg->arch));
    printf("  Path: %s\n", install_dir);

    return 0;
}

/* --------------------------------------------------------------------------
 * eos_pkg_remove — uninstall a package
 * -------------------------------------------------------------------------- */
int eos_pkg_remove(eapp_db_t *db, const char *package_id)
{
    if (!db || !package_id) return -1;

    eapp_package_t *pkg = eos_pkg_find(db, package_id);
    if (!pkg) {
        fprintf(stderr, "eos-pkg: package '%s' not found\n", package_id);
        return -1;
    }

    if (pkg->state == EAPP_STATE_RUNNING) {
        fprintf(stderr, "eos-pkg: cannot remove '%s' — still running (stop it first)\n",
                package_id);
        return -1;
    }

    if (strlen(pkg->install_path) > 0) {
        /* load_db() held the record to this already; hold it again here,
         * where the directory tree is actually removed. */
        char expected[EAPP_MAX_PATH];
        snprintf(expected, sizeof(expected), "%s%c%s",
                 db->apps_dir, EOS_PATH_SEP, pkg->package_id);
        if (strncmp(pkg->install_path, expected, sizeof(pkg->install_path)) != 0) {
            fprintf(stderr, "eos-pkg: refusing to remove '%s': it is not the install "
                            "directory of '%s'\n", pkg->install_path, package_id);
            return -1;
        }
        if (eos_rmdir_recursive(pkg->install_path) != 0) {
            fprintf(stderr, "eos-pkg: warning — could not fully remove '%s'\n",
                    pkg->install_path);
        }
    }

    printf("eos-pkg: removed '%s' v%u.%u.%u\n",
           pkg->name, pkg->ver_major, pkg->ver_minor, pkg->ver_patch);

    uint32_t idx = (uint32_t)(pkg - db->packages);
    for (uint32_t i = idx; i < db->count - 1; i++) {
        db->packages[i] = db->packages[i + 1];
    }
    memset(&db->packages[db->count - 1], 0, sizeof(eapp_package_t));
    db->count--;

    if (eos_pkg_save_db(db) != 0) {
        fprintf(stderr, "eos-pkg: warning — failed to save database\n");
    }

    return 0;
}

/* --------------------------------------------------------------------------
 * eos_pkg_update — atomic update (keep old until new verified)
 * -------------------------------------------------------------------------- */
int eos_pkg_update(eapp_db_t *db, const char *eapp_path)
{
    if (!db || !eapp_path) return -1;

    FILE *f = fopen(eapp_path, "rb");
    if (!f) {
        fprintf(stderr, "eos-pkg: cannot open '%s'\n", eapp_path);
        return -1;
    }

    eapp_header_t hdr;
    if (fread(&hdr, sizeof(hdr), 1, f) != 1 || hdr.magic != EAPP_MAGIC) {
        fprintf(stderr, "eos-pkg: invalid package file\n");
        fclose(f);
        return -1;
    }
    fclose(f);

    /* This copy of the header is the one everything below uses; verify()
     * re-opens the file and validates its own, which says nothing about
     * this one if the file changed in between. */
    if (eos_pkg_check_header_names(&hdr) != 0) return -1;

    /* Verify before the lookup, so an unverifiable package is not told
     * whether its package_id is installed. */
    if (eos_pkg_verify(eapp_path) != 0) {
        fprintf(stderr, "eos-pkg: new package failed verification — update aborted\n");
        return -1;
    }

    eapp_package_t *existing = eos_pkg_find(db, hdr.package_id);
    if (!existing) {
        fprintf(stderr, "eos-pkg: '%s' is not installed (use 'install' instead)\n",
                hdr.package_id);
        return -1;
    }

    existing->state = EAPP_STATE_UPDATING;
    eos_pkg_save_db(db);

    uint8_t old_major = existing->ver_major;
    uint8_t old_minor = existing->ver_minor;
    uint8_t old_patch = existing->ver_patch;

    if (eos_pkg_remove(db, hdr.package_id) != 0) {
        fprintf(stderr, "eos-pkg: failed to remove old version — update aborted\n");
        return -1;
    }

    if (eos_pkg_install(db, eapp_path) != 0) {
        fprintf(stderr, "eos-pkg: failed to install new version — CRITICAL: old version removed\n");
        return -1;
    }

    printf("eos-pkg: updated '%s' from v%u.%u.%u to v%u.%u.%u\n",
           hdr.package_id, old_major, old_minor, old_patch,
           hdr.ver_major, hdr.ver_minor, hdr.ver_patch);

    return 0;
}

/* --------------------------------------------------------------------------
 * eos_pkg_list — print table of installed packages
 * -------------------------------------------------------------------------- */
int eos_pkg_list(const eapp_db_t *db)
{
    if (!db) return -1;

    if (db->count == 0) {
        printf("eos-pkg: no packages installed\n");
        return 0;
    }

    printf("%-24s %-10s %-14s %-10s %-8s %-5s\n",
           "NAME", "VERSION", "PACKAGE ID", "STATE", "SIZE", "ARCH");
    printf("%-24s %-10s %-14s %-10s %-8s %-5s\n",
           "------------------------", "----------", "--------------",
           "----------", "--------", "-----");

    for (uint32_t i = 0; i < db->count; i++) {
        const eapp_package_t *pkg = &db->packages[i];
        char ver[16];
        snprintf(ver, sizeof(ver), "%u.%u.%u",
                 pkg->ver_major, pkg->ver_minor, pkg->ver_patch);

        char size_str[16];
        eos_format_size(pkg->installed_size, size_str, sizeof(size_str));

        char id_short[15];
        strncpy(id_short, pkg->package_id, 14);
        id_short[14] = '\0';

        printf("%-24s %-10s %-14s %-10s %-8s %-5s\n",
               pkg->name, ver, id_short,
               eos_pkg_state_name(pkg->state),
               size_str,
               eos_pkg_arch_name(pkg->arch));
    }

    printf("\n%u package(s) installed.\n", db->count);
    return 0;
}

/* --------------------------------------------------------------------------
 * eos_pkg_info — detailed info for one package
 * -------------------------------------------------------------------------- */
int eos_pkg_info(const eapp_db_t *db, const char *package_id)
{
    if (!db || !package_id) return -1;

    const eapp_package_t *pkg = eos_pkg_find(db, package_id);
    if (!pkg) {
        fprintf(stderr, "eos-pkg: package '%s' not found\n", package_id);
        return -1;
    }

    char size_str[16];
    eos_format_size(pkg->installed_size, size_str, sizeof(size_str));

    char time_str[64];
    time_t t = (time_t)pkg->install_time;
    struct tm *tm_info = localtime(&t);
    if (tm_info) {
        strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", tm_info);
    } else {
        snprintf(time_str, sizeof(time_str), "%u", pkg->install_time);
    }

    printf("Package:       %s\n", pkg->name);
    printf("ID:            %s\n", pkg->package_id);
    printf("Version:       %u.%u.%u\n", pkg->ver_major, pkg->ver_minor, pkg->ver_patch);
    printf("State:         %s\n", eos_pkg_state_name(pkg->state));
    printf("Architecture:  %s\n", eos_pkg_arch_name(pkg->arch));
    printf("Size:          %s (%u bytes)\n", size_str, pkg->installed_size);
    printf("Install Path:  %s\n", pkg->install_path);
    printf("Install Time:  %s\n", time_str);
    printf("GUI:           %s\n", pkg->has_gui ? "yes" : "no");
    printf("CLI:           %s\n", pkg->has_cli ? "yes" : "no");
    printf("Capabilities:  ");
    eos_print_capabilities(pkg->capabilities);
    printf("\n");

    return 0;
}

/* --------------------------------------------------------------------------
 * The recorded-PID file (foundation PR-EOS-5, S-07)
 *
 * run() forks/spawns the binary and used to print the child PID and drop
 * it: the record had no PID field, no file held one, and run() never
 * saved the database, so even the RUNNING state was lost across CLI
 * invocations. stop() then ran `pkill -f -- <name>` -- a full-command-
 * line regex against every process, with '.' (a wildcard) in the name
 * charset -- so it could kill unrelated processes whose command line
 * contained the name and miss the package itself.
 *
 * run() now writes the child PID to <install_path>/.eos-pkg.pid and
 * persists the RUNNING state, and stop() signals exactly that PID. A
 * pidfile -- not a new eapp_package_t field -- keeps the version-1
 * .eapp_db record format untouched, so databases written by earlier
 * versions keep parsing. The file lives inside the install directory,
 * so remove() takes it with the tree and update() takes it with the old
 * version. Its content is one decimal PID, a space, the process start
 * time, and a newline; anything else is a corrupt record and stop()
 * refuses to act on it. The start time is the identity check against
 * PID reuse: stop() verifies the live process started when run()
 * recorded it, and refuses to signal a recycled PID. A pidfile written
 * before start times were recorded holds only the PID; stop() accepts
 * that older form and skips the check (start time 0 means "not
 * recorded"). A start time of 0 also means the platform could not
 * supply one, so the check is skipped there too rather than failing a
 * stop that is otherwise safe.
 * -------------------------------------------------------------------------- */
#define EOS_PKG_PIDFILE_NAME ".eos-pkg.pid"
#define EOS_PKG_STOP_GRACE_MS 2000

static int eos_pkg_pidfile_path(const eapp_package_t *pkg, char *out, size_t out_sz)
{
    int n = snprintf(out, out_sz, "%s%c%s",
                     pkg->install_path, EOS_PATH_SEP, EOS_PKG_PIDFILE_NAME);
    if (n < 0 || (size_t)n >= out_sz) return -1;
    return 0;
}

static int eos_pkg_write_pidfile(const eapp_package_t *pkg, long long pid,
                                 long long start)
{
    char path[EAPP_MAX_PATH + sizeof(EOS_PKG_PIDFILE_NAME) + 2];
    FILE *f;

    if (eos_pkg_pidfile_path(pkg, path, sizeof(path)) != 0) return -1;
    /* The pidfile names the process stop() will signal, so it must not
     * be world-writable: anyone able to rewrite it could point stop() at
     * an arbitrary PID. fopen("w") would create it 0666, so create it
     * 0600 explicitly (the mode is the point, not the open call). */
#ifdef _WIN32
    {
        int fd = _open(path, _O_WRONLY | _O_CREAT | _O_TRUNC, _S_IREAD | _S_IWRITE);
        if (fd < 0) return -1;
        f = _fdopen(fd, "w");
        if (!f) {
            _close(fd);
            return -1;
        }
    }
#else
    {
        int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
        if (fd < 0) return -1;
        f = fdopen(fd, "w");
        if (!f) {
            close(fd);
            return -1;
        }
    }
#endif
    (void)fprintf(f, "%lld %lld\n", pid, start);
    if (fclose(f) != 0) {
        remove(path);
        return -1;
    }
    return 0;
}

/* The PID run() recorded, or -1 when there is no usable record: no file,
 * an unreadable file, a non-numeric line, a non-positive value, or
 * trailing junk after the numbers. The process start time recorded
 * alongside it is returned through start_out, or 0 when the file holds
 * only the PID (written before start times were recorded) -- 0 means
 * "no identity recorded", and stop() skips the check then. */
static long long eos_pkg_read_pidfile(const eapp_package_t *pkg, long long *start_out)
{
    char path[EAPP_MAX_PATH + sizeof(EOS_PKG_PIDFILE_NAME) + 2];
    char buf[64];
    char *end = NULL;
    long long pid;
    long long start = 0;
    FILE *f;

    if (eos_pkg_pidfile_path(pkg, path, sizeof(path)) != 0) return -1;
    f = fopen(path, "r");
    if (!f) return -1;
    if (fgets(buf, sizeof(buf), f) == NULL) {
        fclose(f);
        return -1;
    }
    fclose(f);
    pid = strtoll(buf, &end, 10);
    if (end == buf || pid <= 0) return -1;
    while (*end == ' ' || *end == '\t') end++;
    if (*end != '\n' && *end != '\0') {
        /* A second field: the process start time recorded with the PID. */
        char *num = end;
        start = strtoll(end, &end, 10);
        if (end == num || start < 0) return -1;
        while (*end == ' ' || *end == '\t') end++;
        if (*end != '\n' && *end != '\0') return -1;
    }
    if (start_out) *start_out = start;
    return pid;
}

#ifdef _WIN32
/* The creation time of the process behind h, as seconds since the Unix
 * epoch, or 0 when it cannot be read. The identity stop() checks the
 * recorded start time against. */
static long long eos_pkg_process_start_time(HANDLE h)
{
    FILETIME ft_create, ft_exit, ft_kernel, ft_user;
    ULARGE_INTEGER v;
    if (!GetProcessTimes(h, &ft_create, &ft_exit, &ft_kernel, &ft_user)) return 0;
    v.LowPart = ft_create.dwLowDateTime;
    v.HighPart = ft_create.dwHighDateTime;
    /* FILETIME counts 100ns ticks since 1601-01-01; the Unix epoch is
     * 11644473600 seconds later. */
    if (v.QuadPart < 116444736000000000ULL) return 0;
    return (long long)((v.QuadPart - 116444736000000000ULL) / 10000000ULL);
}
#endif

/* The recorded process is already gone: drop the record and the state,
 * and report the package stopped rather than failing. */
static int eos_pkg_stop_clear_dead(const eapp_db_t *db, eapp_package_t *pkg,
                                   const char *pid_path)
{
    remove(pid_path);
    pkg->state = EAPP_STATE_INSTALLED;
    if (eos_pkg_save_db(db) != 0) {
        fprintf(stderr, "eos-pkg: warning -- failed to save database\n");
    }
    printf("eos-pkg: stopped '%s' (process already exited)\n", pkg->name);
    return 0;
}

#if defined(__linux__) || defined(__APPLE__) || defined(__unix__)
/* True when pid no longer names a live process. A child of this process
 * is reaped when found dead, so a zombie is not mistaken for alive; a
 * process that is not our child is observed with kill(pid, 0). */
static bool eos_pkg_pid_is_gone(pid_t pid)
{
    int status;
    if (waitpid(pid, &status, WNOHANG) == pid) return true;
    if (kill(pid, 0) != 0 && errno == ESRCH) return true;
    return false;
}

/* Poll until pid is gone, or the timeout (milliseconds) runs out. */
static int eos_pkg_wait_pid_gone(pid_t pid, int timeout_ms)
{
    int waited = 0;
    while (waited < timeout_ms) {
        if (eos_pkg_pid_is_gone(pid)) return 0;
        usleep(50000);
        waited += 50;
    }
    return eos_pkg_pid_is_gone(pid) ? 0 : -1;
}

/* The start time of pid, in a platform unit that is stable for the life
 * of the process, or 0 when it cannot be read. Only ever compared
 * against a value read the same way, so the unit does not matter:
 * Linux reads /proc/<pid>/stat field 22 (clock ticks since boot),
 * macOS reads the process start time via sysctl, and other Unix
 * platforms report 0, which makes stop() skip the check. */
#if defined(__linux__)
static long long eos_pkg_pid_start_time(pid_t pid)
{
    char path[64];
    char buf[1024];
    char *p;
    char *end = NULL;
    FILE *f;
    int field;

    if (snprintf(path, sizeof(path), "/proc/%d/stat", (int)pid) < 0) return 0;
    f = fopen(path, "r");
    if (!f) return 0;
    if (fgets(buf, sizeof(buf), f) == NULL) {
        fclose(f);
        return 0;
    }
    fclose(f);
    /* The comm field is parenthesised and may itself contain spaces or
     * ')', so start after the last one: field 3 (state) is the first
     * token after it, and the start time is field 22, the 20th token. */
    p = strrchr(buf, ')');
    if (!p) return 0;
    p++;
    for (field = 3; field <= 22; field++) {
        long long start;
        while (*p == ' ') p++;
        if (*p == '\0') return 0;
        if (field == 22) {
            start = strtoll(p, &end, 10);
            if (end == p || start < 0) return 0;
            return start;
        }
        while (*p != ' ' && *p != '\0') p++;
    }
    return 0;
}
#elif defined(__APPLE__)
static long long eos_pkg_pid_start_time(pid_t pid)
{
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)pid };
    struct kinfo_proc kp;
    size_t len = sizeof(kp);
    if (sysctl(mib, 4, &kp, &len, NULL, 0) != 0) return 0;
    return (long long)kp.kp_proc.p_starttime.tv_sec;
}
#else
static long long eos_pkg_pid_start_time(pid_t pid)
{
    (void)pid;
    return 0;
}
#endif
#endif

/* --------------------------------------------------------------------------
 * eos_pkg_run — launch a package binary
 * -------------------------------------------------------------------------- */
/* Capabilities this loader build can actually enforce on a child process
 * (foundation PR-EOS-3, S-03). The #162 envelope signs the capabilities,
 * so the bits are authentic -- but signing is not enforcement, and this
 * translation unit has no confinement mechanism to enforce them with: no
 * seccomp, landlock, namespace, uid separation, or chroot, on any target
 * it builds for. The child is fork+execv'd (or spawned) with the caller's
 * full privileges, so a "network" package today gets the whole network,
 * or nothing. The answer is therefore none, on every platform, and
 * eos_pkg_run() refuses any package that declares a capability rather
 * than run it unenforced.
 *
 * This function is the extension point: a platform that gains a real
 * confinement mechanism adds its bits here AND the matching child-side
 * enforcement in eos_pkg_run() next to the fork/spawn, in the same change,
 * so the mask and the mechanism can never drift apart. Until then the
 * mask stays 0 and the gate stays a refusal. */
static uint32_t eos_pkg_enforceable_capabilities(void)
{
    return 0;
}

int eos_pkg_run(const eapp_db_t *db, const char *package_id, int argc, char **argv)
{
    if (!db || !package_id) return -1;

    eapp_package_t *pkg = eos_pkg_find(db, package_id);
    if (!pkg) {
        fprintf(stderr, "eos-pkg: package '%s' not found\n", package_id);
        return -1;
    }

    if (pkg->state == EAPP_STATE_DISABLED) {
        fprintf(stderr, "eos-pkg: package '%s' is disabled\n", package_id);
        return -1;
    }

    if (pkg->state == EAPP_STATE_RUNNING) {
        fprintf(stderr, "eos-pkg: package '%s' is already running\n", package_id);
        return -1;
    }

    /* Capability enforcement: the signed capabilities are the contract, and
     * this loader cannot confine the child to them, so refuse what cannot
     * be enforced -- before the binary is touched. A package that declares
     * a capability this loader does not know is refused on the same
     * grounds: an unknown capability must never run unenforced by
     * accident. The package stays installed: the refusal is about this
     * loader, not the package, so its state is left alone. */
    {
        uint32_t unknown = pkg->capabilities & ~EAPP_CAP_KNOWN_MASK;
        uint32_t unenforceable = pkg->capabilities & ~eos_pkg_enforceable_capabilities();
        if (unknown != 0) {
            fprintf(stderr, "eos-pkg: refusing to run '%s': unknown capability "
                            "bits set (0x%08X); a capability this loader does "
                            "not know cannot be enforced\n",
                    package_id, unknown);
            return -1;
        }
        if (unenforceable != 0) {
            fprintf(stderr, "eos-pkg: refusing to run '%s': capabilities "
                            "0x%08X cannot be enforced by this loader -- it "
                            "runs packages with the caller's full privileges "
                            "and has no confinement mechanism\n",
                    package_id, unenforceable);
            return -1;
        }
    }

    char binary_path[EAPP_MAX_PATH];
    snprintf(binary_path, EAPP_MAX_PATH, "%s%c%s",
             pkg->install_path, EOS_PATH_SEP, pkg->name);

    if (eos_access(binary_path, F_OK) != 0) {
        fprintf(stderr, "eos-pkg: binary not found at '%s'\n", binary_path);
        pkg->state = EAPP_STATE_ERROR;
        return -1;
    }

#if defined(_WIN32)
    char **spawn_argv = (char **)malloc((size_t)(argc + 2) * sizeof(char *));
    if (!spawn_argv) {
        fprintf(stderr, "eos-pkg: out of memory\n");
        return -1;
    }
    spawn_argv[0] = binary_path;
    for (int i = 0; i < argc; i++) {
        spawn_argv[i + 1] = argv[i];
    }
    spawn_argv[argc + 1] = NULL;

    /* _spawnvp() with _P_NOWAIT returns a process HANDLE, not a PID:
     * the pidfile must hold the real PID, which stop() hands to
     * OpenProcess(). */
    intptr_t child = _spawnvp(_P_NOWAIT, binary_path, (const char *const *)spawn_argv);
    free(spawn_argv);

    if (child == -1) {
        fprintf(stderr, "eos-pkg: failed to launch '%s'\n", binary_path);
        pkg->state = EAPP_STATE_ERROR;
        return -1;
    }

    DWORD pid = GetProcessId((HANDLE)child);
    if (pid == 0) {
        fprintf(stderr, "eos-pkg: cannot get pid for '%s' -- stopping it\n",
                pkg->name);
        (void)TerminateProcess((HANDLE)child, 1);
        CloseHandle((HANDLE)child);
        pkg->state = EAPP_STATE_ERROR;
        return -1;
    }

    /* The start time is the identity stop() checks the PID against, so
     * it is read from the spawn handle before the handle is closed. */
    long long start = eos_pkg_process_start_time((HANDLE)child);

    /* Record the child before reporting it running: stop() signals
     * exactly this PID, and the record is what a later process uses to
     * find it. If the record cannot be written, the launch is undone
     * rather than reported as running with no way to stop it. */
    if (eos_pkg_write_pidfile(pkg, (long long)pid, start) != 0) {
        fprintf(stderr, "eos-pkg: cannot record pid %lu for '%s' -- stopping it\n",
                (unsigned long)pid, pkg->name);
        (void)TerminateProcess((HANDLE)child, 1);
        CloseHandle((HANDLE)child);
        pkg->state = EAPP_STATE_ERROR;
        return -1;
    }

    pkg->state = EAPP_STATE_RUNNING;
    printf("eos-pkg: launched '%s' (pid %lu)\n", pkg->name, (unsigned long)pid);
    if (eos_pkg_save_db(db) != 0) {
        /* A save failure used to leave the on-disk state INSTALLED with
         * a live child and a pidfile: a later stop() then refused on
         * the state guard and the child was manually-stoppable only.
         * Undo the launch instead, as the pidfile-failure path does. */
        char pid_path[EAPP_MAX_PATH + sizeof(EOS_PKG_PIDFILE_NAME) + 2];
        fprintf(stderr, "eos-pkg: failed to save database -- stopping '%s'\n",
                pkg->name);
        (void)TerminateProcess((HANDLE)child, 1);
        CloseHandle((HANDLE)child);
        if (eos_pkg_pidfile_path(pkg, pid_path, sizeof(pid_path)) == 0) {
            remove(pid_path);
        }
        pkg->state = EAPP_STATE_ERROR;
        return -1;
    }
    /* The spawn handle is no longer needed: stop() is usually a later
     * process and reaches the child by PID, not by this handle. */
    CloseHandle((HANDLE)child);

#elif defined(__linux__) || defined(__APPLE__) || defined(__unix__)
    pid_t pid = fork();
    if (pid < 0) {
        fprintf(stderr, "eos-pkg: fork failed\n");
        pkg->state = EAPP_STATE_ERROR;
        return -1;
    }

    if (pid == 0) {
        char **exec_argv = (char **)malloc((size_t)(argc + 2) * sizeof(char *));
        if (!exec_argv) _exit(127);

        exec_argv[0] = binary_path;
        for (int i = 0; i < argc; i++) {
            exec_argv[i + 1] = argv[i];
        }
        exec_argv[argc + 1] = NULL;

        execv(binary_path, exec_argv);
        fprintf(stderr, "eos-pkg: execv failed for '%s'\n", binary_path);
        free(exec_argv);
        _exit(127);
    }

    /* The start time is the identity stop() checks the PID against. */
    long long start = eos_pkg_pid_start_time(pid);

    /* Record the child before reporting it running: stop() signals
     * exactly this PID, and the record is what a later process uses to
     * find it. If the record cannot be written, the launch is undone
     * rather than reported as running with no way to stop it. */
    if (eos_pkg_write_pidfile(pkg, (long long)pid, start) != 0) {
        int status;
        fprintf(stderr, "eos-pkg: cannot record pid %d for '%s' -- stopping it\n",
                (int)pid, pkg->name);
        (void)kill(pid, SIGKILL);
        (void)waitpid(pid, &status, 0);
        pkg->state = EAPP_STATE_ERROR;
        return -1;
    }

    pkg->state = EAPP_STATE_RUNNING;
    printf("eos-pkg: launched '%s' (pid %d)\n", pkg->name, (int)pid);
    if (eos_pkg_save_db(db) != 0) {
        /* A save failure used to leave the on-disk state INSTALLED with
         * a live child and a pidfile: a later stop() then refused on
         * the state guard and the child was manually-stoppable only.
         * Undo the launch instead, as the pidfile-failure path does. */
        int status;
        char pid_path[EAPP_MAX_PATH + sizeof(EOS_PKG_PIDFILE_NAME) + 2];
        fprintf(stderr, "eos-pkg: failed to save database -- stopping '%s'\n",
                pkg->name);
        (void)kill(pid, SIGKILL);
        (void)waitpid(pid, &status, 0);
        if (eos_pkg_pidfile_path(pkg, pid_path, sizeof(pid_path)) == 0) {
            remove(pid_path);
        }
        pkg->state = EAPP_STATE_ERROR;
        return -1;
    }

#else
    fprintf(stderr, "eos-pkg: process launch not supported on this platform\n");
    fprintf(stderr, "  Binary: %s\n", binary_path);
    (void)argc; (void)argv;
    return -1;
#endif

    return 0;
}

/* --------------------------------------------------------------------------
 * eos_pkg_stop — stop a running package
 * -------------------------------------------------------------------------- */
int eos_pkg_stop(const eapp_db_t *db, const char *package_id)
{
    if (!db || !package_id) return -1;

    eapp_package_t *pkg = eos_pkg_find(db, package_id);
    if (!pkg) {
        fprintf(stderr, "eos-pkg: package '%s' not found\n", package_id);
        return -1;
    }

    if (pkg->state != EAPP_STATE_RUNNING) {
        fprintf(stderr, "eos-pkg: package '%s' is not running (state: %s)\n",
                package_id, eos_pkg_state_name(pkg->state));
        return -1;
    }

    /* Stop signals exactly the process run() recorded, by PID -- never by
     * name. A name is a pattern to pkill -f (and a wildcard at that: '.'
     * is in the name charset), so killing by name can signal unrelated
     * processes whose command line contains the name and miss the
     * package itself. With no PID record there is nothing safe to
     * signal: refuse, fail-closed, and leave the state alone. */
    char pid_path[EAPP_MAX_PATH + sizeof(EOS_PKG_PIDFILE_NAME) + 2];
    if (eos_pkg_pidfile_path(pkg, pid_path, sizeof(pid_path)) != 0) {
        fprintf(stderr, "eos-pkg: cannot stop '%s': install path too long for a pid record\n",
                pkg->name);
        return -1;
    }

    long long start = 0;
    long long pid_ll = eos_pkg_read_pidfile(pkg, &start);
    if (pid_ll <= 0) {
        fprintf(stderr, "eos-pkg: cannot stop '%s': no recorded process id "
                        "(the package was started before PIDs were recorded, "
                        "or its record is missing or corrupt); refusing to kill by name\n",
                pkg->name);
        return -1;
    }

#if defined(_WIN32)
    if (pid_ll > 0xFFFFFFFFLL) {
        fprintf(stderr, "eos-pkg: recorded pid %lld for '%s' is not a process id\n",
                pid_ll, pkg->name);
        return -1;
    }
    {
        /* PROCESS_QUERY_LIMITED_INFORMATION is for GetProcessTimes: the
         * start-time check that guards against a recycled PID. */
        HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE |
                               PROCESS_QUERY_LIMITED_INFORMATION,
                               FALSE, (DWORD)pid_ll);
        if (!h) {
            if (GetLastError() == ERROR_INVALID_PARAMETER) {
                /* No such process: the package is already gone. */
                return eos_pkg_stop_clear_dead(db, pkg, pid_path);
            }
            fprintf(stderr, "eos-pkg: cannot open process %lld for '%s' (error %lu)\n",
                    pid_ll, pkg->name, (unsigned long)GetLastError());
            return -1;
        }
        if (start != 0) {
            /* The recorded PID may have been recycled since run(): refuse
             * to signal a process that did not start when recorded. A
             * start time of 0 (unreadable, or an older pidfile) skips
             * the check rather than failing an otherwise safe stop. */
            long long now = eos_pkg_process_start_time(h);
            if (now != 0 && now != start) {
                fprintf(stderr, "eos-pkg: recorded process %lld for '%s' is not "
                                "the process that was started (start time "
                                "mismatch) -- refusing to signal a possibly "
                                "recycled process id\n",
                        pid_ll, pkg->name);
                CloseHandle(h);
                return -1;
            }
        }
        if (!TerminateProcess(h, 1)) {
            /* Capture the error before anything else runs: a later call
             * (WaitForSingleObject below) may clobber the last-error
             * value, and the printed code would be stale. */
            DWORD err = GetLastError();
            if (WaitForSingleObject(h, 0) != WAIT_OBJECT_0) {
                fprintf(stderr, "eos-pkg: cannot terminate process %lld for '%s' (error %lu)\n",
                        pid_ll, pkg->name, (unsigned long)err);
                CloseHandle(h);
                return -1;
            }
            /* It exited between the open and the terminate: already gone. */
        } else {
            /* TerminateProcess only starts the kill: if the process is
             * still there after the wait, do not claim it stopped --
             * leave the pidfile and the RUNNING state so a later
             * stop() can retry. */
            if (WaitForSingleObject(h, 5000) != WAIT_OBJECT_0) {
                fprintf(stderr, "eos-pkg: process %lld for '%s' is still running\n",
                        pid_ll, pkg->name);
                CloseHandle(h);
                return -1;
            }
        }
        CloseHandle(h);
    }

#elif defined(__linux__) || defined(__APPLE__) || defined(__unix__)
    if (pid_ll > (long long)INT_MAX) {
        fprintf(stderr, "eos-pkg: recorded pid %lld for '%s' is not a process id\n",
                pid_ll, pkg->name);
        return -1;
    }
    {
        pid_t pid = (pid_t)pid_ll;
        if (kill(pid, 0) != 0) {
            if (errno == ESRCH) {
                /* Already dead: clear the record, do not report failure. */
                return eos_pkg_stop_clear_dead(db, pkg, pid_path);
            }
            fprintf(stderr, "eos-pkg: cannot signal process %d for '%s': %s\n",
                    (int)pid, pkg->name, strerror(errno));
            return -1;
        }
        if (start != 0) {
            /* The recorded PID may have been recycled since run(): refuse
             * to signal a process that did not start when recorded. A
             * start time of 0 (unreadable, or an older pidfile) skips
             * the check rather than failing an otherwise safe stop. */
            long long now = eos_pkg_pid_start_time(pid);
            if (now != 0 && now != start) {
                fprintf(stderr, "eos-pkg: recorded process %d for '%s' is not "
                                "the process that was started (start time "
                                "mismatch) -- refusing to signal a possibly "
                                "recycled process id\n",
                        (int)pid, pkg->name);
                return -1;
            }
        }
        if (kill(pid, SIGTERM) != 0) {
            if (errno == ESRCH) {
                /* Died between the check and the signal: same, already gone. */
                return eos_pkg_stop_clear_dead(db, pkg, pid_path);
            }
            fprintf(stderr, "eos-pkg: cannot signal process %d for '%s': %s\n",
                    (int)pid, pkg->name, strerror(errno));
            return -1;
        }
        if (eos_pkg_wait_pid_gone(pid, EOS_PKG_STOP_GRACE_MS) != 0) {
            /* Still there after the grace period: escalate once. */
            if (kill(pid, SIGKILL) != 0 && errno != ESRCH) {
                fprintf(stderr, "eos-pkg: cannot kill process %d for '%s': %s\n",
                        (int)pid, pkg->name, strerror(errno));
                return -1;
            }
            if (eos_pkg_wait_pid_gone(pid, EOS_PKG_STOP_GRACE_MS) != 0) {
                fprintf(stderr, "eos-pkg: process %d for '%s' is still running\n",
                        (int)pid, pkg->name);
                return -1;
            }
        }
    }

#else
    fprintf(stderr, "eos-pkg: stop not supported on this platform\n");
    return -1;
#endif

    remove(pid_path);
    pkg->state = EAPP_STATE_INSTALLED;
    if (eos_pkg_save_db(db) != 0) {
        fprintf(stderr, "eos-pkg: warning -- failed to save database\n");
    }
    printf("eos-pkg: stopped '%s'\n", pkg->name);
    return 0;
}

/* --------------------------------------------------------------------------
 * eos_pkg_enable — re-enable a disabled package
 * -------------------------------------------------------------------------- */
int eos_pkg_enable(eapp_db_t *db, const char *package_id)
{
    if (!db || !package_id) return -1;

    eapp_package_t *pkg = eos_pkg_find(db, package_id);
    if (!pkg) {
        fprintf(stderr, "eos-pkg: package '%s' not found\n", package_id);
        return -1;
    }

    if (pkg->state == EAPP_STATE_NOT_INSTALLED) {
        fprintf(stderr, "eos-pkg: package '%s' is not installed\n", package_id);
        return -1;
    }

    if (pkg->state != EAPP_STATE_DISABLED) {
        fprintf(stderr, "eos-pkg: package '%s' is already enabled (state: %s)\n",
                package_id, eos_pkg_state_name(pkg->state));
        return 0;
    }

    pkg->state = EAPP_STATE_INSTALLED;
    eos_pkg_save_db(db);
    printf("eos-pkg: enabled '%s'\n", pkg->name);
    return 0;
}

/* --------------------------------------------------------------------------
 * eos_pkg_disable — disable a package (prevent running)
 * -------------------------------------------------------------------------- */
int eos_pkg_disable(eapp_db_t *db, const char *package_id)
{
    if (!db || !package_id) return -1;

    eapp_package_t *pkg = eos_pkg_find(db, package_id);
    if (!pkg) {
        fprintf(stderr, "eos-pkg: package '%s' not found\n", package_id);
        return -1;
    }

    if (pkg->state == EAPP_STATE_RUNNING) {
        fprintf(stderr, "eos-pkg: cannot disable '%s' — stop it first\n", package_id);
        return -1;
    }

    if (pkg->state == EAPP_STATE_DISABLED) {
        fprintf(stderr, "eos-pkg: package '%s' is already disabled\n", package_id);
        return 0;
    }

    pkg->state = EAPP_STATE_DISABLED;
    eos_pkg_save_db(db);
    printf("eos-pkg: disabled '%s'\n", pkg->name);
    return 0;
}
