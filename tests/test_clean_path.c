// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file test_clean_path.c
 * @brief `eos clean` deletes only a build_dir inside the project.
 *
 * workspace.build_dir comes from the project's eos.yaml and went to
 * `rm -rf --` (eos_rmtree_win32 on Windows) unchecked, so a cloned project
 * could name /home/victim, ../sibling, or a directory reached through a
 * symlink it ships, and `eos clean` deleted it.
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "clean_path.h"

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define MKDIR(p) _mkdir(p)
#define RMDIR(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define MKDIR(p) mkdir((p), 0700)
#define RMDIR(p) rmdir(p)
#endif

static const char *show(const char *s) { return s ? s : "(null)"; }

static char target[4096];

#define CHECK_IN(root, path, want)                                          \
    do {                                                                    \
        int got_ = eos_clean_path_check((path), (root), target,             \
                                        sizeof(target));                    \
        if (got_ != (want)) {                                               \
            fprintf(stderr, "FAIL %s:%d: check(\"%s\", root \"%s\") = %d, want %d\n", \
                    __FILE__, __LINE__, (path), show(root), got_, (want));  \
            exit(1);                                                        \
        }                                                                   \
    } while (0)
#define CHECK(path, want) CHECK_IN(".", path, want)

#define EXPECT_STR(got, want)                                               \
    do {                                                                    \
        if (strcmp((got), (want)) != 0) {                                   \
            fprintf(stderr, "FAIL %s:%d: got \"%s\", want \"%s\"\n",         \
                    __FILE__, __LINE__, (got), (want));                     \
            exit(1);                                                        \
        }                                                                   \
    } while (0)

static void test_refuses_paths_that_name_somewhere_else(void) {
    CHECK("", EOS_CLEAN_REFUSED);
    CHECK(".", EOS_CLEAN_REFUSED);
    CHECK("./", EOS_CLEAN_REFUSED);
    CHECK("..", EOS_CLEAN_REFUSED);
    CHECK("/", EOS_CLEAN_REFUSED);
    CHECK("/home/victim", EOS_CLEAN_REFUSED);
    CHECK("../sibling", EOS_CLEAN_REFUSED);
    CHECK("build/../../sibling", EOS_CLEAN_REFUSED);
    CHECK("build/..", EOS_CLEAN_REFUSED);
    CHECK("./build", EOS_CLEAN_REFUSED);
    /* Windows spellings are refused on every host. */
    CHECK("C:\\Users\\victim", EOS_CLEAN_REFUSED);
    CHECK("c:victim", EOS_CLEAN_REFUSED);
    CHECK("\\\\server\\share", EOS_CLEAN_REFUSED);
    CHECK("\\Windows", EOS_CLEAN_REFUSED);
    CHECK("build\\..\\..\\sibling", EOS_CLEAN_REFUSED);
    /* A trailing separator makes rm follow a link it would otherwise
     * remove as a link; the caller strips it, the check refuses it. */
    CHECK("build/", EOS_CLEAN_REFUSED);
    CHECK("build\\", EOS_CLEAN_REFUSED);
#ifdef _WIN32
    /* Win32 trims trailing dots and spaces: these mean "." or "..". */
    CHECK(". ", EOS_CLEAN_REFUSED);
    CHECK("...", EOS_CLEAN_REFUSED);
    CHECK(".. ", EOS_CLEAN_REFUSED);
    CHECK("build/.. ", EOS_CLEAN_REFUSED);
#endif
    CHECK_IN(NULL, "build", EOS_CLEAN_REFUSED);
    CHECK_IN("", "build", EOS_CLEAN_REFUSED);
    /* A refusal leaves nothing for the caller to delete. */
    EXPECT_STR(target, "");
    {
        /* A join that does not fit is refused, not cut short. */
        char small[8];
        if (eos_clean_path_check("build", "project_root", small,
                                 sizeof(small)) != EOS_CLEAN_REFUSED ||
            small[0] != '\0') {
            fprintf(stderr, "FAIL %s:%d: truncated join accepted\n",
                    __FILE__, __LINE__);
            exit(1);
        }
    }
    printf("PASS: absolute, '.' and '..' paths refused\n");
}

/* On POSIX a backslash is part of a file name: "foo\\victim" is one entry
 * in the current directory, not victim inside foo. Checking it as foo's
 * child while rm deleted the literal name let a project with a foo link
 * into itself delete a file beside it. */
static void test_backslash_is_a_separator_only_on_windows(void) {
#ifdef _WIN32
    RMDIR("ecp_bs/x");
    RMDIR("ecp_bs");
    assert(MKDIR("ecp_bs") == 0);
    CHECK("ecp_bs\\x", EOS_CLEAN_OK);
    EXPECT_STR(target, "ecp_bs\\x");
    RMDIR("ecp_bs");
#else
    CHECK("foo\\victim", EOS_CLEAN_REFUSED);
    CHECK("build\\x", EOS_CLEAN_REFUSED);
    CHECK("a\\", EOS_CLEAN_REFUSED);
#endif
    printf("PASS: backslash handled per host\n");
}

