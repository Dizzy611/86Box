#!/usr/bin/env python3
"""Analyze the NM2093 host-transfer raster operation and clipping capture."""

import argparse
from pathlib import Path
import struct

ROWS = COLUMNS = 34
PIXELS = ROWS * COLUMNS
CASES = 4
SOURCE_SIZE = SPARSE_SIZE = 16
CAPTURE = struct.Struct(
    f"<8s{3 + CASES * 3}I12B{(2 + CASES) * PIXELS + 2}H"
    f"{(1 + CASES) * (SOURCE_SIZE + SPARSE_SIZE)}s"
)
SOURCE = (0x0000, 0xffff, 0x5555, 0xaaaa, 0x0f0f, 0xf0f0, 0x3333, 0xcccc)
SOURCE_SEED = bytes(((i * 73 + 19) ^ (i * 11)) & 0xff for i in range(SOURCE_SIZE))
SPARSE_SEED = bytes(((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff
                    for i in range(SPARSE_SIZE))
NAMES = ("copy", "AND, broad clip", "AND, partial clip", "XOR")


def expected_pixels(case, clipped=False):
    pixels = [0x1234] * PIXELS
    for row in range(2):
        for col in range(4):
            if clipped and not (row == 1 and 1 <= col < 3):
                continue
            source = SOURCE[row * 4 + col]
            result = source if case == 0 else source ^ 0x1234 if case == 3 else source & 0x1234
            pixels[(row + 1) * COLUMNS + col + 1] = result
    return pixels


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMHROP01":
        raise ValueError("unsupported capture format")
    bar, initial, baseline_status = values[1:4]
    statuses = [values[4 + i * 3:7 + i * 3] for i in range(CASES)]
    flag_start = 4 + CASES * 3
    (a20, first, second, saved, baseline_ok, started, source_saved, source_verified,
     reboot, completed, restored, source_restored) = values[flag_start:flag_start + 12]
    flags = (a20, saved, baseline_ok, source_saved, source_verified, reboot, restored, source_restored)
    if (any(v not in (0, 1) for v in flags) or started > CASES or completed > started
            or (completed and not baseline_ok) or (reboot and completed == CASES)
            or any(s[2] != 0xffffffff and s[2] > 65536 for s in statuses)):
        raise ValueError("invalid or inconsistent capture flags or polling counts")
    pixel_start = flag_start + 12
    pixels = values[pixel_start:pixel_start + (2 + CASES) * PIXELS]
    baseline = pixels[PIXELS:2 * PIXELS]
    if baseline_ok and any(p != 0xf800 for p in baseline):
        raise ValueError("baseline flag disagrees with pixels")
    xms_before, xms_after = values[pixel_start + (2 + CASES) * PIXELS:
                                   pixel_start + (2 + CASES) * PIXELS + 2]
    sources = values[-1]
    sparse_start = (1 + CASES) * SOURCE_SIZE
    print(f"BAR={bar:08x}; initial/baseline status={initial:08x}/{baseline_status:08x}")
    print(f"A20 verified={bool(a20)} ({first:02x} {second:02x}); XMS={xms_before:04x}/{xms_after:04x}")
    print(f"Saved destination/source={bool(saved)}/{bool(source_saved)}; "
          f"baseline/source verified={bool(baseline_ok)}/{bool(source_verified)}; "
          f"started/completed={started}/{completed}")
    damaged = False
    for case in range(started):
        start, final, remaining = statuses[case]
        print(f"{NAMES[case]}: start/final={start:08x}/{final:08x}; remaining={remaining}")
        if case >= completed:
            continue
        result = pixels[(2 + case) * PIXELS:(3 + case) * PIXELS]
        candidates = [("unclipped", expected_pixels(case))]
        if case == 2:
            candidates.append(("clipped", expected_pixels(case, clipped=True)))
        for name, expected in candidates:
            print(f"  {name} mismatches={sum(a != b for a, b in zip(result, expected))}/{PIXELS}")
        guards = sum(result[r * COLUMNS + c] != 0x1234
                     for r in range(ROWS) for c in range(COLUMNS)
                     if not (1 <= r <= 2 and 1 <= c <= 4))
        source = sources[(case + 1) * SOURCE_SIZE:(case + 2) * SOURCE_SIZE]
        sparse = sources[sparse_start + (case + 1) * SPARSE_SIZE:
                         sparse_start + (case + 2) * SPARSE_SIZE]
        source_changes = sum(a != b for a, b in zip(source, SOURCE_SEED))
        sparse_changes = sum(a != b for a, b in zip(sparse, SPARSE_SEED))
        print(f"  Changed guards={guards}; source/sparse changes={source_changes}/{sparse_changes}")
        damaged |= bool(guards or source_changes or sparse_changes)
    print(f"Destination/source restored={bool(restored)}/{bool(source_restored)}; timeout={bool(reboot)}")
    if damaged or not (a20 and saved and baseline_ok and source_saved and source_verified and
                       completed == CASES and restored and source_restored and not reboot):
        raise ValueError("probe did not complete safely and restore all saved regions")


if __name__ == "__main__":
    main()
