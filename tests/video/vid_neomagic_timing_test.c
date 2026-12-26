/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          NeoMagic posted write and scanout timing tests.
 *
 * Authors: Dizzy O'Malley-Morrison <dizzy@domad.science>
 *
 *          Copyright 2026 Dizzy O'Malley-Morrison.
 */
#include <stdio.h>
#include "../../src/video/vid_neomagic.c"

#define CHECK(expr)                                                    \
    do {                                                               \
        if (!(expr)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
            exit(1);                                                   \
        }                                                              \
    } while (0)

cpu_state_t cpu_state;
double      pci_timing = 5;
double      cpuclock   = 150000000;
uint32_t    video_timing_generation;

static neomagic_t dev;
static uint64_t   now;

uint64_t
cpu_bus_timestamp(void)
{
    return now;
}

void
video_timing_update(video_timing_t *timing)
{
    timing->generation = video_timing_generation;
}

void
svga_render_blank(svga_t *svga)
{
    (void) svga;
}

static void
setup(int width, int format)
{
    svga_t *svga = &dev.svga;

    memset(&dev, 0, sizeof(dev));
    dev.panel_id        = 2;
    dev.gr[0x20]        = 2;
    dev.gr[0x90]        = format;
    svga->priv          = &dev;
    svga->fast          = 1;
    svga->gdcreg[6]     = 1;
    svga->hdisp         = width;
    svga->dispend       = 480;
    svga->vtotal        = 525;
    svga->vsyncstart    = 490;
    svga->vc            = 200;
    svga->timing.read_l = svga->timing.read_w = 75;
    neomagic_update_scanout_timing(&dev, svga, 0);
    now    = 1000;
    cycles = 0;
}

static int
store(uint32_t addr, unsigned int width, int linear)
{
    return 8 + neomagic_vram_write_timing(&dev.svga, addr, width, linear, 8);
}

static void
test_posting(void)
{
    setup(640, 3);
    CHECK(store(0, 2, 1) == 0);
    const uint64_t first = dev.write_done[2];
    CHECK(first > now);
    CHECK(store(4, 4, 1) == 0);
    CHECK(store(8, 4, 1) == 0);
    CHECK(store(12, 4, 1) == (int) (first - now));
    now               = first;
    const int pending = (int) (dev.write_done[2] - now);
    neomagic_vram_read_timing(&dev.svga, 12, 4, 1);
    CHECK(-cycles == pending + dev.vram_read_turnaround);
    CHECK(!dev.write_done[2] && !dev.vram_write_deadline);

    /* Split and banked accesses retire outstanding linear stores once. */
    for (int linear = 0; linear <= 1; linear++) {
        const uint32_t addr = linear ? 1 : 0;
        setup(640, 3);
        const int isolated = store(addr, 4, linear);
        setup(640, 3);
        CHECK(store(0, 4, 1) == 0);
        const int drain    = (int) (dev.write_done[2] - now);
        dev.vram_cycle_rem = 0;
        CHECK(store(addr, 4, linear) == drain + isolated);
        CHECK(!dev.write_done[2] && !dev.single_write);
    }

    setup(640, 3);
    CHECK(store(0, 4, 1) == 0);
    const int outstanding = (int) (dev.write_done[2] - now);
    neomagic_end_stream(&dev);
    neomagic_end_stream(&dev);
    CHECK(-cycles == outstanding);
    CHECK(!dev.write_done[2] && !dev.vram_write_deadline && !dev.read_done);
}

static void
test_turnaround(void)
{
    setup(640, 3);
    CHECK(store(0, 4, 1) == 0);
    const int pending = (int) (dev.write_done[2] - now);
    neomagic_vram_read_timing(&dev.svga, 0, 4, 1);
    CHECK(-cycles > pending + dev.vram_read_turnaround);

    setup(640, 3);
    CHECK(store(0, 4, 1) == 0);
    now         = dev.vram_write_deadline;
    dev.svga.vc = dev.svga.vsyncstart;
    neomagic_vram_read_timing(&dev.svga, 0, 4, 1);
    CHECK(cycles == 0);
    CHECK(!dev.write_done[2] && !dev.vram_write_deadline);

    dev.gr[0x10] = 0x30;
    CHECK(store(4, 4, 1) > 0);
    CHECK(!dev.write_done[2]);
}

