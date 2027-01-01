/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Acceleration, Bus Master, cursor and overlay verification for
 *          NeoMagic NM2200 (MagicMedia 256AV) vs NM2093.
 *
 * Authors: Dizzy O'Malley-Morrison <dizzy@domad.science>
 *
 *          Copyright 2026 Dizzy O'Malley-Morrison.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int acpi_external_resume;

#include "../../src/video/vid_neomagic.c"
#include <86box/machine.h>
#include <86box/pit.h>

static int checks;
#define CHECK(expr)                                                         \
    do {                                                                    \
        checks++;                                                           \
        if (!(expr)) {                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            exit(1);                                                        \
        }                                                                   \
    } while (0)

/* Global emulator state referenced by vid_neomagic.c and vid_svga.c. */
uint64_t       tsc;
uint64_t       TIMER_USEC = 1ULL << 32;
uint128_t      timer_cb_ts;
int            timer_cb_active;
unsigned int   cpu_bus_timestamp_users;
double         cpuclock   = 133333333.0;
double         pci_timing = 4.0;
cpu_state_t    cpu_state;
vga_window_t   vga_window;
monitor_t     *video_monitor_pending;
uint8_t        edatlookup[4][4];
dbcs_font_t   *fontdatksc5601;
dbcs_font_t   *fontdatksc5601_user;
uint32_t      *video_16to32;
uint32_t       video_timing_generation;
int            enable_overscan;
int            vga_on;
int            gfxcard[GFXCARD_MAX];
int            video_fullscreen_scale;
video_timing_t video_timing_default = { 0 };
uint8_t        fontdat[2048][8];
uint8_t        fontdatm[2048][16];
uint8_t        fontdatw[512][32];
uint8_t        fontdat8x12[256][16];
uint8_t        fontdat12x18[256][36];
uint8_t        fontdatksc5601_b[1];
int            cga_palette;
int            is_pentium;
int            vid_apis[2][2];
int            monitors_idx;
int            disable_doubling;
int            suppress_overscan;
int            ibm8514_active;
int            xga_active;
int            machine;
double         isa_timing = 4.0;
uint64_t       VGACONST1;
uint64_t       VGACONST2;
uint32_t      *video_15to32;
uint32_t      *video_6to8;
monitor_t     *video_primary_monitor;
const machine_t machines[1] = { { 0 } };

static uint32_t mock_15to32_buf[32768];
static uint32_t mock_16to32_buf[65536];
static uint8_t  mock_sysram[0x40000];
static monitor_t mock_monitor;
static bitmap_t  mock_bitmap;
static uint32_t *mock_fb;
static uint64_t  mock_bus_ts;
static uint8_t   mock_i2c_obj;
static uint8_t   mock_ddc_obj;
static uint8_t   mock_ini_obj;
static uint8_t   mock_ini_sec_obj;
static int       mock_reject_logs;

/* -------- Minimal emulator stubs -------- */
void pclog_ex(const char *fmt, va_list ap) { (void) fmt; (void) ap; }
void pclog(const char *fmt, ...)
{
    if (fmt && strstr(fmt, "unsupported blit"))
        mock_reject_logs++;
}
void fatal(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    exit(2);
}

uint64_t cpu_bus_timestamp(void) { return mock_bus_ts; }
void sub_cycles(int c) { cycles -= c; }

void dma_bm_read(uint32_t PhysAddress, uint8_t *DataRead, uint32_t TotalSize, int TransferSize)
{
    (void) TransferSize;
    if (PhysAddress >= 0x100000u && PhysAddress - 0x100000u + TotalSize <= sizeof(mock_sysram))
        memcpy(DataRead, mock_sysram + (PhysAddress - 0x100000u), TotalSize);
    else
        memset(DataRead, 0, TotalSize);
}

void timer_add(pc_timer_t *timer, void (*callback)(void *priv), void *priv, int start_timer)
{
    memset(timer, 0, sizeof(*timer));
    timer->callback = callback;
    timer->priv     = priv;
    if (start_timer)
        timer->flags |= TIMER_ENABLED;
}
void timer_disable(pc_timer_t *timer) { timer->flags &= ~TIMER_ENABLED; }
void timer_enable(pc_timer_t *timer) { timer->flags |= TIMER_ENABLED; }

void io_sethandler(uint16_t b, uint16_t s, uint8_t (*ib)(uint16_t, void *), uint16_t (*iw)(uint16_t, void *),
                   uint32_t (*il)(uint16_t, void *), void (*ob)(uint16_t, uint8_t, void *),
                   void (*ow)(uint16_t, uint16_t, void *), void (*ol)(uint16_t, uint32_t, void *), void *p)
{ (void) b; (void) s; (void) ib; (void) iw; (void) il; (void) ob; (void) ow; (void) ol; (void) p; }
void io_removehandler(uint16_t b, uint16_t s, uint8_t (*ib)(uint16_t, void *), uint16_t (*iw)(uint16_t, void *),
                      uint32_t (*il)(uint16_t, void *), void (*ob)(uint16_t, uint8_t, void *),
                      void (*ow)(uint16_t, uint16_t, void *), void (*ol)(uint16_t, uint32_t, void *), void *p)
{ (void) b; (void) s; (void) ib; (void) iw; (void) il; (void) ob; (void) ow; (void) ol; (void) p; }

void mem_mapping_add(mem_mapping_t *map, uint32_t base, uint32_t size,
                     uint8_t (*rb)(uint32_t, void *), uint16_t (*rw)(uint32_t, void *), uint32_t (*rl)(uint32_t, void *),
                     void (*wb)(uint32_t, uint8_t, void *), void (*ww)(uint32_t, uint16_t, void *), void (*wl)(uint32_t, uint32_t, void *),
                     uint8_t *exec, uint32_t flags, void *priv)
{
    memset(map, 0, sizeof(*map));
    map->base = base; map->size = size;
    map->read_b = rb; map->read_w = rw; map->read_l = rl;
    map->write_b = wb; map->write_w = ww; map->write_l = wl;
    map->exec = exec; map->flags = flags; map->priv = priv;
}
void mem_mapping_set_handler(mem_mapping_t *map,
                             uint8_t (*rb)(uint32_t, void *), uint16_t (*rw)(uint32_t, void *), uint32_t (*rl)(uint32_t, void *),
                             void (*wb)(uint32_t, uint8_t, void *), void (*ww)(uint32_t, uint16_t, void *), void (*wl)(uint32_t, uint32_t, void *))
{
    map->read_b = rb; map->read_w = rw; map->read_l = rl;
    map->write_b = wb; map->write_w = ww; map->write_l = wl;
}
void mem_mapping_set_addr(mem_mapping_t *map, uint32_t base, uint32_t size) { map->base = base; map->size = size; map->enable = 1; }
void mem_mapping_enable(mem_mapping_t *map) { map->enable = 1; }
void mem_mapping_disable(mem_mapping_t *map) { map->enable = 0; }
void mem_debug_add(uint8_t (*rb)(uint32_t, void *), void (*wb)(uint32_t, uint8_t, void *), uint8_t *(*dp)(uint32_t, int, void *))
{ (void) rb; (void) wb; (void) dp; }

void pci_add_card(uint8_t add_type, uint8_t (*r)(int, int, int, void *), void (*w)(int, int, int, uint8_t, void *), void *p, uint8_t *slot)
{ (void) add_type; (void) r; (void) w; (void) p; if (slot) *slot = 3; }

