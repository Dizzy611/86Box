#!/usr/bin/env python3
"""Summarize an NGRCAP.BIN capture; timestamps are low 32 bits of the TSC."""

import argparse
from collections import Counter
from pathlib import Path
import statistics
import struct


HEADER = struct.Struct("<8sHHHBBBB14s")
RECORD = struct.Struct("<IBBBB")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--mhz", type=float, help="CPU frequency for approximate timing")
    args = parser.parse_args()
    if args.mhz is not None and args.mhz <= 0:
        parser.error("--mhz must be positive")

    data = args.capture.read_bytes()
    if len(data) < HEADER.size:
        raise ValueError("truncated capture header")
    magic, count, size, port, mode, misc, lock, index, reserved = HEADER.unpack_from(data)
    if magic not in (b"NGRCAP01", b"NGRCAP02") or size != RECORD.size or not count or any(reserved):
        raise ValueError("unsupported or invalid capture header")
    if len(data) != HEADER.size + count * size:
        raise ValueError("capture length does not match header")
    if port not in (0x3ba, 0x3da) or port != (0x3da if misc & 1 else 0x3ba):
        raise ValueError("invalid VGA status port")
    records = list(RECORD.iter_unpack(data[HEADER.size:]))
    if magic == b"NGRCAP01" and any(record[4] for record in records):
        raise ValueError("invalid reserved sample byte")
    if magic == b"NGRCAP02" and any(
        later[4] != (earlier[4] + 73) % 256 for earlier, later in zip(records, records[1:])
    ):
        raise ValueError("invalid capture delay sequence")

    times = [record[0] for record in records]
    deltas = [(b - a) & 0xffffffff for a, b in zip(times, times[1:])]
    ticks = sum(deltas)
    print(f"Samples: {count}; BIOS mode: {mode:02x}; status port: {port:04x}")
    print(f"Original GR09: {lock:02x}; graphics index: {index:02x}; misc: {misc:02x}")
    print(f"Elapsed TSC ticks: {ticks}; largest sample gap: {max(deltas, default=0)}")
    if args.mhz:
        print(f"Approximate elapsed: {ticks / args.mhz / 1000:.3f} ms at {args.mhz:g} MHz")
    if deltas:
        common_interval, common_count = Counter(deltas).most_common(1)[0]
        print(f"Most common sample interval: {common_interval} ticks ({common_count}/{len(deltas)})")
    if magic == b"NGRCAP02":
        print("Delay loop: 4 * per-sample delay byte iterations after each sample")
        for lower, upper in ((0, 63), (64, 127), (128, 191), (192, 255)):
            group = [deltas[i] for i in range(len(deltas)) if lower <= records[i][4] <= upper]
            if group:
                print(f"  Delay byte {lower:3d}-{upper:3d}: "
                      f"median sample interval {statistics.median(group):g} ticks "
                      f"({len(group)} intervals)")
    for label, values in (
        ("GRa1 bit 7", [(r[2] >> 7) & 1 for r in records]),
        ("status bit 0 before", [r[1] & 1 for r in records]),
        ("status bit 3 before", [(r[1] >> 3) & 1 for r in records]),
    ):
        changes = sum(a != b for a, b in zip(values, values[1:]))
        print(f"{label}: {values.count(0)} low, {values.count(1)} high, {changes} transitions")
        if label == "GRa1 bit 7":
            transitions = [i for i in range(1, count) if values[i] != values[i - 1]]
            intervals = [(times[b] - times[a]) & 0xffffffff
                         for a, b in zip(transitions, transitions[1:])]
            if intervals:
                median = statistics.median(intervals)
                print(f"  Observed transition interval: median {median:g} ticks, "
                      f"range {min(intervals)}-{max(intervals)}")
                if magic == b"NGRCAP02":
                    elapsed = [0]
                    for delta in deltas:
                        elapsed.append(elapsed[-1] + delta)
                    midpoints = [(elapsed[i - 1] + elapsed[i]) / 2 for i in transitions]
                    n = len(midpoints)
                    mean_index = (n - 1) / 2
                    mean_time = statistics.mean(midpoints)
                    half_period = sum((i - mean_index) * (t - mean_time)
                                      for i, t in enumerate(midpoints)) / sum(
                                          (i - mean_index) ** 2 for i in range(n))
                    print(f"  Conditional fit: {half_period:.2f} ticks per transition")
                    if args.mhz:
                        print(f"  Conditional full-cycle frequency: "
                              f"{args.mhz * 1_000_000 / (2 * half_period):.2f} Hz")
                    print("  Fit assumes exactly one transition per observed change and "
                          "none between equal samples.")
    for bit in (0, 3):
        stable = [r for r in records if not ((r[1] ^ r[3]) & (1 << bit))]
        same = sum(((r[2] >> 7) & 1) == ((r[1] >> bit) & 1) for r in stable)
        print(f"GRa1 bit 7 vs stable status bit {bit}: {same}/{len(stable)} equal; "
              f"{count - len(stable)} changed during read")
    print("Sequential I/O reads can miss transitions; matching samples do not prove equivalence.")


if __name__ == "__main__":
    main()
