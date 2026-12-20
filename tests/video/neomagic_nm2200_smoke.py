#!/usr/bin/env python3
#
# 86Box    A hypervisor and IBM PC system emulator that specializes in
#          running old operating systems and software designed for IBM
#          PC systems and compatibles from 1981 through fairly recent
#          system designs based on the PCI bus.
#
#          This file is part of the 86Box distribution.
#
#          Guest-driven POST, display, and timing fixture for the NeoMagic
#          MagicMedia 256AV (NM2200) using the 48 KiB 380Z VBIOS prefix.
#
# Authors: Dizzy O'Malley-Morrison <dizzy@domad.science>
#
#          Copyright 2026 Dizzy O'Malley-Morrison.
#
"""Exercise the standalone NM2200 on Intel Zappa with the 48 KiB 380Z VBIOS prefix."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import socket
import struct
import subprocess
import tempfile
import time
import zlib


def png_pixel(path, x, y):
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    offset, compressed, width, height = 8, bytearray(), 0, 0
    while offset < len(data):
        size = struct.unpack_from(">I", data, offset)[0]
        kind = data[offset + 4:offset + 8]
        chunk = data[offset + 8:offset + 8 + size]
        offset += size + 12
        if kind == b"IHDR":
            width, height, depth, color, compression, filtering, interlace = struct.unpack(">IIBBBBB", chunk)
            if (depth, color, compression, filtering, interlace) != (8, 2, 0, 0, 0):
                raise ValueError(f"{path}: unsupported PNG format")
        elif kind == b"IDAT":
            compressed.extend(chunk)
        elif kind == b"IEND":
            break
    if not (0 <= x < width and 0 <= y < height):
        raise ValueError(f"{path}: pixel outside {width}x{height}")
    raw = zlib.decompress(compressed)
    stride = width * 3
    previous = bytearray(stride)
    for row in range(y + 1):
        start = row * (stride + 1)
        filter_type = raw[start]
        current = bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride):
            left = current[i - 3] if i >= 3 else 0
            above = previous[i]
            upper_left = previous[i - 3] if i >= 3 else 0
            if filter_type == 1:
                predictor = left
            elif filter_type == 2:
                predictor = above
            elif filter_type == 3:
                predictor = (left + above) // 2
            elif filter_type == 4:
                p = left + above - upper_left
                distances = (abs(p - left), abs(p - above), abs(p - upper_left))
                predictor = (left, above, upper_left)[distances.index(min(distances))]
            elif filter_type == 0:
                predictor = 0
            else:
                raise ValueError(f"{path}: unsupported PNG filter {filter_type}")
            current[i] = (current[i] + predictor) & 0xff
        previous = current
    return tuple(previous[x * 3:x * 3 + 3])


def sha256_file(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def wait_for_emulator_exit(process, log):
    try:
        returncode = process.wait(timeout=10)
    except subprocess.TimeoutExpired as exc:
        raise RuntimeError("Emulator did not exit after quit") from exc
    if returncode:
        log.flush()
        log.seek(0)
        raise RuntimeError(f"Emulator exited with status {returncode}:\n{log.read()}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--emulator", type=Path, required=True, help="Automation-enabled 86Box")
    parser.add_argument("--system-roms", type=Path, required=True, help="86Box ROM root including zappa")
    parser.add_argument("--video-rom", type=Path, required=True, help="48 KiB NM2200 PCIR option ROM prefix")
    parser.add_argument("--work-dir", type=Path, help="Parent for temporary VM directory")
    parser.add_argument("--capture-dir", type=Path, help="Retain screenshots, report.json, and emulator.log here")
    parser.add_argument("--panel", type=int, choices=range(8), default=4,
                        help="Panel ID strap (default: 4 = Color 36-bit XGA TFT)")
    parser.add_argument("--panel-scaling", type=int, choices=(0, 1), default=0,
                        help="Enable native panel scaling (default: 0)")
    parser.add_argument("--ddc-monitor", type=int, choices=(0, 1), default=1,
                        help="Attach external DDC monitor (default: 1)")
    parser.add_argument("--mode", choices=("full", "scaling", "no-ddc", "post-only", "accel"), default="full",
                        help="Test profile to run (default: full)")
    parser.add_argument("--save-emulator-log", action="store_true",
                        help="Copy emulator.log into --capture-dir")
    args = parser.parse_args()

    rom = args.video_rom.read_bytes()
    if len(rom) != 0xc000 or rom[:2] != b"\x55\xaa":
        raise ValueError("Expected the supplied 48 KiB NM2200 PCIR option ROM")
    if sum(rom) & 0xff != 0:
        raise ValueError("NM2200 option ROM checksum is non-zero")

    if args.capture_dir:
        args.capture_dir.mkdir(parents=True, exist_ok=True)

    report = {
        "mode": args.mode,
        "panel": args.panel,
        "panel_scaling": args.panel_scaling,
        "ddc_monitor": args.ddc_monitor,
        "rom_sha256": hashlib.sha256(rom).hexdigest(),
        "screenshots": {},
        "timing": [],
        "vbe_modes": {},
        "checks": {},
    }

    with tempfile.TemporaryDirectory(prefix="nm2200-smoke-", dir=args.work_dir) as temporary:
        root = Path(temporary)
        video_dir = root / "roms/video/neomagic"
        video_dir.mkdir(parents=True)
        shutil.copyfile(args.video_rom, video_dir / "380z.rom")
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
gfxcard = neomagic_nm2200
[Floppy and CD-ROM drives]
fdd_01_type = 35_2hd
fdd_01_fn = vga.img
fdd_02_type = none

[NeoMagic MagicMedia 256AV #1]
bios = 380z
panel = {args.panel}
panel_scaling = {args.panel_scaling}
ddc_monitor = {args.ddc_monitor}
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

                def out(port, value):
                    request(f"iow {port} 2 {value}")

                def read_gr(index):
                    request(f"iow 0x3ce 1 {index}")
                    return request("ior 0x3cf 1")["values"][0]

                def write_gr(index, value):
                    request(f"iow 0x3ce 2 {(value << 8) | index}")

                def read_cr(index):
                    request(f"iow 0x3d4 1 {index}")
                    return request("ior 0x3d5 1")["values"][0]

                def write_cr(index, value):
                    request(f"iow 0x3d4 2 {(value << 8) | index}")

                def capture(label):
                    dest = (args.capture_dir / f"{label}.png") if args.capture_dir else (root / f"{label}.png")
                    shot = request(f"screenshot {dest}")
                    report["screenshots"][label] = {
                        "w": shot["w"],
                        "h": shot["h"],
                        "sha256": sha256_file(dest),
                    }
                    return shot, dest

                def image_pixel(label, x=None, y=None):
                    shot, dest = capture(label)
                    px = shot["w"] // 2 if x is None else x
                    py = shot["h"] // 2 if y is None else y
                    return shot, png_pixel(dest, px, py)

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

                def frames_per_second():
                    start = request("status")["frames"]
                    return request("step 1000")["frames"] - start

                def record_timing(label, measure_crt=False):
                    misc = request("ior 0x3cc 1")["values"][0]
                    gr_lock = read_gr(0x09)
                    write_gr(0x09, 0x26)
                    gr20 = read_gr(0x20)
                    gr30 = read_gr(0x30)
                    gr90 = read_gr(0x90)
                    gr8e = read_gr(0x8e)
                    gr8f = read_gr(0x8f)
                    gr98 = [read_gr(0x98 + i) for i in range(4)]
                    gr9c = [read_gr(0x9c + i) for i in range(4)]
                    crtc = [read_cr(i) for i in range(0x19)]
                    lcd_fps = frames_per_second() if (gr20 & 0x02) else None
                    crt_fps = None
                    if measure_crt:
                        write_gr(0x20, (gr20 & ~0x02) | 0x01)
                        # Re-write active extended VCLK reg to trigger svga_recalctimings()
                        # since GR20 write alone does not recalculate dot clock yet.
                        write_gr(0x8e, gr8e)
                        crt_fps = frames_per_second()
                        write_gr(0x20, gr20)
                        write_gr(0x8e, gr8e)
                    elif not (gr20 & 0x02):
                        crt_fps = frames_per_second()
                    write_gr(0x09, gr_lock)
                    sel = (misc >> 2) & 3
                    n_low = gr98[sel]
                    ext = ((gr8e if sel < 2 else gr8f) >> ((sel & 1) * 4)) & 0x0f
                    n_full = n_low | ((ext & 0x07) << 8)
                    den = gr9c[sel] & 0x1f
                    div2 = 2.0 if (ext & 0x08) else 1.0
                    vclk_mhz = 14.318181 * (n_full + 1) / ((den + 1) * div2)
                    entry = {
                        "label": label,
                        "bios_mode": request("status")["bios_mode"],
                        "miscout": f"{misc:02x}",
                        "clk_sel": sel,
                        "vclk_mhz": round(vclk_mhz, 3),
                        "gr20": f"{gr20:02x}",
                        "gr30": f"{gr30:02x}",
                        "gr90": f"{gr90:02x}",
                        "gr8e": f"{gr8e:02x}",
                        "gr8f": f"{gr8f:02x}",
                        "gr98_9b": [f"{v:02x}" for v in gr98],
                        "gr9c_9f": [f"{v:02x}" for v in gr9c],
                        "htotal": crtc[0],
                        "hdisp": crtc[1],
                        "vtotal": crtc[6] | ((crtc[7] & 1) << 8) | ((crtc[7] & 0x20) << 4),
                        "vdisp": crtc[0x12] | ((crtc[7] & 2) << 7) | ((crtc[7] & 0x40) << 3),
                        "lcd_fps": lcd_fps,
                        "crt_fps": crt_fps,
                    }
                    report["timing"].append(entry)
                    return entry

                def read_cstring(addr, limit=128):
                    raw = bytes.fromhex(request(f"memr {addr:#x} {limit}")["data"])
                    return raw.split(b"\x00", 1)[0].decode("ascii", "replace")

                # 1. System BIOS POST + VBIOS execution.
                request("step 3000")
                status = request("status")
                assert status["bios_mode"] == 3 and status["frames"] > 0, status
                text = request("text")
                assert text["cols"] == 80 and text["rows"] >= 25, text
                assert b"AMIBIOS" in bytes.fromhex("".join(text["chars"])), text
                int10_vec = request("memr 0x40 4")["data"]
                assert int10_vec[4:] == "00c0", int10_vec
                report["checks"]["post_int10_vec"] = int10_vec

                # Wait for floppy boot prompt and press Esc.
                prompt = request("wait text 20000 Press <F1> for Setup")
                assert prompt["matched"], prompt
                request("step 1000")
                request("key down 0x01")
                request("step 100")
                request("key up 0x01")
                wait_stage(1)
                assert request("memr 0xb8000 2")["data"] == "411e"
                video_control = int(request("memr 0x489 1")["data"], 16)
                assert not (video_control & 2), f"POST chose monochrome: {video_control:02x}"

                # Locate NM2200 PCI device and inspect POST state.
                matches = []
                for slot in range(32):
                    if request(f"pcir 0 {slot} 0 0 4")["data"] == "c8100500":
                        matches.append(slot)
                assert len(matches) == 1, matches
                pci = f"0 {matches[0]} 0"
                rev_class = request(f"pcir {pci} 8 4")["data"]
                assert rev_class == "20000003", rev_class
                subsys = request(f"pcir {pci} 0x2c 4")["data"]
                assert subsys == "c8100500", subsys

                # Verify GR09 locked after POST.
                gr_lock_post = read_gr(0x09)
                assert gr_lock_post != 0x26, f"GR09 left unlocked after POST: {gr_lock_post:02x}"

                # Check unlocked post-POST registers.
                write_gr(0x09, 0x26)
                chip_id = read_cr(0x1a)
                assert chip_id == 0x45, hex(chip_id)
                assert (read_cr(0x2e) & 7) == args.panel
                expected_width = {0: 3, 1: 3, 2: 2, 3: 2, 4: 2, 5: 1, 6: 1, 7: 1}[args.panel]
                gr20_post = read_gr(0x20)
                assert (gr20_post >> 3) & 3 == expected_width, hex(gr20_post)
                gr85_89 = [read_gr(r) for r in (0x85, 0x86, 0x88, 0x89)]
                write_cr(0x8e, 7)
                audio_flag = read_cr(0x8f) & 1
                assert audio_flag == 0, audio_flag
                report["checks"]["pci"] = {
                    "slot": matches[0],
                    "rev_class": rev_class,
                    "subsys": subsys,
                    "gr09_post": f"{gr_lock_post:02x}",
                    "chip_id": f"{chip_id:02x}",
                    "gr20_post": f"{gr20_post:02x}",
                    "gr85_86_88_89": [f"{v:02x}" for v in gr85_89],
                    "cr8e7_audio": audio_flag,
                }
                write_gr(0x09, gr_lock_post)

                if args.mode == "post-only":
                    capture("post-text")
                    request("quit")
                    wait_for_emulator_exit(process, log)
                    return

                # 2. Scaling-only profile (panel_scaling=1, panel=0 XGA 1024x768).
                if args.mode == "scaling":
                    # Text 03h (720x400 -> 1024x768).
                    write_gr(0x09, 0x26)
                    gr20 = read_gr(0x20)
                    gr30 = read_gr(0x30)
                    # Ensure LCD on, expansion ON (GR30 bit 4 = 0).
                    write_gr(0x20, (gr20 & ~0x03) | 0x02)
                    write_gr(0x30, gr30 & ~0x10)
                    request("step 200")
                    shot_t_exp, _ = capture("scale-text-expanded")
                    assert (shot_t_exp["w"], shot_t_exp["h"]) == (1024, 768), shot_t_exp
                    write_gr(0x30, gr30 | 0x10)
                    request("step 200")
                    shot_t_ctr, px_t_border = image_pixel("scale-text-centered", 10, 10)
                    assert (shot_t_ctr["w"], shot_t_ctr["h"]) == (1024, 768), shot_t_ctr
                    assert px_t_border == (0, 0, 0), px_t_border
                    write_gr(0x30, gr30 & ~0x10)
                    write_gr(0x09, gr_lock_post)

                    # Advance boot image to mode 12h planar (green fill).
                    request("memw 0x501 01")
                    wait_stage(5)
                    request("memw 0x501 05")
                    wait_stage(6)
                    request("memw 0x501 06")
                    wait_stage(2)
                    write_gr(0x09, 0x26)
                    write_gr(0x20, (read_gr(0x20) & ~0x03) | 0x02)
                    write_gr(0x30, read_gr(0x30) & ~0x10)
                    request("step 200")
                    shot_exp, px_exp_border = image_pixel("scale-12h-expanded", 10, 10)
                    assert (shot_exp["w"], shot_exp["h"]) == (1024, 768), shot_exp
                    assert px_exp_border == (0, 255, 0), px_exp_border
                    write_gr(0x30, read_gr(0x30) | 0x10)
                    request("step 200")
                    shot_ctr, px_ctr_border = image_pixel("scale-12h-centered", 10, 10)
                    _, px_ctr_mid = image_pixel("scale-12h-centered", 512, 384)
                    assert (shot_ctr["w"], shot_ctr["h"]) == (1024, 768), shot_ctr
                    assert px_ctr_border == (0, 0, 0), px_ctr_border
                    assert px_ctr_mid == (0, 255, 0), px_ctr_mid

                    # Switch to CRT-only -> raw 640x480.
                    write_gr(0x20, (read_gr(0x20) & ~0x03) | 0x01)
                    request("step 200")
                    shot_crt, px_crt = image_pixel("scale-12h-crt", 320, 240)
                    assert (shot_crt["w"], shot_crt["h"]) == (640, 480), shot_crt
                    assert px_crt == (0, 255, 0), px_crt
                    write_gr(0x20, (read_gr(0x20) & ~0x03) | 0x02)
                    write_gr(0x30, read_gr(0x30) & ~0x10)
                    report["checks"]["scaling"] = {
                        "expanded_border": list(px_exp_border),
                        "centered_border": list(px_ctr_border),
                        "centered_mid": list(px_ctr_mid),
                        "crt_size": [shot_crt["w"], shot_crt["h"]],
                    }
                    request("quit")
                    wait_for_emulator_exit(process, log)
                    return

                # 3. No-DDC profile (ddc_monitor=0): LCD displays, CRT-only blanks.
                if args.mode == "no-ddc":
                    request("memw 0x501 01")
                    wait_stage(5)
                    request("memw 0x501 05")
                    wait_stage(6)
                    request("memw 0x501 06")
                    wait_stage(2)
                    write_gr(0x09, 0x26)
                    gr20 = read_gr(0x20)
                    write_gr(0x20, (gr20 & ~0x03) | 0x02)
                    request("step 200")
                    _, px_lcd = image_pixel("noddc-lcd")
                    assert px_lcd == (0, 255, 0), px_lcd
                    write_gr(0x20, (gr20 & ~0x03) | 0x01)
                    request("step 200")
                    _, px_crt_blank = image_pixel("noddc-crt-blank")
                    assert px_crt_blank == (0, 0, 0), px_crt_blank
                    write_gr(0x20, (gr20 & ~0x03) | 0x02)
                    request("step 200")
                    _, px_lcd_back = image_pixel("noddc-lcd-restored")
                    assert px_lcd_back == (0, 255, 0), px_lcd_back
                    report["checks"]["no_ddc"] = {
                        "lcd": list(px_lcd),
                        "crt_blank": list(px_crt_blank),
                        "lcd_restored": list(px_lcd_back),
                    }
                    request("quit")
                    wait_for_emulator_exit(process, log)
                    return

                # 3b. NM2200 B6 acceleration, cursor, and overlay fixture.
                if args.mode == "accel":
                    # Advance neomagic_vga_boot.asm into the INT 10h command loop (stage 10).
                    for send_v, wait_v in ((1, 5), (5, 6), (6, 2), (2, 3), (3, 4), (4, 7), (7, 8), (8, 9), (9, 10)):
                        request(f"memw 0x501 {send_v:02x}")
                        wait_stage(wait_v)

                    def mw32(addr, val):
                        request(f"memw {addr:#x} {struct.pack('<I', val).hex()} 4")

                    def mw16(addr, val):
                        request(f"memw {addr:#x} {struct.pack('<H', val).hex()} 2")

                    def mr32(addr):
                        return struct.unpack("<I", bytes.fromhex(request(f"memr {addr:#x} 4 4")["data"]))[0]

                    def wait_idle():
                        for _ in range(500):
                            if (mr32(mmio) & 1) == 0:
                                return
                            request("step 1")
                        raise AssertionError(f"MMIO1 blitter stayed busy: {mr32(mmio):#x}")

                    def close_rgb(actual, expected, tol=8):
                        return all(abs(a - e) <= tol for a, e in zip(actual, expected))

                    def mode_info(mode):
                        assert bios_video(0x4f01, cx=mode)[0] == 0x004f
                        raw = bytes.fromhex(request("memr 0x600 44")["data"])
                        pitch = struct.unpack_from("<H", raw, 0x10)[0]
                        w, h = struct.unpack_from("<HH", raw, 0x12)
                        bpp = raw[0x19]
                        lfb = struct.unpack_from("<I", raw, 0x28)[0]
                        return w, h, bpp, pitch, lfb

                    # Derive BAR1 from PCI config (bus 0, slot where 10c8:0005 lives).
                    mmio = None
                    for dev_slot in range(32):
                        addr_id = 0x80000000 | (dev_slot << 11)
                        request(f"iow 0xcf8 4 {addr_id}")
                        if request("ior 0xcfc 4")["values"][0] == 0x000510c8:
                            request(f"iow 0xcf8 4 {addr_id | 0x14}")
                            mmio = request("ior 0xcfc 4")["values"][0] & ~0x3fffff
                            break
                    assert mmio, "Could not locate NM2200 BAR1"
                    report["checks"]["accel_bar1"] = f"{mmio:#010x}"

                    # ---- 8bpp (VBE 0105h: 1024x768x8) ----
                    w, h, bpp, pitch, lfb = mode_info(0x105)
                    assert bios_video(0x4f02, bx=0x4105)[0] == 0x004f
                    write_gr(0x09, 0x26)
                    write_gr(0x11, read_gr(0x11) | 0xc0)
                    # Palette: 1=red, 2=green, 3=blue, 4=yellow, 5=magenta, 6=cyan
                    request("iow 0x3c8 1 1")
                    for c in (63, 0, 0,  0, 63, 0,  0, 0, 63,  63, 63, 0,  63, 0, 63,  0, 63, 63):
                        request(f"iow 0x3c9 1 {c}")
                    # Solid fill red (0..32, 0..32)
                    mw32(mmio + 0x00, 0x21000000)
                    mw32(mmio + 0x04, 0x600c0008)
                    mw32(mmio + 0x0c, 0x01)
                    mw32(mmio + 0x14, pitch << 16)
                    mw32(mmio + 0x30, (32 << 16) | 32)
                    mw32(mmio + 0x2c, 0)
                    wait_idle()
                    # Copy red to (64, 0)
                    mw32(mmio + 0x04, 0x600c0000)
                    mw32(mmio + 0x14, (pitch << 16) | pitch)
                    mw32(mmio + 0x24, 0)
                    mw32(mmio + 0x30, (32 << 16) | 32)
                    mw32(mmio + 0x2c, 64)
                    wait_idle()
                    # PIO host color 3x2 (odd width) at (128, 0)
                    mw32(mmio + 0x04, 0x600c0080)
                    mw32(mmio + 0x24, 0)
                    mw32(mmio + 0x30, (2 << 16) | 3)
                    mw32(mmio + 0x2c, 128)
                    mw32(mmio + 0x100000, 0x00030201)
                    mw32(mmio + 0x100000, 0x00060504)
                    wait_idle()
                    request("step 200")
                    _, p8 = capture("accel-8bpp")
                    assert png_pixel(p8, 10, 10) == (255, 0, 0)
                    assert png_pixel(p8, 74, 10) == (255, 0, 0)
                    assert png_pixel(p8, 128, 0) == (255, 0, 0)
                    assert png_pixel(p8, 129, 0) == (0, 255, 0)
                    assert png_pixel(p8, 130, 0) == (0, 0, 255)
                    assert png_pixel(p8, 128, 1) == (255, 255, 0)

                    # ---- 16bpp (VBE 0117h: 1024x768x16) + RGB key order + RGB555/YUY2 overlays ----
                    w, h, bpp, pitch, lfb = mode_info(0x117)
                    assert bios_video(0x4f02, bx=0x4117)[0] == 0x004f
                    write_gr(0x09, 0x26)
                    write_gr(0x11, read_gr(0x11) | 0xc0)
                    key16 = (31 << 11) | (0 << 5) | 31  # magenta RGB565 (R=31, G=0, B=31)
                    key16_other = (0 << 11) | (63 << 5) | 0  # green RGB565
                    # Solid fill magenta background at (0, 0) 64x64
                    mw32(mmio + 0x00, 0x22000000)
                    mw32(mmio + 0x04, 0x600c0008)
                    mw32(mmio + 0x0c, key16)
                    mw32(mmio + 0x14, pitch << 16)
                    mw32(mmio + 0x30, (64 << 16) | 64)
                    mw32(mmio + 0x2c, 0)
                    wait_idle()
                    # Solid fill cyan box at (8, 8) 16x16; keyed copy from (0, 0) to (100, 0)
                    mw32(mmio + 0x0c, (0 << 11) | (63 << 5) | 31)
                    mw32(mmio + 0x30, (16 << 16) | 16)
                    mw32(mmio + 0x2c, 8 * pitch + 8 * 2)
                    wait_idle()
                    mw32(mmio + 0x0c, key16_other)
                    mw32(mmio + 0x30, (64 << 16) | 64)
                    mw32(mmio + 0x2c, 100 * 2)
                    wait_idle()
                    mw32(mmio + 0x08, key16)
                    mw32(mmio + 0x04, 0x600c0004)
                    mw32(mmio + 0x14, (pitch << 16) | pitch)
                    mw32(mmio + 0x24, 0)
                    mw32(mmio + 0x30, (32 << 16) | 32)
                    mw32(mmio + 0x2c, 100 * 2)
                    wait_idle()
                    # Hardware cursor at 0x27f800 (above 2 MiB) at (200, 200)
                    cur_addr = 0x27f800
                    request(f"memw {lfb + cur_addr:#x} " + "ff" * 16)  # row0: source=1, mask=1 -> BG
                    request(f"memw {lfb + cur_addr + 8:#x} ff00000000000000")
                    mw32(mmio + 0x1004, 200)
                    mw32(mmio + 0x1008, 200)
                    mw32(mmio + 0x100c, 0x0000ff00)  # BG = green (00,ff,00)
                    mw32(mmio + 0x1010, 0x00ff0000)  # FG = blue (00,00,ff)
                    mw16(mmio + 0x1014, 0x0e9f)
                    write_gr(0x82, 0x01)
                    # Keyed RGB565 overlay (testing NM2200 RGB key order: R=31, G=0, B=31)
                    ov_addr = 0x250000  # above 2 MiB
                    request(f"memw {lfb + ov_addr:#x} " + struct.pack("<H", 0x001f).hex() * 64)  # pure blue (4 rows x 32 B)
                    write_gr(0xb1, 0x00)
                    write_gr(0xb2, 0); write_gr(0xb3, 31)
                    write_gr(0xb4, 0)
                    write_gr(0xb5, 0); write_gr(0xb6, 31)
                    write_gr(0xb7, (ov_addr >> 17) & 0xff)
                    write_gr(0xb8, (ov_addr >> 9) & 0xff)
                    write_gr(0xb9, (ov_addr >> 1) & 0xff)
                    write_gr(0xba, 0); write_gr(0xbb, 16)  # pitch 32 bytes
                    write_gr(0xc0, 0x10); write_gr(0xc1, 0x00)
                    write_gr(0xc2, 0x10); write_gr(0xc3, 0x00)
                    write_gr(0xc5, 31); write_gr(0xc6, 0); write_gr(0xc7, 31)  # NM2200 RGB key!
                    write_gr(0xb0, 0x23)  # enable + keyed + RGB565
                    request("step 200")
                    _, p16 = capture("accel-16bpp")
                    assert close_rgb(png_pixel(p16, 110, 10), (0, 255, 255)), png_pixel(p16, 110, 10)
                    assert close_rgb(png_pixel(p16, 101, 1), (0, 255, 0)), png_pixel(p16, 101, 1)
                    assert close_rgb(png_pixel(p16, 2, 2), (0, 0, 255)), png_pixel(p16, 2, 2)  # overlay matched magenta key
                    assert close_rgb(png_pixel(p16, 12, 12), (0, 255, 255)), png_pixel(p16, 12, 12)  # cyan NOT keyed
                    assert png_pixel(p16, 200, 200) == (0, 255, 0), png_pixel(p16, 200, 200)  # cursor BG
                    # Switch overlay to RGB555 (0xa3) and move to (32, 0)
                    request(f"memw {lfb + ov_addr:#x} " + struct.pack("<H", 0x7c00).hex() * 64)  # pure red RGB555 (4 rows x 32 B)
                    write_gr(0xb2, 32); write_gr(0xb3, 63)
                    write_gr(0xb0, 0xa3)
                    request("step 200")
                    _, p16_555 = capture("accel-16bpp-rgb555")
                    assert close_rgb(png_pixel(p16_555, 34, 2), (255, 0, 0)), png_pixel(p16_555, 34, 2)
                    # Switch overlay to YUY2 (0x03)
                    request(f"memw {lfb + ov_addr:#x} " + "eb80eb80" * 32)  # white YUY2 (4 rows x 32 B)
                    write_gr(0xb0, 0x03)
                    request("step 200")
                    _, p16_yuv = capture("accel-16bpp-yuy2")
                    assert png_pixel(p16_yuv, 34, 2) == (255, 255, 255), png_pixel(p16_yuv, 34, 2)
                    write_gr(0xb0, 0x00)
                    write_gr(0x82, 0x00)

                    # ---- 24bpp (VBE 0118h: 1024x768x24 past 2 MiB!) ----
                    w, h, bpp, pitch, lfb = mode_info(0x118)
                    assert bios_video(0x4f02, bx=0x4118)[0] == 0x004f
                    write_gr(0x09, 0x26)
                    write_gr(0x11, read_gr(0x11) | 0xc0)
                    # Solid fill orange 0xff8000 at (0, 0) 32x32
                    mw32(mmio + 0x00, 0x23000000)
                    mw32(mmio + 0x04, 0x600c0008)
                    mw32(mmio + 0x0c, 0x00ff8000)
                    mw32(mmio + 0x14, pitch << 16)
                    mw32(mmio + 0x30, (32 << 16) | 32)
                    mw32(mmio + 0x2c, 0)
                    wait_idle()
                    # Reverse 24bpp copy (+2 quirk) from (0,0) to (100, 700) past 2 MiB!
                    src_end = 31 * pitch + 31 * 3 + 2
                    dst_end = (700 + 31) * pitch + (100 + 31) * 3 + 2
                    mw32(mmio + 0x04, 0x600c0013)
                    mw32(mmio + 0x14, (pitch << 16) | pitch)
                    mw32(mmio + 0x24, src_end)
                    mw32(mmio + 0x30, (32 << 16) | 32)
                    mw32(mmio + 0x2c, dst_end)
                    wait_idle()
                    # 24bpp 8x8 color pattern (32-byte row stride) in offscreen VRAM at 0x240000
                    pat24 = 0x240000
                    row_bytes = struct.pack("<3B", 0x00, 0xff, 0x00) * 8 + b"\x00" * 8  # pure green + 8-byte pad
                    for r in range(8):
                        request(f"memw {lfb + pat24 + r * 32:#x} {row_bytes.hex()}")
                    mw32(mmio + 0x04, 0x600c0020)
                    mw32(mmio + 0x24, pat24)
                    mw32(mmio + 0x30, (16 << 16) | 16)
                    mw32(mmio + 0x2c, 200 * 3)
                    wait_idle()
                    # 24bpp VRAM mono expansion with bitoff=3 in blt_control[12:10]
                    mono24 = 0x241000
                    request(f"memw {lfb + mono24:#x} 10")  # 00010000 -> bit 3 = 1 -> px0=FG!
                    mw32(mmio + 0x04, 0x600c0044 | (3 << 10))
                    mw32(mmio + 0x0c, 0x0000ffff)  # cyan
                    mw32(mmio + 0x14, (pitch << 16) | 4)
                    mw32(mmio + 0x24, mono24)
                    mw32(mmio + 0x30, (1 << 16) | 4)
                    mw32(mmio + 0x2c, 260 * 3)
                    wait_idle()
                    request("step 200")
                    _, p24 = capture("accel-24bpp")
                    assert png_pixel(p24, 10, 10) == (255, 128, 0), png_pixel(p24, 10, 10)
                    assert png_pixel(p24, 110, 710) == (255, 128, 0), png_pixel(p24, 110, 710)
                    assert png_pixel(p24, 205, 5) == (0, 255, 0), png_pixel(p24, 205, 5)
                    assert png_pixel(p24, 260, 0) == (0, 255, 255), png_pixel(p24, 260, 0)
                    assert png_pixel(p24, 261, 0) == (0, 0, 0), png_pixel(p24, 261, 0)

                    # Return cleanly to text mode 03h.
                    assert bios_video(0x0003)[0] == 3
                    report["checks"]["accel"] = "ok"
                    request("quit")
                    wait_for_emulator_exit(process, log)
                    return

                # 4. Full B5 fixture (panel_scaling=0, ddc_monitor=1).
                # Standard VGA sequence from neomagic_vga_boot.asm.
                record_timing("text-03h-post", measure_crt=True)
                request(f"memw 0x489 {video_control | 2:02x}")
                request("memw 0x501 01")
                wait_stage(5)

                def dac_color(index):
                    request(f"iow 0x3c7 1 {index}")
                    return tuple(request("ior 0x3c9 1")["values"][0] for _ in range(3))

                gray = dac_color(2)
                assert gray[0] == gray[1] == gray[2] and gray[0] != 0, gray
                request(f"memw 0x489 {video_control & ~2:02x}")
                request("memw 0x501 05")
                wait_stage(6)
                color = dac_color(2)
                assert color == (0, 0x2a, 0), color
                request("memw 0x501 06")
                wait_stage(2)
                request("step 200")
                shot, pixel = image_pixel("planar-12h")
                assert (shot["w"], shot["h"]) == (640, 480), shot
                assert pixel == (0, 255, 0), pixel
                for plane, expected in ((0, "00"), (1, "ff"), (2, "00"), (3, "00")):
                    request(f"iow 0x3ce 2 {(plane << 8) | 4}")
                    assert request("memr 0xa0000 1")["data"] == expected
                    assert request("memr 0xa7fff 1")["data"] == expected
                record_timing("vga-12h", measure_crt=True)

                request("memw 0x501 02")
                wait_stage(3)
                request("step 200")
                shot, pixel = image_pixel("chain4-13h")
                assert (shot["w"], shot["h"]) == (640, 400), shot
                assert pixel == (255, 0, 0), pixel
                assert request("memr 0xa0000 4")["data"] == "01020304"
                assert request("memr 0xaf9ff 1")["data"] == "01"
                record_timing("vga-13h", measure_crt=True)

                request("memw 0x501 03")
                wait_stage(4)
                assert request("status")["bios_mode"] == 3
                request("memw 0x501 04")
                wait_stage(7)
                assert request("memr 0x510 2")["data"] == "4f00"
                vbe101 = bytes.fromhex(request("memr 0x600 48")["data"])
                assert struct.unpack_from("<HH", vbe101, 4) == (64, 64)
                assert struct.unpack_from("<HH", vbe101, 18) == (640, 480)
                assert vbe101[25] == 8
                request("memw 0x501 07")
                wait_stage(8)
                assert request("memr 0x512 2")["data"] == "4f00"
                request("memw 0x501 08")
                wait_stage(9)
                request("step 200")
                shot, path = capture("vbe101")
                assert (shot["w"], shot["h"]) == (640, 480), shot
                for x, y, expected in ((320, 100, (255, 0, 0)),
                                       (255, 102, (255, 0, 0)),
                                       (256, 102, (0, 255, 0)),
                                       (320, 110, (0, 255, 0)),
                                       (320, 210, (0, 0, 255)),
                                       (320, 315, (255, 255, 255)),
                                       (320, 430, (255, 255, 0))):
                    assert png_pixel(path, x, y) == expected, (x, y, png_pixel(path, x, y), expected)
                t_101 = record_timing("vbe-101h", measure_crt=True)

                # Test SR01 blank/unblank and GR90 depth toggle.
                request("iow 0x3c4 2 0x2101")
                request("step 200")
                _, pixel = image_pixel("vbe101-blank")
                assert pixel == (0, 0, 0), pixel
                request("iow 0x3c4 2 0x0101")
                request("step 200")
                _, pixel = image_pixel("vbe101-unblank")
                assert pixel == (0, 0, 255), pixel

                # Test NM2200 3-byte VCLK post-divider (GR8E/8F bit 3) in CRT-only mode.
                write_gr(0x09, 0x26)
                saved_gr20 = read_gr(0x20)
                misc = request("ior 0x3cc 1")["values"][0]
                sel = (misc >> 2) & 3
                ext_reg = 0x8e if sel < 2 else 0x8f
                ext_shift = (sel & 1) * 4
                orig_ext = read_gr(ext_reg)
                div_mask = 0x08 << ext_shift
                write_gr(0x20, (saved_gr20 & ~0x02) | 0x01)
                write_gr(ext_reg, orig_ext)  # trigger svga_recalctimings() on CRT-only
                rate_base = frames_per_second()
                toggled_ext = orig_ext ^ div_mask
                write_gr(ext_reg, toggled_ext)
                rate_toggled = frames_per_second()
                write_gr(ext_reg, orig_ext)
                rate_restored = frames_per_second()
                write_gr(0x20, saved_gr20)
                write_gr(ext_reg, orig_ext)
                assert rate_base > 0 and rate_toggled > 0, (rate_base, rate_toggled)
                ratio = (rate_toggled / rate_base) if (orig_ext & div_mask) else (rate_base / rate_toggled)
                assert 1.8 <= ratio <= 2.2, (orig_ext, rate_base, rate_toggled, ratio)
                assert abs(rate_restored - rate_base) <= 2, (rate_base, rate_restored)
                report["checks"]["vclk_div2_test"] = {
                    "clk_sel": sel,
                    "ext_reg": f"{ext_reg:02x}",
                    "orig_ext": f"{orig_ext:02x}",
                    "toggled_ext": f"{toggled_ext:02x}",
                    "crt_fps_base": rate_base,
                    "crt_fps_toggled": rate_toggled,
                    "crt_fps_restored": rate_restored,
                    "ratio": round(ratio, 3),
                }

                # Test GR15 16 KiB banking across 0x120000, 0x200000, 0x27ffff, and open hole 0x280000.
                write_gr(0x15, 0x00)
                request("memw 0xa0000 11")
                write_gr(0x15, 0x47)
                request("memw 0xa3fff 22")
                write_gr(0x15, 0x48)
                request("memw 0xa0000 33")
                write_gr(0x15, 0x80)
                request("memw 0xa0000 44")
                write_gr(0x15, 0x9f)
                request("memw 0xa3fff 55")
                write_gr(0x15, 0xa0)
                request("memw 0xa0000 aa")
                assert request("memr 0xa0000 1")["data"] == "ff"
                for bank, off, exp in ((0x00, 0, "11"), (0x47, 0x3fff, "22"), (0x48, 0, "33"),
                                       (0x80, 0, "44"), (0x9f, 0x3fff, "55")):
                    write_gr(0x15, bank)
                    assert request(f"memr {0xa0000 + off:#x} 1")["data"] == exp, (hex(bank), hex(off))
                write_gr(0x15, 0x00)

                # Enter generic INT 10h command loop (stage 10).
                request("memw 0x501 09")
                wait_stage(10)

                # PCI BAR sizing masks & ROM BAR check.
                request(f"pciw {pci} 0x10 ffffffff")
                assert request(f"pcir {pci} 0x10 4")["data"] == "080000ff"
                request(f"pciw {pci} 0x14 ffffffff")
                assert request(f"pcir {pci} 0x14 4")["data"] == "0000c0ff"
                request(f"pciw {pci} 0x18 ffffffff")
                assert request(f"pcir {pci} 0x18 4")["data"] == "0000c0ff"
                request(f"pciw {pci} 0x30 ffffffff")
                assert request(f"pcir {pci} 0x30 4")["data"] == "0100ffff"
                request(f"pciw {pci} 0x10 000000d0")
                request(f"pciw {pci} 0x14 000000d1")
                request(f"pciw {pci} 0x18 000040d1")
                request(f"pciw {pci} 0x30 010080d1")
                assert request("memr 0xd1800000 16")["data"] == rom[:16].hex()
                assert request("memr 0xd180bfff 2")["data"] == rom[-1:].hex() + "ff"
                request(f"pciw {pci} 0x30 000080d1")
                assert request("memr 0xd1800000 2")["data"] == "ffff"

                # VBE 4F00 controller info + mode list.
                request("memw 0x600 " + "00" * 512)
                assert bios_video(0x4f00)[0] == 0x004f
                ctrl = bytes.fromhex(request("memr 0x600 256")["data"])
                assert ctrl[:4] == b"VESA", ctrl[:4]
                vbe_ver = struct.unpack_from("<H", ctrl, 4)[0]
                oem_off, oem_seg = struct.unpack_from("<HH", ctrl, 6)
                oem_str = read_cstring(oem_seg * 16 + oem_off)
                total_mem = struct.unpack_from("<H", ctrl, 18)[0]
                ml_off, ml_seg = struct.unpack_from("<HH", ctrl, 14)
                ml_addr = ml_seg * 16 + ml_off
                modes = []
                for idx in range(256):
                    m = int.from_bytes(bytes.fromhex(request(f"memr {ml_addr + idx * 2:#x} 2")["data"]), "little")
                    if m == 0xffff:
                        break
                    modes.append(m)
                else:
                    raise AssertionError("Unterminated VBE mode list")
                report["checks"]["vbe4f00"] = {
                    "version": f"{vbe_ver:04x}",
                    "oem_string": oem_str,
                    "total_memory_64k": total_mem,
                    "mode_count": len(modes),
                    "modes": [f"{m:04x}" for m in modes],
                }

                # VBE 4F14 OEM query + 4F15 DDC check.
                oem14 = bios_video(0x4f14, bx=0x0001)
                report["checks"]["vbe4f14_bx01"] = [f"{v:04x}" for v in oem14]
                ddc15_cap = bios_video(0x4f15, bx=0x0000)
                report["checks"]["vbe4f15_cap"] = [f"{v:04x}" for v in ddc15_cap]

                # Direct GRa1 DDC EDID header + clock toggle check.
                write_gr(0x09, 0x26)
                def ddc(scl, sda):
                    write_gr(0xa1, 0x30 | scl | (sda << 2))
                def ddc_sda_in():
                    return (read_gr(0xa1) >> 3) & 1
                def ddc_byte(val):
                    for bit in range(7, -1, -1):
                        ddc(0, (val >> bit) & 1)
                        ddc(1, (val >> bit) & 1)
                    write_gr(0xa1, 0x20)
                    write_gr(0xa1, 0x21)
                    ack = not ddc_sda_in()
                    write_gr(0xa1, 0x20)
                    return ack
                def ddc_read(last):
                    val = 0
                    for _ in range(8):
                        write_gr(0xa1, 0x20)
                        write_gr(0xa1, 0x21)
                        val = (val << 1) | ddc_sda_in()
                    write_gr(0xa1, 0x20)
                    ddc(0, 1 if last else 0)
                    ddc(1, 1 if last else 0)
                    ddc(0, 1 if last else 0)
                    return val
                ddc(1, 1)
                ddc(1, 0)
                assert ddc_byte(0xa0) and ddc_byte(0x00)
                ddc(0, 1)
                ddc(1, 1)
                ddc(1, 0)
                assert ddc_byte(0xa1)
                edid_hdr = bytes(ddc_read(i == 7) for i in range(8))
                ddc(0, 0)
                ddc(1, 0)
                ddc(1, 1)
                assert edid_hdr == bytes.fromhex("00ffffffffffff00"), edid_hdr.hex()
                request("memw 0x502 02")
                assert request("wait mem 5000 0x502 00")["matched"]
                transitions = int.from_bytes(bytes.fromhex(request("memr 0x530 2")["data"]), "little")
                cycles = int.from_bytes(bytes.fromhex(request("memr 0x534 4")["data"]), "little")
                exp_tr = cycles * 65536 / 133333333
                assert abs(transitions - exp_tr) <= 4, (transitions, cycles, exp_tr)
                report["checks"]["gr_a1_clock"] = {"transitions": transitions, "expected": round(exp_tr, 2)}

                # Query VBE 4F01 for every mode in the VBIOS mode list.
                lfb_base = 0xd0000000
                for mode in modes:
                    request("memw 0x600 " + "00" * 256)
                    res = bios_video(0x4f01, cx=mode)
                    assert res[0] == 0x004f, (hex(mode), res)
                    info = bytes.fromhex(request("memr 0x600 64")["data"])
                    attr = struct.unpack_from("<H", info, 0)[0]
                    pitch, w, h = struct.unpack_from("<HHH", info, 16)
                    bpp = info[25]
                    phys = struct.unpack_from("<I", info, 40)[0]
                    report["vbe_modes"][f"{mode:04x}"] = {
                        "attr": f"{attr:04x}",
                        "w": w, "h": h, "bpp": bpp, "pitch": pitch,
                        "phys": f"{phys:08x}",
                    }
                    if attr & 0x80:
                        assert phys == lfb_base, (hex(mode), hex(phys), hex(lfb_base))

                # Panning (4F07) and pitch (4F06) in 8bpp mode 101h (extended start via GR0E).
                assert bios_video(0x4f02, bx=0x101)[0] == 0x004f
                write_gr(0x09, 0x26)
                request("iow 0x3c8 1 1")
                for c in (63, 0, 0, 0, 63, 0, 0, 0, 63):
                    request(f"iow 0x3c9 1 {c}")
                offset = 640 * (410 + 240) + 320
                write_gr(0x15, offset // 0x4000)
                request(f"memw {0xa0000 + offset % 0x4000:#x} {'02' * 64}")
                assert bios_video(0x4f07, cx=0, dx=410)[0] == 0x004f
                write_gr(0x09, 0x26)
                assert read_gr(0x0e) & 0x0f == 1
                request("step 200")
                _, px = image_pixel("vbe101-ext-pan")
                assert px == (0, 255, 0), px
                assert bios_video(0x4f07, cx=0, dx=0)[0] == 0x004f
                res = bios_video(0x4f06, cx=1600)
                assert res[0] == 0x004f and res[1] == 1600, res
                assert bios_video(0x4f06, cx=640)[0] == 0x004f

                # Exercise key listed modes across 8/15/16/24bpp (including XGA 1024x768 24bpp past 2 MiB!).
                def pixel_word(bpp, rgb):
                    r, g, b = rgb
                    if bpp == 15:
                        return ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3)
                    if bpp == 16:
                        return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
                    if bpp == 24:
                        return (r << 16) | (g << 8) | b
                    raise ValueError(bpp)

                test_modes = [m for m in (0x103, 0x105, 0x110, 0x111, 0x112, 0x113, 0x114, 0x115, 0x116, 0x117, 0x118, 0x120, 0x121, 0x122, 0x123) if m in modes]
                highest_24 = None
                for mode in test_modes:
                    meta = report["vbe_modes"][f"{mode:04x}"]
                    w, h, bpp, pitch = meta["w"], meta["h"], meta["bpp"], meta["pitch"]
                    use_lfb = bool(int(meta["attr"], 16) & 0x80)
                    set_bx = mode | (0x4000 if use_lfb else 0)
                    res = bios_video(0x4f02, bx=set_bx)
                    assert res[0] == 0x004f, (hex(mode), hex(set_bx), res)
                    cur = bios_video(0x4f03)
                    assert cur[0] == 0x004f and (cur[1] & 0x1ff) == mode, (hex(mode), cur)
                    if use_lfb:
                        write_gr(0x09, 0x26)
                        assert read_gr(0x11) & 0x80, f"LFB not enabled in mode {mode:04x}"
                    if bpp == 8:
                        request("iow 0x3c8 1 1")
                        for c in (63, 0, 0, 0, 63, 0, 0, 0, 63):
                            request(f"iow 0x3c9 1 {c}")
                        rows_colors = [(0, 1, (255, 0, 0)), (h // 2, 2, (0, 255, 0)), (h - 1, 3, (0, 0, 255))]
                        for ry, idx_c, _ in rows_colors:
                            off = pitch * ry + w // 2
                            if use_lfb:
                                request(f"memw {lfb_base + off:#x} {f'{idx_c:02x}' * 32}")
                            else:
                                assert bios_video(0x4f05, dx=off // 0x10000)[0] == 0x004f
                                request(f"memw {0xa0000 + off % 0x10000:#x} {f'{idx_c:02x}' * 32}")
                    else:
                        bpx = (bpp + 7) // 8
                        rows_colors = [
                            (0, pixel_word(bpp, (255, 0, 0)), (255, 0, 0)),
                            (200, pixel_word(bpp, (0, 255, 0)), (0, 255, 0)),
                            (h - 1, pixel_word(bpp, (0, 0, 255)), (0, 0, 255)),
                        ]
                        if bpp == 24 and w == 1024 and h == 768:
                            # Row 682 straddles 2 MiB (0x200000); row 767 sits at 0x23f400..0x23ffff.
                            rows_colors.append((682, pixel_word(bpp, (255, 255, 0)), (255, 255, 0)))
                            highest_24 = mode
                        elif bpp == 24 and highest_24 is None:
                            highest_24 = mode
                        for ry, pval, _ in rows_colors:
                            off = pitch * ry + (w // 2) * bpx
                            data_hex = pval.to_bytes(bpx, "little").hex() * 16
                            if use_lfb:
                                request(f"memw {lfb_base + off:#x} {data_hex}")
                            else:
                                assert bios_video(0x4f05, dx=off // 0x10000)[0] == 0x004f
                                request(f"memw {0xa0000 + off % 0x10000:#x} {data_hex}")
                    request("step 200")
                    shot, path = capture(f"vbe{mode:03x}")
                    if mode >= 0x120 and (shot["w"], shot["h"]) == (w * 2, h * 2):
                        # Low-res VBE modes (320x240 / 400x300 / 512x384) output doubled.
                        scale_x, scale_y = 2, 2
                    else:
                        assert (shot["w"], shot["h"]) == (w, h), (hex(mode), (w, h, bpp), shot)
                        scale_x, scale_y = 1, 1
                    for ry, _, exp_rgb in rows_colors:
                        actual = png_pixel(path, (w // 2) * scale_x, ry * scale_y)
                        if bpp in (15, 16):
                            # Allow 5/6-bit rounding tolerance.
                            assert all(abs(a - e) <= 8 for a, e in zip(actual, exp_rgb)), (hex(mode), ry, actual, exp_rgb)
                        else:
                            assert actual == exp_rgb, (hex(mode), ry, actual, exp_rgb)
                    record_timing(f"vbe-{mode:03x}h", measure_crt=True)

                # Verify LFB open hole above 0x280000 does not wrap onto 0x000000.
                request(f"memw {lfb_base:#x} 5a")
                request(f"memw {lfb_base + 0x280000:#x} a5")
                assert request(f"memr {lfb_base + 0x280000:#x} 1")["data"] == "ff"
                assert request(f"memr {lfb_base:#x} 1")["data"] == "5a"

                # Test MMIO1 (BAR1) status read, VGA alias, and cursor register window.
                write_gr(0x09, 0x26)
                write_gr(0x11, read_gr(0x11) | 0x40)
                mmio = 0xd1000000
                assert (int(request(f"memr {mmio:#x} 1")["data"], 16) & 1) == 0
                request(f"memw {mmio + 0x3ce:#x} 09")
                assert request(f"memr {mmio + 0x3cf:#x} 1")["data"] == "26"
                assert request(f"memr {mmio + 0x1000:#x} 4")["data"] == "00000000"

                # Test 24bpp panning if a 24bpp mode was entered.
                if highest_24 is not None:
                    meta24 = report["vbe_modes"][f"{highest_24:04x}"]
                    res = bios_video(0x4f02, bx=highest_24 | 0x4000)
                    assert res[0] == 0x004f
                    bpx = 3
                    p_green = pixel_word(24, (0, 255, 0)).to_bytes(3, "little").hex() * 16
                    off = meta24["pitch"] * 201 + (meta24["w"] // 2) * bpx
                    request(f"memw {lfb_base + off:#x} {p_green}")
                    assert bios_video(0x4f07, cx=0, dx=1)[0] == 0x004f
                    request("step 200")
                    _, px_pan = image_pixel(f"vbe{highest_24:03x}-pan", meta24["w"] // 2, 200)
                    assert px_pan == (0, 255, 0), px_pan
                    assert bios_video(0x4f07, cx=0, dx=0)[0] == 0x004f

                # LCD/CRT switching (GR20) in graphics mode.
                write_gr(0x09, 0x26)
                gr20_orig = read_gr(0x20)
                write_gr(0x20, (gr20_orig & ~0x03) | 0x02)  # LCD only
                request("step 200")
                _, px_lcd_only = image_pixel("out-lcd-only", 320, 200)
                write_gr(0x20, (gr20_orig & ~0x03) | 0x03)  # Both
                request("step 200")
                _, px_both = image_pixel("out-both", 320, 200)
                write_gr(0x20, (gr20_orig & ~0x03) | 0x01)  # CRT only
                request("step 200")
                _, px_crt_only = image_pixel("out-crt-only", 320, 200)
                write_gr(0x20, gr20_orig & ~0x03)           # Off
                request("step 200")
                _, px_off = image_pixel("out-off", 320, 200)
                assert px_off == (0, 0, 0), px_off
                write_gr(0x20, gr20_orig)

                # DPMS (4F10) and resume in VBE 101h.
                assert bios_video(0x4f02, bx=0x101)[0] == 0x004f
                request("iow 0x3c8 1 1")
                for c in (0, 0, 63):
                    request(f"iow 0x3c9 1 {c}")
                def memw_fill(addr, byte_hex, count, chunk=1024):
                    for off in range(0, count, chunk):
                        n = min(chunk, count - off)
                        request(f"memw {addr + off:#x} {byte_hex * n}")

                write_gr(0x15, 0)
                memw_fill(0xa0000, "01", 16384)
                memw_fill(0xa4000, "01", 16384)
                write_gr(0x15, 4)
                memw_fill(0xa0000, "01", 16384)
                request("step 200")
                _, px_pre = image_pixel("dpms-pre", 320, 10)
                assert px_pre == (0, 0, 255), px_pre
                dpms_cap = bios_video(0x4f10, bx=0x0000)
                assert dpms_cap[0] == 0x004f, dpms_cap
                dpms_states = {}
                for name, bh, exp_mask in (("standby", 0x01, 0x10), ("suspend", 0x02, 0x20), ("off", 0x04, 0x30)):
                    r = bios_video(0x4f10, bx=(bh << 8) | 0x01)
                    assert r[0] == 0x004f, (name, r)
                    write_gr(0x09, 0x26)
                    gr1a = read_gr(0x1a)
                    assert (gr1a & 0x30) == exp_mask, (name, hex(gr1a))
                    request("step 200")
                    _, px_dpms = image_pixel(f"dpms-{name}", 320, 10)
                    assert px_dpms == (0, 0, 0), (name, px_dpms)
                    dpms_states[name] = {"gr1a": f"{gr1a:02x}", "pixel": list(px_dpms)}
                r_on = bios_video(0x4f10, bx=0x0001)
                assert r_on[0] == 0x004f, r_on
                write_gr(0x09, 0x26)
                gr1a_on = read_gr(0x1a)
                assert (gr1a_on & 0x30) == 0, hex(gr1a_on)
                request("step 200")
                _, px_res = image_pixel("dpms-resume", 320, 10)
                assert px_res == px_pre, (px_res, px_pre)
                report["checks"]["dpms"] = {
                    "cap": [f"{v:04x}" for v in dpms_cap],
                    "states": dpms_states,
                    "resume_gr1a": f"{gr1a_on:02x}",
                    "resume_pixel": list(px_res),
                }

                # Switch cleanly back to text mode 03h.
                assert bios_video(0x0003)[0] == 3
                assert request("status")["bios_mode"] == 3
                write_gr(0x09, 0x26)
                assert (read_gr(0x90) & 7) == 0
                assert read_gr(0x15) == 0
                request("memw 0xb8000 421e")
                request("step 200")
                shot_txt, path_txt = capture("return-text-03h")
                assert (shot_txt["w"], shot_txt["h"]) == (720, 400), shot_txt
                record_timing("text-03h-return", measure_crt=True)

                request("quit")
                wait_for_emulator_exit(process, log)
            finally:
                if client is not None:
                    client.close()
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait(timeout=5)
                if args.capture_dir:
                    if args.save_emulator_log:
                        log.flush()
                        shutil.copyfile(root / "emulator.log", args.capture_dir / "emulator.log")
                    (args.capture_dir / "report.json").write_text(json.dumps(report, indent=2) + "\n")

    if args.capture_dir:
        (args.capture_dir / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"NM2200_SMOKE_OK mode={args.mode} panel={args.panel} scaling={args.panel_scaling} "
          f"ddc={args.ddc_monitor} screenshots={len(report['screenshots'])} "
          f"vbe_modes={len(report['vbe_modes'])}", flush=True)


if __name__ == "__main__":
    main()
