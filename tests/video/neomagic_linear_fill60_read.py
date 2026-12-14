#!/usr/bin/env python3
"""Summarize the NM2093 600c0a08 linear-fill capture."""

import argparse
from pathlib import Path
import struct


ROWS, COLUMNS, CASES = 5, 800, 2
PIXELS = ROWS * COLUMNS
SOURCE_SIZE, SPARSE_SIZE = 16, 16
ALT_ROWS, ALT_COLUMNS = 4, 16
ALT_PIXELS = ALT_ROWS * ALT_COLUMNS
CAPTURE = struct.Struct(
    f"<8s{3 + CASES * 3}I12B{(2 + CASES) * PIXELS + 2}H"
    f"{(1 + CASES) * (SOURCE_SIZE + SPARSE_SIZE)}sB{(1 + CASES) * ALT_PIXELS}H"
)
SOURCE_SEED = bytes(((i * 73 + 19) ^ (i * 11)) & 0xff for i in range(SOURCE_SIZE))
SPARSE_SEED = bytes(((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff
                    for i in range(SPARSE_SIZE))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMF60002":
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
    if a20 and (first != second or xms_after != 1):
        raise ValueError("A20 flag disagrees with XMS or alias samples")
    for case in range(completed):
        if statuses[case][1] & 1 or ((statuses[case][1] ^ initial) & 0xff00):
            raise ValueError("completed case has non-quiescent final status")
    source_index = pixel_start + (2 + CASES) * PIXELS + 2
    sources = values[source_index]
    alt_restored = values[source_index + 1]
    if alt_restored not in (0, 1):
        raise ValueError("invalid alternate-region restoration flag")
    alt = values[source_index + 2:]
    alt_original = alt[:ALT_PIXELS]
    sparse_start = (1 + CASES) * SOURCE_SIZE
    print(f"BAR={bar:08x}; initial/baseline status={initial:08x}/{baseline_status:08x}")
    print(f"A20 verified={bool(a20)} ({first:02x} {second:02x}); XMS={xms_before:04x}/{xms_after:04x}")
    print(f"Saved destination/source={bool(saved)}/{bool(source_saved)}; "
          f"baseline/source verified={bool(baseline_ok)}/{bool(source_verified)}; "
          f"started/completed={started}/{completed}")
    damaged = False
    for case in range(started):
        label = "after destination write" if case == 0 else "after extent write"
        start, final, remaining = statuses[case]
        print(f"{label}: start/final={start:08x}/{final:08x}; remaining={remaining}")
        if case >= completed:
            print("  No result captured: command did not complete safely.")
            continue
        result = pixels[(2 + case) * PIXELS:(3 + case) * PIXELS]
        changed = [(i // COLUMNS, i % COLUMNS, value)
                   for i, value in enumerate(result) if value != 0x1234]
        changed_bytes = sum((value & 0xff != 0x34) + (value >> 8 != 0x12)
                            for _, _, value in changed)
        target = {(row + 1, col + 8) for row in range(2) for col in range(4)}
        guards = sum((row, col) not in target for row, col, _ in changed)
        source = sources[(case + 1) * SOURCE_SIZE:(case + 2) * SOURCE_SIZE]
        sparse = sources[sparse_start + (case + 1) * SPARSE_SIZE:
                         sparse_start + (case + 2) * SPARSE_SIZE]
        source_changes = sum(a != b for a, b in zip(source, SOURCE_SEED))
        sparse_changes = sum(a != b for a, b in zip(sparse, SPARSE_SEED))
        alt_result = alt[(case + 1) * ALT_PIXELS:(case + 2) * ALT_PIXELS]
        alt_changed = [(i // ALT_COLUMNS, i % ALT_COLUMNS, value)
                       for i, value in enumerate(alt_result) if value != alt_original[i]]
        alt_target = {(row + 1, col + 4) for row in range(2) for col in range(4)}
        alt_guards = sum((row, col) not in alt_target for row, col, _ in alt_changed)
        print(f"  Changed words={len(changed)}, bytes={changed_bytes}, outside 4x2 target={guards}; "
              f"source/sparse changes={source_changes}/{sparse_changes}")
        print(f"  Alternate X/Y region changed words={len(alt_changed)}, "
              f"outside 4x2 target={alt_guards}")
        for row, col, value in changed[:32]:
            print(f"    row={row} column={col} value={value:04x}")
        if len(changed) > 32:
            print(f"    ... {len(changed) - 32} more changed words")
        for row, col, value in alt_changed[:32]:
            print(f"    alternate row={row} column={col} value={value:04x}")
        if len(alt_changed) > 32:
            print(f"    ... {len(alt_changed) - 32} more alternate changed words")
        damaged |= bool(source_changes or sparse_changes)
    print(f"Destination/source restored={bool(restored)}/{bool(source_restored)}; "
          f"alternate restored={bool(alt_restored)}; "
          f"timeout={bool(reboot)}; reboot after register writes")
    if damaged or not (a20 and saved and baseline_ok and source_saved and source_verified and
                       completed == CASES and restored and source_restored and alt_restored and not reboot):
        raise ValueError("probe did not complete safely and restore all saved regions")


if __name__ == "__main__":
    main()
