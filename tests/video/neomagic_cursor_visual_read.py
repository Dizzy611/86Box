#!/usr/bin/env python3
"""Report diagnostics from the NM2093 visible cursor probes."""

import argparse
from pathlib import Path
import struct

CAPTURE = struct.Struct("<8sII13B24s")
BACKGROUND_CAPTURE = struct.Struct("<8sII14B24s")
EDGE_CAPTURE = struct.Struct("<8sII15B24s")
ADDRESS_CAPTURE = struct.Struct("<8sII16B24s")
NEAR_ADDRESS_CAPTURE = struct.Struct("<8sII19B24s")
LATCH_ADDRESS_CAPTURE = struct.Struct("<8sII23B24s")


def describe(data):
    extra_flags = ()
    stable_images = False
    latch_states = None
    restoration = "Saved image and rectangle restored and verified by probe."
    if data[:8] == b"NMCUV001" and len(data) == CAPTURE.size:
        (magic, bar, status, index, lock, gr11, gr82, active_gr82, first, second,
         a20, saved, stage1, stage2, image_restored, rect_restored,
         registers) = CAPTURE.unpack(data)
        stages = (stage1, stage2)
    elif data[:8] == b"NMCUB001" and len(data) == BACKGROUND_CAPTURE.size:
        (magic, bar, status, index, lock, gr11, gr82, active_gr82, first, second,
         a20, saved, stage1, stage2, stage3, image_restored, rect_restored,
         registers) = BACKGROUND_CAPTURE.unpack(data)
        stages = (stage1, stage2, stage3)
    elif data[:8] in (b"NMCUE001", b"NMCUT001") and len(data) == EDGE_CAPTURE.size:
        (magic, bar, status, index, lock, gr11, gr82, active_gr82, first, second,
         a20, saved, stage1, stage2, stage3, stage4, image_restored, rect_restored,
         registers) = EDGE_CAPTURE.unpack(data)
        stages = (stage1, stage2, stage3, stage4)
    elif data[:8] == b"NMCUA001" and len(data) == ADDRESS_CAPTURE.size:
        (magic, bar, status, index, lock, gr11, gr82, active_gr82, first, second,
         a20, saved, images_verified, stage1, stage2, stage3, image_restored,
         image2_restored, rect_restored, registers) = ADDRESS_CAPTURE.unpack(data)
        stages = (stage1, stage2, stage3)
        extra_flags = (images_verified, image2_restored)
        restoration = "Both saved images and rectangle restored and verified by probe."
    elif data[:8] in (b"NMCUC001", b"NMCUS001") and len(data) == NEAR_ADDRESS_CAPTURE.size:
        (magic, bar, status, index, lock, gr11, gr82, active_gr82, first, second,
         a20, saved, images_verified, stage1, stage2, stage3, stable1, stable2,
         stable3, image_restored, image2_restored, rect_restored,
         registers) = NEAR_ADDRESS_CAPTURE.unpack(data)
        stages = (stage1, stage2, stage3)
        extra_flags = (images_verified, stable1, stable2, stable3, image2_restored)
        stable_images = True
        restoration = "Both saved images and rectangle restored and verified by probe."
    elif data[:8] == b"NMCUL001" and len(data) == LATCH_ADDRESS_CAPTURE.size:
        (magic, bar, status, index, lock, gr11, gr82, active_gr82, first, second,
         a20, saved, images_verified, stage1, stage2, stage3, stage4, stable1,
         stable2, stable3, stable4, disabled_gr82, reenabled_gr82, image_restored,
         image2_restored, rect_restored, registers) = LATCH_ADDRESS_CAPTURE.unpack(data)
        stages = (stage1, stage2, stage3, stage4)
        extra_flags = (images_verified, stable1, stable2, stable3, stable4, image2_restored)
        stable_images = True
        latch_states = (disabled_gr82, reenabled_gr82)
        restoration = "Both saved images and rectangle restored and verified by probe."
    else:
        raise ValueError("unsupported capture format")
    flags = (a20, saved, *extra_flags, *stages, image_restored, rect_restored)
    if (any(value != 1 for value in flags) or first != second or gr82 & 1 or
            not active_gr82 & 1 or status & 1 or status & 0xff == 0xff or not bar or
            bar & 0x3fffff or bar == 0xffc00000 or
            (latch_states is not None and
             (latch_states[0] & 1 or not latch_states[1] & 1))):
        raise ValueError("incomplete or inconsistent capture")
    lines = [
        f"BAR={bar:08x}, status={status:08x}",
        f"GR index/09/11/82 before={index:02x}/{lock:02x}/{gr11:02x}/{gr82:02x}; "
        f"GR82 active={active_gr82:02x}",
        f"A20 verified=True ({first:02x} {second:02x}); {len(stages)} stages reached",
    ]
    if extra_flags:
        lines.append("Both cursor test images verified before enable.")
    if stable_images:
        lines.append("Both cursor test images verified after each stage.")
    if latch_states is not None:
        lines.append(f"GR82 disabled/re-enabled={latch_states[0]:02x}/{latch_states[1]:02x}")
    lines.extend((restoration, "Active MMIO register dword reads:"))
    for i, name in enumerate(("control", "x", "y", "background", "foreground", "address")):
        value = int.from_bytes(registers[i * 4:i * 4 + 4], "little")
        lines.append(f"  {0x100 + i * 4:03x} {name:<10} {value:08x}")
    lines.append("Visible behavior requires observations or photographs; reboot remains required.")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    args = parser.parse_args()
    print(describe(args.capture.read_bytes()))


if __name__ == "__main__":
    main()
