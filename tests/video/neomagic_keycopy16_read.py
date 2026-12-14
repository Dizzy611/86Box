#!/usr/bin/env python3
"""Analyze the NM2093 16-bit source-keyed linear-copy batch."""

import argparse
from pathlib import Path
import struct

ROWS, COLUMNS, CASES = 5, 800, 3
PIXELS = ROWS * COLUMNS
SOURCE_SIZE, SPARSE_SIZE = 32, 16
CAPTURE = struct.Struct(
    f"<8s{3 + CASES * 3}I12B{(2 + CASES) * PIXELS + 2}H"
    f"{(1 + CASES) * (SOURCE_SIZE + SPARSE_SIZE)}s"
)
SOURCE_PIXELS = (0x0000, 0x003c, 0x5a00, 0x5a3c, 0x2468, 0x3c00, 0x005a, 0xffff,
                 0x5a3c, 0x5a55, 0x773c, 0x0000, 0x00a5, 0xa500, 0x1357, 0xaaaa)
SOURCE_SEED = struct.pack("<16H", *SOURCE_PIXELS)
SWAP_SOURCE_PIXELS = (0x0000, 0x003c, 0x5a00, 0x5a3c, 0x3c5a, 0x3c00, 0x005a, 0xffff,
                      0x3c5a, 0x5a55, 0x773c, 0x0000, 0x3c55, 0x775a, 0x1357, 0xaaaa)
