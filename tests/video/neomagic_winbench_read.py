#!/usr/bin/env python3
"""Analyze the NM2093 WinBench blit batch capture."""

import argparse
from pathlib import Path
import struct

ROWS = COLUMNS = 34
PIXELS = ROWS * COLUMNS
CASES = 5
SOURCE_SIZE, SPARSE_SIZE = 512, 31 * 16
CAPTURE = struct.Struct(
    f"<8s{3 + CASES * 3}I12B{(2 + CASES) * PIXELS + 2}H"
    f"{(1 + CASES) * (SOURCE_SIZE + SPARSE_SIZE)}s"
)
SOURCE_SEED = bytes(
    0 if i in (0, 5) else ((i * 73 + 19) ^ (i * 11)) & 0xff
    for i in range(SOURCE_SIZE)
)
SPARSE_SEED = bytes(((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff
                    for i in range(SPARSE_SIZE))
NAMES = ("8x5 GXand, offset 16h", "8-bit fill", "8-bit copy",
         "8-bit transparent copy, key 00h", "8-bit transparent copy, key 8bh")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMWBP001":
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
        source = sources[(case + 1) * SOURCE_SIZE:(case + 2) * SOURCE_SIZE]
        sparse = sources[sparse_start + (case + 1) * SPARSE_SIZE:
                         sparse_start + (case + 2) * SPARSE_SIZE]
        source_changes = sum(a != b for a, b in zip(source, SOURCE_SEED))
        sparse_changes = sum(a != b for a, b in zip(sparse, SPARSE_SEED))
        if case == 0:
            guards = sum(result[r * COLUMNS + c] != 0x1234
                         for r in range(ROWS) for c in range(COLUMNS)
                         if not (1 <= r <= 5 and 1 <= c <= 8))
            candidates = []
            for stride in (2, 3, 4, 8, 1600):
                for bit_offset in range(16):
                    errors = 0
                    for row in range(5):
                        for col in range(8):
                            bit = col + bit_offset
                            byte = (SPARSE_SEED[(row - 1) * 16 + bit // 8]
                                    if stride == 1600 and row else
                                    SOURCE_SEED[row * stride + bit // 8])
                            expected = 0x1234 if byte & (0x80 >> (bit & 7)) else 0
                            errors += result[(row + 1) * COLUMNS + col + 1] != expected
                    candidates.append((errors, stride, bit_offset))
            for errors, stride, bit in sorted(candidates)[:5]:
                print(f"  GXand MSB-first: stride={stride}, start bit={bit}, mismatches={errors}/40")
        else:
            actual = struct.pack(f"<{PIXELS}H", *result)
            seed = b"\x34\x12" * PIXELS
            offset = (COLUMNS + 1) * 2
            guards = sum(a != b for i, (a, b) in enumerate(zip(actual, seed))
                         if not offset <= i < offset + 17)
            if case == 1:
                expected = bytes([0x5a] * 17)
            elif case == 2:
                expected = SOURCE_SEED[:17]
            else:
                key = 0 if case == 3 else 0x8b
                expected = bytes(seed[offset + i] if b == key else b
                                 for i, b in enumerate(SOURCE_SEED[:17]))
            print(f"  Expected-result mismatches={sum(a != b for a, b in zip(actual[offset:offset + 17], expected))}/17")
            print(f"  Actual bytes={actual[offset:offset + 17].hex()}")
        print(f"  Changed guards={guards}; source/sparse changes={source_changes}/{sparse_changes}")
        damaged |= bool(guards or source_changes or sparse_changes)
    print(f"Destination/source restored={bool(restored)}/{bool(source_restored)}; "
          f"timeout={bool(reboot)}; reboot after register writes")
    if damaged or not (a20 and saved and baseline_ok and source_saved and source_verified and
                       completed == CASES and restored and source_restored and not reboot):
        raise ValueError("probe did not complete safely and restore all saved regions")


if __name__ == "__main__":
    main()
