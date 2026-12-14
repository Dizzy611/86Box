#!/usr/bin/env python3
"""Report the real-DOS NM2093 cursor-register readback snapshot."""

import argparse
from pathlib import Path
import struct

CAPTURE = struct.Struct("<8sII10B24s24s24s")
WRITE_CAPTURE = struct.Struct("<8sII10B24s24s24s2B24s24s")
REGISTERS = ("control", "x", "y", "background", "foreground", "address")


def describe(data):
    magic = data[:8]
    layout = CAPTURE if magic == b"NMCUR001" else WRITE_CAPTURE if magic == b"NMCUW001" else None
    if layout is None:
        raise ValueError("unsupported capture format")
    if len(data) != layout.size:
        raise ValueError(f"expected {layout.size} bytes, got {len(data)}")
    values = layout.unpack(data)
    (magic, bar, status, mode, index, lock, gr11, gr82, gr90, first, second,
     a20, complete, byte_reads, word_reads, dword_reads) = values[:16]
    if (a20 != 1 or complete != 1 or first != second or
            status & 1 or status & 0xff == 0xff or
            not bar or bar & 0x3fffff or bar == 0xffc00000):
        raise ValueError("incomplete or inconsistent capture")
    lines = [
        f"BAR={bar:08x}, status={status:08x}, BIOS mode={mode:02x}",
        f"GR index/09/11/82/90={index:02x}/{lock:02x}/{gr11:02x}/{gr82:02x}/{gr90:02x}",
        f"A20 verified=True ({first:02x} {second:02x})",
        "offset register    byte reads  word reads  dword reads",
    ]
    for i, name in enumerate(REGISTERS):
        offset = i * 4
        values = [int.from_bytes(block[offset:offset + 4], "little")
                  for block in (byte_reads, word_reads, dword_reads)]
        lines.append(f"{0x100 + offset:03x}    {name:<10} " +
                     "  ".join(f"{value:08x}" for value in values))
    if layout is WRITE_CAPTURE:
        started, finished, written, restored = layout.unpack(data)[16:]
        if started != 1 or finished != 1 or gr82 != 0:
            raise ValueError("incomplete or inconsistent write probe")
        lines.append("offset register    after write  after restore")
        for i, name in enumerate(REGISTERS):
            offset = i * 4
            values = [int.from_bytes(block[offset:offset + 4], "little")
                      for block in (written, restored)]
            lines.append(f"{0x100 + offset:03x}    {name:<10} " +
                         "  ".join(f"{value:08x}" for value in values))
        lines.append("Restoration readback does not establish that write-only state was restored; reboot.")
    lines.append("Readback may be write-only or mode-dependent; values are not reset defaults.")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    print(describe(args.capture.read_bytes()))


if __name__ == "__main__":
    main()
