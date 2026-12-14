#!/usr/bin/env python3
"""Analyze the NM2093 16-bit host-transfer batch."""

import argparse
from pathlib import Path
import struct

ROWS, COLUMNS, CASES = 5, 800, 2
PIXELS = ROWS * COLUMNS
SOURCE_SIZE, SPARSE_SIZE = 16, 16
CAPTURE = struct.Struct(
    f"<8s{3 + CASES * 3}I12B{(2 + CASES) * PIXELS + 2}H"
    f"{(1 + CASES) * (SOURCE_SIZE + SPARSE_SIZE)}s"
)
SOURCE_SEED = bytes(((i * 73 + 19) ^ (i * 11)) & 0xff for i in range(SOURCE_SIZE))
SPARSE_SEED = bytes(((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff
                    for i in range(SPARSE_SIZE))
HOST_DATA = bytes(((i * 43 + 29) ^ (i * 7)) & 0xff for i in range(24))
SHAPES = ((4, 3), (5, 2))


def expected_result(width, height, stride, data, row_padded=False):
    expected = bytearray(b"\x34\x12" * PIXELS)
    row_bytes = width * 2
    stream_stride = (row_bytes + 3) & ~3 if row_padded else row_bytes
    for row in range(height):
        for col in range(row_bytes):
            index = row * stream_stride + col
            if index < len(data):
                expected[1600 + 16 + row * stride + col] = data[index]
    return expected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMH16001":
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
    seed = b"\x34\x12" * PIXELS
    for case in range(started):
        width, height = SHAPES[case]
        start, final, remaining = statuses[case]
        print(f"{width}x{height}: start/final={start:08x}/{final:08x}; remaining={remaining}")
        if case >= completed:
            print("  No result captured: command did not complete safely.")
            continue
        result = pixels[(2 + case) * PIXELS:(3 + case) * PIXELS]
        actual = struct.pack(f"<{PIXELS}H", *result)
        source = sources[(case + 1) * SOURCE_SIZE:(case + 2) * SOURCE_SIZE]
        sparse = sources[sparse_start + (case + 1) * SPARSE_SIZE:
                         sparse_start + (case + 2) * SPARSE_SIZE]
        source_changes = sum(a != b for a, b in zip(source, SOURCE_SEED))
        sparse_changes = sum(a != b for a, b in zip(sparse, SPARSE_SEED))
        stream = HOST_DATA[:width * height * 2]
        reversed_dwords = b"".join(stream[i:i + 4][::-1] for i in range(0, len(stream), 4))
        candidates = []
        for stride in (640, 800, 1600):
            for byte_order, ordered in (("little-endian", stream), ("reversed-dwords", reversed_dwords)):
                for padded in (False, True) if width & 1 else (False,):
                    expected = expected_result(width, height, stride, ordered, padded)
                    errors = sum(a != b for a, b in zip(actual, expected))
                    candidates.append((errors, stride, byte_order, padded))
        for errors, stride, order, padded in sorted(candidates)[:4]:
            packing = "row-padded, submitted bytes only" if padded else "continuous"
            print(f"  {packing}, {order}, destination stride={stride}: {errors}/{len(actual)} byte mismatches")
        intended = {1600 + 16 + row * 1600 + col
                    for row in range(height) for col in range(width * 2)}
        guards = sum(a != b for index, (a, b) in enumerate(zip(actual, seed)) if index not in intended)
        print(f"  Changed bytes outside expected rectangle={guards}; "
              f"source/sparse changes={source_changes}/{sparse_changes}")
        damaged |= bool(source_changes or sparse_changes)
    print(f"Entire {PIXELS * 2}-byte destination region/source restored={bool(restored)}/{bool(source_restored)}; "
          f"timeout={bool(reboot)}; reboot after register writes")
    if damaged or not (a20 and saved and baseline_ok and source_saved and source_verified and
                       completed == CASES and restored and source_restored and not reboot):
        raise ValueError("probe did not complete safely and restore all saved regions")


if __name__ == "__main__":
    main()