int rom_present(const char *fn) { (void) fn; return 0; }
int rom_init(rom_t *rom, const char *fn, uint32_t addr, int size, int mask, int off, uint32_t flags)
{ (void) rom; (void) fn; (void) addr; (void) size; (void) mask; (void) off; (void) flags; return 0; }

void *i2c_gpio_init(char *n) { (void) n; return &mock_i2c_obj; }
void i2c_gpio_close(void *d) { (void) d; }
void i2c_gpio_set(void *d, uint8_t scl, uint8_t sda) { (void) d; (void) scl; (void) sda; }
uint8_t i2c_gpio_get_scl(void *d) { (void) d; return 1; }
uint8_t i2c_gpio_get_sda(void *d) { (void) d; return 1; }
void *i2c_gpio_get_bus(void *d) { (void) d; return &mock_i2c_obj; }
void *ddc_init(void *b) { (void) b; return &mock_ddc_obj; }
void ddc_close(void *d) { (void) d; }

void device_set_context(device_context_t *ctx, const device_t *dev, int inst)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->dev = dev; ctx->instance = inst;
    snprintf(ctx->name, sizeof(ctx->name), "%s", dev ? dev->internal_name : "");
}
int device_get_instance(void) { return 1; }
void *device_get_priv(const device_t *d) { (void) d; return NULL; }
void *device_get_priv_inst(const device_t *d, int i) { (void) d; (void) i; return NULL; }
const char *device_get_config_bios(const char *n) { (void) n; return "380d"; }
const char *device_get_bios_file(const device_t *d, const char *n, unsigned int f) { (void) d; (void) n; (void) f; return "380d.rom"; }
int device_get_config_int(const char *n) { return (n && !strcmp(n, "panel")) ? 4 : 0; }
void device_set_config_string(const char *n, const char *v) { (void) n; (void) v; }

ini_t config_get_ini(void) { return &mock_ini_obj; }
ini_section_t ini_find_section(ini_t i, const char *n) { (void) i; (void) n; return &mock_ini_sec_obj; }
ini_section_t ini_find_or_create_section(ini_t i, const char *n) { (void) i; (void) n; return &mock_ini_sec_obj; }
char *ini_section_get_string(ini_section_t s, const char *n, char *def) { (void) s; (void) n; return def; }
void ini_section_set_int(ini_section_t s, const char *n, int v) { (void) s; (void) n; (void) v; }

void video_inform_card(video_timing_t *c, const video_timings_t *t, int type, monitor_t *m)
{ (void) type; (void) m; c->write_b = t->write_b; c->write_w = t->write_w; c->write_l = t->write_l; c->read_b = t->read_b; c->read_w = t->read_w; c->read_l = t->read_l; }
void video_wait_for_buffer_monitor(monitor_t *m) { (void) m; }
void video_wait_for_blit_monitor(monitor_t *m) { (void) m; }
void video_blit_memtoscreen_monitor(int x, int y, int w, int h, monitor_t *m) { (void) x; (void) y; (void) w; (void) h; (void) m; }
void video_blit_memtoscreen_8_monitor(int x, int y, int w, int h, monitor_t *m) { (void) x; (void) y; (void) w; (void) h; (void) m; }
void video_lightpen_check_trigger_strobe(int x, int y, int v, int f, double d, monitor_t *m) { (void) x; (void) y; (void) v; (void) f; (void) d; (void) m; }
void video_lightpen_hsync(monitor_t *m) { (void) m; }
void video_lightpen_vsync(monitor_t *m) { (void) m; }
uint8_t video_force_resize_get_monitor(monitor_t *m) { (void) m; return 0; }
void video_force_resize_set_monitor(uint8_t v, monitor_t *m) { (void) v; (void) m; }
void set_screen_size_monitor(int w, int h, monitor_t *m) { (void) w; (void) h; (void) m; }
void video_update_timing_monitor(monitor_t *m) { (void) m; }
bitmap_t *create_bitmap(int w, int h)
{
    bitmap_t *b = calloc(1, sizeof(*b));
    CHECK(b);
    b->w = w; b->h = h;
    b->dat = calloc((size_t) w * h, sizeof(uint32_t));
    CHECK(b->dat);
    for (int y = 0; y < h; y++)
        b->line[y] = b->dat + (size_t) w * y;
    return b;
}
void destroy_bitmap(bitmap_t *b) { if (b) { free(b->dat); free(b); } }
void video_reset_close(void) {}
void cga_palette_recalc(void) {}
void video_load_font(char *f, int m, int o) { (void) f; (void) m; (void) o; }
void video_timing_update(video_timing_t *t) { t->generation = video_timing_generation; }
int machine_has_bus(int m, uintptr_t f) { (void) m; (void) f; return 0; }
void ibm8514_set_poll(svga_t *s) { (void) s; }
void ibm8514_recalctimings(svga_t *s) { (void) s; }
void ibm8514_output_recalctimings(svga_t *s) { (void) s; }
void ibm8514_redraw(svga_t *s) { (void) s; }
void xga_set_poll(svga_t *s) { (void) s; }
void xga_recalctimings(svga_t *s) { (void) s; }
uint8_t xga_read_test(uint32_t a, void *p) { (void) a; (void) p; return 0xff; }
void xga_write_test(uint32_t a, uint8_t v, void *p) { (void) a; (void) v; (void) p; }
void bt481_render_24bpp_lowres(svga_t *s) { (void) s; }
void bt481_render_24bpp_highres(svga_t *s) { (void) s; }

/* -------- Helpers -------- */
static void
init_lut_and_monitor(void)
{
    for (uint32_t c = 0; c < 32768; c++) {
        uint32_t r = ((c >> 10) & 31) << 3;
        uint32_t g = ((c >> 5) & 31) << 3;
        uint32_t b = (c & 31) << 3;
        mock_15to32_buf[c] = (r << 16) | (g << 8) | b;
    }
    for (uint32_t c = 0; c < 65536; c++) {
        uint32_t r = ((c >> 11) & 31) << 3;
        uint32_t g = ((c >> 5) & 63) << 2;
        uint32_t b = (c & 31) << 3;
        mock_16to32_buf[c] = (r << 16) | (g << 8) | b;
    }
    video_15to32 = mock_15to32_buf;
    video_16to32 = mock_16to32_buf;
    if (!mock_fb) {
        mock_fb = calloc(1280u * 1024u, sizeof(uint32_t));
        CHECK(mock_fb);
        mock_bitmap.w   = 1280;
        mock_bitmap.h   = 1024;
        mock_bitmap.dat = mock_fb;
        for (int y = 0; y < 1024; y++)
            mock_bitmap.line[y] = mock_fb + (size_t) 1280 * y;
    }
    mock_monitor.target_buffer       = &mock_bitmap;
    mock_monitor.mon_changeframecount = 1;
    video_monitor_pending            = &mock_monitor;
}

static neomagic_t *
create_nm2200(void)
{
    neomagic_t *dev = neomagic_init(&neomagic_nm2200_onboard_device);
    CHECK(dev);
    dev->svga.monitor = &mock_monitor;
    neomagic_pci_write(0, 0x04, 1, 0x07, dev);
    neomagic_pci_write(0, 0x17, 1, 0x49, dev); /* BAR1 = 0x49000000 */
    neomagic_out(0x3ce, 0x09, dev);
    neomagic_out(0x3cf, 0x26, dev);
    neomagic_out(0x3ce, 0x11, dev);
    neomagic_out(0x3cf, 0xc0, dev);
    memset(dev->svga.vram, 0, dev->vram_size);
    mock_bus_ts      = 1000000;
    mock_reject_logs = 0;
    return dev;
}

