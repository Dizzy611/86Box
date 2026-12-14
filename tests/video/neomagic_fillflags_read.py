#!/usr/bin/env python3
"""Summarize the NM2093 linear-fill control-field capture."""

import argparse
from pathlib import Path
import struct

from neomagic_linear_fill60_read import SOURCE_SEED, SOURCE_SIZE, SPARSE_SEED, SPARSE_SIZE


ROWS, COLUMNS, CASES = 4, 600, 7
PIXELS = ROWS * COLUMNS
ALT_ROWS, ALT_COLUMNS = 4, 16
ALT_PIXELS = ALT_ROWS * ALT_COLUMNS
CAPTURE = struct.Struct(
    f"<8s{3 + CASES * 3}I12B{(2 + CASES) * PIXELS + 2}H"
    f"{(1 + CASES) * (SOURCE_SIZE + SPARSE_SIZE)}sB{(1 + CASES) * ALT_PIXELS}H"
    + "IIIHHH" * CASES + "B"
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMFLG001":
        raise ValueError("unsupported capture format")
    bar, initial, baseline_status = values[1:4]
    statuses = [values[4 + i * 3:7 + i * 3] for i in range(CASES)]
    flag_start = 4 + CASES * 3
    (a20, first, second, saved, baseline_ok, started, source_saved, source_verified,
     reboot, completed, restored, source_restored) = values[flag_start:flag_start + 12]
    flags = (a20, saved, baseline_ok, source_saved, source_verified, reboot, restored, source_restored)
    if (any(v not in (0, 1) for v in flags) or started > CASES or completed > started
            or (completed and not baseline_ok) or (reboot and completed == CASES)):
        raise ValueError("invalid or inconsistent capture flags")
    pixel_start = flag_start + 12
    pixels = values[pixel_start:pixel_start + (2 + CASES) * PIXELS]
    if baseline_ok and any(p != 0xf800 for p in pixels[PIXELS:2 * PIXELS]):
        raise ValueError("baseline flag disagrees with pixels")
    xms_index = pixel_start + (2 + CASES) * PIXELS
    xms_before, xms_after = values[xms_index:xms_index + 2]
    if a20 and (first != second or xms_after != 1):
        raise ValueError("A20 flag disagrees with XMS or alias samples")
    sources = values[xms_index + 2]
    alt_restored = values[xms_index + 3]
    if alt_restored not in (0, 1):
        raise ValueError("invalid alternate-region restoration flag")
    alt_start = xms_index + 4
    alt = values[alt_start:alt_start + (1 + CASES) * ALT_PIXELS]
    alt_original = alt[:ALT_PIXELS]
    pre_values = values[alt_start + (1 + CASES) * ALT_PIXELS:-1]
    guard_changed = values[-1]
    if guard_changed not in (0, 1):
        raise ValueError("invalid guard flag")
    sparse_start = (1 + CASES) * SOURCE_SIZE
    print(f"BAR={bar:08x}; initial/baseline status={initial:08x}/{baseline_status:08x}")
    print(f"A20 verified={bool(a20)} ({first:02x} {second:02x}); XMS={xms_before:04x}/{xms_after:04x}")
    print(f"Saved destination/source={bool(saved)}/{bool(source_saved)}; "
          f"baseline/source verified={bool(baseline_ok)}/{bool(source_verified)}; "
          f"started/completed={started}/{completed}")
    damaged = False
    for case in range(started):
        control = 0x600c0a08 | ((case + 1) << 20)
        pre_start, pre_final, pre_remaining, pre_changed, pre_alt, pre_pixel = pre_values[case * 6:case * 6 + 6]
        post_start, post_final, post_remaining = statuses[case]
        print(f"control={control:08x}: destination status={pre_start:08x}/{pre_final:08x}; "
              f"remaining={pre_remaining}")
        if pre_remaining == 0xffffffff:
            print("  Destination status was not recorded.")
        elif pre_remaining == 0:
            print("  Destination write did not quiesce; no pre-extent snapshot.")
        else:
            if (pre_remaining > 65536 or pre_final & 1 or ((pre_final ^ initial) & 0xff00)
                    or pre_changed > PIXELS or pre_alt > ALT_PIXELS):
                raise ValueError("invalid pre-extent status or change count")
            print(f"  Before extent: destination changes={pre_changed}, alternate changes={pre_alt}, "
                  f"target word={pre_pixel:04x}")
        if case >= completed:
            print("  No final result captured: command did not complete safely.")
            continue
        if (pre_remaining in (0, 0xffffffff) or post_remaining in (0, 0xffffffff)
                or post_remaining > 65536 or post_final & 1 or ((post_final ^ initial) & 0xff00)):
            raise ValueError("completed case has invalid or non-quiescent status")
        print(f"  Extent status={post_start:08x}/{post_final:08x}; remaining={post_remaining}")
        result = pixels[(2 + case) * PIXELS:(3 + case) * PIXELS]
        changed = [(i // COLUMNS, i % COLUMNS, value)
                   for i, value in enumerate(result) if value != 0x1234]
        target = {(row + 1, col + 8) for row in range(2) for col in range(4)}
        guards = sum((row, col) not in target for row, col, _ in changed)
        alt_result = alt[(case + 1) * ALT_PIXELS:(case + 2) * ALT_PIXELS]
        alt_changed = [(i // ALT_COLUMNS, i % ALT_COLUMNS, value)
                       for i, value in enumerate(alt_result) if value != alt_original[i]]
        alt_target = {(row + 1, col + 4) for row in range(2) for col in range(4)}
        alt_guards = sum((row, col) not in alt_target for row, col, _ in alt_changed)
        source = sources[(case + 1) * SOURCE_SIZE:(case + 2) * SOURCE_SIZE]
        sparse = sources[sparse_start + (case + 1) * SPARSE_SIZE:
                         sparse_start + (case + 2) * SPARSE_SIZE]
        source_changes = sum(a != b for a, b in zip(source, SOURCE_SEED))
        sparse_changes = sum(a != b for a, b in zip(sparse, SPARSE_SEED))
        print(f"  After extent: destination changes={len(changed)}, outside target={guards}; "
              f"alternate changes={len(alt_changed)}, outside target={alt_guards}; "
              f"source/sparse changes={source_changes}/{sparse_changes}")
        for row, col, value in changed[:16]:
            print(f"    row={row} column={col} value={value:04x}")
        for row, col, value in alt_changed[:16]:
            print(f"    alternate row={row} column={col} value={value:04x}")
        if len(changed) > 16 or len(alt_changed) > 16:
            print("    Additional changed words omitted.")
        damaged |= bool(source_changes or sparse_changes)
    print(f"Destination/source restored={bool(restored)}/{bool(source_restored)}; "
          f"alternate restored={bool(alt_restored)}; timeout={bool(reboot)}; "
          f"unexpected guard change={bool(guard_changed)}")
    if damaged or not (a20 and saved and baseline_ok and source_saved and source_verified and
                       completed == CASES and restored and source_restored and alt_restored and
                       not reboot and not guard_changed):
        raise ValueError("probe did not complete safely and restore all saved regions")


if __name__ == "__main__":
    main()
