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

/* The stream, scanout and retrace model is the NM2093's (380D measurements). The
   NM2160 has its own, below; the NM2200 keeps the earlier posted-write model and
   the CRTC status until its laptop is measured. Without a frame both show the CRTC status. */
static void
test_other_chips(void)
{
    static const int models[] = { NEOMAGIC_NM2160, NEOMAGIC_NM2200 };

    for (unsigned i = 0; i < sizeof(models) / sizeof(models[0]); i++) {
        int pw, ph, sw, sh;

        setup(640, 3);
        dev.model = models[i];
        neomagic_vram_read_timing(&dev.svga, 0, 4, 1);
        CHECK(!dev.read_done);
        dev.panel_retrace_end = now + 1000; /* as if a retrace pulse were running */
        CHECK(neomagic_status(&dev, 0x31) == 0x31 && neomagic_status(&dev, 0x39) == 0x39);
        dev.panel_scaling = 1;
        dev.svga.vdisp    = 480;
        dev.panel_id      = 3;
        dev.gr[0x30]      = 0xc2;
        CHECK(neomagic_overlay_stretch(&dev.svga, &pw, &ph, &sw, &sh) == (models[i] == NEOMAGIC_NM2160));
    }
}

/* The 380XD's panel runs at 80.81 Hz in every mode; without the LCD the CRTC timings count. */
static void
test_lcd_frame_rate(void)
{
    static const int modes[][3] = { { 1056, 628, 0 }, { 800, 525, 0 }, { 800, 449, 0 }, { 400, 449, 8 } };

    for (unsigned i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        for (int lcd = 0; lcd < 2; lcd++) {
            setup(640, 1);
            dev.model               = NEOMAGIC_NM2160;
            dev.panel_id            = 3;
            dev.gr[0x20]            = lcd ? 2 : 1;
            dev.gr[0x98]            = 0xc1;
            dev.gr[0x9c]            = 0x09;
            dev.svga.miscout        = 0;
            dev.svga.seqregs[1]     = modes[i][2];
            dev.svga.char_width     = 8;
            dev.svga.htotal         = modes[i][0] / 8;
            dev.svga.vtotal         = modes[i][1];
            const double dots  = (double) modes[i][0] * modes[i][1] * (modes[i][2] ? 2 : 1);
            const double frame = neomagic_vclk(&dev, &dev.svga) / dots;
            CHECK(lcd ? (frame > 80.80 && frame < 80.82) : (frame > 47.24e6 / dots && frame < 47.26e6 / dots));
        }
    }
    dev.gr[0x20] = 2;
    dev.model    = NEOMAGIC_NM2200;
    CHECK(neomagic_lcd_frame_hz(&dev) == 0.0);
}

/* ThinkPad 380XD: 233.33 MHz, 30 ns PCI clock. */
static void
setup_2160(int width, int lines, int format)
{
    pci_timing = 7;
    cpuclock   = 233333333;
    setup(width, format);
    dev.model               = NEOMAGIC_NM2160;
    dev.panel_id            = 3;
    dev.vram_size           = 0x200000;
    dev.gr[0x10]            = 0x30;
    dev.svga.packed_chain4  = 1;
    dev.svga.dispend        = lines;
    dev.svga.char_width     = 8;
    neomagic_2160_update_timing(&dev, &dev.svga, 0);
    now               = 100000000;
    dev.frame_retrace = now;
}

/* Put the present moment at a line of the frame, counted from the start of blanking. */
static void
at_line(double line)
{
    if (line < 0.8)
        line += dev.frame_lines;
    dev.frame_retrace    = now - (uint64_t) ((line - 0.8) * dev.frame_line_cycles + 0.5);
    dev.frame_region_end = 0;
}

static int
near(double value, double expected, double tolerance)
{
    return fabs(value - expected) <= expected * tolerance;
}