static void
mw32(neomagic_t *dev, uint32_t off, uint32_t val)
{
    neomagic_mmio_writel(dev->mmio_base + off, val, dev);
}

static void
mw16(neomagic_t *dev, uint32_t off, uint16_t val)
{
    neomagic_mmio_writew(dev->mmio_base + off, val, dev);
}

static uint32_t
mr32(neomagic_t *dev, uint32_t off)
{
    return neomagic_mmio_readl(dev->mmio_base + off, dev);
}

static void
idle_advance(void)
{
    mock_bus_ts += 1000000000ULL;
}

static uint32_t
get_px(const neomagic_t *dev, uint32_t off, uint32_t bytes)
{
    return neomagic_read_px(dev->svga.vram, off, bytes);
}

static void
set_px(neomagic_t *dev, uint32_t off, uint32_t bytes, uint32_t val)
{
    neomagic_write_px(dev->svga.vram, off, bytes, val);
}

static void
gr_wr(neomagic_t *dev, uint8_t idx, uint8_t val)
{
    neomagic_out(0x3ce, idx, dev);
    neomagic_out(0x3cf, val, dev);
}

/* -------- Group 1: Trigger & Mode Decode -------- */
static void
test_trigger_and_decode(void)
{
    neomagic_t *dev = create_nm2200();

    /* Bit 29 = 1: trigger on dst (0x2c), NOT extent (0x30). */
    mw32(dev, 0x00, 0x21000000u);
    mw32(dev, 0x04, 0x600c0008u);
    mw32(dev, 0x0c, 0xaau);
    mw32(dev, 0x14, 64u << 16);
    mw32(dev, 0x30, (2u << 16) | 4u);
    CHECK(dev->svga.vram[0x100] == 0x00);
    mw32(dev, 0x2c, 0x100u);
    CHECK(dev->svga.vram[0x100] == 0xaa && dev->svga.vram[0x143] == 0xaa);
    CHECK(dev->svga.vram[0x104] == 0x00);
    idle_advance();

    /* Bit 29 = 0: trigger on extent (0x30), NOT dst (0x2c). */
    mw32(dev, 0x00, 0x01000000u);
    mw32(dev, 0x0c, 0x55u);
    mw32(dev, 0x2c, 0x200u);
    CHECK(dev->svga.vram[0x200] == 0x00);
    mw32(dev, 0x30, (1u << 16) | 3u);
    CHECK(dev->svga.vram[0x200] == 0x55 && dev->svga.vram[0x202] == 0x55);
    CHECK(dev->svga.vram[0x203] == 0x00);
    idle_advance();

    /* NMGCDD5 NOP flush 0x000a0000 succeeds silently. */
    uint32_t rej_before = dev->blt_rejects;
    mw32(dev, 0x00, 0x21000000u);
    mw32(dev, 0x04, 0x000a0000u);
    mw32(dev, 0x2c, 0x300u);
    CHECK(dev->blt_rejects == rej_before);
    CHECK(dev->svga.vram[0x300] == 0x00);

    /* bytes = 0 fails closed. */
    mw32(dev, 0x00, 0x20000000u);
    mw32(dev, 0x04, 0x600c0008u);
    mw32(dev, 0x2c, 0x300u);
    CHECK(dev->blt_rejects == rej_before + 1);
    CHECK(dev->svga.vram[0x300] == 0x00);

    /* Unknown control bit (bit 28 set) fails closed. */
    mw32(dev, 0x00, 0x21000000u);
    mw32(dev, 0x04, 0x700c0008u);
    mw32(dev, 0x2c, 0x300u);
    CHECK(dev->blt_rejects == rej_before + 2);

    /* bm_host without sysmem fails closed. */
    mw32(dev, 0x04, 0x680c0080u);
    mw32(dev, 0x2c, 0x300u);
    CHECK(dev->blt_rejects == rej_before + 3);

    neomagic_close(dev);
}

/* -------- Group 2: Solid Fill, 16-ROP Truth Table & Dest-Only -------- */
static void
test_solid_fill_and_rops(void)
{
    neomagic_t *dev = create_nm2200();
    const uint32_t widths[3] = { 5, 7, 13 };
    const uint32_t pitches[3] = { 17, 23, 47 }; /* odd independent byte pitches */
    const uint32_t fgs[3] = { 0x5au, 0x3c9au, 0x123456u };
    const uint32_t bgs[3] = { 0xa3u, 0x55aau, 0xa1b2c3u };

    for (uint32_t bytes = 1; bytes <= 3; bytes++) {
        uint32_t mask = (bytes == 1) ? 0xffu : (bytes == 2) ? 0xffffu : 0xffffffu;
        uint32_t w = widths[bytes - 1];
        uint32_t pitch = pitches[bytes - 1];
        uint32_t fg = fgs[bytes - 1];
        uint32_t bg = bgs[bytes - 1];

        for (uint32_t rop = 0; rop < 16; rop++) {
            uint32_t dst = 0x1000u + bytes * 0x1000u;
            memset(dev->svga.vram + dst, 0x77, pitch * 4);
            for (uint32_t r = 0; r < 3; r++)
                for (uint32_t c = 0; c < w; c++)
                    set_px(dev, dst + r * pitch + c * bytes, bytes, bg);

            mw32(dev, 0x00, 0x20000000u | (bytes << 24));
            mw32(dev, 0x04, 0x60000008u | (rop << 16));
            mw32(dev, 0x0c, fg);
            mw32(dev, 0x14, pitch << 16);
            mw32(dev, 0x30, (3u << 16) | w);
            mw32(dev, 0x2c, dst);
            idle_advance();

            uint32_t expect = neomagic_rop(rop, fg, bg) & mask;
            for (uint32_t r = 0; r < 3; r++) {
                for (uint32_t c = 0; c < w; c++)
                    CHECK(get_px(dev, dst + r * pitch + c * bytes, bytes) == expect);
                if (w * bytes < pitch)
                    CHECK(dev->svga.vram[dst + r * pitch + w * bytes] == 0x77);
            }
        }

        /* Dest-only fills (0x60000000 with source-independent ROPs 0, 5, 0xa, 0xf). */
        const uint32_t dest_rops[4] = { 0x0u, 0x5u, 0xau, 0xfu };
        for (int i = 0; i < 4; i++) {
            uint32_t dst = 0x10000u;
            uint32_t rop = dest_rops[i];
            set_px(dev, dst, bytes, bg);
            set_px(dev, dst + bytes, bytes, bg);
            mw32(dev, 0x00, 0x20000000u | (bytes << 24));
            mw32(dev, 0x04, 0x60000000u | (rop << 16));
            mw32(dev, 0x14, pitch << 16);
            mw32(dev, 0x24, 0x280000u); /* ignored since ROP does not use src */
            mw32(dev, 0x30, (1u << 16) | 2u);
            mw32(dev, 0x2c, dst);
            idle_advance();
            uint32_t expect = neomagic_rop(rop, 0, bg) & mask;
            CHECK(get_px(dev, dst, bytes) == expect);
            CHECK(get_px(dev, dst + bytes, bytes) == expect);
        }
    }
    CHECK(dev->blt_rejects == 0);
    neomagic_close(dev);
}

