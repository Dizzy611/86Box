#!/usr/bin/env python3
"""Analyze the NM2093 32x32 monochrome source-stride capture."""

import argparse
from pathlib import Path
import struct

ROWS = COLUMNS = 34
PIXELS = ROWS * COLUMNS
SOURCE_SIZE = 512
SPARSE_SIZE = 31 * 16
CAPTURE = struct.Struct(f"<8s10I12B{3 * PIXELS + 2}H{2 * SOURCE_SIZE + 2 * SPARSE_SIZE}s")
SOURCE_SEED = bytes(((i * 73 + 19) ^ (i * 11)) & 0xff for i in range(SOURCE_SIZE))
SPARSE_SEED = bytes(((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff for i in range(SPARSE_SIZE))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMMST001":
        raise ValueError("unsupported capture format")
    bar, initial, baseline_status, start = values[1:5]
    reserved = values[5:9]
    final, remaining = values[9:11]
    (a20, first, second, saved, baseline_ok, started, source_saved, source_verified,
     reboot, complete, restored, source_restored) = values[11:23]
    flags = (a20, saved, baseline_ok, started, source_saved, source_verified,
             reboot, complete, restored, source_restored)
    if (any(v not in (0, 1) for v in flags) or any(v != 0xffffffff for v in reserved)
            or (remaining != 0xffffffff and remaining > 65536)):
        raise ValueError("invalid capture flags or polling count")
    if (complete and (not (started and baseline_ok and source_verified) or reboot)
            or source_verified and not source_saved):
        raise ValueError("inconsistent capture flags")
    original = values[23:23 + PIXELS]
    baseline = values[23 + PIXELS:23 + 2 * PIXELS]
    result = values[23 + 2 * PIXELS:23 + 3 * PIXELS]
    xms_before, xms_after = values[23 + 3 * PIXELS:25 + 3 * PIXELS]
    source_original_and_after = values[-1]
    source_after = source_original_and_after[SOURCE_SIZE:2 * SOURCE_SIZE]
    sparse_after = source_original_and_after[2 * SOURCE_SIZE + SPARSE_SIZE:]
    if baseline_ok and any(p != 0xf800 for p in baseline):
        raise ValueError("baseline flag disagrees with pixels")
    print(f"BAR={bar:08x}; status initial/baseline/start/final="
          f"{initial:08x}/{baseline_status:08x}/{start:08x}/{final:08x}; remaining={remaining}")
    print(f"A20 verified={bool(a20)} ({first:02x} {second:02x}); XMS={xms_before:04x}/{xms_after:04x}")
    print(f"Saved destination/source={bool(saved)}/{bool(source_saved)}; "
          f"baseline/source seed verified={bool(baseline_ok)}/{bool(source_verified)}; "
          f"started/completed={bool(started)}/{bool(complete)}")
    if complete:
        guard_changes = sum(result[r * COLUMNS + c] != 0x1234
                            for r in range(ROWS) for c in range(COLUMNS)
                            if r in (0, ROWS - 1) or c in (0, COLUMNS - 1))
        print(f"Changed guards: {guard_changes} of 132; "
              f"source bytes changed: {sum(a != b for a, b in zip(source_after, SOURCE_SEED))}; "
              f"sparse bytes changed: {sum(a != b for a, b in zip(sparse_after, SPARSE_SEED))}")
        for stride in (4, 8, 12, 16, 1600):
            errors = 0
            for r in range(32):
                for c in range(32):
                    if stride == 1600 and r:
                        byte = SPARSE_SEED[(r - 1) * 16 + c // 8]
                    else:
                        byte = SOURCE_SEED[r * stride + c // 8]
                    bit = byte & (0x80 >> (c % 8))
                    expected = 0x1234 if bit else 0xffff
                    errors += result[(r + 1) * COLUMNS + c + 1] != expected
            print(f"MSB-first, transparent ones, {stride}-byte stride: {errors} mismatches of 1024")
    print(f"Destination/source restored={bool(restored)}/{bool(source_restored)}; "
          f"timeout={bool(reboot)}; reboot after register writes")
    if len(original) != PIXELS:
        raise ValueError("invalid original pixel count")


if __name__ == "__main__":
    main()