SPARSE_SEED = bytes(((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff
                    for i in range(SPARSE_SIZE))
KEYS = (None, 0, 0x5a3c)


def expected_result(key, mode, pixels=PIXELS, source_pixels=SOURCE_PIXELS):
    expected = bytearray(b"\x34\x12" * pixels)
    source_seed = struct.pack("<16H", *source_pixels)
    for index, value in enumerate(source_pixels):
        destination = 1600 + 16 + (index // 8) * 1600 + (index % 8) * 2
        source = source_seed[index * 2:index * 2 + 2]
        if key is None or mode == "unkeyed":
            expected[destination:destination + 2] = source
        elif mode == "16-bit":
            if value != key:
                expected[destination:destination + 2] = source
        elif mode == "16-bit-byte-swapped":
            swapped_key = ((key & 0xff) << 8) | (key >> 8)
            if value != swapped_key:
                expected[destination:destination + 2] = source
        elif mode == "low-byte":
            if value & 0xff != key & 0xff:
                expected[destination:destination + 2] = source
        elif mode == "high-byte":
            if value >> 8 != key >> 8:
                expected[destination:destination + 2] = source
        elif mode in ("per-byte", "per-byte-swapped"):
            comparison_key = (((key & 0xff) << 8) | (key >> 8)
                              if mode == "per-byte-swapped" else key)
            for byte in range(2):
                if source[byte] != (comparison_key >> (byte * 8)) & 0xff:
                    expected[destination + byte] = source[byte]
        else:
            raise ValueError(f"unknown comparison mode: {mode}")
    return expected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    source_pixels = SOURCE_PIXELS
    if data[:8] == b"NMK16001":
        rows, cases = ROWS, CASES
        keys = KEYS
        names = ("unkeyed", "key 0000h", "key 5a3ch")
        capture_format = CAPTURE
    elif data[:8] in (b"NMK16W01", b"NMK16S01"):
        rows, cases = 4, 4
        if data[:8] == b"NMK16S01":
            keys = (None, 0, 0x5a3c, 0x3c5a)
            names = ("unkeyed", "word 0000h", "word 5a3ch", "word 3c5ah")
            source_pixels = SWAP_SOURCE_PIXELS
        else:
            keys = (0, 0x5a3c, 0x5a3c, 0x5a3c)
            names = ("word 0000h", "word 5a3ch", "dword 00005a3ch", "dword 5a3c5a3ch")
        pixels = rows * COLUMNS
        capture_format = struct.Struct(
            f"<8s{3 + cases * 3}I12B{(2 + cases) * pixels + 2}H"
            f"{(1 + cases) * (SOURCE_SIZE + SPARSE_SIZE)}s"
        )
    else:
        raise ValueError("unsupported capture format")
    if len(data) != capture_format.size:
        raise ValueError(f"expected {capture_format.size} bytes, got {len(data)}")
    values = capture_format.unpack(data)
    pixels_per_region = rows * COLUMNS
    bar, initial, baseline_status = values[1:4]
    statuses = [values[4 + i * 3:7 + i * 3] for i in range(cases)]
    flag_start = 4 + cases * 3
    (a20, first, second, saved, baseline_ok, started, source_saved, source_verified,
     reboot, completed, restored, source_restored) = values[flag_start:flag_start + 12]
    flags = (a20, saved, baseline_ok, source_saved, source_verified, reboot, restored, source_restored)
    if (any(v not in (0, 1) for v in flags) or started > cases or completed > started
            or (completed and not baseline_ok) or (reboot and completed == cases)
            or any(s[2] != 0xffffffff and s[2] > 65536 for s in statuses)):
        raise ValueError("invalid or inconsistent capture flags or polling counts")
    pixel_start = flag_start + 12
    pixels = values[pixel_start:pixel_start + (2 + cases) * pixels_per_region]
    if baseline_ok and any(p != 0xf800 for p in pixels[pixels_per_region:2 * pixels_per_region]):
        raise ValueError("baseline flag disagrees with pixels")
    xms_before, xms_after = values[pixel_start + (2 + cases) * pixels_per_region:
                                   pixel_start + (2 + cases) * pixels_per_region + 2]
    sources = values[-1]
    sparse_start = (1 + cases) * SOURCE_SIZE
    print(f"BAR={bar:08x}; initial/baseline status={initial:08x}/{baseline_status:08x}")
    print(f"A20 verified={bool(a20)} ({first:02x} {second:02x}); XMS={xms_before:04x}/{xms_after:04x}")
    print(f"Saved destination/source={bool(saved)}/{bool(source_saved)}; "
          f"baseline/source verified={bool(baseline_ok)}/{bool(source_verified)}; "
          f"started/completed={started}/{completed}")
    damaged = False
    seed = b"\x34\x12" * pixels_per_region
    intended = {1600 + 16 + row * 1600 + col for row in range(2) for col in range(16)}
    for case in range(started):
        key = keys[case]
        start, final, remaining = statuses[case]
        print(f"{names[case]}: start/final={start:08x}/{final:08x}; remaining={remaining}")
        if case >= completed:
            print("  No result captured: command did not complete safely.")
            continue
        result = pixels[(2 + case) * pixels_per_region:(3 + case) * pixels_per_region]
        actual = struct.pack(f"<{pixels_per_region}H", *result)
        source = sources[(case + 1) * SOURCE_SIZE:(case + 2) * SOURCE_SIZE]
        sparse = sources[sparse_start + (case + 1) * SPARSE_SIZE:
                         sparse_start + (case + 2) * SPARSE_SIZE]
        source_seed = struct.pack("<16H", *source_pixels)
        source_changes = sum(a != b for a, b in zip(source, source_seed))
        sparse_changes = sum(a != b for a, b in zip(sparse, SPARSE_SEED))
        modes = (("unkeyed",) if key is None else
                 ("16-bit", "16-bit-byte-swapped", "low-byte", "high-byte",
                  "per-byte", "per-byte-swapped", "unkeyed"))
        for mode in modes:
            expected = expected_result(key, mode, pixels_per_region, source_pixels)
            errors = sum(a != b for a, b in zip(actual, expected))
            print(f"  {mode} comparison: {errors}/{len(actual)} byte mismatches")
        guards = sum(a != b for index, (a, b) in enumerate(zip(actual, seed)) if index not in intended)
        print(f"  Changed bytes outside expected rectangle={guards}; "
              f"source/sparse changes={source_changes}/{sparse_changes}")
        damaged |= bool(source_changes or sparse_changes)
    print(f"Entire {pixels_per_region * 2}-byte destination region/source restored={bool(restored)}/{bool(source_restored)}; "
          f"timeout={bool(reboot)}; power off after an incomplete run")
    if damaged or not (a20 and saved and baseline_ok and source_saved and source_verified and
                       completed == cases and restored and source_restored and not reboot):
        raise ValueError("probe did not complete safely and restore all saved regions")


if __name__ == "__main__":
    main()
