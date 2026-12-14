#!/usr/bin/env python3
"""Analyze the NM2093 WinBench transparent and opaque monochrome batch."""

import argparse
from pathlib import Path
import struct

ROWS, COLUMNS, CASES = 15, 146, 5
PIXELS = ROWS * COLUMNS
SOURCE_SIZE, SPARSE_SIZE = 512, 31 * 16
CAPTURE = struct.Struct(
    f"<8s{3 + CASES * 3}I12B{(2 + CASES) * PIXELS + 2}H"
    f"{(1 + CASES) * (SOURCE_SIZE + SPARSE_SIZE)}s"
)
SOURCE_SEED = bytes(((i * 73 + 19) ^ (i * 11)) & 0xff for i in range(SOURCE_SIZE))
SPARSE_SEED = bytes(((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff
                    for i in range(SPARSE_SIZE))
CASES_INFO = (
    (144, 24, 5, 0xffff, 0x000f, True),
    (144, 24, 4, 0xffff, 0x000f, True),
    (66, 16, 7, 0xbdf7, 0x7bef, True),
    (16, 8, 6, 0, 0xbdf7, False),
    (39, 12, 6, 0, 0xbdf7, False),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMWB2001":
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
        width, expected_stride, expected_bit, fg, bg, transparent = CASES_INFO[case]
        print(f"{width}x13 {'transparent' if transparent else 'opaque'} mono, "
              f"pitch {expected_stride}, offset {expected_bit}: "
              f"start/final={start:08x}/{final:08x}; remaining={remaining}")
        if case >= completed:
            continue
        result = pixels[(2 + case) * PIXELS:(3 + case) * PIXELS]
        source = sources[(case + 1) * SOURCE_SIZE:(case + 2) * SOURCE_SIZE]
        sparse = sources[sparse_start + (case + 1) * SPARSE_SIZE:
                         sparse_start + (case + 2) * SPARSE_SIZE]
        source_changes = sum(a != b for a, b in zip(source, SOURCE_SEED))
        sparse_changes = sum(a != b for a, b in zip(sparse, SPARSE_SEED))
        guards = sum(result[r * COLUMNS + c] != 0x1234
                     for r in range(ROWS) for c in range(COLUMNS)
                     if not (1 <= r <= 13 and 1 <= c <= width))
        candidates = []
        for stride in (8, 12, 16, 20, 24):
            for bit_offset in range(16):
                errors = 0
                for row in range(13):
                    for col in range(width):
                        bit = col + bit_offset
                        byte = SOURCE_SEED[1 + row * stride + bit // 8]
                        expected = fg if byte & (0x80 >> (bit & 7)) else (0x1234 if transparent else bg)
                        errors += result[(row + 1) * COLUMNS + col + 1] != expected
                candidates.append((errors, stride, bit_offset))
        for errors, stride, bit in sorted(candidates)[:5]:
            print(f"  MSB-first: stride={stride}, start bit={bit}, mismatches={errors}/{width * 13}")
        print(f"  Changed guards={guards}; source/sparse changes={source_changes}/{sparse_changes}")
        damaged |= bool(guards or source_changes or sparse_changes)
    print(f"Destination/source restored={bool(restored)}/{bool(source_restored)}; "
          f"timeout={bool(reboot)}; reboot after register writes")
    if damaged or not (a20 and saved and baseline_ok and source_saved and source_verified and
                       completed == CASES and restored and source_restored and not reboot):
        raise ValueError("probe did not complete safely and restore all saved regions")


if __name__ == "__main__":
    main()
