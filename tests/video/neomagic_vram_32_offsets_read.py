#!/usr/bin/env python3
"""Analyze the NM2093 32x32 batched monochrome source-offset capture."""

import argparse
from pathlib import Path
import struct

ROWS = COLUMNS = 34
PIXELS, CASES = ROWS * COLUMNS, 7
SOURCE_SIZE, SPARSE_SIZE = 512, 31 * 16
CAPTURE = struct.Struct(
    f"<8s{3 + CASES * 3}I12B{(2 + CASES) * PIXELS + 2}H"
    f"{(1 + CASES) * (SOURCE_SIZE + SPARSE_SIZE)}s"
)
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
    if values[0] != b"NM32A001":
        raise ValueError("unsupported capture format")
    bar, initial, baseline_status = values[1:4]
    statuses = [values[4 + i * 3:7 + i * 3] for i in range(CASES)]
    flag_start = 4 + CASES * 3
    (a20, first, second, saved, baseline_ok, started, source_saved, source_verified,
     reboot, completed, restored, source_restored) = values[flag_start:flag_start + 12]
    flags = (a20, saved, baseline_ok, source_saved, source_verified, reboot, restored, source_restored)
    if (any(v not in (0, 1) for v in flags) or started > CASES or completed > started
            or (completed and not (baseline_ok and source_verified))
            or (reboot and completed == CASES)
            or any(s[2] != 0xffffffff and s[2] > 65536 for s in statuses)):
        raise ValueError("invalid or inconsistent capture flags or polling counts")
    pixel_start = flag_start + 12
    pixels = values[pixel_start:pixel_start + (2 + CASES) * PIXELS]
    baseline = pixels[PIXELS:2 * PIXELS]
    results = [pixels[(2 + i) * PIXELS:(3 + i) * PIXELS] for i in range(CASES)]
    xms_before, xms_after = values[pixel_start + (2 + CASES) * PIXELS:
                                   pixel_start + (2 + CASES) * PIXELS + 2]
    sources = values[-1]
    sparse_start = (1 + CASES) * SOURCE_SIZE
    if baseline_ok and any(p != 0xf800 for p in baseline):
        raise ValueError("baseline flag disagrees with pixels")
    print(f"BAR={bar:08x}; initial/baseline status={initial:08x}/{baseline_status:08x}")
    print(f"A20 verified={bool(a20)} ({first:02x} {second:02x}); XMS={xms_before:04x}/{xms_after:04x}")
    print(f"Saved destination/source={bool(saved)}/{bool(source_saved)}; "
          f"baseline/source verified={bool(baseline_ok)}/{bool(source_verified)}; "
          f"started/completed={started}/{completed}")
    for case in range(started):
        start, final, remaining = statuses[case]
        print(f"Offset {case * 16:02x}h: start/final={start:08x}/{final:08x}; remaining={remaining}")
        if case >= completed:
            continue
        result = results[case]
        guard = sum(result[r * COLUMNS + c] != 0x1234 for r in range(ROWS) for c in range(COLUMNS)
                    if r in (0, ROWS - 1) or c in (0, COLUMNS - 1))
        source = sources[(case + 1) * SOURCE_SIZE:(case + 2) * SOURCE_SIZE]
        sparse = sources[sparse_start + (case + 1) * SPARSE_SIZE:
                         sparse_start + (case + 2) * SPARSE_SIZE]
        print(f"  Changed guards={guard}/132; source/sparse changes="
              f"{sum(a != b for a, b in zip(source, SOURCE_SEED))}/"
              f"{sum(a != b for a, b in zip(sparse, SPARSE_SEED))}")
        for stride in (4, 8, 12, 16, 1600):
            errors = 0
            for r in range(32):
                for c in range(32):
                    byte = SPARSE_SEED[(r - 1) * 16 + c // 8] if stride == 1600 and r else SOURCE_SEED[r * stride + c // 8]
                    expected = 0x1234 if byte & (0x80 >> (c % 8)) else 0xffff
                    errors += result[(r + 1) * COLUMNS + c + 1] != expected
            print(f"  MSB-first transparent ones, {stride}-byte stride: {errors}/1024 mismatches")
        if case:
            print(f"  Differences vs offset 00h: {sum(a != b for a, b in zip(results[0], result))}/{PIXELS}")
    print(f"Destination/source restored={bool(restored)}/{bool(source_restored)}; "
          f"timeout={bool(reboot)}; reboot after register writes")


if __name__ == "__main__":
    main()