/* -------- Group 3: Linear Copy, Direction, 24bpp +2 Quirk & Overlap -------- */
static void
test_copy_and_overlap(void)
{
    neomagic_t *dev = create_nm2200();

    for (uint32_t bytes = 1; bytes <= 3; bytes++) {
        uint32_t src = 0x20000u;
        uint32_t dst = 0x30000u;
        uint32_t sp = 31u, dp = 43u;
        uint32_t w = 5u, h = 4u;
        for (uint32_t r = 0; r < h; r++)
            for (uint32_t c = 0; c < w; c++)
                set_px(dev, src + r * sp + c * bytes, bytes, (bytes * 0x10000u) + r * 0x100u + c + 1u);

        /* Forward copy with independent pitches. */
        mw32(dev, 0x00, 0x20000000u | (bytes << 24));
        mw32(dev, 0x04, 0x600c0000u);
        mw32(dev, 0x14, (dp << 16) | sp);
        mw32(dev, 0x24, src);
        mw32(dev, 0x30, (h << 16) | w);
        mw32(dev, 0x2c, dst);
        idle_advance();
        for (uint32_t r = 0; r < h; r++)
            for (uint32_t c = 0; c < w; c++)
                CHECK(get_px(dev, dst + r * dp + c * bytes, bytes) ==
                      get_px(dev, src + r * sp + c * bytes, bytes));

        /* Overlapping scroll down + right (reverse X+Y; 24bpp uses +2 last-byte quirk). */
        uint32_t ov = 0x40000u, ov_pitch = 32u;
        uint32_t ref[4][5];
        for (uint32_t r = 0; r < h; r++)
            for (uint32_t c = 0; c < w; c++) {
                uint32_t v = (0x330000u + r * 0x100u + c * 7u + bytes) & ((bytes == 1) ? 0xffu : (bytes == 2) ? 0xffffu : 0xffffffu);
                ref[r][c] = v;
                set_px(dev, ov + r * ov_pitch + c * bytes, bytes, v);
            }
        uint32_t s_end = ov + (h - 1) * ov_pitch + (w - 1) * bytes + (bytes == 3 ? 2u : 0u);
        uint32_t d_end = ov + 1 * ov_pitch + (1 + w - 1) * bytes + (bytes == 3 ? 2u : 0u);
        /* Wait: copy to (row+1, col+1) with same pitch! */
        d_end = ov + h * ov_pitch + w * bytes + (bytes == 3 ? 2u : 0u);
        mw32(dev, 0x04, 0x600c0013u);
        mw32(dev, 0x14, (ov_pitch << 16) | ov_pitch);
        mw32(dev, 0x24, s_end);
        mw32(dev, 0x30, (h << 16) | w);
        mw32(dev, 0x2c, d_end);
        idle_advance();
        for (uint32_t r = 0; r < h; r++)
            for (uint32_t c = 0; c < w; c++)
                CHECK(get_px(dev, ov + (r + 1) * ov_pitch + (c + 1) * bytes, bytes) == ref[r][c]);

        /* Overlapping scroll left (forward X) */
        uint32_t ov2 = 0x50000u;
        for (uint32_t c = 0; c < 6; c++)
            set_px(dev, ov2 + c * bytes, bytes, (0x80u + c * 0x11u) & ((bytes == 1) ? 0xffu : (bytes == 2) ? 0xffffu : 0xffffffu));
        uint32_t keep = get_px(dev, ov2 + bytes, bytes);
        uint32_t keep_last = get_px(dev, ov2 + 5 * bytes, bytes);
        mw32(dev, 0x04, 0x600c0000u);
        mw32(dev, 0x24, ov2 + bytes);
        mw32(dev, 0x30, (1u << 16) | 5u);
        mw32(dev, 0x2c, ov2);
        idle_advance();
        CHECK(get_px(dev, ov2, bytes) == keep);
        CHECK(get_px(dev, ov2 + 4 * bytes, bytes) == keep_last);
    }

    /* 24bpp reverse-X with address < 2 fails closed (no unsigned underflow). */
    mw32(dev, 0x00, 0x23000000u);
    mw32(dev, 0x04, 0x600c0013u);
    mw32(dev, 0x14, (32u << 16) | 32u);
    mw32(dev, 0x24, 1u);
    mw32(dev, 0x30, (1u << 16) | 1u);
    mw32(dev, 0x2c, 1u);
    CHECK(dev->blt_rejects == 1);

    /* X-only reverse (0x600c0002) and Y-only reverse (0x600c0011) at 24bpp. */
    uint32_t base = 0x60000u;
    set_px(dev, base, 3, 0x112233u);
    set_px(dev, base + 3, 3, 0x445566u);
    mw32(dev, 0x04, 0x600c0002u);
    mw32(dev, 0x14, (16u << 16) | 16u);
    mw32(dev, 0x24, base + 3 + 2);
    mw32(dev, 0x30, (1u << 16) | 2u);
    mw32(dev, 0x2c, base + 16 + 3 + 2);
    idle_advance();
    CHECK(get_px(dev, base + 16, 3) == 0x112233u);
    CHECK(get_px(dev, base + 19, 3) == 0x445566u);

    set_px(dev, base, 3, 0xaabbccu);
    set_px(dev, base + 16, 3, 0xddeeffu);
    mw32(dev, 0x04, 0x600c0011u);
    mw32(dev, 0x24, base + 16);
    mw32(dev, 0x30, (2u << 16) | 1u);
    mw32(dev, 0x2c, base + 32 + 16);
    idle_advance();
    CHECK(get_px(dev, base + 32, 3) == 0xaabbccu);
    CHECK(get_px(dev, base + 48, 3) == 0xddeeffu);

    neomagic_close(dev);
}

/* -------- Group 4: Non-Byte-Swapped 32-bit Source Color Key -------- */
static void
test_color_key(void)
{
    neomagic_t *dev = create_nm2200();
    const uint32_t keys[3] = { 0x42u, 0x1234u, 0x123456u };

    for (uint32_t bytes = 1; bytes <= 3; bytes++) {
        uint32_t key = keys[bytes - 1];
        uint32_t bg  = (bytes == 1) ? 0xeeu : (bytes == 2) ? 0x9988u : 0xabcdefu;
        uint32_t fg  = (bytes == 1) ? 0x11u : (bytes == 2) ? 0x5566u : 0x224466u;
        uint32_t src = 0x70000u, dst = 0x71000u;

        set_px(dev, src, bytes, fg);
        set_px(dev, src + bytes, bytes, key);
        set_px(dev, src + 2 * bytes, bytes, fg);
        for (int c = 0; c < 3; c++)
            set_px(dev, dst + c * bytes, bytes, bg);

        /* Missing key write fails closed. */
        dev->blt_key32_written = 0;
        mw32(dev, 0x00, 0x20000000u | (bytes << 24));
        mw32(dev, 0x04, 0x600c0004u);
        mw32(dev, 0x14, (32u << 16) | 32u);
        mw32(dev, 0x24, src);
        mw32(dev, 0x30, (1u << 16) | 3u);
        mw32(dev, 0x2c, dst);
        CHECK(get_px(dev, dst, bytes) == bg);

        /* Exact little-endian non-byte-swapped key skips middle pixel only. */
        mw32(dev, 0x08, key);
        CHECK(mr32(dev, 0x08) == key);
        mw32(dev, 0x2c, dst);
        idle_advance();
        CHECK(get_px(dev, dst, bytes) == fg);
        CHECK(get_px(dev, dst + bytes, bytes) == bg);
        CHECK(get_px(dev, dst + 2 * bytes, bytes) == fg);

        /* Reverse keyed copy (0x600c0017). */
        uint32_t dst2 = 0x72000u;
        for (int c = 0; c < 3; c++)
            set_px(dev, dst2 + c * bytes, bytes, bg);
        mw32(dev, 0x04, 0x600c0017u);
        mw32(dev, 0x24, src + 2 * bytes + (bytes == 3 ? 2u : 0u));
        mw32(dev, 0x2c, dst2 + 2 * bytes + (bytes == 3 ? 2u : 0u));
        idle_advance();
        CHECK(get_px(dev, dst2, bytes) == fg);
        CHECK(get_px(dev, dst2 + bytes, bytes) == bg);
        CHECK(get_px(dev, dst2 + 2 * bytes, bytes) == fg);
    }

    neomagic_close(dev);
}

