#!/usr/bin/env python3
"""Analyze an NM2093 multirow reverse copy with a captured source span."""

import argparse
from pathlib import Path
import struct


ROWS = 21
COLUMNS = 66
PIXELS = ROWS * COLUMNS
SOURCE_PREFIX_WORDS = 77
SOURCE_WORDS = 800 + SOURCE_PREFIX_WORDS
CAPTURE = struct.Struct(f"<8s9I13B{4 * PIXELS + 3 * SOURCE_WORDS + 2}H")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--compare-copy", type=Path, help="Compare a completed NMCOP2.BIN capture")
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMSRC001":
        raise ValueError("unsupported capture format")
    (bar, initial, baseline_status, start, final, remaining,
     pitch_before, pitch_start, pitch_final) = values[1:10]
    (a20, first, second, saved, baseline_ok, started, seed_ok, reboot,
     complete, restored, source_saved, source_seed_ok, source_restored) = values[10:23]
    flags = (a20, saved, baseline_ok, started, seed_ok, reboot, complete,
             restored, source_saved, source_seed_ok, source_restored)
    if any(v not in (0, 1) for v in flags) or (remaining != 0xffffffff and remaining > 65536):
        raise ValueError("invalid capture flags or polling count")
    if ((seed_ok and not (baseline_ok and source_seed_ok and saved and source_saved))
            or (started and not seed_ok)
            or (complete and (not started or reboot))
            or ((restored or source_restored) and not (saved and source_saved))):
        raise ValueError("inconsistent capture flags")
    pos = 23

    def take(count):
        nonlocal pos
        part = values[pos:pos + count]
        pos += count
        return part

    original, baseline, seeded, result = (take(PIXELS) for _ in range(4))
    source_original, source_seeded, source_result = (take(SOURCE_WORDS) for _ in range(3))
    xms_before, xms_after = take(2)
    if baseline_ok and any(p != 0xf800 for p in baseline):
        raise ValueError("baseline flag disagrees with captured pixels")
    if seed_ok and seeded != tuple((0x4a31 + i * 0x2d7) & 0xffff for i in range(PIXELS)):
        raise ValueError("destination seed flag disagrees with captured pixels")
    overlap = SOURCE_PREFIX_WORDS + 64
    if seed_ok and source_seed_ok and seeded[19 * COLUMNS:20 * COLUMNS] != source_seeded[overlap:overlap + COLUMNS]:
        raise ValueError("overlapping source and destination seeds disagree")
    if seed_ok and source_seed_ok and any(
            source_seeded[i] != ((0xa53c ^ (i * 0x3d)) & 0xffff)
            for i in range(SOURCE_WORDS) if not overlap <= i < overlap + COLUMNS):
        raise ValueError("source seed flag disagrees with captured pixels")
    if saved and source_saved and original[19 * COLUMNS:20 * COLUMNS] != source_original[overlap:overlap + COLUMNS]:
        raise ValueError("overlapping original snapshots disagree")

    print(f"PCI BAR: {bar:08x}; initial/baseline status: {initial:08x}/{baseline_status:08x}")
    print(f"XMS A20 before/after: {xms_before:04x}/{xms_after:04x}; "
          f"alias check: {bool(a20)} ({first:02x} {second:02x})")
    print(f"MMIO+14h raw before/start/final: {pitch_before:08x}/{pitch_start:08x}/{pitch_final:08x}")
    print(f"Saved destination/source: {bool(saved)}/{bool(source_saved)}; "
          f"baseline/destination/source seed verified: {bool(baseline_ok)}/{bool(seed_ok)}/{bool(source_seed_ok)}")
    print(f"Copy started/completed: {bool(started)}/{bool(complete)}; "
          f"status: {start:08x}/{final:08x}; polls remaining: {remaining}")
    if complete:
        guard_changes = sum(
            result[r * COLUMNS + c] != seeded[r * COLUMNS + c]
            for r in range(ROWS) for c in range(COLUMNS)
            if not (1 <= r <= 19 and 5 <= c <= 64)
        )
        print(f"Changed destination guard pixels: {guard_changes} of 246")
        base = 609 * 800 + 64
        row_base = 628 * 800
        source_base = row_base - SOURCE_PREFIX_WORDS
        initial_memory = {source_base + i: p for i, p in enumerate(source_seeded)}
        initial_memory.update({base + r * 800 + c: seeded[r * COLUMNS + c]
                               for r in range(ROWS) for c in range(COLUMNS)})
        observed = {source_base + i: p for i, p in enumerate(source_result)}
        for r in range(ROWS):
            for c in range(COLUMNS):
                address = base + r * 800 + c
                pixel = result[r * COLUMNS + c]
                if address in observed and observed[address] != pixel:
                    raise ValueError("overlapping source and destination results disagree")
                observed[address] = pixel
        for stride in (6, 8, 800):
            memory = initial_memory.copy()
            for row in range(19):
                for col in range(60):
                    source = row_base + 126 - row * stride - col
                    destination = row_base + 128 - row * 800 - col
                    memory[destination] = memory.get(source)
            known = sum(memory.get(address) is not None for address in observed)
            mismatches = sum(memory.get(address) is not None and memory[address] != pixel
                             for address, pixel in observed.items())
            print(f"{stride * 2}-byte source-row stride: {mismatches} mismatches "
                  f"among {known} known pixels; {len(observed) - known} unknown")
        if args.compare_copy:
            copy_data = args.compare_copy.read_bytes()
            copy_format = struct.Struct(f"<8s6I10B{4 * PIXELS + 2}H")
            if len(copy_data) != copy_format.size:
                raise ValueError(f"comparison capture must be {copy_format.size} bytes")
            copy = copy_format.unpack(copy_data)
            if copy[0] != b"NMCOP201" or any(copy[i] != 1 for i in (7, 10, 11, 12, 13, 15, 16)) or copy[14] != 0:
                raise ValueError("comparison capture is not a completed, restored NMCOP2 probe")
            copy_seed = copy[17 + 2 * PIXELS:17 + 3 * PIXELS]
            copy_result = copy[17 + 3 * PIXELS:17 + 4 * PIXELS]
            if copy_seed != seeded:
                raise ValueError("comparison destination seeds differ")
            differences = sum(copy_result[r * COLUMNS + c] != result[r * COLUMNS + c]
                              for r in range(1, 20) for c in range(5, 65))
            print(f"Same-seed NMCOP2 comparison: {differences} differences among 1140 copied pixels")
    elif args.compare_copy:
        raise ValueError("cannot compare an incomplete capture")
    print(f"Destination/source restored: {bool(restored)}/{bool(source_restored)}; "
          f"reboot required: {bool(reboot)}")


if __name__ == "__main__":
    main()
