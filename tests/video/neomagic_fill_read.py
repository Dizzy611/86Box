#!/usr/bin/env python3
"""Summarize a real-DOS NM2093 fill-probe capture."""

import argparse
from pathlib import Path
import struct


CAPTURE = struct.Struct("<8s8I8B24H")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) not in (CAPTURE.size, CAPTURE.size + 4):
        raise ValueError(f"expected {CAPTURE.size} or {CAPTURE.size + 4} bytes, got {len(data)}")
    values = CAPTURE.unpack_from(data)
    magic = values[0]
    bar, initial, baseline_first, baseline_last, baseline_remaining, \
        windows_first, windows_last, windows_remaining = values[1:9]
    saved, baseline_ok, windows_complete, timed_out, restored, *reserved = values[9:17]
    original, baseline, windows = values[17:25], values[25:33], values[33:41]
    if (magic, len(data)) not in ((b"NMFILL02", CAPTURE.size), (b"NMFILL03", CAPTURE.size + 4)) \
            or any(value not in (0, 1) for value in
                                    (saved, baseline_ok, windows_complete, timed_out, restored)) \
            or any(reserved):
        raise ValueError("invalid or unsupported capture")
    print(f"PCI BAR: {bar:08x}; initial status: {initial:08x}")
    for label, first, last, remaining, pixels in (
        ("Baseline", baseline_first, baseline_last, baseline_remaining, baseline),
        ("Windows", windows_first, windows_last, windows_remaining, windows),
    ):
        if remaining == 0xffffffff:
            print(f"{label}: not reached")
            continue
        if remaining > 65536:
            raise ValueError(f"{label}: invalid polling counter")
        print(f"{label}: first status {first:08x}, final {last:08x}, "
              f"polls remaining {remaining}")
        if remaining:
            print(f"  Pixels: {' '.join(f'{pixel:04x}' for pixel in pixels)}")
        else:
            print("  Pixels: not read after busy timeout")
    print(f"Original pixels saved: {bool(saved)}; baseline verified: {bool(baseline_ok)}; "
          f"Windows command completed: {bool(windows_complete)}")
    print(f"Timed out: {bool(timed_out)}; pixel restoration verified: {bool(restored)}")
    if saved:
        print(f"Original pixels: {' '.join(f'{pixel:04x}' for pixel in original)}")
    if magic == b"NMFILL03":
        done, before, first, second = data[CAPTURE.size:]
        if done not in (0, 1):
            raise ValueError("invalid A20 test flag")
        if done:
            result = "aliased (consistent with A20 masked)" if (first, second) == (0xa6, 0x3c) \
                else "distinct" if first == second else "inconclusive"
            print(f"A20 alias sample: {before:02x} {first:02x} {second:02x}; {result}")
        else:
            print("A20 alias test: not reached")
    if timed_out:
        print("The engine was still busy; reboot the machine before using graphics.")


if __name__ == "__main__":
    main()