/* -------- Group 5: 8x8 Color & Mono Pattern Fills -------- */
static void
test_patterns(void)
{
    neomagic_t *dev = create_nm2200();

    /* 24bpp color pattern with 32-byte row stride, phase_x (blt_mode[23:21]) and phase_y (ctrl[22:20]). */
    uint32_t pat24 = 0x80000u, dst24 = 0x81000u;
    for (uint32_t r = 0; r < 8; r++)
        for (uint32_t c = 0; c < 8; c++)
            set_px(dev, pat24 + r * 32u + c * 3u, 3, (r << 16) | (c << 8) | 0x5au);
    mw32(dev, 0x00, 0x23000000u | (3u << 21)); /* phase_x = 3 */
    mw32(dev, 0x04, 0x600c0020u | (2u << 20)); /* phase_y = 2 */
    mw32(dev, 0x14, 32u << 16);
    mw32(dev, 0x24, pat24);
    mw32(dev, 0x30, (4u << 16) | 6u);
    mw32(dev, 0x2c, dst24);
    idle_advance();
    for (uint32_t r = 0; r < 4; r++)
        for (uint32_t c = 0; c < 6; c++) {
            uint32_t pr = (2u + r) & 7u;
            uint32_t pc = (3u + c) & 7u;
            CHECK(get_px(dev, dst24 + r * 32u + c * 3u, 3) == ((pr << 16) | (pc << 8) | 0x5au));
        }

    /* Keyed 24bpp color pattern. */
    uint32_t dst_k = 0x82000u;
    set_px(dev, dst_k, 3, 0xfefdfcu);
    mw32(dev, 0x08, (2u << 16) | (3u << 8) | 0x5au);
    mw32(dev, 0x04, 0x600c0024u | (2u << 20));
    mw32(dev, 0x30, (1u << 16) | 2u);
    mw32(dev, 0x2c, dst_k);
    idle_advance();
    CHECK(get_px(dev, dst_k, 3) == 0xfefdfcu); /* skipped */
    CHECK(get_px(dev, dst_k + 3, 3) == ((2u << 16) | (4u << 8) | 0x5au));

    /* 16bpp transparent mono pattern. */
    uint32_t pat_m = 0x83000u, dst_m = 0x84000u;
    for (uint32_t r = 0; r < 8; r++)
        dev->svga.vram[pat_m + r] = 0xaa; /* 10101010 */
    for (uint32_t c = 0; c < 8; c++)
        set_px(dev, dst_m + c * 2, 2, 0x1111u);
    mw32(dev, 0x00, 0x22000000u);
    mw32(dev, 0x04, 0x600c0064u);
    mw32(dev, 0x0c, 0x2222u);
    mw32(dev, 0x10, 0x3333u);
    mw32(dev, 0x14, 32u << 16);
    mw32(dev, 0x24, pat_m);
    mw32(dev, 0x30, (1u << 16) | 8u);
    mw32(dev, 0x2c, dst_m);
    idle_advance();
    for (uint32_t c = 0; c < 8; c++)
        CHECK(get_px(dev, dst_m + c * 2, 2) == ((c & 1) ? 0x1111u : 0x2222u));

    /* Overlap guard fails closed. */
    uint32_t rej = dev->blt_rejects;
    mw32(dev, 0x2c, pat_m);
    CHECK(dev->blt_rejects == rej + 1);

    neomagic_close(dev);
}

/* -------- Group 6: VRAM Mono Expansion (bitoff 0..7 in blt_control[12:10]) -------- */
static void
test_vram_mono(void)
{
    neomagic_t *dev = create_nm2200();
    uint32_t src = 0x90000u;
    dev->svga.vram[src]     = 0x9c; /* 10011100 */
    dev->svga.vram[src + 1] = 0xa5; /* 10100101 */
    dev->svga.vram[src + 4] = 0x3f;
    dev->svga.vram[src + 5] = 0x80;

    for (uint32_t bytes = 1; bytes <= 3; bytes++) {
        uint32_t fg = (bytes == 1) ? 0x71u : (bytes == 2) ? 0x7172u : 0x717273u;
        uint32_t bg = (bytes == 1) ? 0x12u : (bytes == 2) ? 0x1234u : 0x123456u;
        uint32_t keep = (bytes == 1) ? 0xf9u : (bytes == 2) ? 0x9876u : 0xabcdefu;

        for (uint32_t bitoff = 0; bitoff < 8; bitoff++) {
            uint32_t dst = 0x91000u + bitoff * 0x100u;
            uint32_t w = 9u;
            for (uint32_t r = 0; r < 2; r++)
                for (uint32_t c = 0; c < w; c++)
                    set_px(dev, dst + r * 32u + c * bytes, bytes, keep);

            /* Transparent VRAM mono (0x600c0044 | bitoff<<10) */
            mw32(dev, 0x00, 0x20000000u | (bytes << 24));
            mw32(dev, 0x04, 0x600c0044u | (bitoff << 10));
            mw32(dev, 0x0c, fg);
            mw32(dev, 0x10, bg);
            mw32(dev, 0x14, (32u << 16) | 4u);
            mw32(dev, 0x24, src);
            mw32(dev, 0x30, (2u << 16) | w);
            mw32(dev, 0x2c, dst);
            idle_advance();

            for (uint32_t r = 0; r < 2; r++)
                for (uint32_t c = 0; c < w; c++) {
                    uint32_t bit = c + bitoff;
                    int set = !!(dev->svga.vram[src + r * 4u + bit / 8u] & (0x80u >> (bit & 7u)));
                    CHECK(get_px(dev, dst + r * 32u + c * bytes, bytes) == (set ? fg : keep));
                }

            /* Opaque VRAM mono (0x600c0040 | bitoff<<10) */
            mw32(dev, 0x04, 0x600c0040u | (bitoff << 10));
            mw32(dev, 0x2c, dst);
            idle_advance();
            for (uint32_t r = 0; r < 2; r++)
                for (uint32_t c = 0; c < w; c++) {
                    uint32_t bit = c + bitoff;
                    int set = !!(dev->svga.vram[src + r * 4u + bit / 8u] & (0x80u >> (bit & 7u)));
                    CHECK(get_px(dev, dst + r * 32u + c * bytes, bytes) == (set ? fg : bg));
                }
        }
    }
    CHECK(dev->blt_rejects == 0);
    neomagic_close(dev);
}