static void
test_scanout(void)
{
    setup(640, 1);
    CHECK(dev.scanout_read_fp > 0);
    CHECK(dev.paced_read_fp == dev.scanout_read_fp && dev.idle_read_fp == dev.scanout_read_fp);
    CHECK(!dev.turnaround_fp);

    setup(640, 3);
    neomagic_vram_read_timing(&dev.svga, 0, 4, 1);
    CHECK(dev.read_done == now + 75 - cycles);
    now = dev.read_done + 36;
    CHECK(neomagic_read_service(&dev, now, 4) > dev.scanout_read_fp);
    CHECK(neomagic_read_service(&dev, now, 2) == dev.scanout_read_fp);
    CHECK(neomagic_read_service(&dev, now + 32, 4) < dev.scanout_read_fp);
    dev.svga.vc = dev.svga.vsyncstart;
    cycles      = 0;
    neomagic_vram_read_timing(&dev.svga, 4, 4, 1);
    CHECK(cycles == 0);
    neomagic_end_stream(&dev);
    CHECK(!dev.read_done);

    setup(800, 3);
    CHECK(dev.paced_read_fp < dev.scanout_read_fp);
    CHECK(dev.idle_read_fp > dev.paced_read_fp);
    CHECK(!dev.turnaround_fp);
}

static void
test_panel_retrace(void)
{
    setup(640, 1);
    CHECK(neomagic_status(&dev, 0x39) == 0x31);
    for (int i = 0; i < 2; i++) {
        dev.svga.vtotal     = i ? 628 : 525;
        dev.svga.crtc[0x11] = i ? 0x8c : 0x8b;
        neomagic_vsync(&dev.svga);
        CHECK(neomagic_status(&dev, 0x31) == 0x39);
        now += 15000; /* 100 us */
        CHECK(neomagic_status(&dev, 0x31) == 0x39);
        now += 1500; /* 110 us */
        CHECK(neomagic_status(&dev, 0x39) == 0x31);
    }

    dev.gr[0x20] = 1;
    neomagic_vsync(&dev.svga);
    CHECK(neomagic_status(&dev, 0x31) == 0x31);
    CHECK(neomagic_status(&dev, 0x39) == 0x39);
}

/* The retrace pulse and the panel-pixel overlay step are the NM2093's (380D
   measurements). The NM2200 keeps the CRTC status until the 380Z is measured. */
static void
test_nm2200(void)
{
    int pw, ph, sw, sh;

    setup(640, 3);
    dev.model             = NEOMAGIC_NM2200;
    dev.panel_retrace_end = now + 1000; /* as if a retrace pulse were running */
    CHECK(neomagic_status(&dev, 0x31) == 0x31 && neomagic_status(&dev, 0x39) == 0x39);
    dev.panel_scaling = 1;
    dev.svga.vdisp    = 480;
    CHECK(!neomagic_overlay_stretch(&dev.svga, &pw, &ph, &sw, &sh));
}

static void
mmio_le(uint32_t offset, uint32_t value, int bytes)
{
    for (int i = 0; i < bytes; i++)
        neomagic_overlay_mmio_write(&dev, offset + i, value >> (i * 8)); /* padding bytes are refused */
}

/* Values logged from the 380Z's Windows 98 driver playing a 320x240 video. */
static void
test_nm2200_overlay_mmio(void)
{
    static monitor_t monitor;

    setup(1024, 1);
    dev.model        = NEOMAGIC_NM2200;
    dev.svga.monitor = &monitor;
    dev.gr[0xb0]     = 0x01;
    mmio_le(0x2014, 0x0010306f, 4);
    mmio_le(0x2018, 0x00104332, 4);
    mmio_le(0x201c, 0x0010b000, 4);
    mmio_le(0x2020, 0x0280, 2);
    mmio_le(0x2028, 0x1000, 2);
    CHECK(!dev.svga.overlay.ena); /* no vertical step yet */
    mmio_le(0x202a, 0x0fde, 2);
    CHECK(dev.svga.overlay.ena);
    CHECK(dev.svga.overlay.x == 48 && dev.svga.overlay.cur_xsize == 320);
    CHECK(dev.svga.overlay.y == 67 && dev.svga.overlay.cur_ysize == 240);
    CHECK(dev.svga.overlay.addr == 0x10b000 && dev.svga.overlay.pitch == 640);
    CHECK(dev.gr[0xc0] == 0x10 && dev.gr[0xc1] == 0x00);
    CHECK(dev.gr[0xc2] == 0x0f && dev.gr[0xc3] == 0xde);
    mmio_le(0x201c, 0x000e5800, 4);
    CHECK(dev.svga.overlay.addr == 0x0e5800);

    /* Offsets the driver was not seen to use for this stay unhandled. */
    CHECK(!neomagic_overlay_mmio_write(&dev, 0x2017, 0));
    CHECK(!neomagic_overlay_mmio_write(&dev, 0x2024, 0x15));
    CHECK(!neomagic_overlay_mmio_write(&dev, 0x2044, 0xd7));
}

int
main(void)
{
    test_posting();
    test_turnaround();
    test_scanout();
    test_panel_retrace();
    test_nm2200();
    test_nm2200_overlay_mmio();
    return 0;
}
