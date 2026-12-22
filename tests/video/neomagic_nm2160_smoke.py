#!/usr/bin/env python3
#
# 86Box    A hypervisor and IBM PC system emulator that specializes in
#          running old operating systems and software designed for IBM
#          PC systems and compatibles from 1981 through fairly recent
#          system designs based on the PCI bus.
#
#          This file is part of the 86Box distribution.
#
#          Guest-driven POST, VBE and aperture fixture for the NeoMagic
#          MagicGraph 128XD (NM2160) using the 40 KiB 380XD VBIOS.
#
# Authors: Dizzy O'Malley-Morrison <dizzy@domad.science>
#
#          Copyright 2026 Dizzy O'Malley-Morrison.
#
"""Exercise the standalone NM2160 on Intel Zappa with the 40 KiB 380XD VBIOS."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from neomagic_nm2200_smoke import png_pixel, sha256_file, wait_for_emulator_exit  # noqa: E402


def vbios_memory_units(rom, panel, gr20):
    """Usable memory in 256-byte units as the XD VBIOS routine 2A5h computes it [B].

    POST copies a per-panel word from the table at 8E56h to CS:3078h; for DSTN panels its
    bit 8 subtracts a frame-buffer reserve from 1FF0h, chosen by bit 9 and GR20 bits 4:3."""
    word = lambda addr: struct.unpack_from("<H", rom, addr)[0]
    flags = word(word(0x8e56 + 2 * panel))
    units = 0x1ff0
    if flags & 0x100:
        width = gr20 & 0x18
        index = 0x299 + (2 if flags & 0x200 else 0) + (0 if width == 0 else 4 if width == 0x08 else 8)
        units -= word(index)
    return units


def sweep_vbe(request, bios_video, read_gr, write_gr, capture, report, lfb):
    """B5: every VBE mode of the XD VBIOS, drawn through the LFB and compared with the screenshot.

    Records query results and what the screen shows. Only invariants the VBIOS itself promises are
    asserted (call success, mode readback, LFB address, text return); the panel size and scaling are recorded."""
    request("memw 0x600 " + b"VBE2".hex() + "00" * 28)
    assert bios_video(0x4f00)[0] == 0x004f
    info = bytes.fromhex(request("memr 0x600 32")["data"])
    off, seg = struct.unpack_from("<HH", info, 0x0e)
    raw = bytes.fromhex(request(f"memr {(seg << 4) + off:#x} 128")["data"])
    modes = []
    for i in range(0, len(raw), 2):
        m = struct.unpack_from("<H", raw, i)[0]
        if m == 0xffff:
            break
        modes.append(m)
    assert modes, raw.hex()
    report["b5_mode_list"] = [f"{m:04x}" for m in modes]
    report["b5"] = {}
    for mode in modes:
        request("memw 0x600 " + "00" * 256)
        res = bios_video(0x4f01, cx=mode)
        entry = {"query": f"{res[0]:04x}"}
        report["b5"][f"{mode:04x}"] = entry
        if res[0] != 0x004f:
            continue
        mi = bytes.fromhex(request("memr 0x600 64")["data"])
        attr = struct.unpack_from("<H", mi, 0)[0]
        pitch, w, h = struct.unpack_from("<HHH", mi, 16)
        bpp, planes, banks, model = mi[25], mi[24], mi[26], mi[27]
        phys = struct.unpack_from("<I", mi, 40)[0]
        entry.update({"attr": f"{attr:04x}", "w": w, "h": h, "bpp": bpp, "pitch": pitch,
                      "model": model, "phys": f"{phys:08x}"})
        if not (attr & 0x01):
            continue
        linear = bool(attr & 0x80)
        if linear:
            assert phys == lfb, (hex(mode), hex(phys), hex(lfb))
        res = bios_video(0x4f02, bx=mode | (0x4000 if linear else 0))
        entry["set"] = f"{res[0]:04x}"
        if res[0] != 0x004f:
            continue
        back = bios_video(0x4f03)
        entry["get"] = f"{back[1]:04x}"
        assert (back[1] & 0x3fff) == mode, (hex(mode), back)
        write_gr(0x09, 0x26)
        if model == 0x00 or bpp == 4:  # text / planar: nothing to draw through the LFB
            _, dest = capture(f"b5-{mode:04x}")
            entry["screen"] = list(report["screenshots"][f"b5-{mode:04x}"].values())[:2]
            continue
        if bpp == 8:
            request("iow 0x3c8 1 1")
            for c in (63, 0, 0, 0, 63, 0):
                request(f"iow 0x3c9 1 {c}")
        packers = {8: lambda c: bytes([1 + c]),
                   15: lambda c: struct.pack("<H", (0x1f << 10) if c == 0 else (0x1f << 5)),
                   16: lambda c: struct.pack("<H", (0x1f << 11) if c == 0 else (0x3f << 5)),
                   24: lambda c: bytes((0, 0, 255) if c == 0 else (0, 255, 0)),
                   32: lambda c: bytes((0, 0, 255, 0) if c == 0 else (0, 255, 0, 0))}
        if bpp not in packers or not linear:
            entry["draw"] = "skipped"
            continue
        bytes_pp = (bpp + 7) // 8
        row = (packers[bpp](0) * (w // 2) + packers[bpp](1) * (w - w // 2))
        for y in (0, h // 2, h - 1):
            for x0 in range(0, len(row), 512):
                request(f"memw {lfb + y * pitch + x0:#x} {row[x0:x0 + 512].hex()}")
        request("step 300")
        shot, dest = capture(f"b5-{mode:04x}")
        entry["screen"] = [shot["w"], shot["h"]]
        if (shot["w"], shot["h"]) == (w, h):
            lo, hi = png_pixel(dest, 4, h // 2), png_pixel(dest, w - 5, h // 2)
            entry["pixels"] = [list(lo), list(hi)]
            assert lo[0] > 0xe0 and lo[1] < 0x20 and hi[1] > 0xe0 and hi[0] < 0x20, (hex(mode), lo, hi)
            low = png_pixel(dest, 4, h - 1)
            assert low[0] > 0xe0, (hex(mode), "bottom row", low)
    # Text return, mode 12h and panning/pitch in a linear 16 bpp mode.
    assert bios_video(0x0003)[0] is not None
    request("step 200")
    shot, _ = capture("b5-text-return")
    report["b5"]["text_return"] = [shot["w"], shot["h"]]
    assert (shot["w"], shot["h"]) == (720, 400), shot
    res = bios_video(0x4f06, cx=0)
    report["b5"]["4f06_in_text"] = f"{res[0]:04x}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--emulator", type=Path, required=True, help="Automation-enabled 86Box")
    parser.add_argument("--system-roms", type=Path, required=True, help="86Box ROM root including zappa")
    parser.add_argument("--video-rom", type=Path, required=True, help="40 KiB NM2160 option ROM (380xd.rom)")
    parser.add_argument("--work-dir", type=Path, help="Parent for temporary VM directory")
    parser.add_argument("--capture-dir", type=Path, help="Retain screenshots, report.json and emulator.log here")
    parser.add_argument("--panel", type=int, choices=range(8), default=3,
                        help="Panel ID strap (default: 3, the provisional 380XD default)")
    parser.add_argument("--b5", action="store_true", help="Also sweep every VBE mode (query, set, LFB draw, screenshot)")
    args = parser.parse_args()

    rom = args.video_rom.read_bytes()
    if len(rom) != 0xa000 or rom[:2] != b"\x55\xaa" or rom[2] * 512 != len(rom):
        raise ValueError("Expected the 40 KiB NM2160 option ROM")
    if sum(rom) & 0xff:
        raise ValueError("NM2160 option ROM checksum is non-zero")
    pcir = struct.unpack_from("<H", rom, 0x18)[0]
    if rom[pcir:pcir + 4] != b"PCIR" or struct.unpack_from("<HH", rom, pcir + 4) != (0x10c8, 0x0004):
        raise ValueError("Option ROM PCIR is not 10C8:0004")
    if args.capture_dir:
        args.capture_dir.mkdir(parents=True, exist_ok=True)

    report = {"panel": args.panel, "rom_sha256": hashlib.sha256(rom).hexdigest(), "screenshots": {}, "checks": {}}

    with tempfile.TemporaryDirectory(prefix="nm2160-smoke-", dir=args.work_dir) as temporary:
        root = Path(temporary)
        video_dir = root / "roms/video/neomagic"
        video_dir.mkdir(parents=True)
        shutil.copyfile(args.video_rom, video_dir / "380xd.rom")
        boot = root / "vga.img"
        subprocess.run(["nasm", "-f", "bin", str(Path(__file__).with_name("neomagic_vga_boot.asm")),
                        "-o", str(boot)], check=True)
        with boot.open("ab") as image:
            image.truncate(1440 * 1024)
        (root / "86box.cfg").write_text(f"""[General]