/* -------- Group 7: Host Color/Mono Transfers, Packing, Clipping & Interrupted -------- */
static void
test_host_transfers(void)
{
    neomagic_t *dev = create_nm2200();

    /* 24bpp host color with odd width = 3 (9 bytes/row -> 12-byte dword padded stream) + key. */
    uint32_t dst = 0xa0000u;
    for (int r = 0; r < 2; r++)
        for (int c = 0; c < 3; c++)
            set_px(dev, dst + r * 16 + c * 3, 3, 0xdeadbeu);
    mw32(dev, 0x00, 0x23000000u);
    mw32(dev, 0x04, 0x600c0084u);
    mw32(dev, 0x08, 0x665544u); /* key skips pixel (0,1) across dword boundary! */
    mw32(dev, 0x14, 16u << 16);
    mw32(dev, 0x24, 0u);
    mw32(dev, 0x30, (2u << 16) | 3u);
    mw32(dev, 0x2c, dst);
    CHECK(dev->transfer_active == 1);
    CHECK((neomagic_mmio_read(dev->mmio_base, dev) & 0x01) == 0x01);

    /* Row 0: [11 22 33 44] [55 66 77 88] [99 xx xx xx] */
    mw32(dev, 0x100000u, 0x44332211u);
    mw32(dev, 0x100000u, 0x88776655u);
    mw32(dev, 0x100000u, 0x00000099u);
    CHECK(dev->transfer_active == 1);
    /* Row 1: [aa bb cc dd] [ee ff 01 02] [03 yy yy yy] */
    mw32(dev, 0x100000u, 0xddccbbaau);
    mw32(dev, 0x100000u, 0x0201ffeeu);
    mw32(dev, 0x100000u, 0xffffff03u);
    CHECK(dev->transfer_active == 0);
    idle_advance();
    CHECK(get_px(dev, dst + 0, 3) == 0x332211u);
    CHECK(get_px(dev, dst + 3, 3) == 0xdeadbeu); /* keyed! */
    CHECK(get_px(dev, dst + 6, 3) == 0x998877u);
    CHECK(get_px(dev, dst + 16, 3) == 0xccbbaau);
    CHECK(get_px(dev, dst + 19, 3) == 0xffeeddu);
    CHECK(get_px(dev, dst + 22, 3) == 0x030201u);

    /* Clipped 24bpp host mono transfer (clip cols [1, 3), row [0, 1)). */
    uint32_t dst_m = 0xa1000u;
    for (int r = 0; r < 2; r++)
        for (int c = 0; c < 4; c++)
            set_px(dev, dst_m + r * 16 + c * 3, 3, 0x102030u);
    mw32(dev, 0x00, 0x23000000u);
    mw32(dev, 0x04, 0x640c00c0u); /* clip + mono + host + SRCCOPY */
    mw32(dev, 0x0c, 0xa1a2a3u);
    mw32(dev, 0x10, 0xb1b2b3u);
    mw32(dev, 0x14, 16u << 16);
    mw32(dev, 0x18, (0u << 16) | 1u); /* left=1, top=0 */
    mw32(dev, 0x1c, (1u << 16) | 3u); /* right=3, bottom=1 */
    mw32(dev, 0x24, 0u);
    mw32(dev, 0x30, (2u << 16) | 4u);
    mw32(dev, 0x2c, dst_m);
    mw32(dev, 0x100000u, 0x0000ffa0u); /* row0=1010, row1=1111 */
    CHECK(dev->transfer_active == 0);
    CHECK(get_px(dev, dst_m + 0, 3) == 0x102030u);  /* clipped */
    CHECK(get_px(dev, dst_m + 3, 3) == 0xb1b2b3u);  /* bg */
    CHECK(get_px(dev, dst_m + 6, 3) == 0xa1a2a3u);  /* fg */
    CHECK(get_px(dev, dst_m + 9, 3) == 0x102030u);  /* clipped */
    CHECK(get_px(dev, dst_m + 16, 3) == 0x102030u); /* clipped row */

    /* Interrupted transfer: new trigger while active clears transfer_active and rejects. */
    uint32_t rej = dev->blt_rejects;
    mw32(dev, 0x04, 0x600c0080u);
    mw32(dev, 0x30, (2u << 16) | 4u);
    mw32(dev, 0x2c, dst);
    CHECK(dev->transfer_active == 1);
    mw32(dev, 0x2c, dst);
    CHECK(dev->transfer_active == 0 && dev->blt_rejects == rej + 1);

    /* Non-dword write to data window aborts transfer safely. */
    mw32(dev, 0x2c, dst);
    CHECK(dev->transfer_active == 1);
    neomagic_mmio_write(dev->mmio_base + 0x100000u, 0xaa, dev);
    CHECK(dev->transfer_active == 0);

    /* Extra dword while idle is ignored safely. */
    mw32(dev, 0x100000u, 0x12345678u);
    CHECK(dev->transfer_active == 0);

    neomagic_close(dev);
}

/* -------- Group 8: Bounds Guards (0x280000), Busy/FIFO & Reset -------- */
static void
test_bounds_busy_reset(void)
{
    neomagic_t *dev = create_nm2200();
    uint32_t last = dev->vram_size - 1u; /* 0x27ffff */

    /* Last valid byte at 0x27ffff succeeds. */
    mw32(dev, 0x00, 0x21000000u);
    mw32(dev, 0x04, 0x600c0008u);
    mw32(dev, 0x0c, 0x7eu);
    mw32(dev, 0x14, 1u << 16);
    mw32(dev, 0x30, (1u << 16) | 1u);
    mw32(dev, 0x2c, last);
    CHECK(dev->svga.vram[last] == 0x7e);
    /* Busy status + FIFO=8 mirrored to GR40 bit 0. */
    CHECK(mr32(dev, 0x00) == 0x00000801u);
    neomagic_out(0x3ce, 0x40, dev);
    CHECK((neomagic_in(0x3cf, dev) & 0x01) == 0x01);
    idle_advance();
    CHECK(mr32(dev, 0x00) == 0x00000800u);
    CHECK((neomagic_in(0x3cf, dev) & 0x01) == 0x00);

    /* First invalid byte 0x280000 fails closed. */
    uint32_t rej = dev->blt_rejects;
    mw32(dev, 0x2c, dev->vram_size);
    CHECK(dev->blt_rejects == rej + 1);

    /* Pitch overflow past 0x280000 fails closed. */
    mw32(dev, 0x14, 0x1000u << 16);
    mw32(dev, 0x30, (2u << 16) | 1u);
    mw32(dev, 0x2c, dev->vram_size - 0x100u);
    CHECK(dev->blt_rejects == rej + 2);

    /* Zero width / zero height fails closed. */
    mw32(dev, 0x30, (1u << 16) | 0u);
    mw32(dev, 0x2c, 0u);
    CHECK(dev->blt_rejects == rej + 3);
    mw32(dev, 0x30, (0u << 16) | 4u);
    mw32(dev, 0x2c, 0u);
    CHECK(dev->blt_rejects == rej + 4);

    /* Reset clears NM2200 blitter & BM state, restores default cursor 0x0e9f. */
    mw32(dev, 0x08, 0x112233u);
    mw32(dev, 0x80, 0x00000004u);
    mw32(dev, 0x88, 0x00100000u);
    neomagic_reset(dev);
    CHECK(dev->blt_mode == 0 && dev->blt_control == 0 && dev->blt_key32 == 0);
    CHECK(dev->bm_ctrl == 0 && dev->bm_base == 0 && dev->bm_head == 0 && dev->bm_tail == 0);
    CHECK(!neomagic_blt_busy(dev));
    CHECK(dev->svga.hwcursor.addr == 0x27f800u);

    neomagic_close(dev);
}

