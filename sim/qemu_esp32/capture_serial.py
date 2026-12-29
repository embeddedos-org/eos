#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 EoS Project
"""Reset an ESP32 board into its flashed image and record its UART0 output.

    capture_serial.py /dev/ttyUSB0 [seconds]

Prints each line prefixed with the host time since reset, then checks the
scheduler test's verdict and the heartbeat spacing. The image prints a
heartbeat every 1000 kernel ticks, so on a board whose tick matches wall time
the heartbeats arrive 1.000 s apart. Exits 0 only if the board printed
"SCHEDULER TEST PASSED" and at least three heartbeats arrived 0.9-1.1 s
apart; 1 otherwise.

Needs pyserial (installed with esptool). Uses the DTR/RTS auto-reset circuit
of DevKit boards: RTS drives EN, DTR drives GPIO0.
"""

import itertools
import statistics
import sys
import time

import serial

BAUD = 115200
DEFAULT_SECONDS = 12.0
# A short read timeout: each line is stamped when a read returns, so the
# timeout bounds the timestamp error (50 ms skewed one gap to 0.954 s).
READ_TIMEOUT_S = 0.002
READ_CHUNK = 256
RESET_HOLD_S = 0.1

# "rst:0x1 (POWERON_RESET),boot:0x13 (...)"; stale bytes can run into the
# front of it, so match its tail.
BOOT_BANNER_TAIL = "_RESET),boot:"
VERDICT_PASSED = "SCHEDULER TEST PASSED"
HEARTBEAT_PREFIX = "heartbeat tick="
# Heartbeats are 1000 ticks apart, so 1.000 s on a board whose tick is wall time.
HEARTBEAT_GAP_MIN_S = 0.9
HEARTBEAT_GAP_MAX_S = 1.1
MIN_HEARTBEAT_GAPS = 2


def reset_board(ser) -> float:
    """Pulse EN into a normal boot; return the monotonic time of release."""
    # Hold EN low with GPIO0 high (normal boot, not download mode), release.
    ser.dtr = False
    ser.rts = True
    time.sleep(RESET_HOLD_S)
    ser.reset_input_buffer()
    ser.rts = False
    return time.monotonic()


def capture(ser, t0: float, seconds: float) -> list:
    """Print and return (seconds since t0, line) for each line after the boot banner."""
    lines = []
    buf = b""
    # The USB-serial bridge can still hold bytes from before the reset, which
    # arrive in the first few ms; record from the boot ROM's banner on.
    booted = False
    while time.monotonic() - t0 < seconds:
        buf += ser.read(READ_CHUNK)
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            text = raw.decode("utf-8", "replace").rstrip("\r")
            if not booted:
                if BOOT_BANNER_TAIL not in text:
                    continue
                booted = True
                text = text[max(text.rfind("(", 0, text.index(BOOT_BANNER_TAIL)), 0) :]
            stamp = time.monotonic() - t0
            lines.append((stamp, text))
            print(f"[{stamp:7.3f}s] {text}", flush=True)
    return lines


def judge(lines: list) -> int:
    """Report the verdict and heartbeat spacing; 0 if both are good, else 1."""
    passed = any(VERDICT_PASSED in t for _, t in lines)
    beats = [s for s, t in lines if t.startswith(HEARTBEAT_PREFIX)]
    gaps = [b - a for a, b in itertools.pairwise(beats)]
    print(f"verdict: {'PASS' if passed else 'missing'}; heartbeats: {len(beats)}")
    if gaps:
        print(
            f"heartbeat spacing: mean {statistics.mean(gaps):.4f}s "
            f"min {min(gaps):.4f}s max {max(gaps):.4f}s over {len(gaps)} gaps"
        )
    timing_ok = len(gaps) >= MIN_HEARTBEAT_GAPS and all(
        HEARTBEAT_GAP_MIN_S <= g <= HEARTBEAT_GAP_MAX_S for g in gaps
    )
    return 0 if passed and timing_ok else 1


def main() -> int:
    port = sys.argv[1]
    seconds = float(sys.argv[2]) if len(sys.argv) > 2 else DEFAULT_SECONDS

    ser = serial.Serial(port, BAUD, timeout=READ_TIMEOUT_S)
    t0 = reset_board(ser)
    lines = capture(ser, t0, seconds)
    ser.close()
    return judge(lines)


if __name__ == "__main__":
    sys.exit(main())