/* The display's share of the memory time, fitted to drawing in five modes [M: 380XD]. */
static void
test_2160_frame(void)
{
    static const struct {
        int    width, lines, format;
        double rate;
        int    first, last;
    } modes[] = {
        { 640, 480, 1, 0.641, 84, 564 }, { 800, 600, 1, 0.615, 28, 628 }, { 640, 480, 3, 0.537, 84, 564 },
        { 800, 600, 3, 0.484, 28, 628 }, { 800, 600, 4, 0.353, 28, 628 }, { 640, 400, 0, 0.694, 128, 528 }
    };

    for (unsigned i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        double end;

        setup_2160(modes[i].width, modes[i].lines, modes[i].format);
        CHECK(near(dev.frame_line_cycles * 628, 2887478, 0.001));
        CHECK(near(dev.frame_rate[NM_FRAME_PICTURE], modes[i].rate, 0.01));
        CHECK(near(dev.frame_rate[NM_FRAME_BORDER], 0.746, 0.001) && dev.frame_rate[NM_FRAME_BLANK] == 1.0);
        CHECK(neomagic_2160_region(&dev, 27.9, &end) == NM_FRAME_BLANK && end == 28);
        CHECK(neomagic_2160_region(&dev, modes[i].first, &end) == NM_FRAME_PICTURE && end == modes[i].last);
        if (modes[i].first > 28)
            CHECK(neomagic_2160_region(&dev, 28, &end) == NM_FRAME_BORDER && end == modes[i].first);
        if (modes[i].last < 628)
            CHECK(neomagic_2160_region(&dev, modes[i].last, &end) == NM_FRAME_BORDER && end == 628);

        /* Four lines of retrace, and display enable in the picture rows only. */
        at_line(0.5);
        CHECK(neomagic_status(&dev, 0x38) == 0x31);
        at_line(1.0);
        CHECK(neomagic_status(&dev, 0x30) == 0x39);
        at_line(5.0);
        CHECK(neomagic_status(&dev, 0x38) == 0x31);
        at_line(modes[i].first + 10.1);
        CHECK(neomagic_status(&dev, 0x39) == 0x30);
        at_line(modes[i].first + 10.9);
        CHECK(neomagic_status(&dev, 0x30) == 0x31);
    }

    /* The overlay's rows. */
    double end;
    setup_2160(800, 600, 3);
    dev.svga.overlay.ena       = 1;
    dev.svga.overlay.y         = 100;
    dev.svga.overlay.cur_ysize = 240;
    CHECK(neomagic_2160_region(&dev, 50, &end) == NM_FRAME_PICTURE && end == 128);
    CHECK(neomagic_2160_region(&dev, 128, &end) == NM_FRAME_OVERLAY && end == 368);
    CHECK(neomagic_2160_region(&dev, 368, &end) == NM_FRAME_PICTURE && end == 628);
}

static double
draw(int kind, uint32_t rop, uint32_t dst, uint32_t src, uint32_t bytes, uint32_t height, double line)
{
    at_line(line);
    return (double) (neomagic_2160_blt_end(&dev, kind, rop, dst, 1600, src, 1600, bytes, height) - now);
}

/* Drawing times in the picture rows of 800x600, 16 bpp, in CPU clocks [M: 380XD]. */
static void
test_2160_drawing(void)
{
    setup_2160(800, 600, 3);
    const double copy = draw(NM_WORK_COPY, 0xc, 0, 0x100000, 128, 64, 100);

    CHECK(near(draw(NM_WORK_FILL, 0xc, 0, 0, 128, 64, 100), 13500, 0.06));
    CHECK(near(copy, 30600, 0.05));
    CHECK(near(draw(NM_WORK_COPY, 0xc, 2, 0x100000, 128, 64, 100), 40500, 0.06));
    CHECK(near(draw(NM_WORK_COPY, 0xc, 8, 0x100000, 128, 64, 100), 40400, 0.06));
    CHECK(draw(NM_WORK_COPY, 0xc, 32, 0x100000, 128, 64, 100) == copy);
    CHECK(near(draw(NM_WORK_FILL, 0xa, 0, 0, 128, 64, 100), 25200, 0.06));
    CHECK(near(draw(NM_WORK_COPY, 0x6, 0, 0x100000, 128, 64, 100), 40300, 0.06));
    CHECK(near(draw(NM_WORK_MONO_16, 0xc, 0, 0, 128, 64, 100), 22400, 0.06));
    /* A letter of Windows 98 text, and one row as wide as the screen: no source rows to fetch. */
    CHECK(near(draw(NM_WORK_HOST_MONO_16, 0xc, 0, 0, 10, 7, 100), 860, 0.1));
    CHECK(near(draw(NM_WORK_HOST_MONO_16, 0xc, 0, 0, 1280, 1, 100), 2500, 0.06));
    CHECK(draw(NM_WORK_COPY, 0xa, 0, 0x100000, 128, 64, 100) == draw(NM_WORK_FILL, 0xa, 0, 0, 128, 64, 100));
    CHECK(near(draw(NM_WORK_FILL, 0xc, 0, 0, 2, 1, 100), 530, 0.1));
    /* About twice as fast in blanking; a screen-high copy crosses it once. */
    CHECK(near(draw(NM_WORK_COPY, 0xc, 0, 0x100000, 128, 64, 5) * 2, copy, 0.05));
    CHECK(near(draw(NM_WORK_COPY, 0xc, 0, 0x100000, 1280, 400, 100), 1880000, 0.03));
    CHECK(near(draw(NM_WORK_COPY, 0xc, 0, 0x100000, 1280, 400, 300), 1743839, 0.03));
}