/* -------- Group 9: Bus Master Ring & SysMem DMA Blits -------- */
static void
test_bus_master(void)
{
    neomagic_t *dev = create_nm2200();
    uint32_t *ring = (uint32_t *) mock_sysram; /* phys 0x100000 */
    uint8_t  *src_color = mock_sysram + 0x2000; /* phys 0x102000 */
    uint8_t  *src_mono  = mock_sysram + 0x3000; /* phys 0x103000 */

    /* Ring size 256 entries (bits 15:8 = 0). */
    const uint32_t bm_ctrl = 0x00000004u;
    int idx = 0;
#define EMIT(r, v) do { ring[idx * 2] = (r); ring[idx * 2 + 1] = (v); idx++; } while (0)
    /* Solid fill at 0xb0000 (16bpp) */
    EMIT(0x00, 0x22000000u);
    EMIT(0x04, 0x600c0008u);
    EMIT(0x0c, 0x4567u);
    EMIT(0x14, 16u << 16);
    EMIT(0x30, (2u << 16) | 3u);
    EMIT(0x2c, 0xb0000u);
    /* Sysmem DMA color xfer (_BusMaster2200XferBlt style: 0x680c4080) */
    neomagic_write_px(src_color, 0, 2, 0x1111u);
    neomagic_write_px(src_color, 2, 2, 0x2222u);
    neomagic_write_px(src_color, 4, 2, 0x3333u);
    EMIT(0x04, 0x680c4080u);
    EMIT(0x24, 0x102000u);
    EMIT(0x30, (1u << 16) | 3u);
    EMIT(0x2c, 0xb0100u);
    /* Sysmem DMA mono xfer (_BusMaster2200Xfer1Bpp style: 0x680c40c4 transparent) */
    src_mono[0] = 0xa0; /* 1010 */
    EMIT(0x04, 0x680c40c4u);
    EMIT(0x0c, 0x9999u);
    EMIT(0x24, 0x103000u);
    EMIT(0x30, (1u << 16) | 4u);
    EMIT(0x2c, 0xb0200u);
    /* NMGCDD5 sysmem linear copy (0x600c4000) */
    EMIT(0x04, 0x600c4000u);
    EMIT(0x24, 0x102000u);
    EMIT(0x30, (1u << 16) | 2u);
    EMIT(0x2c, 0xb0300u);
#undef EMIT

    set_px(dev, 0xb0200u + 2, 2, 0x4444u);
    mw32(dev, 0x88, 0x100000u);
    mw32(dev, 0x80, bm_ctrl);

    /* PCI_COMMAND_MASTER cleared -> ring does NOT drain. */
    neomagic_pci_write(0, 0x04, 1, 0x03, dev);
    mw16(dev, 0x8e, (uint16_t) idx);
    CHECK((mr32(dev, 0x8c) & 0xffffu) == 0);
    CHECK(get_px(dev, 0xb0000u, 2) == 0);

    /* Enable PCI Bus Master and write tail -> ring executes and head == tail. */
    neomagic_pci_write(0, 0x04, 1, 0x07, dev);
    mw16(dev, 0x8e, (uint16_t) idx);
    CHECK((mr32(dev, 0x8c) & 0xffffu) == (uint32_t) idx);
    CHECK(get_px(dev, 0xb0000u, 2) == 0x4567u);
    CHECK(get_px(dev, 0xb0000u + 16 + 4, 2) == 0x4567u);
    CHECK(get_px(dev, 0xb0100u, 2) == 0x1111u);
    CHECK(get_px(dev, 0xb0102u, 2) == 0x2222u);
    CHECK(get_px(dev, 0xb0104u, 2) == 0x3333u);
    CHECK(get_px(dev, 0xb0200u, 2) == 0x9999u);
    CHECK(get_px(dev, 0xb0202u, 2) == 0x4444u); /* skipped */
    CHECK(get_px(dev, 0xb0204u, 2) == 0x9999u);
    CHECK(get_px(dev, 0xb0300u, 2) == 0x1111u);
    CHECK(get_px(dev, 0xb0302u, 2) == 0x2222u);

    /* Ring wrap-around across entry 255 -> 0. */
    dev->bm_head = 255;
    ring[255 * 2] = 0x0c; ring[255 * 2 + 1] = 0x7777u;
    ring[0 * 2]   = 0x2c; ring[0 * 2 + 1]   = 0xb0400u;
    mw32(dev, 0x04, 0x600c0008u);
    mw32(dev, 0x30, (1u << 16) | 1u);
    mw16(dev, 0x8e, 1u);
    CHECK((mr32(dev, 0x8c) & 0xffffu) == 1u);
    CHECK(get_px(dev, 0xb0400u, 2) == 0x7777u);

    /* Invalid ring register write (0x8c) fails closed without recursion. */
    uint32_t rej = dev->blt_rejects;
    ring[1 * 2] = 0x8cu; ring[1 * 2 + 1] = 0u;
    mw16(dev, 0x8e, 2u);
    CHECK(dev->blt_rejects == rej + 1);

    /* Out-of-range tail fails closed. */
    mw16(dev, 0x8e, 300u);
    CHECK(dev->blt_rejects == rej + 2);

    neomagic_close(dev);
}

