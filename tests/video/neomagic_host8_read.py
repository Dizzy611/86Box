#!/usr/bin/env python3
"""Analyze the NM2093 8-bit coordinate host-transfer and XOR-fill capture."""

import argparse
from pathlib import Path
import struct

ROWS, COLUMNS = 34, 34
ROW_BYTES = COLUMNS * 2
PIXELS = ROWS * COLUMNS
SOURCE_SIZE = SPARSE_SIZE = 16
def capture_format(cases):
    return struct.Struct(
        f"<8s{3 + cases * 3}I12B{(2 + cases) * PIXELS + 2}H"
        f"{(1 + cases) * (SOURCE_SIZE + SPARSE_SIZE)}s"
    )
SOURCE_SEED = bytes(((i * 73 + 19) ^ (i * 11)) & 0xff for i in range(SOURCE_SIZE))
SPARSE_SEED = bytes(((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff
                    for i in range(SPARSE_SIZE))
HOST_DATA = bytes.fromhex("0123456789abcdef1032547698badcfe")
NAMES = ("8x2 copy", "8x2 XOR transfer", "8x2 XOR fill",
         "6x2 copy, final offset 4", "6x2 copy, final offset 0") + tuple(
             f"8x2 {'copy' if i < 4 else 'XOR'} fill, x={36 + i % 4}"
             for i in range(8)
         )


def expected_pixels(case, row_padded=True):
    width = 8 if case < 3 else 6
    result = bytearray(b"\x34\x12" * PIXELS)
    for row in range(2):
        for col in range(width):
            index = (row + 1) * ROW_BYTES + col + 1
            source_index = row * (8 if row_padded else width) + col
            source = HOST_DATA[source_index]
            if case == 1:
                result[index] ^= source
            elif case == 2:
                result[index] ^= 0x5a if col % 2 == 0 else 0xa5
            else:
                result[index] = source
    return bytes(result)


def expected_fill_pixels(case, lanes, absolute=True):
    result = bytearray(b"\x34\x12" * PIXELS)
    start = 4 + (case - 5) % 4
    color = bytes.fromhex("a55ac336")
    for row in range(2):
        for col in range(8):
            index = (row + 1) * ROW_BYTES + start + col
            lane = ((32 + start + col) if absolute else col) % lanes
            if case >= 9:
                result[index] ^= color[lane]
            else:
                result[index] = color[lane]
    return bytes(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    magic = data[:8]
    if magic == b"NMH8A001":
        first_case, cases = 0, 3
    elif magic == b"NMH8U001":
        first_case, cases = 3, 2
    elif magic == b"NMF80001":
        first_case, cases = 5, 8
    else:
        raise ValueError("unsupported capture format")
    capture = capture_format(cases)
    if len(data) != capture.size:
        raise ValueError(f"expected {capture.size} bytes, got {len(data)}")
    values = capture.unpack(data)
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
    pixels = values[pixel_start:pixel_start + (2 + cases) * PIXELS]
    baseline = pixels[PIXELS:2 * PIXELS]
    if baseline_ok and any(p != 0x5a5a for p in baseline):
        raise ValueError("baseline flag disagrees with pixels")
    xms_before, xms_after = values[pixel_start + (2 + cases) * PIXELS:
                                   pixel_start + (2 + cases) * PIXELS + 2]
    sources = values[-1]
    sparse_start = (1 + cases) * SOURCE_SIZE
    print(f"BAR={bar:08x}; initial/baseline status={initial:08x}/{baseline_status:08x}")
    print(f"A20 verified={bool(a20)} ({first:02x} {second:02x}); XMS={xms_before:04x}/{xms_after:04x}")
    print(f"Saved destination/source={bool(saved)}/{bool(source_saved)}; "
          f"baseline/source verified={bool(baseline_ok)}/{bool(source_verified)}; "
          f"started/completed={started}/{completed}")
    damaged = False
    seed = b"\x34\x12" * PIXELS
    for index in range(started):
        case = first_case + index
        start, final, remaining = statuses[index]
        print(f"{NAMES[case]}: start/final={start:08x}/{final:08x}; remaining={remaining}")
        if index >= completed:
            print("  No result captured: command did not complete safely.")
            continue
        words = pixels[(2 + index) * PIXELS:(3 + index) * PIXELS]
        actual = struct.pack(f"<{PIXELS}H", *words)
        if case >= 5:
            for label, lanes, absolute in (("2-byte absolute", 2, True),
                                           ("4-byte absolute", 4, True),
                                           ("2-byte relative", 2, False),
                                           ("low-byte", 1, True)):
                expected = expected_fill_pixels(case, lanes, absolute)
                mismatches = sum(a != b for a, b in zip(actual, expected))
                print(f"  {label} model mismatches={mismatches}/{len(actual)} bytes")
            first_pixel = ROW_BYTES + 4 + (case - 5) % 4
            print(f"  First row pixels={actual[first_pixel:first_pixel + 8].hex(' ')}")
        else:
            expected = expected_pixels(case)
            mismatches = sum(a != b for a, b in zip(actual, expected))
            model = "Fill" if case == 2 else "Row-padded"
            print(f"  {model} model mismatches={mismatches}/{len(actual)} bytes")
        if 3 <= case < 5:
            continuous = expected_pixels(case, row_padded=False)
            print(f"  Continuous model mismatches={sum(a != b for a, b in zip(actual, continuous))}/{len(actual)} bytes")
        width = 6 if 3 <= case < 5 else 8
        start_col = 4 + (case - 5) % 4 if case >= 5 else 1
        intended = {(row + 1) * ROW_BYTES + col + start_col for row in range(2) for col in range(width)}
        guards = sum(a != b for index, (a, b) in enumerate(zip(actual, seed)) if index not in intended)
        source = sources[(index + 1) * SOURCE_SIZE:(index + 2) * SOURCE_SIZE]
        sparse = sources[sparse_start + (index + 1) * SPARSE_SIZE:
                         sparse_start + (index + 2) * SPARSE_SIZE]
        source_changes = sum(a != b for a, b in zip(source, SOURCE_SEED))
        sparse_changes = sum(a != b for a, b in zip(sparse, SPARSE_SEED))
        print(f"  Changed guard bytes={guards}; source/sparse changes={source_changes}/{sparse_changes}")
        damaged |= bool(guards or source_changes or sparse_changes)
    print(f"Destination/source restored={bool(restored)}/{bool(source_restored)}; timeout={bool(reboot)}")
    if damaged or not (a20 and saved and baseline_ok and source_saved and source_verified and
                       completed == cases and restored and source_restored and not reboot):
        raise ValueError("probe did not complete safely and restore all saved regions")


if __name__ == "__main__":
    main()