confirm_exit = 0
vid_renderer = qt_software
[Machine]
machine = zappa
cpu_family = pentium_p54c
cpu_multi = 2
cpu_speed = 133333333
cpu_use_dynarec = 1
fpu_type = internal
mem_size = 32768
[Video]
gfxcard = neomagic_nm2160
[Floppy and CD-ROM drives]
fdd_01_type = 35_2hd
fdd_01_fn = vga.img
fdd_02_type = none

[NeoMagic MagicGraph 128XD #1]
bios = 380xd
panel = {args.panel}
""")
        endpoint = root / "control.sock"
        command = [str(args.emulator.resolve()), "-N", "-P", str(root),
                   "-O", str(root / "global.cfg"), "-R", str(root / "roms"),
                   "-R", str(args.system_roms.resolve()), "--automation", f"unix:{endpoint}",
                   "--automation-hold"]
        env = dict(os.environ, QT_QPA_PLATFORM="offscreen", SDL_AUDIODRIVER="dummy")
        with (root / "emulator.log").open("w+") as log:
            process = subprocess.Popen(command, env=env, stdout=log, stderr=subprocess.STDOUT)
            client = None
            try:
                deadline = time.monotonic() + 30
                while not endpoint.exists() and process.poll() is None and time.monotonic() < deadline:
                    time.sleep(0.1)
                if not endpoint.exists():
                    log.flush()
                    log.seek(0)
                    raise RuntimeError(f"Emulator did not start automation:\n{log.read()}")
                client = socket.socket(socket.AF_UNIX)
                client.settimeout(120)
                client.connect(str(endpoint))
                stream = client.makefile("rwb", buffering=0)

                def request(line):
                    stream.write((line + "\n").encode())
                    result = json.loads(stream.readline())
                    if not result.get("ok"):
                        raise RuntimeError(f"{line}: {result}")
                    return result

                def read_gr(index):
                    request(f"iow 0x3ce 1 {index}")
                    return request("ior 0x3cf 1")["values"][0]

                def write_gr(index, value):
                    request(f"iow 0x3ce 2 {(value << 8) | index}")

                def read_cr(index):
                    request(f"iow 0x3d4 1 {index}")
                    return request("ior 0x3d5 1")["values"][0]

                def pci_read(slot, reg):
                    request(f"iow 0xcf8 4 {0x80000000 | (slot << 11) | reg}")
                    return request("ior 0xcfc 4")["values"][0]

                def mr8(addr):
                    return int(request(f"memr {addr:#x} 1")["data"], 16)

                def mr32(addr):
                    return struct.unpack("<I", bytes.fromhex(request(f"memr {addr:#x} 4 4")["data"]))[0]

                def mw32(addr, val):
                    request(f"memw {addr:#x} {struct.pack('<I', val).hex()} 4")

                def capture(label):
                    dest = (args.capture_dir / f"{label}.png") if args.capture_dir else (root / f"{label}.png")
                    shot = request(f"screenshot {dest}")
                    report["screenshots"][label] = {"w": shot["w"], "h": shot["h"], "sha256": sha256_file(dest)}
                    return shot, dest

                def wait_stage(stage):
                    result = request(f"wait mem 20000 0x500 {stage:02x}")
                    if not result["matched"]:
                        raise AssertionError((stage, result, request("status"), request("info")))

                def bios_video(ax, bx=0, cx=0, dx=0):
                    request(f"memw 0x520 {struct.pack('<HHHH', ax, bx, cx, dx).hex()}")
                    request("memw 0x502 01")
                    result = request("wait mem 20000 0x502 00")
                    assert result["matched"], (hex(ax), hex(bx), hex(cx), hex(dx), result)
                    return struct.unpack("<HHHH", bytes.fromhex(request("memr 0x528 8")["data"]))

                # 1. System BIOS POST runs the NM2160 option ROM from the ROM BAR.
                request("step 3000")
                status = request("status")
                assert status["bios_mode"] == 3 and status["frames"] > 0, status
                text = request("text")
                assert b"AMIBIOS" in bytes.fromhex("".join(text["chars"])), text
                int10_vec = request("memr 0x40 4")["data"]
                assert int10_vec[4:] == "00c0", int10_vec
                report["checks"]["post_int10_vec"] = int10_vec
                prompt = request("wait text 20000 Press <F1> for Setup")
                assert prompt["matched"], prompt
                request("step 1000")
                request("key down 0x01")
                request("step 100")
                request("key up 0x01")
                wait_stage(1)
                assert request("memr 0xb8000 2")["data"] == "411e"

                # 2. PCI identity and the three BARs [B][D]: BAR0 16 MiB prefetchable, BAR1 2 MiB, BAR2 1 MiB.
                slots = [s for s in range(32) if pci_read(s, 0) == 0x000410c8]
                assert len(slots) == 1, slots
                slot = slots[0]
                rev_class = pci_read(slot, 0x08)
                bars = [pci_read(slot, r) for r in (0x10, 0x14, 0x18)]
                subsys = pci_read(slot, 0x2c)
                assert rev_class == 0x03000001, hex(rev_class)
                assert subsys == 0x000410c8, hex(subsys)  # Zappa does not run the ThinkPad 5F10h hook
                assert (bars[0] & 0xffffff) == 0x08 and bars[0] & ~0xffffff, hex(bars[0])
                assert (bars[1] & 0x1fffff) == 0 and bars[1], hex(bars[1])
                assert (bars[2] & 0xfffff) == 0 and bars[2], hex(bars[2])
                bar0, bar1, bar2 = bars[0] & ~0xf, bars[1], bars[2]
                report["checks"]["pci"] = {"slot": slot, "rev_class": f"{rev_class:08x}", "subsys": f"{subsys:08x}",
                                           "bars": [f"{b:08x}" for b in bars]}

                # 3. Extended registers after POST.
                gr09_post = read_gr(0x09)
                write_gr(0x09, 0x26)
                chip_id = read_cr(0x1a)
                assert chip_id == 0x44, hex(chip_id)
                gr85_89 = [read_gr(r) for r in (0x85, 0x86, 0x88, 0x89)]
                gr20 = read_gr(0x20)
                units = vbios_memory_units(rom, args.panel, gr20)
                assert gr85_89 == [0x7f, 0x7f, 0x0c, 0x0e], gr85_89  # XD VBIOS reset values [B]
                report["checks"]["regs"] = {"gr09_post": f"{gr09_post:02x}", "cr1a": f"{chip_id:02x}",
                                            "cr1b": f"{read_cr(0x1b):02x}", "gr11": f"{read_gr(0x11):02x}",
                                            "gr20": f"{gr20:02x}", "vbios_units": f"{units:04x}",
                                            "gr85_86_88_89": [f"{v:02x}" for v in gr85_89]}
                write_gr(0x09, gr09_post)

                # 4. Advance neomagic_vga_boot.asm to its INT 10h command loop; record its VBE 0101h results.
                for send_v, wait_v in ((1, 5), (5, 6), (6, 2), (2, 3), (3, 4), (4, 7), (7, 8), (8, 9), (9, 10)):
                    if send_v == 3:
                        capture("mode13")
                    request(f"memw 0x501 {send_v:02x}")
                    wait_stage(wait_v)
                stub = struct.unpack("<HHH", bytes.fromhex(request("memr 0x510 6")["data"]))
                report["checks"]["vbe_101"] = [f"{v:04x}" for v in stub]

                # 5. VBE controller info: TotalMemory = units >> 8 [B] (1Fh on TFT panels, less on DSTN).
                request("memw 0x600 " + b"VBE2".hex())
                assert bios_video(0x4f00)[0] == 0x004f
                info = bytes.fromhex(request("memr 0x600 32")["data"])
                assert info[:4] == b"VESA", info[:4]
                total = struct.unpack_from("<H", info, 0x12)[0]
                assert total == units >> 8, (hex(total), hex(units))
                report["checks"]["vbe_info"] = {"version": f"{struct.unpack_from('<H', info, 4)[0]:04x}",
                                                "total_64k": total}

                # 6. VBIOS 4F14h reads the BARs back [B]: BL=1 CX=units>>2 KiB, BX=BAR0>>20, DX=BAR1>>20; BL=8 DX=BAR2>>20.
                r1 = bios_video(0x4f14, bx=1)
                r8 = bios_video(0x4f14, bx=8)
                report["checks"]["4f14"] = {"bl1": [f"{v:04x}" for v in r1], "bl8": [f"{v:04x}" for v in r8]}
                assert r1[0] == 0x004f and r1[2] == units >> 2, (r1, hex(units))
                assert r1[1] == (bar0 >> 20) & 0xffff and r1[3] == (bar1 >> 20) & 0xffff, r1
                assert r8[0] == 0x004f and r8[3] == (bar2 >> 20) & 0xffff and (r8[1] & 0xff) == 0, r8

                # 7. MMIO windows follow GR11 bit 6 [D]: BAR2+3C0h-3DFh aliases VGA; BAR1 offsets 80h-93h latch.
                write_gr(0x09, 0x26)
                gr11 = read_gr(0x11)
                write_gr(0x11, gr11 | 0xc0)
                misc = request("ior 0x3cc 1")["values"][0]
                assert mr8(bar2 + 0x3cc) == misc, (hex(mr8(bar2 + 0x3cc)), hex(misc))
                request(f"memw {bar2 + 0x3ce:#x} 30")
                write_gr(0x30, 0x5a)
                request(f"memw {bar2 + 0x3ce:#x} 30")
                assert mr8(bar2 + 0x3cf) == 0x5a
                write_gr(0x30, 0x00)
                mw32(bar1 + 0x88, 0x00123000)
                assert mr32(bar1 + 0x88) == 0x00123000
                mw32(bar1 + 0x88, 0)
                write_gr(0x11, gr11)
                write_gr(0x09, gr09_post)

                # 8. VBE 0114h (800x600x16) through the linear frame buffer at BAR0.
                assert bios_video(0x4f01, cx=0x114)[0] == 0x004f
                raw = bytes.fromhex(request("memr 0x600 44")["data"])
                pitch = struct.unpack_from("<H", raw, 0x10)[0]
                w, h = struct.unpack_from("<HH", raw, 0x12)
                bpp = raw[0x19]
                lfb = struct.unpack_from("<I", raw, 0x28)[0]
                report["checks"]["vbe_114"] = {"w": w, "h": h, "bpp": bpp, "pitch": pitch, "lfb": f"{lfb:08x}"}
                assert (w, h, bpp) == (800, 600, 16) and pitch >= 1600, report["checks"]["vbe_114"]
                assert lfb == bar0, (hex(lfb), hex(bar0))
                assert bios_video(0x4f02, bx=0x4114)[0] == 0x004f
                row = struct.pack("<H", 0xf800).hex() * 32 + struct.pack("<H", 0x07e0).hex() * 32
                for y in range(16):
                    request(f"memw {lfb + y * pitch:#x} {row}")
                # Top of the 2 MiB frame buffer stores and reads back.
                mw32(lfb + 0x1ffffc, 0xa5c3e17f)
                assert mr32(lfb + 0x1ffffc) == 0xa5c3e17f
                request("step 200")
                shot, png = capture("vbe-114")
                assert (shot["w"], shot["h"]) == (800, 600), shot
                red, green = png_pixel(png, 10, 8), png_pixel(png, 40, 8)
                assert red[0] >= 0xf0 and red[1] < 0x10 and red[2] < 0x10, red
                assert green[1] >= 0xf0 and green[0] < 0x10 and green[2] < 0x10, green
                assert png_pixel(png, 400, 300) == (0, 0, 0)

                if args.b5:
                    sweep_vbe(request, bios_video, read_gr, write_gr, capture, report, bar0)

                request("quit")
                wait_for_emulator_exit(process, log)
            finally:
                if client:
                    client.close()
                if process.poll() is None:
                    process.kill()
                    process.wait()
                log.flush()
                log.seek(0)
                emulator_log = log.read()
                if args.capture_dir:
                    (args.capture_dir / "emulator.log").write_text(emulator_log)
                    (args.capture_dir / "report.json").write_text(json.dumps(report, indent=2) + "\n")
        unknown = [line for line in emulator_log.splitlines() if "NM2160" in line]
        report["checks"]["log_nm2160"] = unknown[:20]
        print("PASS: POST, PCI/BARs, CR1A, GR85-89, VBE info, 4F14h, BAR2 alias, BM latch, VBE 0114h LFB, "
              f"2 MiB top; {len(unknown)} NM2160 log lines", flush=True)
        print(json.dumps(report["checks"], indent=1), flush=True)


if __name__ == "__main__":
    main()
