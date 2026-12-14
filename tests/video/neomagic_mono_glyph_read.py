#!/usr/bin/env python3
"""Analyze NM2093 host monochrome glyph captures."""

import argparse
from pathlib import Path
import struct

ROWS, COLUMNS = 13, 8
PIXELS = ROWS * COLUMNS
SOURCE_SIZE, SPARSE_SIZE = 512, 31 * 16
SOURCE_SEED = bytes(((i * 73 + 19) ^ (i * 11)) & 0xff for i in range(SOURCE_SIZE))
SPARSE_SEED = bytes(((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff for i in range(SPARSE_SIZE))
GLYPHS = (
    (5, 8, bytes.fromhex("0000888888889868")),
    (2, 10, bytes.fromhex("00008080c08080808040")),
    (1, 11, bytes.fromhex("0000808080808080808080")),
    (7, 11, bytes.fromhex("aa55c638e01cfe826cd600")),
)
WINDOW_GLYPHS = (
    (5, 11, bytes.fromhex("0000788484848484848478")),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if data[:8] not in (b"NMM71101", b"NMWCOL01"):
        raise ValueError("unsupported capture format")
    cases = 2 if data[:8] == b"NMWCOL01" else 8
    capture = struct.Struct(
        f"<8s{3 + cases * 6}I12B{(2 + cases) * PIXELS + 2}H"
        f"{(1 + cases) * (SOURCE_SIZE + SPARSE_SIZE)}s"
    )
    if len(data) != capture.size:
        raise ValueError(f"expected {capture.size} bytes, got {len(data)}")
    values = capture.unpack(data)
    glyphs = WINDOW_GLYPHS if values[0] == b"NMWCOL01" else GLYPHS
    bar, initial, baseline_status = values[1:4]
    statuses = [values[4 + i * 6:10 + i * 6] for i in range(cases)]
    flag_start = 4 + cases * 6
    (a20, first, second, saved, baseline_ok, started, source_saved, source_verified,
     reboot, completed, restored, source_restored) = values[flag_start:flag_start + 12]
    flags = (a20, saved, baseline_ok, source_saved, source_verified, reboot, restored, source_restored)
    if (any(v not in (0, 1) for v in flags) or started > cases or completed > started
            or (completed and not (baseline_ok and source_verified))
            or (reboot and completed == cases)
            or any(s[5] != 0xffffffff and s[5] > 65536 for s in statuses)):
        raise ValueError("invalid or inconsistent capture flags or polling counts")
    pixel_start = flag_start + 12
    pixels = values[pixel_start:pixel_start + (2 + cases) * PIXELS]
    baseline = pixels[PIXELS:2 * PIXELS]
    results = [pixels[(2 + i) * PIXELS:(3 + i) * PIXELS] for i in range(cases)]
    xms_before, xms_after = values[pixel_start + (2 + cases) * PIXELS:
                                   pixel_start + (2 + cases) * PIXELS + 2]
    source_data = values[-1]
    sparse_start = (1 + cases) * SOURCE_SIZE
    if baseline_ok and any(p != 0xf800 for p in baseline):
        raise ValueError("baseline flag disagrees with pixels")
    print(f"BAR={bar:08x}; initial/baseline status={initial:08x}/{baseline_status:08x}")
    print(f"A20 verified={bool(a20)} ({first:02x} {second:02x}); XMS={xms_before:04x}/{xms_after:04x}")
    print(f"Saved destination/source={bool(saved)}/{bool(source_saved)}; "
          f"baseline/source verified={bool(baseline_ok)}/{bool(source_verified)}; "
          f"started/completed={started}/{completed}")
    for i in range(started):
        width, height, rows = glyphs[i // 2]
        status = statuses[i]
        print(f"Case {i + 1}: {width}x{height}, {'nonzero' if i % 2 else 'zero'} source; "
              f"status=" + "/".join(f"{n:08x}" for n in status[:5]) + f"; remaining={status[5]}")
        if i >= completed:
            continue
        result = results[i]
        mismatches = 0
        guard_changes = 0
        for r in range(ROWS):
            for c in range(COLUMNS):
                inside = 1 <= r <= height and 1 <= c <= width
                foreground = 0 if values[0] == b"NMWCOL01" else 0xffff
                expected = foreground if inside and rows[r - 1] & (0x80 >> (c - 1)) else 0x1234
                if inside:
                    mismatches += result[r * COLUMNS + c] != expected
                else:
                    guard_changes += result[r * COLUMNS + c] != 0x1234
        source = source_data[(i + 1) * SOURCE_SIZE:(i + 2) * SOURCE_SIZE]
        sparse = source_data[sparse_start + (i + 1) * SPARSE_SIZE:
                             sparse_start + (i + 2) * SPARSE_SIZE]
        print(f"  Host-data model mismatches={mismatches}/{width * height}; "
              f"changed guards={guard_changes}/{PIXELS - width * height}; "
              f"source/sparse changes={sum(a != b for a, b in zip(source, SOURCE_SEED))}/"
              f"{sum(a != b for a, b in zip(sparse, SPARSE_SEED))}")
        if i % 2:
            print(f"  Zero vs nonzero destination differences="
                  f"{sum(a != b for a, b in zip(results[i - 1], result))}/{PIXELS}")
    print(f"Destination/source restored={bool(restored)}/{bool(source_restored)}; "
          f"timeout={bool(reboot)}; reboot after register writes")


if __name__ == "__main__":
    main()
