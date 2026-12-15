// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file clean_path.h
 * @brief Decide whether `eos clean` may recursively delete a build_dir.
 *
 * workspace.build_dir comes from eos.yaml, which travels with the project:
 * whoever wrote the project chose it, not the person running `eos clean`.
 * Removing shell interpretation (issue #172) stopped it running commands,
 * but `rm -rf -- <build_dir>` still deleted whatever it named -- an
 * absolute path such as a home directory, or `../` out of the project.
 *
 * A build directory belongs inside the project, so that is all `eos clean`
 * will delete: a relative path, with no `.` or `..` component and no
 * trailing separator, whose parent resolves -- following any symlink or
 * junction the project ships -- to the project root or below it. The root
 * is the directory holding the config file, not wherever `eos` was run
 * from, and build_dir is taken relative to it: `eos clean -c
 * clone/eos.yaml` run in $HOME with `build_dir: Documents` touches
 * clone/Documents, never $HOME/Documents.
 */

#ifndef EOS_CLEAN_PATH_H
#define EOS_CLEAN_PATH_H

/** build_dir may be removed. */
#define EOS_CLEAN_OK       0
/** build_dir's parent does not exist, so there is nothing to remove. */
#define EOS_CLEAN_ABSENT   1
/** build_dir is, or may resolve to, a path outside the project root. */
#define EOS_CLEAN_REFUSED -1

#include <stddef.h>

/**
 * @brief Path separator test used by the check: '/' and '\\' on Windows,
 *        '/' only on POSIX, where a backslash is part of a file name.
 */
int eos_clean_is_sep(char c);

/**
 * @brief The project root: the directory holding the config file.
 *
 * "eos.yaml" gives ".", "proj/eos.yaml" gives "proj", "/eos.yaml" gives "/".
 *
 * @return 0, or -1 if config_path does not fit in out (a truncated path
 *         would name an ancestor of the project) or an argument is invalid.
 */
int eos_clean_root_dir(const char *config_path, char *out, size_t out_sz);

/**
 * @brief Check build_dir before `eos clean` deletes it, and give the path
 *        to delete.
 *
 * build_dir is taken relative to root_dir, not to the current directory,
 * so `eos clean -c proj/eos.yaml` cleans proj's build directory wherever it
 * is run from. The final component is not resolved: rm -rf and
 * eos_rmtree_win32 remove a symlink or junction there as a link, without
 * following it.
 *
 * Known limit: the check and the delete both go by path name, so a link
 * swapped into the parent between them by another local process is still
 * followed. That needs a handle-based delete to close.
 *
 * @param build_dir  The configured build directory, with any trailing
 *                   separators stripped.
 * @param root_dir   The project root, from eos_clean_root_dir().
 * @param target     Receives the path to delete: build_dir joined to
 *                   root_dir (build_dir itself when root_dir is ".").
 *                   Empty unless the result is EOS_CLEAN_OK or
 *                   EOS_CLEAN_ABSENT.
 * @param target_sz  Size of target; a join that does not fit is refused.
 * @return EOS_CLEAN_OK, EOS_CLEAN_ABSENT or EOS_CLEAN_REFUSED.
 */
int eos_clean_path_check(const char *build_dir, const char *root_dir,
                         char *target, size_t target_sz);

#endif /* EOS_CLEAN_PATH_H */
