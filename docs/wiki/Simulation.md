# Simulation

The kernel has no host port, so QEMU is where EoS tasks actually run. `sim/` holds the targets; CI boots three of them on every push.

| Target | Machine | CPU | What it proves | In CI |
|---|---|---|---|---|
| `sim/qemu_cortex_m3` | `lm3s6965evb` | Cortex-M3 | SysTick and PendSV switch tasks | Yes |
| `sim/qemu_cortex_m33` | `mps2-an505` | Cortex-M33 with FPU | The FPU half of the context switch (`s16`–`s31`, lazy stacking) | Yes |
| `sim/qemu_esp32` | Espressif QEMU `esp32` | Xtensa LX6, 1 or 2 CPUs | Windowed-ABI context switch, faults, SMP | Yes |
| `sim/qemu_arm64`, `sim/rpi4`, `sim/stm32mp1` | — | Cortex-A | Entry stubs and linker scripts | Not verified here |

## Cortex-M3

```bash
sudo apt install gcc-arm-none-eabi qemu-system-arm python3-yaml

sim/qemu_cortex_m3/build.sh /tmp/sched.elf sim/qemu_cortex_m3/scheduler_test.c
qemu-system-arm -M lm3s6965evb -nographic -semihosting -kernel /tmp/sched.elf
```

```
scheduler: worker_a=40 worker_b=20
SCHEDULER TEST PASSED
```

QEMU exits with status 0 on success. Console output goes through Arm semihosting, not a UART model.

| File | Purpose |
|---|---|
| `sim.yaml` | Compiler and linker flags, kernel and HAL sources, QEMU command line |
| `build.sh` | Builds an image from `sim.yaml` plus your application sources |
| `console.c` | Opens semihosting stdout before `main()` |
| `scheduler_test.c` | Starts the kernel and checks that tasks are switched |

**To run your own kernel code**, pass your source file to `build.sh` in place of `scheduler_test.c`.

## Cortex-M33 with FPU

```bash
sim/qemu_cortex_m33/build.sh fpu.elf sim/qemu_cortex_m33/fpu_context_test.c
qemu-system-arm -M mps2-an505 -nographic -semihosting -kernel fpu.elf
```

```
FPU context test: 20 rounds x 2 tasks, 0 corrupted
FPU CONTEXT TEST PASSED
```

Two tasks each write a distinct pattern into `s16`–`s31`, block, and check the pattern survived. With the FPU save removed from `context_switch.S`, the same test reports 39 corruptions and fails, so it does detect a broken path. Every Cortex-M4F board, the STM32F4 included, depends on this code.

## ESP32: QEMU and a real board

The same image runs in Espressif's QEMU and on an ESP-WROOM-32 DevKit. The boot ROM loads it straight from flash: no ESP-IDF and no second-stage bootloader.

```bash
pip install esptool pyyaml      # plus Espressif's Xtensa toolchain and QEMU

EOS_EXTRA_CFLAGS=-DEOS_TEST_PAD_READBACK=0 \
  sim/qemu_esp32/build.sh /tmp/sched.elf sim/qemu_esp32/scheduler_test.c
sim/qemu_esp32/run.sh /tmp/sched.flash.bin
```

| Test | Runs in | Checks |
|---|---|---|
| `scheduler_test.c` | QEMU, board | Tick and context switch; LED through the HAL |
| `context_test.c` | QEMU, board | Register integrity across switches, deep recursion through window overflow |
| `fault_test.c` | QEMU | A returning task is reported as `EOS FATAL code=7` |
| `smp_test.c` | QEMU, board | Both CPUs: parallelism, mutex, migration, cross-CPU wake-ups, pinning |
| `periph_test.c` | Board | ADC with eFuse calibration, DAC, PWM, UART1/2 via internal loopbacks |
| `bus_test.c` | Board | GPIO pulls, SPI2/SPI3, I²S0, I²C0 against I²C1 |
| `rtc_test.c` | Board | Touch pads, light sleep, deep sleep |

The tests are mutation-checked: breaking the window spill, a register restore or the fault path makes the matching test fail.

### On a board

```bash
sim/qemu_esp32/build.sh /tmp/sched.elf sim/qemu_esp32/scheduler_test.c
esptool --chip esp32 --port /dev/ttyUSB0 write_flash 0x1000 /tmp/sched.bin
sim/qemu_esp32/capture_serial.py /dev/ttyUSB0 12
```

> [!WARNING]
> Writing at `0x1000` replaces the board's second-stage bootloader. Back up the flash first with `esptool read_flash 0 0x400000 backup.bin`, and write it back at offset 0 to restore the board.

Recorded on a HiLetGo ESP-WROOM-32 (ESP32-D0WD-V3 rev 3.1, 4 MB flash) on 23 Nov 2026:

```
[  0.071s] EoS on ESP32 (Xtensa LX6): booting
[  0.472s] scheduler: worker_a=40 worker_b=20 led_toggles=8 led_readback_errors=0 ticks=400
[  0.473s] SCHEDULER TEST PASSED
verdict: PASS; heartbeats: 11
```

### What the ESP32 port does and does not do

- Windowed ABI; tick on `CCOMPARE0`, yield on a software interrupt; a separate 2 KB interrupt stack.
- SMP with `-DEOS_SMP_CORES=2`: one scheduler run by each CPU, with a spinlock-backed kernel critical section.
- FPU off: floating-point use in a task faults.
- Unexpected exceptions print `EOS FATAL code=… exccause=… epc1=…` on UART0 and halt.
- **Wi-Fi and Bluetooth are not implemented.**

Full detail, including the secure-boot rehearsal scripts, is in [`sim/qemu_esp32/README.md`](https://github.com/embeddedos-org/eos/blob/master/sim/qemu_esp32/README.md).

## Limits of simulation

- QEMU is not cycle accurate. Delays track wall-clock time only roughly.
- `lm3s6965evb` is not an STM32. Code that touches STM32 registers will not behave as on hardware.
- `mps2-an505` is Armv8-M, so it is not peripheral-accurate for any Armv7E-M part.
- A passing simulation is evidence for the kernel port, not for a board.

## EoSim

[EoSim](https://github.com/embeddedos-org) is a separate repository in the organisation. This repository's CI installs it (`.github/actions/install-eosim/`) and runs against it in the `eosim-sanity`, `eos-simulation` and `simulation-test` workflows. The targets on this page are EoS's own and need only QEMU.
