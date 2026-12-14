#!/usr/bin/env python3
"""Summarize an NM2093 real-DOS video-memory monochrome blit capture."""

import argparse
from pathlib import Path
import struct


CAPTURE = struct.Struct("<8s10I12B770H128s")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMVRAM01":
        raise ValueError("unsupported capture format")
    bar, initial, baseline_status, start = values[1:5]
    final, remaining = values[9:11]
    (a20, first, second, saved, baseline_ok, started, source_saved, source_verified,
     reboot, complete, restored, source_restored) = values[11:23]
    flags = (a20, saved, baseline_ok, started, source_saved, source_verified,
             reboot, complete, restored, source_restored)
    if any(v not in (0, 1) for v in flags) or (remaining != 0xffffffff and remaining > 65536):
        raise ValueError("invalid capture flags or polling count")
    original, baseline, pixels = values[23:279], values[279:535], values[535:791]
    xms_before, xms_after = values[791:793]
    print(f"PCI BAR: {bar:08x}; initial status: {initial:08x}; baseline status: {baseline_status:08x}")
    print(f"XMS A20 before/after: {xms_before:04x} {xms_after:04x}; "
          f"alias check: {bool(a20)} ({first:02x} {second:02x})")
    print(f"Pixels saved: {bool(saved)}; baseline verified: {bool(baseline_ok)}; "
          f"source saved/verified: {bool(source_saved)}/{bool(source_verified)}")
    print(f"Blit started: {bool(started)}; start/final status: {start:08x}/{final:08x}; "
          f"polls remaining: {remaining}; complete: {bool(complete)}")
    if complete:
        print("Destination RGB565 pixels:")
        for row in range(16):
            print(f"  {row:2d}: " + " ".join(f"{p:04x}" for p in pixels[row * 16:(row + 1) * 16]))
    print(f"Pixels/source restored: {bool(restored)}/{bool(source_restored)}; reboot required: {bool(reboot)}")
    if saved and any(pixel != 0xf800 for pixel in baseline) and baseline_ok:
        raise ValueError("baseline flag disagrees with captured pixels")
    if len(original) != 256:
        raise ValueError("invalid original pixel count")


if __name__ == "__main__":
    main()
