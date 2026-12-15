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
 * from: `eos clean -c clone/eos.yaml` run in $HOME must not accept
 * `build_dir: Documents`.
 */

#ifndef EOS_CLEAN_PATH_H
#define EOS_CLEAN_PATH_H

/** build_dir may be removed. */
#define EOS_CLEAN_OK       0
/** build_dir's parent does not exist, so there is nothing to remove. */
#define EOS_CLEAN_ABSENT   1
/** build_dir is, or may resolve to, a path outside the project root. */
#define EOS_CLEAN_REFUSED -1

/**
 * @brief Check build_dir before `eos clean` deletes it.
 *
 * The final component is not resolved: rm -rf and eos_rmtree_win32 remove
 * a symlink or junction there as a link, without following it.
 *
 * @param build_dir  The configured build directory, relative to the
 *                   current directory, as the delete will be given it.
 * @param root_dir   The project root: the config file's directory.
 * @return EOS_CLEAN_OK, EOS_CLEAN_ABSENT or EOS_CLEAN_REFUSED.
 */
int eos_clean_path_check(const char *build_dir, const char *root_dir);

#endif /* EOS_CLEAN_PATH_H */
