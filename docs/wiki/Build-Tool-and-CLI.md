# Build Tool and CLI

Besides the RTOS libraries, the repository contains a host-side build orchestrator: the `eos` command. It reads a project file (`eos.yaml`), resolves packages and layers into a dependency graph, drives external build systems through backend adapters, and assembles firmware and images.

It is built with the rest of the tree on a host and lands at `build/host/cmd/eos/eos`. It is not built when cross-compiling.

> [!NOTE]
> Two tools share similar names. `eos` is the C program in this repository (`cmd/eos/`). `ebuild` is a separate Python tool in its own repository that can build EoS and generate board configuration. This page is about `eos`.

## Commands

```
Usage: eos <command> [options]

Commands:
  build          Build all packages in the project
  system         Build complete Linux OS image (kernel + rootfs + image)
  firmware       Build RTOS firmware image
  hybrid         Build hybrid system (Linux + RTOS)
  add <package>  Add a package to eos.yaml
  clean          Remove build artifacts
  info           Show project info, resolved deps, toolchain
  help           Show this help message

Options:
  -c, --config <file>  Config file (default: eos.yaml)
  -v, --verbose        Enable verbose output
  -n, --dry-run        Show what would be done without executing
  -j, --jobs <N>       Parallel build jobs (default: 4)
      --no-docs        Skip documentation generation
```

### What each command really does today

| Command | State |
|---|---|
| `eos info` | Works. Prints the project, workspace, toolchain, layers, packages and system kind |
| `eos build` | Builds packages through the selected backend, with hash-based caching |
| `eos firmware` | The real pipeline: configure → build → firmware as `bin`, `elf`, `hex` or `uf2`. Needs a `system.rtos` section |
| `eos system` | **Scaffold.** The kernel step is skipped with a warning, the raw image is an empty file plus a partition table, and the rootfs is a directory skeleton with hostname and fstab |
| `eos hybrid` | Runs the Linux phase and one firmware phase per RTOS target. There is no combine step |

Start with `--dry-run` to see the plan without executing it:

```bash
eos firmware --dry-run
```

## The project file

A minimal bare-metal project ([`examples/blink-gpio/eos.yaml`](https://github.com/embeddedos-org/eos/blob/master/examples/blink-gpio/eos.yaml)):

```yaml
project:
  name: blink-gpio
  version: 0.1.0

workspace:
  backend: ninja
  build_dir: .eos/build

toolchain:
  target: host

system:
  kind: baremetal
  entry: main.c
  output: blink-gpio
```

A hybrid Linux plus RTOS project ([`examples/industrial-gateway/eos.yaml`](https://github.com/embeddedos-org/eos/blob/master/examples/industrial-gateway/eos.yaml), abridged):

```yaml
layers:
  - layers/core
  - layers/distro/minimal
  - layers/rtos/freertos

toolchain:
  linux:
    target: aarch64-linux-gnu
  rtos:
    target: arm-none-eabi

packages:
  - name: zlib
    version: 1.2.13
    build:
      type: cmake

system:
  kind: hybrid
  linux:
    provider: buildroot
  rtos:
    - provider: freertos
      core: m4
      board: stm32mp1-m4
      entry: apps/realtime-io
      output: firmware-m4.bin
```

| Section | Purpose |
|---|---|
| `project` | Name and version |
| `workspace` | Backend, build directory, cache directory |
| `layers` | Ordered list of layer directories to apply |
| `toolchain` | Target triple, or one per system half |
| `packages` | Name, version, source URL, hash, build type, dependencies |
| `system` | `kind` (`linux`, `rtos` or `hybrid`) and the kernel, rootfs or RTOS targets |
| `docs` | Whether to generate API docs (Doxygen) and user docs (MkDocs) |

Some example files use `kind: baremetal`. The tool models three kinds, and `eos info` reported that example as `linux`, so prefer one of the three.

Give packages a `hash`. Sources are fetched by git or tarball and checked against it.

## Backends

One adapter per external build system, in `backends/src/`, behind a common interface (configure → build → install → clean) declared in `include/eos/backend.h`:

`cmake` · `ninja` · `make` · `kbuild` · `autotools` · `meson` · `cargo` · `buildroot` · `freertos` · `zephyr` · `nuttx`

Backends validate configuration before it reaches a shell and never run a truncated command line.

## Layers

| Type | Instances in the tree |
|---|---|
| `core` | one |
| `bsp` | `generic-x86`, `qemu-arm64`, `raspberrypi4`, `stm32h7`, `stm32mp1` |
| `distro` | `minimal` |
| `product` | `demo` |
| `rtos` | `freertos`, `zephyr` |
| `ai` | the eAI/eNI bridge API (the only layer with code; its bridge functions are stubs) |

Each layer is defined by a `layer.yaml`.

## Core engine

| Module | Role |
|---|---|
| `core/src/config.c` | Parses `eos.yaml` into `EosConfig`, with bounds checks on package counts |
| `core/src/graph.c` | Dependency graph |
| `core/src/scheduler.c` | Schedules package builds |
| `core/src/cache.c` | Build cache keyed by content hash |
| `core/src/lockfile.c` | Lockfile handling |
| `core/src/layer.c` | Layer resolution |
| `core/src/shell_cmd.c` | Guarded command execution |

Covered by `test_config`, `test_graph`, `test_cache`, `test_scheduler_cache_key`, `test_shell_cmd`, `test_firmware`, `test_backend_install` and `test_package`.

## Relationship to the RTOS build

The two halves are configured separately. `eos` takes its board string from `eos.yaml` and does not read `boards/*.yaml`; the RTOS libraries take their feature set from `-DEOS_PRODUCT`. See [Architecture](Architecture#where-the-halves-meet).
