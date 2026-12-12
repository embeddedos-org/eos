# Development

How to set up, what the code must look like, and what a pull request needs. The authoritative text is [`CONTRIBUTING.md`](https://github.com/embeddedos-org/eos/blob/master/CONTRIBUTING.md); the [Code of Conduct](https://github.com/embeddedos-org/eos/blob/master/CODE_OF_CONDUCT.md) applies to all participation.

## Set up

```bash
git clone https://github.com/embeddedos-org/eos.git
cd eos
python -m venv .venv
source .venv/bin/activate               # Windows PowerShell: .venv\Scripts\Activate.ps1
python -m pip install -r requirements-dev.txt

cmake -B build -DEOS_BUILD_TESTS=ON -DEOS_PRODUCT=vbox_test
cmake --build build
ctest --test-dir build --output-on-failure
python -m pytest tests/ -v
```

| Tool | Minimum |
|---|---|
| CMake | 3.16 (the root `CMakeLists.txt` requires it) |
| GCC or Clang | 10; MSVC 2019 or newer on Windows |
| Git | 2.25 |
| Python | 3.8 |
| Doxygen | 1.9 (optional) |

## Workflow

1. Fork the repository and branch: `git checkout -b feat/my-feature`.
2. Make a scoped change, with tests.
3. Build and run the tests locally ([Testing and CI](Testing-and-CI)).
4. Open a pull request against `master`. Link the issue it addresses; a linked-issue policy check runs on every pull request.
5. A code owner must approve before merge.

## Code guidelines

### C style

- **Standard:** C11. `-Wall -Wextra` must be clean, with zero warnings on GCC, Clang and MSVC.
- **Naming:** `snake_case` for functions, types and variables. Every public symbol carries the `eos_` prefix.
- **Types:** `<stdint.h>` types (`uint32_t`, `int8_t`).
- **Headers:** include guards of the form `#ifndef EOS_<NAME>_H`. Guards must be unique across the tree; the `eos_include_guards` test enforces it. Headers must compile standalone; `eos_headers_standalone` enforces that.
- **Documentation:** Doxygen `/** */` comments on every public API.

### Portability

- Guard platform-specific code: `#ifdef _WIN32`, `#ifdef __APPLE__`, `#ifdef _MSC_VER`, `#if defined(__GNUC__) || defined(__clang__)`.
- No `__builtin_*` without an MSVC fallback. Use helpers such as `eos_popcount32()`.
- No hardcoded Unix paths such as `/tmp/`.
- Include `<stddef.h>` when you use `size_t` and `<stdlib.h>` when you use `getenv()` or `malloc()`.

### Formatting and linting

The tree has a `.clang-format`, a `.clang-tidy` and an `.editorconfig`. CI runs cppcheck and clang-tidy. To run clang-tidy locally during compilation:

```bash
cmake --preset static-analysis && cmake --build --preset static-analysis
```

## Commit messages

[Conventional Commits](https://www.conventionalcommits.org/):

```
feat: add CAN bus driver for automotive profile
fix: datacenter popcount portability for MSVC
docs: add quickstart guide for nRF52
ci: add aerospace product build to CI matrix
```

## Pull request checklist

- [ ] Compiles with zero warnings on GCC, Clang and MSVC
- [ ] All existing tests pass
- [ ] New behaviour has a test that fails without the change
- [ ] New HAL peripherals include stubs in `hal_extended_stubs.c`
- [ ] New services include a `CMakeLists.txt` with proper `target_link_libraries`
- [ ] Platform-specific code has `#ifdef` guards
- [ ] No GCC-only builtins without portable fallbacks
- [ ] No hardcoded filesystem paths
- [ ] Commit messages follow Conventional Commits
- [ ] Documentation states only what the change demonstrates

## Recipes

### Add a product profile

1. Create `products/<name>.h` with `EOS_ENABLE_*` flags.
2. Add the `#elif` case to `include/eos/eos_config.h`.
3. Add the profile to the CI matrix.
4. Test: `cmake -B build -DEOS_PRODUCT=<name> && cmake --build build`.

### Add or change an extended HAL peripheral

In `hal/include/eos/hal_extended.h`:

- Keep type names consistent (`eos_imu_vec3_t`, not a second name for the same thing).
- Types used in `eos_hal_ext_backend_t` must match the API declarations.
- Every `#if EOS_ENABLE_*` block must be self-contained.
- Stubs in `hal/src/hal_extended_stubs.c` must match the header exactly.

### Add a service

1. Create `services/<name>/` with `include/eos/<name>.h`, `src/` and a `CMakeLists.txt`.
2. Gate the sources with an `EOS_ENABLE_<NAME>` flag and default it to `0` in `eos_config.h`.
3. Add a `tests/test_<name>.c` and register it in `tests/CMakeLists.txt`.
4. Enable the flag in `products/vbox_test.h` so the test builds.

### Bump the version

One pull request changes `project(EoS VERSION …)` in the root `CMakeLists.txt` and every place that mirrors it. The steps are in the [API versioning policy](https://github.com/embeddedos-org/eos/blob/master/docs/api-versioning-policy.md#how-a-version-bumps).

## Writing documentation

The project's documentation rule is that every claim cites a command that was run or says plainly that it was not. When you document something:

- State present behaviour, verified from the code. Mark anything else as planned.
- Do not call a board "supported" because a descriptor exists.
- Do not publish a performance or size figure without a reproducible command.
- Report unrun checks as `NOT RUN`.

[`QUALITY.md`](https://github.com/embeddedos-org/eos/blob/master/QUALITY.md) and [`TESTING.md`](https://github.com/embeddedos-org/eos/blob/master/TESTING.md) hold the full standards.

## Good first contributions

- Make another example build on a host or under a QEMU target ([Examples](Examples) lists which fail and why).
- Add a regression test for an error path.
- Reconcile an older guide in `docs/` with [`STATUS.md`](https://github.com/embeddedos-org/eos/blob/master/docs/process/STATUS.md).

## Reporting issues

Use [GitHub Issues](https://github.com/embeddedos-org/eos/issues) with the `bug`, `enhancement` or `question` label. Include your OS, compiler version, product profile and full error output; for build failures, attach the CMake configure and build log. Report vulnerabilities privately, as described on [Security](Security).

## License

Contributions are licensed under the [MIT License](https://github.com/embeddedos-org/eos/blob/master/LICENSE).