/* -------- Group 10: Cursor & Overlays (NM2200 vs NM2093 Key Order) -------- */
static void
test_cursor_and_overlays(void)
{
    neomagic_t *z = create_nm2200();
    neomagic_t *d = neomagic_init(&neomagic_nm2093_onboard_device);
    CHECK(d);
    d->svga.monitor = &mock_monitor;

    /* NM2200 cursor above 2 MiB via MMIO1+0x1014 and GR85/GR88. */
    CHECK(z->svga.hwcursor.addr == 0x27f800u);
    mw16(z, 0x1014u, 0x0fa0u); /* (0xfa0 -> 0xa0<<4|0x0f)<<10 = 0x283c00? Use valid 0x27fc00 = 0x0e9f+1 -> addr 0x0f9f! */
    gr_wr(z, 0x85, 0x9fu);
    gr_wr(z, 0x88, 0x0fu);
    CHECK(z->svga.hwcursor.addr == 0x27fc00u);
    gr_wr(z, 0x82, 0x01u);
    mw32(z, 0x1004u, 10u);
    mw32(z, 0x1008u, 20u);
    mw32(z, 0x100cu, 0x00112233u); /* BG = BB=11, GG=22, RR=33 -> 0x332211 */
    mw32(z, 0x1010u, 0x00aabbccu); /* FG = BB=aa, GG=bb, RR=cc -> 0xccbbaa */
    /* Row 0: source=0xC0 (bits 0,1), mask=0xA0 (bits 0,2) -> px0=BG, px1=XOR, px2=FG, px3=trans */
    memset(z->svga.vram + 0x27fc00u, 0, 16);
    z->svga.vram[0x27fc00u]     = 0xc0;
    z->svga.vram[0x27fc00u + 8] = 0xa0;
    z->svga.hwcursor_latch.addr = 0x27fc00u;
    z->svga.hwcursor_latch.x    = 10;
    z->svga.x_add               = 0;
    z->svga.interlace           = 0;
    mock_bitmap.line[20][10] = 0x010203u;
    mock_bitmap.line[20][11] = 0x010203u;
    mock_bitmap.line[20][12] = 0x010203u;
    mock_bitmap.line[20][13] = 0x010203u;
    neomagic_cursor_draw(&z->svga, 20);
    CHECK(mock_bitmap.line[20][10] == 0x332211u);
    CHECK(mock_bitmap.line[20][11] == (0x010203u ^ 0xffffffu));
    CHECK(mock_bitmap.line[20][12] == 0xccbbaau);
    CHECK(mock_bitmap.line[20][13] == 0x010203u);

    /* Overlay key order comparison at 16bpp RGB565: R=5, G=12, B=29. */
    uint16_t rgb565 = (5u << 11) | (12u << 5) | 29u;
    z->gr[0x90] = 3; d->gr[0x90] = 3;
    z->svga.vram[0] = rgb565 & 0xff; z->svga.vram[1] = rgb565 >> 8;
    d->svga.vram[0] = rgb565 & 0xff; d->svga.vram[1] = rgb565 >> 8;
    z->svga.vram_display_mask = 0x3fffffu;
    d->svga.vram_display_mask = 0x1fffffu;
    z->svga.memaddr_backup = 0; d->svga.memaddr_backup = 0;
    /* NM2200 expects RGB (c5=R, c6=G, c7=B); NM2093 expects BGR (c5=B, c6=G, c7=R). */
    z->gr[0xc5] = 5;  z->gr[0xc6] = 12; z->gr[0xc7] = 29;
    d->gr[0xc5] = 29; d->gr[0xc6] = 12; d->gr[0xc7] = 5;
    CHECK(neomagic_overlay_key_match(z, 0) == 1);
    CHECK(neomagic_overlay_key_match(d, 0) == 1);
    z->gr[0xc5] = 29; z->gr[0xc7] = 5;
    d->gr[0xc5] = 5;  d->gr[0xc7] = 29;
    CHECK(neomagic_overlay_key_match(z, 0) == 0);
    CHECK(neomagic_overlay_key_match(d, 0) == 0);

    /* NM2200 8bpp, 15bpp, 24bpp key matching. */
    z->gr[0x90] = 1; z->svga.vram[0] = 0x7a; z->gr[0xc5] = 0x7a;
    CHECK(neomagic_overlay_key_match(z, 0) == 1);
    z->gr[0x90] = 2;
    uint16_t rgb555 = (9u << 10) | (15u << 5) | 22u;
    z->svga.vram[0] = rgb555 & 0xff; z->svga.vram[1] = rgb555 >> 8;
    z->gr[0xc5] = 9; z->gr[0xc6] = 15; z->gr[0xc7] = 22;
    CHECK(neomagic_overlay_key_match(z, 0) == 1);
    z->gr[0x90] = 4;
    z->svga.vram[0] = 0x33; z->svga.vram[1] = 0x22; z->svga.vram[2] = 0x11;
    z->gr[0xc5] = 0x11; z->gr[0xc6] = 0x22; z->gr[0xc7] = 0x33;
    CHECK(neomagic_overlay_key_match(z, 0) == 1);

    /* NM2200 supports RGB555 (GRb0 = 0xa1) while NM2093 rejects it. */
    z->gr[0xb0] = 0xa1; d->gr[0xb0] = 0xa1;
    CHECK(neomagic_overlay_supported(z) == 1);
    CHECK(neomagic_overlay_supported(d) == 0);
    /* GRb0 = 0x81 (bit 7 without RGB bit 5) rejected on NM2200. */
    z->gr[0xb0] = 0x81;
    CHECK(neomagic_overlay_supported(z) == 0);

    /* Overlay draw: YUY2, RGB565, RGB555, moving, reallocating past 2 MiB, edge clipping. */
    uint32_t ov_addr = 0x220000u; /* > 2 MiB */
    gr_wr(z, 0xb0, 0xa1); /* RGB555 */
    gr_wr(z, 0xb1, 0x00);
    gr_wr(z, 0xb2, 4); gr_wr(z, 0xb3, 7); /* x: 4..7 (4 px) */
    gr_wr(z, 0xb4, 0x00);
    gr_wr(z, 0xb5, 10); gr_wr(z, 0xb6, 11); /* y: 10..11 */
    gr_wr(z, 0xb7, (ov_addr >> 17) & 0xff);
    gr_wr(z, 0xb8, (ov_addr >> 9) & 0xff);
    gr_wr(z, 0xb9, (ov_addr >> 1) & 0xff);
    gr_wr(z, 0xba, 0x00); gr_wr(z, 0xbb, 4); /* pitch = 8 bytes */
    gr_wr(z, 0xc0, 0x10); gr_wr(z, 0xc1, 0x00); /* 1:1 hstep */
    gr_wr(z, 0xc2, 0x10); gr_wr(z, 0xc3, 0x00); /* 1:1 vstep */
    CHECK(z->svga.overlay.ena == 1 && z->svga.overlay.addr == ov_addr && z->svga.overlay.pitch == 8);
    set_px(z, ov_addr, 2, (31u << 10) | (0u << 5) | 0u); /* pure red RGB555 */
    z->svga.overlay_latch = z->svga.overlay;
    z->svga.displine      = 10;
    z->svga.hdisp         = 64;
    z->svga.x_add         = 0;
    mock_bitmap.line[10][4] = 0;
    neomagic_overlay_draw(&z->svga, 10);
    CHECK(mock_bitmap.line[10][4] == video_15to32[31u << 10]);

    /* Move overlay and reallocate to VRAM end (0x27fffc -> 4 bytes = 1 YUY2 pair). */
    ov_addr = 0x27fffcu;
    gr_wr(z, 0xb0, 0x01); /* YUY2 */
    gr_wr(z, 0xb2, 20); gr_wr(z, 0xb3, 25);
    gr_wr(z, 0xb7, (ov_addr >> 17) & 0xff);
    gr_wr(z, 0xb8, (ov_addr >> 9) & 0xff);
    gr_wr(z, 0xb9, (ov_addr >> 1) & 0xff);
    z->svga.vram[ov_addr + 0] = 235; z->svga.vram[ov_addr + 1] = 128;
    z->svga.vram[ov_addr + 2] = 16;  z->svga.vram[ov_addr + 3] = 128;
    z->svga.overlay_latch = z->svga.overlay;
    mock_bitmap.line[10][20] = 0x111111u;
    mock_bitmap.line[10][21] = 0x111111u;
    mock_bitmap.line[10][22] = 0x111111u; /* past VRAM end: untouched */
    neomagic_overlay_draw(&z->svga, 10);
    CHECK(mock_bitmap.line[10][20] == 0xffffffu);
    CHECK(mock_bitmap.line[10][21] == 0x000000u);
    CHECK(mock_bitmap.line[10][22] == 0x111111u);

    neomagic_close(d);
    neomagic_close(z);
}

int
main(void)
{
    init_lut_and_monitor();
    test_trigger_and_decode();
    test_solid_fill_and_rops();
    test_copy_and_overlap();
    test_color_key();
    test_patterns();
    test_vram_mono();
    test_host_transfers();
    test_bounds_busy_reset();
    test_bus_master();
    test_cursor_and_overlays();
    printf("NeoMagic NM2200 accel tests passed (%d checks)\n", checks);
    return 0;
}