static int
store_2160(uint32_t addr, unsigned int width)
{
    const int wait = neomagic_2160_store_wait(&dev, addr, width);

    now += wait;
    return wait;
}

static double
stream_2160(int step, unsigned int width, uint32_t offset)
{
    const uint64_t start = now;

    for (int i = 0; i < 512; i++)
        store_2160(offset + i * step, width);
    return (double) (now - start) / 512;
}

/* Accesses by the processor: clocks each in a long run [M: 380XD]. */
static void
test_2160_accesses(void)
{
    setup_2160(800, 600, 3);
    at_line(5);
    CHECK(near(stream_2160(4, 4, 0), 10.7, 0.03));
    CHECK(near(stream_2160(2, 2, 0), 17.5, 0.05));
    CHECK(near(stream_2160(1, 1, 0), 22.7, 0.05));
    CHECK(near(stream_2160(64, 4, 0), 27.9, 0.03));
    CHECK(near(stream_2160(4, 4, 1), 55.9, 0.03));
    at_line(100);
    CHECK(near(stream_2160(4, 4, 0), 16.5, 0.06));
    CHECK(near(stream_2160(64, 4, 0), 35.2, 0.06));
    CHECK(near(stream_2160(4, 4, 2), 69.3, 0.03));

    /* Two stores are free; the third waits for the first. */
    memset(dev.write_done, 0, sizeof(dev.write_done));
    CHECK(store_2160(0, 4) == 0 && store_2160(64, 4) == 0);
    CHECK(store_2160(128, 4) > 0);
    /* A load waits for all of them, then for the display. */
    const int pending = (int) (dev.write_done[1] - now);
    CHECK(near(neomagic_2160_load_wait(&dev, 0, 4), pending + 42 + 110 + 40, 0.03));
    CHECK(!neomagic_2160_drain(&dev));
    CHECK(near(neomagic_2160_load_wait(&dev, 0, 1), 110 + 40, 0.03));
    CHECK(near(neomagic_2160_load_wait(&dev, 2, 4), 2 * (110 + 40), 0.03));
    at_line(5);
    CHECK(near(neomagic_2160_load_wait(&dev, 0, 4), 110, 0.03));
    now += 1000;
    CHECK(near(neomagic_2160_load_wait(&dev, 0, 4), 110 + 55, 0.03));

    /* Mode 13h does not burst, whatever GR10 says. */
    setup_2160(640, 400, 0);
    dev.svga.chain4 = 1;
    at_line(300);
    CHECK(near(stream_2160(4, 4, 0), 22.1, 0.06));
    /* Planar: each byte is a dword of memory. */
    dev.svga.chain4 = dev.svga.fast = 0;
    CHECK(near(stream_2160(4, 4, 0), 57.5, 0.04));
    CHECK(near(stream_2160(1, 1, 0), 23.4, 0.04));
}

int
main(void)
{
    test_lcd_frame_rate();
    test_posting();
    test_turnaround();
    test_scanout();
    test_panel_retrace();
    test_other_chips();
    test_2160_frame();
    test_2160_drawing();
    test_2160_accesses();
    return 0;
}
