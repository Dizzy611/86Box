#!/usr/bin/env python3
"""Summarize an NM2093 real-DOS host-to-video transfer capture."""

import argparse
from pathlib import Path
import struct


CAPTURE = struct.Struct("<8s10I12B26H")
EXPECTED = (0xf800, 0x07e0, 0x001f, 0xffff, 0xffff, 0x001f, 0x07e0, 0xf800)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    data = args.capture.read_bytes()
    if len(data) != CAPTURE.size:
        raise ValueError(f"expected {CAPTURE.size} bytes, got {len(data)}")
    values = CAPTURE.unpack(data)
    if values[0] != b"NMXFER01":
        raise ValueError("unsupported capture format")
    (bar, initial, baseline_status, start, after1, after2, after3, after4,
     final, remaining) = values[1:11]
    (a20, a20_first, a20_second, saved, baseline_ok, started, writes, premature,
     reboot, complete, restored, reserved) = values[11:23]
    original, baseline, transferred = values[23:31], values[31:39], values[39:47]
    xms_before, xms_after = values[47:49]
    if any(v not in (0, 1) for v in
           (a20, saved, baseline_ok, started, premature, reboot, complete, restored)) \
            or writes > 4 or reserved or (remaining != 0xffffffff and remaining > 65536):
        raise ValueError("invalid capture flags or polling count")
    print(f"PCI BAR: {bar:08x}; initial status: {initial:08x}; baseline status: {baseline_status:08x}")
    print(f"XMS A20 query before/after local enable: {xms_before:04x} {xms_after:04x}")
    print(f"A20 verified: {bool(a20)}; high-address samples: {a20_first:02x} {a20_second:02x}")
    print(f"Saved: {bool(saved)}; baseline verified: {bool(baseline_ok)}; transfer started: {bool(started)}")
    if started:
        print(f"Start status: {start:08x}; data writes: {writes}; premature idle: {bool(premature)}")
        for i, status in enumerate((after1, after2, after3, after4)[:writes], 1):
            print(f"  Status after write {i}: {status:08x}")
    if complete:
        print(f"Final status: {final:08x}; polls remaining: {remaining}")
        print(f"Pixels: {' '.join(f'{pixel:04x}' for pixel in transferred)}")
        print(f"Matches expected RGB565 pattern: {transferred == EXPECTED}")
    print(f"Original pixels restored and verified: {bool(restored)}; reboot required: {bool(reboot)}")
    if saved:
        print(f"Original pixels: {' '.join(f'{pixel:04x}' for pixel in original)}")
        print(f"Baseline pixels: {' '.join(f'{pixel:04x}' for pixel in baseline)}")


if __name__ == "__main__":
    main()