static void test_root_is_the_config_files_directory(void) {
    char root[16];
    if (eos_clean_root_dir("eos.yaml", root, sizeof(root)) != 0) exit(1);
    EXPECT_STR(root, ".");
    if (eos_clean_root_dir("proj/eos.yaml", root, sizeof(root)) != 0) exit(1);
    EXPECT_STR(root, "proj");
    if (eos_clean_root_dir("a/b/eos.yaml", root, sizeof(root)) != 0) exit(1);
    EXPECT_STR(root, "a/b");
    if (eos_clean_root_dir("/eos.yaml", root, sizeof(root)) != 0) exit(1);
    EXPECT_STR(root, "/");
#ifdef _WIN32
    if (eos_clean_root_dir("proj\\eos.yaml", root, sizeof(root)) != 0) exit(1);
    EXPECT_STR(root, "proj");
#else
    if (eos_clean_root_dir("odd\\eos.yaml", root, sizeof(root)) != 0) exit(1);
    EXPECT_STR(root, ".");
#endif
    /* Too long for the buffer: refused rather than cut to a shorter path,
     * which could name an ancestor of the project. */
    if (eos_clean_root_dir("some/project/dir/eos.yaml", root, sizeof(root)) != -1) {
        fprintf(stderr, "FAIL %s:%d: truncated config path accepted\n",
                __FILE__, __LINE__);
        exit(1);
    }
    if (eos_clean_root_dir(NULL, root, sizeof(root)) != -1) exit(1);
    printf("PASS: project root is the config file's directory\n");
}

static void test_accepts_a_build_dir_inside_the_project(void) {
    /* The default, before and after it exists. */
    RMDIR("ecp_proj/.eos/build");
    RMDIR("ecp_proj/.eos");
    RMDIR("ecp_proj");
    RMDIR("ecp_other/x");
    RMDIR("ecp_other");
    CHECK("ecp_proj/.eos/build", EOS_CLEAN_ABSENT);
    assert(MKDIR("ecp_proj") == 0);
    assert(MKDIR("ecp_proj/.eos") == 0);
    assert(MKDIR("ecp_proj/.eos/build") == 0);
    CHECK("ecp_proj/.eos/build", EOS_CLEAN_OK);
    CHECK("ecp_proj//.eos//build", EOS_CLEAN_OK);
    CHECK("ecp_proj", EOS_CLEAN_OK);
    EXPECT_STR(target, "ecp_proj");

    /* build_dir is relative to the config file's directory, not the
     * current one: `eos clean -c ecp_proj/eos.yaml` cleans
     * ecp_proj/.eos/build from anywhere, and a build_dir naming a
     * directory beside ecp_proj names one inside it instead. */
    CHECK_IN("ecp_proj", ".eos/build", EOS_CLEAN_OK);
    EXPECT_STR(target, "ecp_proj/.eos/build");
    assert(MKDIR("ecp_other") == 0);
    assert(MKDIR("ecp_other/x") == 0);
    CHECK_IN("ecp_proj", "ecp_other/x", EOS_CLEAN_ABSENT);
    EXPECT_STR(target, "ecp_proj/ecp_other/x");
    CHECK_IN("ecp_proj", "ecp_other", EOS_CLEAN_OK);
    EXPECT_STR(target, "ecp_proj/ecp_other");
    RMDIR("ecp_other/x");
    RMDIR("ecp_other");
#ifdef _WIN32
    CHECK("ecp_proj\\.eos\\build", EOS_CLEAN_OK);
#endif
    RMDIR("ecp_proj/.eos/build");
    RMDIR("ecp_proj/.eos");
    RMDIR("ecp_proj");
    printf("PASS: relative build_dir inside the project accepted\n");
}

/* A project can ship a link: `.eos -> $HOME` makes the harmless-looking
 * `.eos/build` mean $HOME/build. The link is made with an absolute target
 * so it points outside the current directory whatever that is. */
static void test_refuses_a_link_that_leads_out_of_the_project(void) {
    char outside[4096];
#ifdef _WIN32
    char cmd[8192];
    DWORD n = GetTempPathA((DWORD)sizeof(outside), outside);
    assert(n > 0 && n < sizeof(outside) - 32);
    snprintf(outside + n, sizeof(outside) - n, "ecp_outside_%lu",
             (unsigned long)GetCurrentProcessId());
    RMDIR("ecp_link");
    _mkdir(outside);
    /* A directory junction needs no privilege, unlike a symlink. */
    snprintf(cmd, sizeof(cmd), "mklink /J ecp_link \"%s\" >NUL", outside);
    assert(system(cmd) == 0);
#else
    char *tmp = getenv("TMPDIR");
    snprintf(outside, sizeof(outside), "%s/ecp_outside_%ld",
             (tmp && tmp[0]) ? tmp : "/tmp", (long)getpid());
    unlink("ecp_link");
    assert(MKDIR(outside) == 0);
    assert(symlink(outside, "ecp_link") == 0);
#endif

    CHECK("ecp_link/build", EOS_CLEAN_REFUSED);
    CHECK("ecp_link/", EOS_CLEAN_REFUSED);   /* rm -rf ecp_link/ would follow it */
    CHECK("ecp_link/a/b", EOS_CLEAN_ABSENT);  /* nothing there to delete */
    /* The link itself is the final component: removed as a link, so it is
     * the parent (the project) that counts. */
    CHECK("ecp_link", EOS_CLEAN_OK);

#ifdef _WIN32
    RMDIR("ecp_link");
#else
    unlink("ecp_link");
#endif
    RMDIR(outside);
    printf("PASS: link leading out of the project refused\n");
}

int main(void) {
    test_refuses_paths_that_name_somewhere_else();
    test_backslash_is_a_separator_only_on_windows();
    test_root_is_the_config_files_directory();
    test_accepts_a_build_dir_inside_the_project();
    test_refuses_a_link_that_leads_out_of_the_project();
    printf("All clean_path tests passed\n");
    return 0;
}
