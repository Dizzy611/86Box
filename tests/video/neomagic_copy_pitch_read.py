#!/usr/bin/env python3
"""Analyze repeated NM2093 copies before and after a register write."""

import argparse
from pathlib import Path
import struct

from neomagic_copy_source_read import COLUMNS, PIXELS, ROWS, SOURCE_PREFIX_WORDS, SOURCE_WORDS


HEADER = struct.Struct("<8s4I11B")
CASE_HEADER = struct.Struct("<4IB")
WORDS = struct.Struct(f"<{SOURCE_WORDS + PIXELS + SOURCE_WORDS}H")
ORIGINALS = struct.Struct(f"<{2 * PIXELS + SOURCE_WORDS}H")
CAPTURE_SIZE = HEADER.size + ORIGINALS.size + 4 * (CASE_HEADER.size + WORDS.size) + 4
DEST_SEED = tuple((0x4a31 + i * 0x2d7) & 0xffff for i in range(PIXELS))
SOURCE_SEED = tuple((0xa53c ^ (i * 0x3d)) & 0xffff for i in range(SOURCE_WORDS))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE_SIZE:
        raise ValueError(f"expected {CAPTURE_SIZE} bytes, got {len(data)}")
    signature, bar, initial, baseline_status, pitch_before, *flags = HEADER.unpack_from(data)
    if signature != b"NMPIT001":
        raise ValueError("unsupported capture format")
    a20, first, second, saved, baseline_ok, reboot, complete, restored, source_saved, source_restored, written = flags
    if any(v not in (0, 1) for v in (a20, saved, baseline_ok, reboot, complete, restored,
                                       source_saved, source_restored, written)):
        raise ValueError("invalid capture flags")
    if ((complete and (not baseline_ok or reboot or not written)) or
            ((restored or source_restored) and not (saved and source_saved))):
        raise ValueError("inconsistent capture flags")
    offset = HEADER.size
    original_words = ORIGINALS.unpack_from(data, offset)
    offset += ORIGINALS.size
    original = original_words[:PIXELS]
    baseline = original_words[PIXELS:2 * PIXELS]
    source_original = original_words[2 * PIXELS:]
    overlap = SOURCE_PREFIX_WORDS + 64
    if saved and source_saved and original[19 * COLUMNS:20 * COLUMNS] != source_original[overlap:overlap + COLUMNS]:
        raise ValueError("overlapping original snapshots disagree")
    if baseline_ok and any(p != 0xf800 for p in baseline):
        raise ValueError("baseline flag disagrees with captured pixels")
    print(f"BAR: {bar:08x}; status initial/baseline: {initial:08x}/{baseline_status:08x}; "
          f"MMIO+14h initial raw: {pitch_before:08x}")
    print(f"A20 verified: {bool(a20)} ({first:02x} {second:02x}); saved destination/source: "
          f"{bool(saved)}/{bool(source_saved)}; baseline verified: {bool(baseline_ok)}")
    results = []
    for index in range(4):
        pitch, start, final, remaining, state = CASE_HEADER.unpack_from(data, offset)
        offset += CASE_HEADER.size
        words = WORDS.unpack_from(data, offset)
        offset += WORDS.size
        source = words[:SOURCE_WORDS]
        result = words[SOURCE_WORDS:SOURCE_WORDS + PIXELS]
        source_result = words[SOURCE_WORDS + PIXELS:]
        if state not in (0, 1, 3, 7) or (remaining != 0xffffffff and remaining > 65536):
            raise ValueError(f"case {index + 1}: invalid flags or poll count")
        if state and not baseline_ok:
            raise ValueError(f"case {index + 1}: no verified baseline")
        condition = "before write" if index < 2 else "after write"
        if index >= 2 and state and not written:
            raise ValueError(f"case {index + 1}: register write not recorded")
        print(f"Case {index + 1} ({condition} source): flags={state} pitch raw={pitch:08x} "
              f"status={start:08x}/{final:08x} polls={remaining}")
        if not state:
            results.append(None)
            continue
        expected_source = list(SOURCE_SEED)
        expected_source[overlap:overlap + COLUMNS] = DEST_SEED[19 * COLUMNS:20 * COLUMNS]
        if tuple(expected_source) != source:
            raise ValueError(f"case {index + 1}: captured source seed disagrees")
        if state != 7:
            results.append(None)
            continue
        row_base = 628 * 800
        source_base = row_base - SOURCE_PREFIX_WORDS
        dest_base = 609 * 800 + 64
        memory_initial = {source_base + i: p for i, p in enumerate(source)}
        memory_initial.update({dest_base + r * 800 + c: DEST_SEED[r * COLUMNS + c]
                               for r in range(ROWS) for c in range(COLUMNS)})
        observed = {source_base + i: p for i, p in enumerate(source_result)}
        for r in range(ROWS):
            for c in range(COLUMNS):
                address = dest_base + r * 800 + c
                pixel = result[r * COLUMNS + c]
                if address in observed and observed[address] != pixel:
                    raise ValueError(f"case {index + 1}: overlapping results disagree")
                observed[address] = pixel
        guards = sum(result[r * COLUMNS + c] != DEST_SEED[r * COLUMNS + c]
                     for r in range(ROWS) for c in range(COLUMNS)
                     if not (1 <= r <= 19 and 5 <= c <= 64))
        print(f"  changed destination guards: {guards}/246")
        for stride in (6, 8, 800):
            memory = memory_initial.copy()
            for r in range(19):
                for c in range(60):
                    memory[row_base + 128 - r * 800 - c] = memory.get(row_base + 126 - r * stride - c)
            unknown = sum(memory.get(address) is None for address in observed)
            errors = sum(memory.get(address) is not None and memory[address] != pixel
                         for address, pixel in observed.items())
            print(f"  {stride * 2}-byte step: {errors} mismatches, {unknown} unknown")
        results.append((source, result, source_result))
    for a, b in ((0, 1), (2, 3), (0, 2)):
        if results[a] is not None and results[b] is not None:
            print(f"Comparison {a + 1}/{b + 1}: source equal={results[a][0] == results[b][0]}, "
                  f"destination differences={sum(x != y for x, y in zip(results[a][1], results[b][1]))}, "
                  f"source-result differences={sum(x != y for x, y in zip(results[a][2], results[b][2]))}")
    xms_before, xms_after = struct.unpack_from("<HH", data, offset)
    if complete and any(result is None for result in results):
        raise ValueError("complete flag disagrees with case results")
    print(f"XMS A20 before/after: {xms_before:04x}/{xms_after:04x}; complete={bool(complete)}; "
          f"restored destination/source={bool(restored)}/{bool(source_restored)}; "
          f"register written={bool(written)}; timeout={bool(reboot)}; reboot recommended={bool(written or reboot)}")


if __name__ == "__main__":
    main()
