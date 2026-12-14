#!/usr/bin/env python3
"""Analyze the NM2093 host monochrome source-register comparison."""

import argparse
from pathlib import Path
import struct

ROWS, COLUMNS = 13, 8
PIXELS = ROWS * COLUMNS
SOURCE_SIZE, SPARSE_SIZE = 512, 31 * 16
CAPTURE = struct.Struct(f"<8s15I12B{4 * PIXELS + 2}H{3 * SOURCE_SIZE + 3 * SPARSE_SIZE}s")
SOURCE_SEED = bytes(((i * 73 + 19) ^ (i * 11)) & 0xff for i in range(SOURCE_SIZE))
SPARSE_SEED = bytes(((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff for i in range(SPARSE_SIZE))
HOST_ROWS = bytes.fromhex("000078848484848484847800")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMMHST01":
        raise ValueError("unsupported capture format")
    bar, initial, baseline_status = values[1:4]
    statuses = (values[4:10], values[10:16])
    (a20, first, second, saved, baseline_ok, started, source_saved, source_verified,
     reboot, completed, restored, source_restored) = values[16:28]
    flags = (a20, saved, baseline_ok, source_saved, source_verified, reboot, restored, source_restored)
    if (any(v not in (0, 1) for v in flags) or started > 2 or completed > started
            or (completed and not (baseline_ok and source_verified))
            or (reboot and completed == 2)
            or any(s[5] != 0xffffffff and s[5] > 65536 for s in statuses)):
        raise ValueError("invalid or inconsistent capture flags or polling counts")
    pixels = values[28:28 + 4 * PIXELS]
    baseline = pixels[PIXELS:2 * PIXELS]
    results = (pixels[2 * PIXELS:3 * PIXELS], pixels[3 * PIXELS:])
    xms_before, xms_after = values[28 + 4 * PIXELS:30 + 4 * PIXELS]
    sources = values[-1]
    source_after = (sources[SOURCE_SIZE:2 * SOURCE_SIZE], sources[2 * SOURCE_SIZE:3 * SOURCE_SIZE])
    sparse_start = 3 * SOURCE_SIZE
    sparse_after = (sources[sparse_start + SPARSE_SIZE:sparse_start + 2 * SPARSE_SIZE],
                    sources[sparse_start + 2 * SPARSE_SIZE:sparse_start + 3 * SPARSE_SIZE])
    if baseline_ok and any(p != 0xf800 for p in baseline):
        raise ValueError("baseline flag disagrees with pixels")
    print(f"BAR={bar:08x}; initial/baseline status={initial:08x}/{baseline_status:08x}")
    print(f"A20 verified={bool(a20)} ({first:02x} {second:02x}); XMS={xms_before:04x}/{xms_after:04x}")
    print(f"Saved destination/source={bool(saved)}/{bool(source_saved)}; "
          f"baseline/source verified={bool(baseline_ok)}/{bool(source_verified)}; "
          f"started/completed={started}/{completed}")
    for case in range(started):
        status = statuses[case]
        print(f"{'Nonzero' if case else 'Zero'} source status start/after1/after2/after3/final="
              + "/".join(f"{n:08x}" for n in status[:5]) + f"; remaining={status[5]}")
        if case >= completed:
            continue
        result = results[case]
        guard = sum(result[r * COLUMNS + c] != 0x1234 for r in range(ROWS) for c in range(COLUMNS)
                    if r in (0, ROWS - 1) or c in (0, COLUMNS - 1))
        mismatch = sum(result[(r + 1) * COLUMNS + c + 1] !=
                       (0xffff if HOST_ROWS[r] & (0x80 >> c) else 0x1234)
                       for r in range(11) for c in range(6))
        source_changes = sum(a != b for a, b in zip(source_after[case], SOURCE_SEED))
        sparse_changes = sum(a != b for a, b in zip(sparse_after[case], SPARSE_SEED))
        print(f"  Host-data model mismatches={mismatch}/66; changed guards={guard}/38; "
              f"source/sparse changes={source_changes}/{sparse_changes}")
        for r in range(11):
            print(f"  {r:2d}: " + " ".join(f"{p:04x}" for p in result[(r + 1) * COLUMNS + 1:
                                                                       (r + 1) * COLUMNS + 7]))
    if completed == 2:
        print(f"Zero vs nonzero destination differences: "
              f"{sum(a != b for a, b in zip(*results))}/{PIXELS}")
    print(f"Destination/source restored={bool(restored)}/{bool(source_restored)}; "
          f"timeout={bool(reboot)}; reboot after register writes")


if __name__ == "__main__":
    main()
