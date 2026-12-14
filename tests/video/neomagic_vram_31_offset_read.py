#!/usr/bin/env python3
"""Analyze the NM2093 31-pixel GXorInverted offset capture."""

import argparse
from pathlib import Path

from neomagic_vram_20_offset_read import CAPTURE, COLUMNS, PIXELS, ROWS, SOURCE_SEED, SOURCE_SIZE, SPARSE_SEED, SPARSE_SIZE


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NM31B001":
        raise ValueError("unsupported capture format")
    bar, initial, baseline_status = values[1:4]
    statuses = [values[4 + i * 3:7 + i * 3] for i in range(2)]
    flag_start = 10
    (a20, first, second, saved, baseline_ok, started, source_saved, source_verified,
     reboot, completed, restored, source_restored) = values[flag_start:flag_start + 12]
    flags = (a20, saved, baseline_ok, source_saved, source_verified, reboot, restored, source_restored)
    if (any(v not in (0, 1) for v in flags) or started > 2 or completed > started
            or (completed and not baseline_ok) or (reboot and completed == 2)
            or any(s[2] != 0xffffffff and s[2] > 65536 for s in statuses)):
        raise ValueError("invalid or inconsistent capture flags or polling counts")
    pixel_start = flag_start + 12
    pixels = values[pixel_start:pixel_start + 4 * PIXELS]
    baseline = pixels[PIXELS:2 * PIXELS]
    if baseline_ok and any(p != 0xf800 for p in baseline):
        raise ValueError("baseline flag disagrees with pixels")
    xms_before, xms_after = values[pixel_start + 4 * PIXELS:pixel_start + 4 * PIXELS + 2]
    sources = values[-1]
    sparse_start = 3 * SOURCE_SIZE
    print(f"BAR={bar:08x}; initial/baseline status={initial:08x}/{baseline_status:08x}")
    print(f"A20 verified={bool(a20)} ({first:02x} {second:02x}); XMS={xms_before:04x}/{xms_after:04x}")
    print(f"Saved destination/source={bool(saved)}/{bool(source_saved)}; "
          f"baseline/source verified={bool(baseline_ok)}/{bool(source_verified)}; "
          f"started/completed={started}/{completed}")
    for case, height in enumerate((11, 32)):
        if case >= started:
            break
        start, final, remaining = statuses[case]
        print(f"31x{height}, offset 01h: start/final={start:08x}/{final:08x}; remaining={remaining}")
        if case >= completed:
            continue
        result = pixels[(2 + case) * PIXELS:(3 + case) * PIXELS]
        guard = sum(result[r * COLUMNS + c] != 0x1234 for r in range(ROWS) for c in range(COLUMNS)
                    if not (1 <= r <= height and 1 <= c <= 31))
        source = sources[(case + 1) * SOURCE_SIZE:(case + 2) * SOURCE_SIZE]
        sparse = sources[sparse_start + (case + 1) * SPARSE_SIZE:
                         sparse_start + (case + 2) * SPARSE_SIZE]
        print(f"  Changed guards={guard}/{PIXELS - 31 * height}; source/sparse changes="
              f"{sum(a != b for a, b in zip(source, SOURCE_SEED))}/"
              f"{sum(a != b for a, b in zip(sparse, SPARSE_SEED))}")
        candidates = []
        for stride in (4, 8, 12, 16, 1600):
            for bit_offset in range(16):
                errors = 0
                for r in range(height):
                    for c in range(31):
                        bit = c + bit_offset
                        byte = (SPARSE_SEED[(r - 1) * 16 + bit // 8]
                                if stride == 1600 and r else SOURCE_SEED[r * stride + bit // 8])
                        expected = 0x1234 if byte & (0x80 >> (bit % 8)) else 0xffff
                        errors += result[(r + 1) * COLUMNS + c + 1] != expected
                candidates.append((errors, stride, bit_offset))
        for errors, stride, bit_offset in sorted(candidates)[:5]:
            print(f"  GXorInverted, MSB-first: stride={stride}, start bit={bit_offset}, "
                  f"mismatches={errors}/{31 * height}")
    print(f"Destination/source restored={bool(restored)}/{bool(source_restored)}; "
          f"timeout={bool(reboot)}; reboot after register writes")
    if not (a20 and saved and baseline_ok and source_saved and source_verified and
            completed == 2 and restored and source_restored and not reboot):
        raise ValueError("probe did not complete and restore all saved regions")


if __name__ == "__main__":
    main()
