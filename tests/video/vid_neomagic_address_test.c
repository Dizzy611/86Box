/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Address-handling proof for NeoMagic NM2093 (1.125 MiB, 21-bit)
 *          and NM2200 (2.5 MiB, 22-bit, 16 MiB aperture).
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
uint64_t      tsc;
uint64_t      TIMER_USEC = 1ULL << 32;
uint128_t     timer_cb_ts;
int           timer_cb_active;
unsigned int  cpu_bus_timestamp_users;
double        cpuclock   = 133333333.0;
double        pci_timing = 4.0;
cpu_state_t   cpu_state;
monitor_t    *video_monitor_pending;
uint8_t       edatlookup[4][4];
dbcs_font_t  *fontdatksc5601;
dbcs_font_t  *fontdatksc5601_user;
uint32_t     *video_16to32;
uint32_t      video_timing_generation;
int           enable_overscan;
int           vga_on;
vga_window_t  vga_window;
int           gfxcard[GFXCARD_MAX];
int           video_fullscreen_scale;
video_timing_t video_timing_default = { 0 };
uint8_t       fontdat[2048][8];
uint8_t       fontdatm[2048][16];
uint8_t       fontdatw[512][32];
uint8_t       fontdat8x12[256][16];
uint8_t       fontdat12x18[256][36];
uint8_t       fontdatksc5601_b[1];
int           cga_palette;
int           is_pentium;
int           vid_apis[2][2];
int           monitors_idx;
int           disable_doubling;
int           suppress_overscan;
int           ibm8514_active;
int           xga_active;
int           machine;
double        isa_timing = 4.0;
uint64_t      VGACONST1;
uint64_t      VGACONST2;
uint32_t     *video_15to32;
uint32_t     *video_6to8;
monitor_t    *video_primary_monitor;
const machine_t machines[1] = { { 0 } };

static uint32_t   mock_16to32_buf[65536];
static monitor_t  mock_monitor;
static bitmap_t   mock_bitmap;
static uint32_t  *mock_fb;
static uint64_t   mock_bus_ts;
static int        mock_cfg_panel;
static int        mock_cfg_panel_dstn;
static int        mock_cfg_panel_scaling;
static int        mock_cfg_ddc_monitor;
static const char *mock_cfg_bios = "380d";
static int        mock_rom_380d_present = 1;
static neomagic_t *mock_onboard_nm2093_priv;
static uint8_t   (*mock_pci_read_fn)(int, int, int, void *);
static void      (*mock_pci_write_fn)(int, int, int, uint8_t, void *);
static void       *mock_pci_priv;
static uint8_t     mock_i2c_obj;
static uint8_t     mock_ddc_obj;
static int         mock_scl_in = 1;
static int         mock_sda_in = 1;
static uint8_t     mock_ini_obj;
static uint8_t     mock_ini_sec_obj;
static int         mock_io_enabled;

/* -------- Minimal emulator stubs -------- */
void
pclog_ex(const char *fmt, va_list ap)
{
    (void) fmt;
    (void) ap;
}

void
pclog(const char *fmt, ...)
{
    (void) fmt;
}

void
fatal(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    exit(2);
}

uint64_t
cpu_bus_timestamp(void)
{
    return mock_bus_ts;
}

void
dma_bm_read(uint32_t PhysAddress, uint8_t *DataRead, uint32_t TotalSize, int TransferSize)
{
    (void) PhysAddress;
    (void) TransferSize;
    memset(DataRead, 0, TotalSize);
}

void
sub_cycles(int c)
{
    cycles -= c;
}

void
timer_add(pc_timer_t *timer, void (*callback)(void *priv), void *priv, int start_timer)
{
    memset(timer, 0, sizeof(*timer));
    timer->callback = callback;
    timer->priv     = priv;
    if (start_timer)
        timer->flags |= TIMER_ENABLED;
}

void
timer_disable(pc_timer_t *timer)
{
    timer->flags &= ~TIMER_ENABLED;
}

void
timer_enable(pc_timer_t *timer)
{
    timer->flags |= TIMER_ENABLED;
}

void
io_sethandler(uint16_t base, uint16_t size,
              uint8_t (*inb)(uint16_t addr, void *priv),
              uint16_t (*inw)(uint16_t addr, void *priv),
              uint32_t (*inl)(uint16_t addr, void *priv),
              void (*outb)(uint16_t addr, uint8_t val, void *priv),
              void (*outw)(uint16_t addr, uint16_t val, void *priv),
              void (*outl)(uint16_t addr, uint32_t val, void *priv),
              void *priv)
{
    (void) base;
    (void) size;
    (void) inb;
    (void) inw;
    (void) inl;
    (void) outb;
    (void) outw;
    (void) outl;
    (void) priv;
    mock_io_enabled = 1;
}

void
io_removehandler(uint16_t base, uint16_t size,
                 uint8_t (*inb)(uint16_t addr, void *priv),
                 uint16_t (*inw)(uint16_t addr, void *priv),
                 uint32_t (*inl)(uint16_t addr, void *priv),
                 void (*outb)(uint16_t addr, uint8_t val, void *priv),
                 void (*outw)(uint16_t addr, uint16_t val, void *priv),
                 void (*outl)(uint16_t addr, uint32_t val, void *priv),
                 void *priv)
{
    (void) base;
    (void) size;
    (void) inb;
    (void) inw;
    (void) inl;
    (void) outb;
    (void) outw;
    (void) outl;
    (void) priv;
    mock_io_enabled = 0;
}

void
mem_mapping_add(mem_mapping_t *map, uint32_t base, uint32_t size,
                uint8_t (*read_b)(uint32_t addr, void *priv),
                uint16_t (*read_w)(uint32_t addr, void *priv),
                uint32_t (*read_l)(uint32_t addr, void *priv),
                void (*write_b)(uint32_t addr, uint8_t val, void *priv),
                void (*write_w)(uint32_t addr, uint16_t val, void *priv),
                void (*write_l)(uint32_t addr, uint32_t val, void *priv),
                uint8_t *exec, uint32_t flags, void *priv)
{
    memset(map, 0, sizeof(*map));
    map->base    = base;
    map->size    = size;
    map->read_b  = read_b;
    map->read_w  = read_w;
    map->read_l  = read_l;
    map->write_b = write_b;
    map->write_w = write_w;
    map->write_l = write_l;
    map->exec    = exec;
    map->flags   = flags;
    map->priv    = priv;
}

void
mem_mapping_set_handler(mem_mapping_t *map,
                        uint8_t (*read_b)(uint32_t addr, void *priv),
                        uint16_t (*read_w)(uint32_t addr, void *priv),
                        uint32_t (*read_l)(uint32_t addr, void *priv),
                        void (*write_b)(uint32_t addr, uint8_t val, void *priv),
                        void (*write_w)(uint32_t addr, uint16_t val, void *priv),
                        void (*write_l)(uint32_t addr, uint32_t val, void *priv))
{
    map->read_b  = read_b;
    map->read_w  = read_w;
    map->read_l  = read_l;
    map->write_b = write_b;
    map->write_w = write_w;
    map->write_l = write_l;
}

void
mem_mapping_set_addr(mem_mapping_t *map, uint32_t base, uint32_t size)
{
    map->base   = base;
    map->size   = size;
    map->enable = 1;
}

void
mem_mapping_enable(mem_mapping_t *map)
{
    map->enable = 1;
}

void
mem_mapping_disable(mem_mapping_t *map)
{
    map->enable = 0;
}

void
mem_debug_add(uint8_t (*read_b)(uint32_t addr, void *priv),
              void (*write_b)(uint32_t addr, uint8_t val, void *priv),
              uint8_t *(*debug_ptr)(uint32_t addr, int write, void *priv))
{
    (void) read_b;
    (void) write_b;
    (void) debug_ptr;
}

void
pci_add_card(uint8_t add_type,
             uint8_t (*read)(int func, int addr, int len, void *priv),
             void (*write)(int func, int addr, int len, uint8_t val, void *priv),
             void *priv, uint8_t *slot)
{
    (void) add_type;
    mock_pci_read_fn  = read;
    mock_pci_write_fn = write;
    mock_pci_priv     = priv;
    if (slot)
        *slot = 3;
}

int
rom_present(const char *fn)
{
    if (fn && strstr(fn, "380d"))
        return mock_rom_380d_present;
    return 0;
}

int
rom_init(rom_t *rom, const char *fn, uint32_t address, int size, int mask, int file_offset, uint32_t flags)
{
    (void) fn;
    (void) file_offset;
    rom->rom  = calloc(1, (size_t) size);
    rom->sz   = (uint32_t) size;
    rom->mask = (uint32_t) mask;
    mem_mapping_add(&rom->mapping, address, (uint32_t) size, NULL, NULL, NULL, NULL, NULL, NULL, rom->rom, flags, rom);
    return rom->rom ? 0 : -1;
}

void *
i2c_gpio_init(char *bus_name)
{
    (void) bus_name;
    return &mock_i2c_obj;
}

void
i2c_gpio_close(void *dev)
{
    (void) dev;
}

void
i2c_gpio_set(void *dev, uint8_t scl, uint8_t sda)
{
    (void) dev;
    (void) scl;
    (void) sda;
}

uint8_t
i2c_gpio_get_scl(void *dev)
{
    (void) dev;
    return (uint8_t) mock_scl_in;
}

uint8_t
i2c_gpio_get_sda(void *dev)
{
    (void) dev;
    return (uint8_t) mock_sda_in;
}

void *
i2c_gpio_get_bus(void *dev)
{
    (void) dev;
    return &mock_i2c_obj;
}

void *
ddc_init(void *bus)
{
    (void) bus;
    return &mock_ddc_obj;
}

void
ddc_close(void *dev)
{
    (void) dev;
}

void
device_set_context(device_context_t *ctx, const device_t *dev, int inst)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->dev      = dev;
    ctx->instance = inst;
    snprintf(ctx->name, sizeof(ctx->name), "%s", dev ? dev->internal_name : "");
}

int
device_get_instance(void)
{
    return 1;
}

void *
device_get_priv(const device_t *dev)
{
    if (dev == &neomagic_nm2093_onboard_device)
        return mock_onboard_nm2093_priv;
    return NULL;
}

void *
device_get_priv_inst(const device_t *dev, int inst)
{
    (void) dev;
    (void) inst;
    return NULL;
}

const char *
device_get_config_bios(const char *name)
{
    (void) name;
    return mock_cfg_bios;
}

const char *
device_get_bios_file(const device_t *dev, const char *internal_name, unsigned int file_no)
{
    (void) dev;
    (void) file_no;
    if (internal_name && !strcmp(internal_name, "380z"))
        return "roms/video/neomagic/380z.rom";
    if (internal_name && !strcmp(internal_name, "380xd"))
        return "roms/video/neomagic/380xd.rom";
    return "roms/video/neomagic/380d.rom";
}

int
device_get_config_int(const char *name)
{
    if (!strcmp(name, "panel"))
        return mock_cfg_panel;
    if (!strcmp(name, "panel_dstn"))
        return mock_cfg_panel_dstn;
    if (!strcmp(name, "panel_scaling"))
        return mock_cfg_panel_scaling;
    if (!strcmp(name, "ddc_monitor"))
        return mock_cfg_ddc_monitor;
    return 0;
}

void
device_set_config_string(const char *name, const char *val)
{
    (void) name;
    (void) val;
}

ini_t
config_get_ini(void)
{
    return &mock_ini_obj;
}

ini_section_t
ini_find_section(ini_t ini, const char *name)
{
    (void) ini;
    (void) name;
    return &mock_ini_sec_obj;
}

ini_section_t
ini_find_or_create_section(ini_t ini, const char *name)
{
    (void) ini;
    (void) name;
    return &mock_ini_sec_obj;
}

char *
ini_section_get_string(ini_section_t section, const char *name, char *def)
{
    (void) section;
    (void) name;
    return def;
}

void
ini_section_set_int(ini_section_t section, const char *name, int val)
{
    (void) section;
    (void) name;
    (void) val;
}

void
video_inform_card(video_timing_t *card, const video_timings_t *timings, int type, monitor_t *monitor)
{
    (void) type;
    (void) monitor;
    card->write_b = timings->write_b;
    card->write_w = timings->write_w;
    card->write_l = timings->write_l;
    card->read_b  = timings->read_b;
    card->read_w  = timings->read_w;
    card->read_l  = timings->read_l;
}

void
video_wait_for_buffer_monitor(monitor_t *m)
{
    (void) m;
}

void
video_wait_for_blit_monitor(monitor_t *m)
{
    (void) m;
}

void
video_blit_memtoscreen_monitor(int x, int y, int w, int h, monitor_t *m)
{
    (void) x;
    (void) y;
    (void) w;
    (void) h;
    (void) m;
}

void
video_blit_memtoscreen_8_monitor(int x, int y, int w, int h, monitor_t *m)
{
    (void) x;
    (void) y;
    (void) w;
    (void) h;
    (void) m;
}

void
video_lightpen_check_trigger_strobe(int x, int y, int is_v, int fl, double dt, monitor_t *m)
{
    (void) x;
    (void) y;
    (void) is_v;
    (void) fl;
    (void) dt;
    (void) m;
}

void
video_lightpen_hsync(monitor_t *m)
{
    (void) m;
}

void
video_lightpen_vsync(monitor_t *m)
{
    (void) m;
}

uint8_t
video_force_resize_get_monitor(monitor_t *m)
{
    (void) m;
    return 0;
}

void
video_force_resize_set_monitor(uint8_t v, monitor_t *m)
{
    (void) v;
    (void) m;
}

void
set_screen_size_monitor(int w, int h, monitor_t *m)
{
    (void) w;
    (void) h;
    (void) m;
}

void
video_update_timing_monitor(monitor_t *m)
{
    (void) m;
}

bitmap_t *
create_bitmap(int w, int h)
{
    bitmap_t *b = calloc(1, sizeof(*b));
    if (!b)
        return NULL;
    b->w   = w;
    b->h   = h;
    b->dat = calloc((size_t) w * (size_t) h, sizeof(uint32_t));
    if (!b->dat) {
        free(b);
        return NULL;
    }
    for (int y = 0; y < h; y++)
        b->line[y] = b->dat + (size_t) w * (size_t) y;
    return b;
}

void
destroy_bitmap(bitmap_t *b)
{
    if (!b)
        return;
    free(b->dat);
    free(b);
}

void
video_reset_close(void)
{
}

void
cga_palette_recalc(void)
{
}

void
video_load_font(char *fn, int fmt, int offset)
{
    (void) fn;
    (void) fmt;
    (void) offset;
}

void
video_timing_update(video_timing_t *timing)
{
    timing->generation = video_timing_generation;
    if (timing->desc) {
        timing->write_b = timing->desc->write_b;
        timing->write_w = timing->desc->write_w;
        timing->write_l = timing->desc->write_l;
        timing->read_b  = timing->desc->read_b;
        timing->read_w  = timing->desc->read_w;
        timing->read_l  = timing->desc->read_l;
    }
}

int
machine_has_bus(int m, uintptr_t bus_flags)
{
    (void) m;
    (void) bus_flags;
    return 0;
}

void
ibm8514_set_poll(svga_t *svga)
{
    (void) svga;
}

void
ibm8514_recalctimings(svga_t *svga)
{
    (void) svga;
}

void
ibm8514_output_recalctimings(svga_t *svga)
{
    (void) svga;
}

void
ibm8514_redraw(svga_t *svga)
{
    (void) svga;
}

void
xga_set_poll(svga_t *svga)
{
    (void) svga;
}

void
xga_recalctimings(svga_t *svga)
{
    (void) svga;
}

uint8_t
xga_read_test(uint32_t addr, void *priv)
{
    (void) addr;
    (void) priv;
    return 0xff;
}

void
xga_write_test(uint32_t addr, uint8_t val, void *priv)
{
    (void) addr;
    (void) val;
    (void) priv;
}

void
bt481_render_24bpp_lowres(svga_t *svga)
{
    (void) svga;
}

void
bt481_render_24bpp_highres(svga_t *svga)
{
    (void) svga;
}

/* -------- Test helpers -------- */
static void
init_bitmap(void)
{
    const int w = 1152;
    const int h = 864;
    if (!mock_fb) {
        mock_fb = calloc((size_t) w * (size_t) h, sizeof(uint32_t));
        CHECK(mock_fb != NULL);
        mock_bitmap.w   = w;
        mock_bitmap.h   = h;
        mock_bitmap.dat = mock_fb;
        for (int y = 0; y < h; y++)
            mock_bitmap.line[y] = mock_fb + (size_t) w * (size_t) y;
    }
    memset(mock_fb, 0, (size_t) w * (size_t) h * sizeof(uint32_t));
    memset(&mock_monitor, 0, sizeof(mock_monitor));
    mock_monitor.target_buffer       = &mock_bitmap;
    mock_monitor.mon_changeframecount = 2;
    video_monitor_pending            = &mock_monitor;

    for (uint32_t p = 0; p < 65536; p++) {
        uint32_t r = ((p >> 11) & 31) * 255 / 31;
        uint32_t g = ((p >> 5) & 63) * 255 / 63;
        uint32_t b = (p & 31) * 255 / 31;
        mock_16to32_buf[p] = (r << 16) | (g << 8) | b;
    }
    video_16to32 = mock_16to32_buf;
}

static void
gr_write(neomagic_t *dev, uint8_t idx, uint8_t val)
{
    neomagic_out(0x3ce, idx, dev);
    neomagic_out(0x3cf, val, dev);
}

static uint8_t
gr_read(neomagic_t *dev, uint8_t idx)
{
    neomagic_out(0x3ce, idx, dev);
    return neomagic_in(0x3cf, dev);
}

static void
cr_write(neomagic_t *dev, uint8_t idx, uint8_t val)
{
    neomagic_out(0x3d4, idx, dev);
    neomagic_out(0x3d5, val, dev);
}

static void
mmio_writel_off(neomagic_t *dev, uint32_t off, uint32_t val)
{
    neomagic_mmio_writel(dev->mmio_base + off, val, dev);
}

static void
setup_card_basic(neomagic_t *dev, int is_2200)
{
    neomagic_out(0x3c2, 0x03, dev); /* colour CRTC + RAM enable */
    neomagic_out(0x3c4, 0x02, dev);
    neomagic_out(0x3c5, 0x0f, dev); /* SR02: all planes enabled */
    neomagic_out(0x3c4, 0x04, dev);
    neomagic_out(0x3c5, 0x0e, dev); /* SR04: chain-4 */
    gr_write(dev, 0x08, 0xff);      /* GR08: full bit mask */
    gr_write(dev, 0x09, 0x26);      /* unlock extended GR/CR */
    gr_write(dev, 0x11, 0xc0);      /* enable LFB + MMIO */
    gr_write(dev, 0x06, 0x05);      /* A0000 64 KiB graphics mode */
    neomagic_pci_write(0, 0x10, 1, 0x00, dev);
    neomagic_pci_write(0, 0x11, 1, 0x00, dev);
    neomagic_pci_write(0, 0x12, 1, 0x00, dev);
    neomagic_pci_write(0, 0x13, 1, 0x48, dev);
    if (is_2200) {
        neomagic_pci_write(0, 0x14, 1, 0x00, dev);
        neomagic_pci_write(0, 0x15, 1, 0x00, dev);
        neomagic_pci_write(0, 0x16, 1, 0x00, dev);
        neomagic_pci_write(0, 0x17, 1, 0x49, dev);
        neomagic_pci_write(0, 0x18, 1, 0x00, dev);
        neomagic_pci_write(0, 0x19, 1, 0x00, dev);
        neomagic_pci_write(0, 0x1a, 1, 0x40, dev);
        neomagic_pci_write(0, 0x1b, 1, 0x49, dev);
    }
    dev->svga.fast          = 1;
    dev->svga.chain4        = 1;
    dev->svga.packed_chain4 = 1;
    dev->svga.fb_only       = 1;
}

static void
clear_changed(svga_t *svga, uint32_t alloc)
{
    memset(svga->changedvram, 0, (alloc >> 12) + 1);
}

static void
check_dirty_range(svga_t *svga, uint32_t start, uint32_t len)
{
    uint32_t first = start >> 12;
    uint32_t last  = (start + len - 1) >> 12;
    for (uint32_t p = first; p <= last; p++)
        CHECK(svga->changedvram[p] == svga->monitor->mon_changeframecount);
}

static void
write_linear_pattern_bytes(neomagic_t *dev, uint32_t addr, const uint8_t *buf, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++)
        neomagic_write_linear(addr + i, buf[i], &dev->svga);
}

/* -------- Group 1: CPU LFB -------- */
static void
test_group1_cpu_lfb(neomagic_t *nm22, neomagic_t *nm20)
{
    svga_t *s22 = &nm22->svga;
    svga_t *s20 = &nm20->svga;

    /* NM2200 distinct bytes across 0, 0x11ffff, 0x120000, 0x1fffff, 0x200000, 0x27ffff. */
    clear_changed(s22, nm22->vram_alloc);
    neomagic_write_linear(0x000000, 0x11, s22);
    neomagic_write_linear(0x11ffff, 0x22, s22);
    neomagic_write_linear(0x120000, 0x33, s22);
    neomagic_write_linear(0x1fffff, 0x44, s22);
    neomagic_write_linear(0x200000, 0x55, s22);
    neomagic_write_linear(0x27ffff, 0x66, s22);

    /* Holes must return 0xff and never alias low VRAM. */
    neomagic_write_linear(0x280000, 0xaa, s22);
    neomagic_write_linear(0x3fffff, 0xbb, s22);
    neomagic_write_linear(0x400000, 0xcc, s22);
    neomagic_write_linear(0xffffff, 0xdd, s22);

    CHECK(neomagic_read_linear(0x000000, s22) == 0x11);
    CHECK(neomagic_read_linear(0x11ffff, s22) == 0x22);
    CHECK(neomagic_read_linear(0x120000, s22) == 0x33);
    CHECK(neomagic_read_linear(0x1fffff, s22) == 0x44);
    CHECK(neomagic_read_linear(0x200000, s22) == 0x55);
    CHECK(neomagic_read_linear(0x27ffff, s22) == 0x66);
    CHECK(neomagic_read_linear(0x280000, s22) == 0xff);
    CHECK(neomagic_read_linear(0x3fffff, s22) == 0xff);
    CHECK(neomagic_read_linear(0x400000, s22) == 0xff);
    CHECK(neomagic_read_linear(0xffffff, s22) == 0xff);
    CHECK(s22->vram[0x280000] == 0x00);

    /* Unaligned word/dword straddling 0x11ffff, 0x1fffff, 0x200fff, 0x23ffff, 0x27fffd..0x27ffff. */
    clear_changed(s22, nm22->vram_alloc);
    neomagic_writew_linear(0x11ffff, 0x89ab, s22);
    CHECK(neomagic_readw_linear(0x11ffff, s22) == 0x89ab);
    CHECK(s22->changedvram[0x11f] == 2 && s22->changedvram[0x120] == 2);

    neomagic_writel_linear(0x1ffffe, 0x12345678u, s22);
    CHECK(neomagic_readl_linear(0x1ffffe, s22) == 0x12345678u);
    CHECK(s22->changedvram[0x1ff] == 2 && s22->changedvram[0x200] == 2);
    CHECK(neomagic_read_linear(0x000000, s22) == 0x11);

    neomagic_writel_linear(0x200ffe, 0x9abcdef0u, s22);
    CHECK(neomagic_readl_linear(0x200ffe, s22) == 0x9abcdef0u);
    CHECK(s22->changedvram[0x200] == 2 && s22->changedvram[0x201] == 2);

    neomagic_writew_linear(0x23ffff, 0x5aa5, s22);
    CHECK(neomagic_readw_linear(0x23ffff, s22) == 0x5aa5);
    CHECK(s22->changedvram[0x23f] == 2 && s22->changedvram[0x240] == 2);

    memset(&s22->vram[0x280000], 0, 16);
    clear_changed(s22, nm22->vram_alloc);
    neomagic_writel_linear(0x27fffd, 0xdeadbeefu, s22);
    CHECK(neomagic_readl_linear(0x27fffd, s22) == 0xffadbeefu);
    CHECK(s22->vram[0x280000] == 0x00);
    CHECK(s22->changedvram[0x27f] == 2 && s22->changedvram[0x280] == 0);

    neomagic_writew_linear(0x27ffff, 0x4243, s22);
    CHECK(neomagic_readw_linear(0x27ffff, s22) == 0xff43u);
    CHECK(s22->vram[0x280000] == 0x00);

    /* NM2093 contrast: 0x11ffff valid, 0x120000 invalid, 0x200000 folds to 0x000000 (21-bit mask). */
    clear_changed(s20, nm20->vram_alloc);
    neomagic_write_linear(0x000000, 0x77, s20);
    neomagic_write_linear(0x11ffff, 0x88, s20);
    neomagic_write_linear(0x120000, 0x99, s20);
    CHECK(neomagic_read_linear(0x11ffff, s20) == 0x88);
    CHECK(neomagic_read_linear(0x120000, s20) == 0xff);
    CHECK(neomagic_read_linear(0x200000, s20) == 0x77);
    clear_changed(s20, nm20->vram_alloc);
    memset(&s20->vram[0x120000], 0, 16);
    neomagic_writel_linear(0x11fffe, 0xa1b2c3d4u, s20);
    CHECK(neomagic_readl_linear(0x11fffe, s20) == 0xffffc3d4u);
    CHECK(s20->vram[0x120000] == 0x00 && s20->changedvram[0x11f] == 2 && s20->changedvram[0x120] == 0);
}

/* -------- Group 2: Banked VRAM (GR15 16 KiB units) -------- */
static void
test_group2_banked(neomagic_t *nm22)
{
    svga_t *s22 = &nm22->svga;

    /* Zero base marker to detect unintended wrap. */
    neomagic_write_linear(0x000000, 0x19, s22);

    /* GR15 = 0x47 -> 0x11c000; 0x48 -> 0x120000. */
    gr_write(nm22, 0x15, 0x47);
    neomagic_write(0xa3fff, 0x21, s22);
    CHECK(neomagic_read(0xa3fff, s22) == 0x21 && s22->vram[0x11ffff] == 0x21);
    gr_write(nm22, 0x15, 0x48);
    neomagic_write(0xa0000, 0x32, s22);
    CHECK(neomagic_read(0xa0000, s22) == 0x32 && s22->vram[0x120000] == 0x32);

    /* GR15 = 0x7c -> 0x1f0000..0x1fffff crossing into 0x200000 without folding to 0. */
    gr_write(nm22, 0x15, 0x7c);
    neomagic_write(0xaffff, 0x43, s22);
    gr_write(nm22, 0x15, 0x80);
    neomagic_write(0xa0000, 0x54, s22);
    CHECK(s22->vram[0x1fffff] == 0x43 && s22->vram[0x200000] == 0x54 && s22->vram[0x000000] == 0x19);

    /* GR15 = 0x9f -> 0x27c000: offset 0x3fff is 0x27ffff (last valid), 0x4000 is 0x280000 (hole). */
    gr_write(nm22, 0x15, 0x9f);
    memset(&s22->vram[0x280000], 0, 16);
    clear_changed(s22, nm22->vram_alloc);
    neomagic_write(0xa3fff, 0x65, s22);
    neomagic_write(0xa4000, 0x76, s22);
    CHECK(neomagic_read(0xa3fff, s22) == 0x65);
    CHECK(neomagic_read(0xa4000, s22) == 0xff && s22->vram[0x280000] == 0x00);

    /* Unaligned word/dword straddling page boundary 0xa0fff and VRAM end 0xa3fff. */
    neomagic_writew(0xa0fff, 0x1122, s22);
    CHECK(neomagic_readw(0xa0fff, s22) == 0x1122);
    CHECK(s22->changedvram[0x27c] == 2 && s22->changedvram[0x27d] == 2);

    neomagic_writel(0xa3ffe, 0x55667788u, s22);
    CHECK(neomagic_readl(0xa3ffe, s22) == 0xffff7788u);
    CHECK(s22->vram[0x280000] == 0x00 && s22->changedvram[0x27f] == 2 && s22->changedvram[0x280] == 0);

    /* 64 KiB window end straddle at 0xaffff (within valid bank 0x80 -> 0x200000..0x20ffff). */
    gr_write(nm22, 0x15, 0x80);
    neomagic_writel(0xafffe, 0xcafebabeu, s22);
    CHECK(neomagic_readl(0xafffe, s22) == 0xffffbabeu);

    /* Holes above 2.5 MiB. */
    gr_write(nm22, 0x15, 0xa0);
    neomagic_write(0xa0000, 0x99, s22);
    CHECK(neomagic_read(0xa0000, s22) == 0xff);
    gr_write(nm22, 0x15, 0xff);
    neomagic_write(0xa0000, 0x88, s22);
    CHECK(neomagic_read(0xa0000, s22) == 0xff);
    CHECK(s22->vram[0x000000] == 0x19);
}

/* -------- Group 3: Scanout & XGA 24-bit tightly packed beyond 2 MiB -------- */
static void
test_group3_scanout_xga24(neomagic_t *nm22)
{
    svga_t *s22 = &nm22->svga;
    uint8_t row0[3072], row682[3072], row767[3072];

    for (uint32_t x = 0; x < 1024; x++) {
        row0[3 * x + 0]   = (uint8_t) (0x10 + (x & 0x3f));
        row0[3 * x + 1]   = 0x20;
        row0[3 * x + 2]   = 0x30;

        row682[3 * x + 0] = (uint8_t) (0x40 + (x & 0x3f));
        row682[3 * x + 1] = 0x55;
        row682[3 * x + 2] = 0xaa;

        row767[3 * x + 0] = (uint8_t) (0x80 + (x & 0x7f));
        row767[3 * x + 1] = (uint8_t) (x >> 2);
        row767[3 * x + 2] = 0xee;
    }

    /* Configure 1024x768x24bpp tightly packed: stride = 3072, total = 0x240000 (2,359,296 bytes). */
    gr_write(nm22, 0x06, 0x01); /* graphics mode */
    gr_write(nm22, 0x90, 0x04); /* 24bpp */
    gr_write(nm22, 0x0e, 0x00);
    gr_write(nm22, 0x0f, 0x01); /* rowoffset high = 1 -> 0x180 = 384 */
    cr_write(nm22, 0x0c, 0x00);
    cr_write(nm22, 0x0d, 0x00);
    neomagic_in(0x3da, nm22);
    neomagic_out(0x3c0, 0x20, nm22); /* enable attribute palette */
    neomagic_out(0x3c4, 0x01, nm22);
    neomagic_out(0x3c5, 0x01, nm22);
    cr_write(nm22, 0x00, 160);
    cr_write(nm22, 0x01, 127);  /* hdisp = 1024 */
    cr_write(nm22, 0x06, 0x20);
    cr_write(nm22, 0x12, 0xff);
    cr_write(nm22, 0x13, 0x80); /* rowoffset low = 0x80 */
    cr_write(nm22, 0x17, 0xc3);
    s22->scrblank       = 0;
    s22->lowres         = 0;
    s22->hdisp          = 1024;
    s22->scrollcache    = 0;
    s22->x_add          = 8;
    s22->y_add          = 16;
    s22->remap_required = 0;
    s22->force_old_addr = 0;
    svga_recalctimings(s22);
    s22->hdisp = 1024;
    CHECK(s22->rowoffset == 384 && s22->render == svga_render_24bpp_highres);

    /* Write via CPU LFB with fullchange=0 to verify dirty-page tracking drives scanout. */
    clear_changed(s22, nm22->vram_alloc);
    s22->fullchange = 0;
    write_linear_pattern_bytes(nm22, 0x000000, row0, 3072);
    write_linear_pattern_bytes(nm22, 682u * 3072u, row682, 3072);
    write_linear_pattern_bytes(nm22, 767u * 3072u, row767, 3072);

    /* Render rows 0, 682 (straddles 0x200000), and 767 (bottom edge 0x23f400..0x23ffff). */
    const uint32_t test_rows[3] = { 0, 682, 767 };
    const uint8_t *test_data[3] = { row0, row682, row767 };
    for (int i = 0; i < 3; i++) {
        uint32_t r = test_rows[i];
        s22->displine = (int) r;
        s22->memaddr  = r * 3072u;
        s22->firstline_draw = 2000;
        svga_render_24bpp_highres(s22);
        CHECK(s22->firstline_draw == (int) r);
        uint32_t *line = mock_monitor.target_buffer->line[r + (uint32_t) s22->y_add] + s22->x_add;
        for (uint32_t x = 0; x < 1024; x++) {
            uint32_t expect = (uint32_t) test_data[i][3 * x + 0]
                | ((uint32_t) test_data[i][3 * x + 1] << 8)
                | ((uint32_t) test_data[i][3 * x + 2] << 16);
            CHECK(line[x] == expect);
        }
    }

    /* Verify GR0E panning and pitch overflow past 0x280000 stay safe (no OOB, no crash). */
    gr_write(nm22, 0x0e, 0x09);
    cr_write(nm22, 0x0c, 0xfc);
    cr_write(nm22, 0x0d, 0x00);
    neomagic_recalctimings(s22);
    CHECK(s22->memaddr_latch == 0x9fc00u); /* << 2 = 0x27f000 */
    s22->displine = 0;
    s22->memaddr  = 0x27f800u;
    s22->fullchange = 1;
    svga_render_24bpp_highres(s22);

    /* Restore start address. */
    gr_write(nm22, 0x0e, 0x00);
    cr_write(nm22, 0x0c, 0x00);
    cr_write(nm22, 0x0d, 0x00);
}

/* -------- Group 4: Hardware Cursor -------- */
static void
test_group4_cursor(neomagic_t *nm22)
{
    svga_t *s22 = &nm22->svga;

    /* Default cursor address 0x0e9f -> 0x27f800. */
    CHECK(s22->hwcursor.addr == 0x27f800u);
    CHECK(gr_read(nm22, 0x85) == 0x9f && gr_read(nm22, 0x88) == 0x0e);

    /* Writing NM2093 cursor offset 0x100 must NOT alter NM2200 cursor. */
    mmio_writel_off(nm22, 0x104, 0x0123);
    CHECK(s22->hwcursor.x == 0);

    /* Writing NM2200 cursor offset 0x1000..0x1017 updates cursor & GR82/GR85/GR88. */
    mmio_writel_off(nm22, 0x1004, 16);
    mmio_writel_off(nm22, 0x1008, 20);
    mmio_writel_off(nm22, 0x100c, 0x0000ff); /* bg -> swapped to 0xff0000 */
    mmio_writel_off(nm22, 0x1010, 0x00ff00); /* fg -> 0x00ff00 */
    neomagic_mmio_write(nm22->mmio_base + 0x1000, 0x01, nm22);
    CHECK(s22->hwcursor.ena == 1 && (gr_read(nm22, 0x82) & 1) == 1);
    CHECK(s22->hwcursor.x == 16 && s22->hwcursor.y == 20);

    /* GR85/GR88 sync to cursor address: ((0x80 << 4) | 0x00) << 10 = 0x200000. */
    gr_write(nm22, 0x85, 0x80);
    gr_write(nm22, 0x88, 0x00);
    CHECK(s22->hwcursor.addr == 0x200000u);

    /* Place distinct cursor rows at 0x000000 vs 0x200000, 0x27f800, 0x27fc00. */
    memset(&s22->vram[0x000000], 0, 64);
    memset(&s22->vram[0x200000], 0, 64);
    s22->vram[0x200000 + 8] = 0x80; /* pixel 0 opaque fg */
    memset(&s22->vram[0x27f800], 0, 64);
    s22->vram[0x27f800 + 8] = 0xc0; /* pixel 0,1 opaque fg */
    memset(&s22->vram[0x27fc00], 0, 1024);
    s22->vram[0x27fc00 + 63 * 16 + 8] = 0x80; /* last row (row 63) inside 0x27ffff */

    const uint32_t bases[3] = { 0x200000u, 0x27f800u, 0x27fc00u };
    for (int i = 0; i < 3; i++) {
        memset(mock_monitor.target_buffer->line[10], 0, 1024 * sizeof(uint32_t));
        s22->hwcursor_latch.addr = bases[i] + (i == 2 ? 63u * 16u : 0u);
        s22->hwcursor_latch.x    = 16;
        s22->x_add               = 0;
        neomagic_cursor_draw(s22, 10);
        CHECK(mock_monitor.target_buffer->line[10][16] == 0x00ff00u);
        CHECK((mock_monitor.target_buffer->line[10][17] == 0x00ff00u) == (i == 1));
    }

    /* Invalid base 0x280000 must draw nothing. */
    memset(mock_monitor.target_buffer->line[10], 0x5a, 64 * sizeof(uint32_t));
    s22->hwcursor_latch.addr = 0x280000u;
    neomagic_cursor_draw(s22, 10);
    CHECK(mock_monitor.target_buffer->line[10][16] == 0x5a5a5a5au);
}

/* -------- Group 5: Overlay -------- */
static void
test_group5_overlay(neomagic_t *nm22)
{
    svga_t *s22 = &nm22->svga;

    gr_write(nm22, 0x90, 0x04); /* 24bpp for color-key test */
    s22->x_add    = 0;
    s22->hdisp    = 1024;
    s22->displine = 10;
    gr_write(nm22, 0xb1, 0x00);
    gr_write(nm22, 0xb2, 0x00); /* x1 = 0 */
    gr_write(nm22, 0xb3, 0x03); /* x2 = 3 (4 pixels) */
    gr_write(nm22, 0xb4, 0x00);
    gr_write(nm22, 0xb5, 10);   /* y1 = 10 */
    gr_write(nm22, 0xb6, 10);   /* y2 = 10 */
    gr_write(nm22, 0xba, 0x00);
    gr_write(nm22, 0xbb, 0x08); /* pitch = 16 bytes */
    gr_write(nm22, 0xc0, 0x10);
    gr_write(nm22, 0xc1, 0x00); /* hstep = 1.0 */
    gr_write(nm22, 0xc2, 0x10);
    gr_write(nm22, 0xc3, 0x00); /* vstep = 1.0 */

    /* RGB565 red (0xf800) at 0x200000 vs zero at 0x000000. */
    memset(&s22->vram[0x000000], 0, 16);
    s22->vram[0x200000] = 0x00;
    s22->vram[0x200001] = 0xf8;
    gr_write(nm22, 0xb0, NM_OVERLAY_ENABLE | NM_OVERLAY_RGB);
    gr_write(nm22, 0xb7, 0x10); /* 0x200000 >> 1 = 0x100000 */
    gr_write(nm22, 0xb8, 0x00);
    gr_write(nm22, 0xb9, 0x00);
    s22->overlay_latch = s22->overlay;
    memset(mock_monitor.target_buffer->line[10], 0x77, 16 * sizeof(uint32_t));
    neomagic_overlay_draw(s22, 10);
    CHECK(mock_monitor.target_buffer->line[10][0] == 0xff0000u);
    CHECK(mock_monitor.target_buffer->line[10][0] == 0xff0000u);

    /* Last valid RGB565 pixel at 0x27fffe draws; YUY2 at 0x27fffe skipped (needs 4 bytes). */
    s22->vram[0x27fffe] = 0x1f;
    s22->vram[0x27ffff] = 0x00; /* RGB565 blue = 0x0000ff */
    s22->overlay_latch.addr = 0x27fffeu;
    memset(mock_monitor.target_buffer->line[10], 0x11, 16 * sizeof(uint32_t));
    neomagic_overlay_draw(s22, 10);
    CHECK(mock_monitor.target_buffer->line[10][0] == 0x0000ffu);
    CHECK(mock_monitor.target_buffer->line[10][1] == 0x11111111u);

    gr_write(nm22, 0xb0, NM_OVERLAY_ENABLE); /* YUY2 */
    s22->overlay_latch.addr = 0x27fffeu;
    memset(mock_monitor.target_buffer->line[10], 0x22, 16 * sizeof(uint32_t));
    neomagic_overlay_draw(s22, 10);
    CHECK(mock_monitor.target_buffer->line[10][0] == 0x22222222u);

    /* Last valid YUY2 pair at 0x27fffc draws. */
    s22->vram[0x27fffc] = 0xeb;
    s22->vram[0x27fffd] = 0x80;
    s22->vram[0x27fffe] = 0xeb;
    s22->vram[0x27ffff] = 0x80;
    s22->overlay_latch.addr = 0x27fffcu;
    memset(mock_monitor.target_buffer->line[10], 0, 16 * sizeof(uint32_t));
    neomagic_overlay_draw(s22, 10);
    CHECK((mock_monitor.target_buffer->line[10][0] & 0xffffffu) == 0xffffffu);

    /* Invalid base 0x280000 skipped. */
    s22->overlay_latch.addr = 0x280000u;
    memset(mock_monitor.target_buffer->line[10], 0x33, 16 * sizeof(uint32_t));
    neomagic_overlay_draw(s22, 10);
    CHECK(mock_monitor.target_buffer->line[10][0] == 0x33333333u);

    /* 24bpp color-key match on XGA bottom-edge row 767 (0x23f400). */
    s22->vram[0x23f400] = 0x11; /* B */
    s22->vram[0x23f401] = 0x22; /* G */
    s22->vram[0x23f402] = 0x33; /* R */
    s22->vram[0x23f403] = 0x00;
    s22->vram[0x23f404] = 0x00;
    s22->vram[0x23f405] = 0x00;
    s22->memaddr_backup = 0x23f400u;
    gr_write(nm22, 0xc5, 0x33); /* R key */
    gr_write(nm22, 0xc6, 0x22); /* G key */
    gr_write(nm22, 0xc7, 0x11); /* B key */
    gr_write(nm22, 0xb0, NM_OVERLAY_ENABLE | NM_OVERLAY_KEYED | NM_OVERLAY_RGB);
    s22->overlay_latch.addr = 0x200000u;
    memset(mock_monitor.target_buffer->line[10], 0x44, 16 * sizeof(uint32_t));
    neomagic_overlay_draw(s22, 10);
    CHECK(mock_monitor.target_buffer->line[10][0] == 0xff0000u);
    CHECK(mock_monitor.target_buffer->line[10][1] == 0x44444444u);
}

/* -------- Group 6: Blitter -------- */
static void
test_group6_blitter(neomagic_t *nm22, neomagic_t *nm20)
{
    svga_t *s22 = &nm22->svga;

    /* NM2200 linear 8bpp fill across 0x1ff800..0x201800 without folding to 0. */
    s22->vram[0x000000] = 0x77;
    clear_changed(s22, nm22->vram_alloc);
    mmio_writel_off(nm22, 0x00, 0x21000000u);           /* linear 8bpp, trigger on DST */
    mmio_writel_off(nm22, NM_BLT_CONTROL, 0x600c0008u); /* solid fill SRCCOPY */
    mmio_writel_off(nm22, NM_BLT_FG, 0x0000abab);
    mmio_writel_off(nm22, NM_BLT_PITCH, 0x10000000u);   /* dst pitch = 0x1000 */
    mmio_writel_off(nm22, NM_BLT_EXTENT, 0x00020800u);  /* 2048 x 2 */
    mmio_writel_off(nm22, NM_BLT_DST, 0x001ff800u);
    CHECK(s22->vram[0x1ff800] == 0xab && s22->vram[0x200800] == 0xab && s22->vram[0x000000] == 0x77);
    check_dirty_range(s22, 0x1ff800, 0x0800);
    check_dirty_range(s22, 0x200800, 0x0800);

    /* NM2200 linear copy from 0x120000 to 0x200000 (high bits above 0x3fffff masked). */
    s22->vram[0x120000] = 0xde;
    s22->vram[0x120001] = 0xad;
    clear_changed(s22, nm22->vram_alloc);
    mmio_writel_off(nm22, 0x00, 0x22000000u);           /* linear 16bpp, trigger on DST */
    mmio_writel_off(nm22, NM_BLT_CONTROL, 0x600c0000u); /* linear copy SRCCOPY */
    mmio_writel_off(nm22, NM_BLT_PITCH, 0x00400040u);
    mmio_writel_off(nm22, NM_BLT_SRC, 0x80120000u);     /* masked by 0x3fffff -> 0x120000 */
    mmio_writel_off(nm22, NM_BLT_EXTENT, 0x00010001u);
    mmio_writel_off(nm22, NM_BLT_DST, 0xc0200000u);     /* masked by 0x3fffff -> 0x200000 */
    CHECK(s22->vram[0x200000] == 0xde && s22->vram[0x200001] == 0xad);
    check_dirty_range(s22, 0x200000, 2);

    /* Last valid 8bpp (0x27ffff) and 16bpp (0x27fffe). */
    mmio_writel_off(nm22, 0x00, 0x21000000u);
    mmio_writel_off(nm22, NM_BLT_CONTROL, 0x600c0008u);
    mmio_writel_off(nm22, NM_BLT_FG, 0x00003333);
    mmio_writel_off(nm22, NM_BLT_PITCH, 0x00040000u);
    mmio_writel_off(nm22, NM_BLT_EXTENT, 0x00010001u);
    mmio_writel_off(nm22, NM_BLT_DST, 0x0027ffffu);
    CHECK(s22->vram[0x27ffff] == 0x33);

    mmio_writel_off(nm22, 0x00, 0x22000000u);
    mmio_writel_off(nm22, NM_BLT_CONTROL, 0x600c0008u);
    mmio_writel_off(nm22, NM_BLT_FG, 0x000055aa);
    mmio_writel_off(nm22, NM_BLT_DST, 0x0027fffeu);
    CHECK(s22->vram[0x27fffe] == 0xaa && s22->vram[0x27ffff] == 0x55);

    /* First invalid (0x280000), unaligned 16bpp (0x27ffff), pitch overflow rejected. */
    memset(&s22->vram[0x280000], 0, 16);
    mmio_writel_off(nm22, 0x00, 0x21000000u);
    mmio_writel_off(nm22, NM_BLT_CONTROL, 0x600c0008u);
    mmio_writel_off(nm22, NM_BLT_FG, 0x00009999);
    mmio_writel_off(nm22, NM_BLT_DST, 0x00280000u);
    CHECK(s22->vram[0x280000] == 0x00);

    mmio_writel_off(nm22, 0x00, 0x22000000u);
    mmio_writel_off(nm22, NM_BLT_CONTROL, 0x600c0008u);
    mmio_writel_off(nm22, NM_BLT_DST, 0x0027ffffu);
    CHECK(s22->vram[0x27ffff] == 0x55 && s22->vram[0x280000] == 0x00);

    mmio_writel_off(nm22, 0x00, 0x21000000u);
    mmio_writel_off(nm22, NM_BLT_CONTROL, 0x600c0008u);
    mmio_writel_off(nm22, NM_BLT_PITCH, 0x20000000u);
    mmio_writel_off(nm22, NM_BLT_EXTENT, 0x00020001u);
    mmio_writel_off(nm22, NM_BLT_DST, 0x0027f000u);
    CHECK(s22->vram[0x27f000] != 0x99);

    /* Coordinate 1024-wide overflow rejected. */
    s22->vram[0x0003ff] = 0x00;
    s22->vram[0x000400] = 0x00;
    mmio_writel_off(nm22, NM_BLT_CONTROL, 0x620c1108u); /* xy fill, width=1024, 8bpp */
    mmio_writel_off(nm22, NM_BLT_DST, 0x000003ffu);
    mmio_writel_off(nm22, NM_BLT_EXTENT, 0x00010002u);
    CHECK(s22->vram[0x0003ff] == 0x00 && s22->vram[0x000400] == 0x00);

    /* NM2200 pattern & host transfer at 0x200000. */
    memset(&s22->vram[0x201000], 0x55, 8);
    mmio_writel_off(nm22, 0x00, 0x21000000u);
    mmio_writel_off(nm22, NM_BLT_CONTROL, 0x600c0060u); /* linear mono pattern, trigger DST */
    mmio_writel_off(nm22, NM_BLT_FG, 0x0000ffff);
    mmio_writel_off(nm22, NM_BLT_BG, 0x00000000);
    mmio_writel_off(nm22, NM_BLT_PITCH, 0x00100000u);
    mmio_writel_off(nm22, NM_BLT_SRC, 0x00201000u);
    mmio_writel_off(nm22, NM_BLT_EXTENT, 0x00010002u);
    mmio_writel_off(nm22, NM_BLT_DST, 0x00202000u);
    CHECK(s22->vram[0x202000] == 0x00 && s22->vram[0x202001] == 0xff);

    mmio_writel_off(nm22, 0x00, 0x21000000u);
    mmio_writel_off(nm22, NM_BLT_CONTROL, 0x600c0080u); /* linear host color transfer */
    mmio_writel_off(nm22, NM_BLT_PITCH, 0x00040000u);
    mmio_writel_off(nm22, NM_BLT_SRC, 0);
    mmio_writel_off(nm22, NM_BLT_EXTENT, 0x00010004u);
    mmio_writel_off(nm22, NM_BLT_DST, 0x0027fffcu);
    CHECK(nm22->transfer_active == 1);
    mmio_writel_off(nm22, NM_BLT_DATA, 0x44332211u);
    CHECK(nm22->transfer_active == 0 && s22->vram[0x27fffc] == 0x11 && s22->vram[0x27ffff] == 0x44);

    /* NM2093 contrast: 0x11fffe valid, 0x120000 rejected, 21-bit mask folds 0x200000 to 0. */
    mmio_writel_off(nm20, NM_BLT_CONTROL, 0x700c0208u);
    mmio_writel_off(nm20, NM_BLT_FG, 0x00001234);
    mmio_writel_off(nm20, NM_BLT_PITCH, 0x00040000u);
    mmio_writel_off(nm20, NM_BLT_EXTENT, 0x00010001u);
    mmio_writel_off(nm20, NM_BLT_DST, 0x0011fffeu);
    CHECK(nm20->svga.vram[0x11fffe] == 0x34 && nm20->svga.vram[0x11ffff] == 0x12);
    mmio_writel_off(nm20, NM_BLT_DST, 0x00120000u);
    CHECK(nm20->svga.vram[0x120000] == 0x00);
    mmio_writel_off(nm20, NM_BLT_DST, 0x00200000u);
    CHECK(nm20->svga.vram[0x000000] == 0x34 && nm20->svga.vram[0x000001] == 0x12);
}

/* -------- Group 7: PCI, BARs, subsystem lock, VGA alias, isolation -------- */
static uint32_t
pci_read32(neomagic_t *dev, int addr)
{
    return (uint32_t) neomagic_pci_read(0, addr, 1, dev)
        | ((uint32_t) neomagic_pci_read(0, addr + 1, 1, dev) << 8)
        | ((uint32_t) neomagic_pci_read(0, addr + 2, 1, dev) << 16)
        | ((uint32_t) neomagic_pci_read(0, addr + 3, 1, dev) << 24);
}

static void
pci_write32(neomagic_t *dev, int addr, uint32_t val)
{
    for (int i = 0; i < 4; i++)
        neomagic_pci_write(0, addr + i, 1, (uint8_t) (val >> (i * 8)), dev);
}

static void
test_group7_pci_and_isolation(neomagic_t *nm22)
{
    neomagic_reset(nm22);
    CHECK(pci_read32(nm22, 0x00) == 0x000510c8u);
    CHECK(neomagic_pci_read(0, 0x08, 1, nm22) == 0x20);
    CHECK(pci_read32(nm22, 0x2c) == 0x000510c8u);
    CHECK(pci_read32(nm22, 0x30) == 0x00000000u);

    /* BAR sizing masks: BAR0 16 MiB prefetchable, BAR1/2 4 MiB non-prefetchable. */
    pci_write32(nm22, 0x10, 0xffffffffu);
    pci_write32(nm22, 0x14, 0xffffffffu);
    pci_write32(nm22, 0x18, 0xffffffffu);
    pci_write32(nm22, 0x30, 0xffffffffu);
    CHECK(pci_read32(nm22, 0x10) == 0xff000008u);
    CHECK(pci_read32(nm22, 0x14) == 0xffc00000u);
    CHECK(pci_read32(nm22, 0x18) == 0xffc00000u);
    CHECK(pci_read32(nm22, 0x30) == 0x00000000u);

    /* PCI_COMMAND bit 2 (Bus Master) writable on NM2200. */
    neomagic_pci_write(0, 0x04, 1, 0x07, nm22);
    CHECK(neomagic_pci_read(0, 0x04, 1, nm22) == 0x07);

    /* Subsystem ID lock: locked write ignored, unlock via GR09=26, GR6E=0, GR6F|=80 writes 1014:00DD, relock blocks. */
    pci_write32(nm22, 0x2c, 0x00dd1014u);
    CHECK(pci_read32(nm22, 0x2c) == 0x000510c8u);

    gr_write(nm22, 0x09, 0x26);
    gr_write(nm22, 0x6e, 0x00);
    gr_write(nm22, 0x6f, 0x80);
    pci_write32(nm22, 0x2c, 0x00dd1014u);
    CHECK(pci_read32(nm22, 0x2c) == 0x00dd1014u);

    gr_write(nm22, 0x6f, 0x00);
    pci_write32(nm22, 0x2c, 0x12345678u);
    CHECK(pci_read32(nm22, 0x2c) == 0x00dd1014u);

    /* MMIO1 mapping from BAR1 and VGA I/O port alias at MMIO1 + 0x3ce/0x3cf. */
    pci_write32(nm22, 0x14, 0x49000000u);
    gr_write(nm22, 0x11, 0xc0);
    CHECK(nm22->mmio_base == 0x49000000u);
    neomagic_mmio_write(nm22->mmio_base + 0x3ce, 0x09, nm22);
    CHECK(neomagic_mmio_read(nm22->mmio_base + 0x3cf, nm22) == 0x26);

    /* No audio device: GR8E=7 -> GR8F bit 0 is 0 (and CR8E=7 -> CR8F bit 0 is 0). */
    gr_write(nm22, 0x8e, 0x07);
    CHECK((gr_read(nm22, 0x8f) & 0x01) == 0);
    cr_write(nm22, 0x8e, 0x07);
    neomagic_out(0x3d4, 0x8f, nm22);
    CHECK((neomagic_in(0x3d5, nm22) & 0x01) == 0);

    /* NM2093 + DSTN isolation. */
    CHECK(nm22->dstn == NULL);
    CHECK(neomagic_dstn_get(&mock_monitor, NULL, NULL) == 0);

    /* Fail-closed checks: standalone NM2200 without BIOS config and unknown model. */
    mock_cfg_bios = NULL;
    const device_t nm22_addin = { .name = "NM2200 test", .internal_name = "nm2200_test", .local = NEOMAGIC_NM2200 };
    const device_t nm_unknown = { .name = "Unknown", .internal_name = "nm_unknown", .local = 99 };
    CHECK(neomagic_init(&nm22_addin) == NULL);
    CHECK(neomagic_init(&nm_unknown) == NULL);
    mock_cfg_bios = "380d";
}

static uint8_t
cr_read(neomagic_t *dev, uint8_t idx)
{
    neomagic_out(0x3d4, idx, dev);
    return neomagic_in(0x3d5, dev);
}

/* -------- Group 8: B5 CR8E/CR8F bank, NM2200 3-byte VCLK, standalone device -------- */
static void
test_group8_b5_registers_and_device(neomagic_t *nm22, neomagic_t *nm20)
{
    /* 1. CR8E/CR8F indirect scratchpad bank on NM2200 (unlocked). */
    neomagic_reset(nm22);
    gr_write(nm22, 0x09, 0x26);
    for (uint8_t idx = 0; idx <= 9; idx++) {
        cr_write(nm22, 0x8e, idx);
        cr_write(nm22, 0x8f, (uint8_t) (0x30u + idx * 7u));
    }
    cr_write(nm22, 0x8e, 0x0f);
    cr_write(nm22, 0x8f, 0xa5);
    for (uint8_t idx = 0; idx <= 9; idx++) {
        cr_write(nm22, 0x8e, idx);
        CHECK(cr_read(nm22, 0x8f) == (uint8_t) (0x30u + idx * 7u));
    }
    cr_write(nm22, 0x8e, 0x0f);
    CHECK(cr_read(nm22, 0x8f) == 0xa5);
    cr_write(nm22, 0x8e, 0x07);
    CHECK((cr_read(nm22, 0x8f) & 0x01) == 0x01);

    /* Reset clears the entire CR8E/CR8F scratchpad bank. */
    neomagic_reset(nm22);
    gr_write(nm22, 0x09, 0x26);
    for (uint8_t idx = 0; idx <= 0x0f; idx++) {
        cr_write(nm22, 0x8e, idx);
        CHECK(cr_read(nm22, 0x8f) == 0x00);
    }

    /* NM2093 is unaffected: CR8F remains a single direct crtc[0x8f] byte. */
    neomagic_reset(nm20);
    gr_write(nm20, 0x09, 0x26);
    cr_write(nm20, 0x8e, 0x01);
    cr_write(nm20, 0x8f, 0x55);
    cr_write(nm20, 0x8e, 0x02);
    CHECK(cr_read(nm20, 0x8f) == 0x55);

    /* 2. NM2200 3-byte extended VCLK (CRT-only so panel lock does not override freq). */
    const double saved_cpuclock = cpuclock;
    cpuclock                    = 133333333.0;

    neomagic_reset(nm22);
    gr_write(nm22, 0x09, 0x26);
    gr_write(nm22, 0x20, 0x01); /* CRT-only */
    neomagic_out(0x3c2, 0x03, nm22); /* miscout clock select 0 */

    /* 0d 08 03 -> N=13, D=3, div=2 -> 25.05681675 MHz */
    gr_write(nm22, 0x98, 0x0d);
    gr_write(nm22, 0x8e, 0x08);
    gr_write(nm22, 0x9c, 0x03);
    uint64_t exp_25 = (uint64_t) ((cpuclock * (double) (1ULL << 32)) / (14318181.0 * 14.0 / 8.0));
    CHECK(llabs((long long) (nm22->svga.clock - exp_25)) <= 1024);

    /* Clearing GR8E bit 3 removes /2 -> frequency doubles (clock halves). */
    gr_write(nm22, 0x8e, 0x00);
    uint64_t exp_50 = (uint64_t) ((cpuclock * (double) (1ULL << 32)) / (14318181.0 * 14.0 / 4.0));
    CHECK(llabs((long long) (nm22->svga.clock - exp_50)) <= 1024);

    /* VCLK1 (miscout 0x04) uses GR8E high nibble: 51 08 08 -> N=81, D=8, div=2 -> 65.227 MHz */
    neomagic_out(0x3c2, 0x07, nm22);
    gr_write(nm22, 0x99, 0x51);
    gr_write(nm22, 0x8e, 0x80);
    gr_write(nm22, 0x9d, 0x08);
    uint64_t exp_65 = (uint64_t) ((cpuclock * (double) (1ULL << 32)) / (14318181.0 * 82.0 / 18.0));
    CHECK(llabs((long long) (nm22->svga.clock - exp_65)) <= 1024);

    /* VCLK2 (miscout 0x08) uses GR8F low nibble: 34 00 06 -> N=52, D=6, div=1 -> 108.409 MHz */
    neomagic_out(0x3c2, 0x0b, nm22);
    gr_write(nm22, 0x9a, 0x34);
    gr_write(nm22, 0x8f, 0x00);
    gr_write(nm22, 0x9e, 0x06);
    uint64_t exp_108 = (uint64_t) ((cpuclock * (double) (1ULL << 32)) / (14318181.0 * 53.0 / 7.0));
    CHECK(llabs((long long) (nm22->svga.clock - exp_108)) <= 1024);

    /* Extended numerator bits (ext & 0x07) extend N above 255: GR98=0x00, GR8E=0x01 -> N=256, D=15 -> 230.0 MHz */
    neomagic_out(0x3c2, 0x03, nm22);
    gr_write(nm22, 0x98, 0x00);
    gr_write(nm22, 0x8e, 0x01);
    gr_write(nm22, 0x9c, 0x0f);
    uint64_t exp_ext = (uint64_t) ((cpuclock * (double) (1ULL << 32)) / (14318181.0 * 257.0 / 16.0));
    CHECK(llabs((long long) (nm22->svga.clock - exp_ext)) <= 1024);

    /* NM2093 still uses GR98 bit 7 as /2 post-divider. */
    neomagic_reset(nm20);
    gr_write(nm20, 0x09, 0x26);
    gr_write(nm20, 0x20, 0x01);
    neomagic_out(0x3c2, 0x03, nm20);
    gr_write(nm20, 0x98, 0x8d);
    gr_write(nm20, 0x9c, 0x03);
    CHECK(llabs((long long) (nm20->svga.clock - exp_25)) <= 1024);
    gr_write(nm20, 0x98, 0x0d);
    CHECK(llabs((long long) (nm20->svga.clock - exp_50)) <= 1024);

    cpuclock = saved_cpuclock;

    /* 3. Standalone neomagic_nm2200_device metadata, ROM BAR, and DSTN exclusion. */
    CHECK(neomagic_nm2200_device.local == NEOMAGIC_NM2200);
    CHECK((neomagic_nm2200_device.local & NEOMAGIC_ONBOARD) == 0);
    mock_cfg_panel = 0;
    mock_cfg_bios  = "380z";
    neomagic_t *nm22_ext = neomagic_init(&neomagic_nm2200_device);
    CHECK(nm22_ext != NULL);
    CHECK(nm22_ext->onboard == 0);
    CHECK(nm22_ext->dstn == NULL);
    CHECK(nm22_ext->rom.rom != NULL && nm22_ext->rom.sz == 0x10000);
    pci_write32(nm22_ext, 0x30, 0xffffffffu);
    CHECK(pci_read32(nm22_ext, 0x30) == 0xffff0001u);
    CHECK(neomagic_dstn_get(&mock_monitor, NULL, NULL) == 0);
    neomagic_close(nm22_ext);

    /* Confirm standalone NM2200 fails closed if bios config is NULL. */
    mock_cfg_bios = NULL;
    CHECK(neomagic_init(&neomagic_nm2200_device) == NULL);
    mock_cfg_bios = "380d";

    /* 4. Model-aware panel size table (NM2200 60020.bin 0xA7B6 vs NM2093). */
    static const int exp_2200[8][2] = {
        { 1280, 1024 }, { 1280, 1024 },
        { 1024,  768 }, { 1024,  768 }, { 1024, 768 },
        {  800,  600 }, {  800,  600 }, {  800, 600 },
    };
    static const int exp_2093[8][2] = {
        { 1024, 768 }, { 1024, 768 },
        {  800, 600 }, {  800, 600 },
        {  640, 480 }, {  640, 480 },
        {  800, 600 }, {  800, 600 },
    };
    for (uint8_t pid = 0; pid < 8; pid++) {
        int pw = 0, ph = 0;
        neomagic_panel_size(NEOMAGIC_NM2200, pid, &pw, &ph);
        CHECK(pw == exp_2200[pid][0] && ph == exp_2200[pid][1]);
        neomagic_panel_size(NEOMAGIC_NM2093, pid, &pw, &ph);
        CHECK(pw == exp_2093[pid][0] && ph == exp_2093[pid][1]);
    }
}

/* -------- Group 9: NM2160 (128XD) identity, BARs, aliases, cursor, SR08-1Fh, bus master -------- */
static void
test_group9_nm2160(neomagic_t *nm20)
{
    mock_cfg_panel = 3;
    neomagic_t *xd = neomagic_init(&neomagic_nm2160_onboard_device);
    CHECK(xd != NULL);
    CHECK(xd->model == NEOMAGIC_NM2160 && xd->onboard);
    CHECK(xd->rom.rom == NULL);
    CHECK(xd->svga.vram_max == 0x200000);
    CHECK(xd->dstn == NULL);

    /* Identity and reset values. */
    CHECK(pci_read32(xd, 0x00) == 0x000410c8u);
    CHECK(neomagic_pci_read(0, 0x08, 1, xd) == 0x01);
    CHECK(pci_read32(xd, 0x2c) == 0x000410c8u);
    CHECK(pci_read32(xd, 0x30) == 0x00000000u);
    neomagic_out(0x3c2, 0x03, xd);
    gr_write(xd, 0x09, 0x26);
    neomagic_out(0x3d4, 0x1a, xd);
    CHECK(neomagic_in(0x3d5, xd) == 0x44);
    CHECK(gr_read(xd, 0x85) == 0x7f && gr_read(xd, 0x86) == 0x7f);
    CHECK(gr_read(xd, 0x88) == 0x0c && gr_read(xd, 0x89) == 0x0e);
    CHECK(xd->svga.hwcursor.addr == 0x1ff000u);

    /* CR25 bit 5 is the CRT sense (set: no external monitor), as on the NM2200; the NM2093 keeps the stored bit. */
    {
        const int saved_xd = xd->monitor, saved_nm20 = nm20->monitor;

        neomagic_out(0x3d4, 0x25, xd);
        neomagic_out(0x3d5, 0x00, xd);
        xd->monitor = 0;
        CHECK((neomagic_in(0x3d5, xd) & 0x20) == 0x20);
        xd->monitor = 1;
        CHECK((neomagic_in(0x3d5, xd) & 0x20) == 0x00);
        neomagic_out(0x3d5, 0x20, xd);
        CHECK((neomagic_in(0x3d5, xd) & 0x20) == 0x00);
        xd->monitor = saved_xd;
        neomagic_out(0x3d5, 0x00, xd);

        neomagic_out(0x3c2, 0x03, nm20);
        gr_write(nm20, 0x09, 0x26);
        neomagic_out(0x3d4, 0x25, nm20);
        neomagic_out(0x3d5, 0x00, nm20);
        nm20->monitor = 0;
        CHECK((neomagic_in(0x3d5, nm20) & 0x20) == 0x00);
        nm20->monitor = saved_nm20;
    }

    /* BAR sizing: BAR0 16 MiB prefetchable, BAR1 2 MiB, BAR2 1 MiB; no ROM BAR on board. */
    pci_write32(xd, 0x10, 0xffffffffu);
    pci_write32(xd, 0x14, 0xffffffffu);
    pci_write32(xd, 0x18, 0xffffffffu);
    pci_write32(xd, 0x30, 0xffffffffu);
    CHECK(pci_read32(xd, 0x10) == 0xff000008u);
    CHECK(pci_read32(xd, 0x14) == 0xffe00000u);
    CHECK(pci_read32(xd, 0x18) == 0xfff00000u);
    CHECK(pci_read32(xd, 0x30) == 0x00000000u);
    neomagic_pci_write(0, 0x04, 1, 0x07, xd);
    CHECK(neomagic_pci_read(0, 0x04, 1, xd) == 0x07);

    /* Subsystem lock as written by the 380XD BIOS (INT 15h 5F10h): 1014:00BAh. */
    pci_write32(xd, 0x2c, 0x00ba1014u);
    CHECK(pci_read32(xd, 0x2c) == 0x000410c8u);
    gr_write(xd, 0x6e, 0x00);
    gr_write(xd, 0x6f, 0x80);
    pci_write32(xd, 0x2c, 0x00ba1014u);
    gr_write(xd, 0x6f, 0x00);
    CHECK(pci_read32(xd, 0x2c) == 0x00ba1014u);

    /* The MMX board's layout: BAR0 48000000h, BAR1 49200000h, BAR2 49000000h. */
    pci_write32(xd, 0x10, 0x48000000u);
    pci_write32(xd, 0x14, 0x49200000u);
    pci_write32(xd, 0x18, 0x49000000u);
    gr_write(xd, 0x11, 0x80);
    CHECK(!xd->mmio_mapping.enable && !xd->mmio2_mapping.enable);
    gr_write(xd, 0x11, 0xc0);
    CHECK(xd->mmio_base == 0x49200000u && xd->mmio_mapping.enable && xd->mmio_mapping.size == 0x200000);
    CHECK(xd->mmio2_mapping.enable && xd->mmio2_mapping.base == 0x49000000u && xd->mmio2_mapping.size == 0x100000);
    neomagic_pci_write(0, 0x04, 1, 0x05, xd);
    CHECK(!xd->mmio_mapping.enable && !xd->mmio2_mapping.enable);
    neomagic_pci_write(0, 0x04, 1, 0x07, xd);

    /* BAR2 VGA alias: GR index/data and DAC; other offsets read FFh. MMIO1 has no alias. */
    neomagic_mmio2_writew(0x49000000u + 0x3ce, 0x5a30, xd);
    CHECK(gr_read(xd, 0x30) == 0x5a);
    neomagic_mmio2_write(0x49000000u + 0x3ce, 0x30, xd);
    CHECK(neomagic_mmio2_read(0x49000000u + 0x3cf, xd) == 0x5a);
    CHECK(neomagic_mmio2_read(0x49000000u + 0x3bf, xd) == 0xff);
    CHECK(neomagic_mmio2_read(0x49000000u + 0x3e0, xd) == 0xff);
    neomagic_mmio_write(xd->mmio_base + 0x3ce, 0x31, xd);
    neomagic_mmio_write(xd->mmio_base + 0x3cf, 0x77, xd);
    CHECK(gr_read(xd, 0x31) == 0x00);

    /* Cursor registers at MMIO+100h (not +1000h); the address register mirrors GR85/GR88. */
    neomagic_mmio_write(xd->mmio_base + 0x104, 0x20, xd);
    neomagic_mmio_write(xd->mmio_base + 0x108, 0x10, xd);
    CHECK(xd->svga.hwcursor.x == 0x20 && xd->svga.hwcursor.y == 0x10);
    neomagic_mmio_write(xd->mmio_base + 0x114, 0x7e, xd);
    CHECK(gr_read(xd, 0x85) == 0x7e);
    CHECK(xd->svga.hwcursor.addr == (((0x7eu << 4) | 0x0cu) << 10));
    gr_write(xd, 0x85, 0x7f);
    CHECK(xd->svga.hwcursor.addr == 0x1ff000u);

    /* SR08-1Fh are storage on the NM2160; SR05-07h still read zero; the NM2093 keeps none. */
    for (uint8_t i = 0x05; i <= 0x1f; i++) {
        neomagic_out(0x3c4, i, xd);
        neomagic_out(0x3c5, (uint8_t) (0xa0 + i), xd);
    }
    for (uint8_t i = 0x05; i <= 0x1f; i++) {
        neomagic_out(0x3c4, i, xd);
        CHECK(neomagic_in(0x3c5, xd) == ((i >= 0x08) ? (uint8_t) (0xa0 + i) : 0x00));
    }
    neomagic_mmio2_writew(0x49000000u + 0x3c4, 0x330a, xd);
    neomagic_out(0x3c4, 0x0a, xd);
    CHECK(neomagic_in(0x3c5, xd) == 0x33);
    neomagic_out(0x3c4, 0x08, nm20);
    neomagic_out(0x3c5, 0x55, nm20);
    CHECK(neomagic_in(0x3c5, nm20) == 0x00);
    neomagic_reset(xd);
    neomagic_out(0x3c4, 0x1c, xd);
    CHECK(neomagic_in(0x3c5, xd) == 0x00);

    /* 380XD, measured: the subsystem ID survives the reset that ends a suspend. */
    xd->pci_subsys_vendor = 0x1014;
    xd->pci_subsys_id     = 0x00ba;
    acpi_external_resume  = 1;
    neomagic_reset(xd);
    acpi_external_resume = 0;
    CHECK(pci_read32(xd, 0x2c) == 0x00ba1014u);
    neomagic_reset(xd);
    CHECK(pci_read32(xd, 0x2c) == 0x000410c8u);

    /* Bus-master registers latch (the driver's enable sequence); no DMA. */
    pci_write32(xd, 0x14, 0x49200000u);
    gr_write(xd, 0x09, 0x26);
    gr_write(xd, 0x11, 0xc0);
    neomagic_mmio_writel(xd->mmio_base + 0x80, 0x00ff0f04u, xd);
    neomagic_mmio_writel(xd->mmio_base + 0x88, 0x00123000u, xd);
    CHECK(neomagic_mmio_readl(xd->mmio_base + 0x80, xd) == 0x00ff0f04u);
    CHECK(neomagic_mmio_readl(xd->mmio_base + 0x88, xd) == 0x00123000u);
    CHECK(neomagic_mmio_readw(xd->mmio_base + 0x8e, xd) == 0x0000);
    neomagic_mmio_writew(xd->mmio_base + 0x8e, 0x0010, xd);
    CHECK(neomagic_mmio_readw(xd->mmio_base + 0x8e, xd) == 0x0010);
    CHECK(xd->bm_ctrl == 0 && xd->bm_tail == 0);
    neomagic_close(xd);

    /* Panel sizes from the 380XD VBIOS table. */
    static const int exp_2160[8][2] = {
        { 1024, 768 }, { 800, 600 }, { 800, 600 }, { 800, 600 },
        {  640, 480 }, { 800, 600 }, { 800, 600 }, { 800, 600 },
    };
    for (uint8_t pid = 0; pid < 8; pid++) {
        int pw = 0, ph = 0;
        neomagic_panel_size(NEOMAGIC_NM2160, pid, &pw, &ph);
        CHECK(pw == exp_2160[pid][0] && ph == exp_2160[pid][1]);
    }

    /* Standalone card: ROM BAR, VBIOS required. */
    mock_cfg_bios = "380xd";
    neomagic_t *xd_ext = neomagic_init(&neomagic_nm2160_device);
    CHECK(xd_ext != NULL && !xd_ext->onboard);
    CHECK(xd_ext->rom.rom != NULL && xd_ext->rom.sz == 0x10000);
    pci_write32(xd_ext, 0x30, 0xffffffffu);
    CHECK(pci_read32(xd_ext, 0x30) == 0xffff0001u);
    neomagic_close(xd_ext);
    mock_cfg_bios = NULL;
    CHECK(neomagic_init(&neomagic_nm2160_device) == NULL);
    mock_cfg_bios = "380d";

    /* The NM2093 still has one BAR and no subsystem ID. */
    CHECK(pci_read32(nm20, 0x14) == 0 && pci_read32(nm20, 0x18) == 0 && pci_read32(nm20, 0x2c) == 0);
}

static const uint32_t *
overlay_line(svga_t *s, int width, int line)
{
    s->hdisp         = width; /* the GR writes recalculate timings */
    s->x_add         = 0;
    s->displine      = line;
    s->overlay_latch = s->overlay;
    memset(mock_monitor.target_buffer->line[line], 0x33, 64 * sizeof(uint32_t));
    neomagic_overlay_draw(s, line);
    return mock_monitor.target_buffer->line[line];
}

/* The overlay as measured on a 380XD (XDPAN): first line, fetch length, blending and brightness. */
static void
test_nm2160_overlay(neomagic_t *xd)
{
    static const uint16_t lines[3][2] = { { 0x001f, 0x001f }, { 0x0000, 0xf800 }, { 0x07e0, 0x07e0 } };
    svga_t               *s           = &xd->svga;
    const uint8_t         gr20        = xd->gr[0x20];
    const uint32_t       *p;

    memset(&s->vram[0x150000], 0xff, 0x400);
    for (int y = 0; y < 3; y++)
        for (int x = 0; x < 32; x++) {
            s->vram[0x150000 + y * 256 + 2 * x]     = lines[y][x & 1];
            s->vram[0x150000 + y * 256 + 2 * x + 1] = lines[y][x & 1] >> 8;
        }
    gr_write(xd, 0x20, 0x02);
    static const uint8_t regs[][2] = { { 0xb1, 0 }, { 0xb2, 0 }, { 0xb3, 63 }, { 0xb4, 0 }, { 0xb5, 10 }, { 0xb6, 41 }, { 0xb7, 0x0a }, { 0xb8, 0x80 }, { 0xb9, 0 }, { 0xba, 0 }, { 0xbb, 128 }, { 0xbc, 0 }, { 0xc0, 0x10 }, { 0xc1, 0 }, { 0xc2, 0x10 }, { 0xc3, 0 }, { 0xc4, 0 }, { 0xb0, NM_OVERLAY_ENABLE | NM_OVERLAY_RGB } };
    for (unsigned i = 0; i < sizeof(regs) / sizeof(regs[0]); i++)
        gr_write(xd, regs[i][0], regs[i][1]);

    /* The first source line shows at 640 pixels, the second at 800; without the LCD always the first. */
    CHECK(overlay_line(s, 640, 10)[0] == 0x0000ffu);
    p = overlay_line(s, 800, 10);
    CHECK(p[0] == 0 && p[1] == 0xff0000u && p[7] == 0xff0000u);
    CHECK(p[9] == 0 && p[63] == 0); /* GRbc = 0: eight pixels */
    gr_write(xd, 0xbc, 1);
    p = overlay_line(s, 800, 10);
    CHECK(p[9] == 0xff0000u && p[15] == 0xff0000u && p[17] == 0);
    CHECK(overlay_line(s, 800, 11)[0] == 0x00ff00u);
    gr_write(xd, 0x20, 0x01);
    CHECK(overlay_line(s, 800, 10)[0] == 0x0000ffu);
    gr_write(xd, 0x20, 0x02);

    /* GRc4 is signed and moves red only. */
    gr_write(xd, 0xc4, 0x18);
    p = overlay_line(s, 800, 10);
    CHECK(p[0] == 0x180000u && p[1] == 0xff0000u && overlay_line(s, 800, 11)[0] == 0x18ff00u);
    gr_write(xd, 0xc4, 0x80);
    p = overlay_line(s, 800, 10);
    CHECK(p[0] == 0 && p[1] == 0x7f0000u);
    gr_write(xd, 0xc4, 0);

    /* Bit 7 changes nothing; a step of 2000h acts as zero; 3:2 blends in eighths: 5/8, then 2/8 away. */
    gr_write(xd, 0xb0, NM_OVERLAY_ENABLE | NM_OVERLAY_RGB | NM_OVERLAY_RGB555);
    CHECK(overlay_line(s, 800, 10)[1] == 0xff0000u);
    gr_write(xd, 0xc0, 0x20);
    CHECK(overlay_line(s, 800, 11)[20] == 0x00ff00u && overlay_line(s, 800, 10)[21] == 0);
    gr_write(xd, 0xc0, 0x0a);
    gr_write(xd, 0xc1, 0xab);
    p = overlay_line(s, 800, 10);
    CHECK(p[0] == 0 && p[1] == (uint32_t) (255 * 5 / 8) << 16 && p[2] == (uint32_t) (255 * 6 / 8) << 16);

    /* Above 1000h each pixel still moves on by one, blended with the next. */
    gr_write(xd, 0xc0, 0x18);
    gr_write(xd, 0xc1, 0x00);
    p = overlay_line(s, 800, 10);
    CHECK(p[0] == 0 && p[1] == (uint32_t) (255 * 4 / 8) << 16 && p[2] == 0 && p[3] == p[1]);
    gr_write(xd, 0xc0, 0x10);

    /* Vertically, one step is counted before the first line at 800 pixels; 1800h shows lines twice. */
    gr_write(xd, 0xc2, 0x08);
    CHECK(overlay_line(s, 800, 10)[0] == 0x0000ffu && overlay_line(s, 800, 11)[0] == 0);
    CHECK(overlay_line(s, 800, 12)[0] == 0 && overlay_line(s, 800, 13)[0] == 0x00ff00u);
    CHECK(overlay_line(s, 640, 11)[0] == 0x0000ffu && overlay_line(s, 640, 12)[0] == 0);
    gr_write(xd, 0xc2, 0x18);
    CHECK(overlay_line(s, 800, 10)[0] == 0 && overlay_line(s, 800, 11)[0] == 0 && overlay_line(s, 800, 12)[0] == 0x00ff00u);
    gr_write(xd, 0xc2, 0x10);

    /* Unused register bits read back as zero. */
    static const uint8_t masks[][2] = { { 0xb1, 0x77 }, { 0xb4, 0x33 }, { 0xb7, 0x0f }, { 0xba, 0x07 }, { 0xbc, 0xff }, { 0xbd, 0x07 }, { 0xc0, 0x1f }, { 0xc2, 0x1f }, { 0xc4, 0xff } };
    for (unsigned i = 0; i < sizeof(masks) / sizeof(masks[0]); i++) {
        const uint8_t old = xd->gr[masks[i][0]];
        gr_write(xd, masks[i][0], 0xff);
        CHECK(xd->gr[masks[i][0]] == masks[i][1]);
        gr_write(xd, masks[i][0], old);
    }

    /* Expanded, the steps count panel pixels and lines, from panel column floor(1.25 * x - 0.75). */
    const int     scaling = xd->panel_scaling;
    const uint8_t gr30    = xd->gr[0x30];
    const int     vdisp   = s->vdisp;
    gr_write(xd, 0xb2, 16);
    gr_write(xd, 0xbc, 7);
    xd->panel_scaling = 1;
    xd->gr[0x30]      = 0xc2;
    s->vdisp          = 480;
    overlay_line(s, 640, 10);
    s->vdisp = 480;
    overlay_line(s, 640, 12);
    CHECK(xd->panel_layer && xd->panel_layer_used[13] && !xd->panel_layer_used[14] && xd->panel_layer_used[15] && xd->panel_layer_used[16]);
    for (int x = 0; x < 50; x++)
        CHECK(xd->panel_layer[13 * 800 + x] == ((x < 19) ? 0 : (NM_PANEL_LAYER_SET | 0x0000ffu)));
    CHECK(xd->panel_layer[15 * 800 + 19] == (NM_PANEL_LAYER_SET | 0x00ff00u));
    CHECK((xd->panel_layer[15 * 800 + 78] & NM_PANEL_LAYER_SET) && !xd->panel_layer[15 * 800 + 79]);
    neomagic_panel_layer_show(xd, mock_monitor.target_buffer, 800, 600, 0);
    CHECK(!xd->panel_layer_used[13] && !xd->panel_layer_used[15]);
    xd->panel_scaling = scaling;
    xd->gr[0x30]      = gr30;
    s->vdisp          = vdisp;
    gr_write(xd, 0xb2, 0);
    gr_write(xd, 0xbc, 0);

    /* YUY2: GRc4 goes to Y, clamped before the conversion (black 16 and yellow 210/16/146 at 40h). */
    static const uint8_t yuy2[8] = { 16, 128, 16, 128, 210, 16, 210, 146 };
    memcpy(&s->vram[0x150100], yuy2, sizeof(yuy2));
    gr_write(xd, 0xc0, 0x10);
    gr_write(xd, 0xc1, 0x00);
    gr_write(xd, 0xc4, 0x40);
    gr_write(xd, 0xb0, NM_OVERLAY_ENABLE);
    p = overlay_line(s, 800, 10);
    CHECK(p[0] == 0x4b4b4bu && (p[2] & 0xffff00u) == 0xffff00u && (p[2] & 0xff) == 0x34);
    gr_write(xd, 0xb0, 0);
    gr_write(xd, 0xc4, 0);
    gr_write(xd, 0x20, gr20);
}

/* -------- Group 10 (B4): NM2160 2 MiB addressing via CPU, banking, scanout, cursor, overlay, blitter --------
 * The NM2093 limit at 0x120000 must not apply. Above 2 MiB the addresses fold [M: 380XD]. */
static void
render_row_check(svga_t *s, uint32_t row, uint32_t stride, int bpp24, const uint8_t *src, uint32_t width)
{
    s->displine       = (int) row;
    s->memaddr        = row * stride;
    s->firstline_draw = 2000;
    if (bpp24)
        svga_render_24bpp_highres(s);
    else
        svga_render_16bpp_highres(s);
    CHECK(s->firstline_draw == (int) row);
    uint32_t *line = mock_monitor.target_buffer->line[row + (uint32_t) s->y_add] + s->x_add;
    for (uint32_t x = 0; x < width; x++) {
        uint32_t expect;
        if (bpp24)
            expect = src[3 * x] | ((uint32_t) src[3 * x + 1] << 8) | ((uint32_t) src[3 * x + 2] << 16);
        else
            expect = mock_16to32_buf[src[2 * x] | ((uint32_t) src[2 * x + 1] << 8)];
        CHECK(line[x] == expect);
    }
}

static void
test_group10_nm2160_addressing(void)
{
    mock_cfg_panel = 3;
    neomagic_t *xd = neomagic_init(&neomagic_nm2160_onboard_device);
    CHECK(xd != NULL);
    svga_t *s = &xd->svga;
    setup_card_basic(xd, 1);
    neomagic_pci_write(0, 0x14, 1, 0x00, xd);
    neomagic_pci_write(0, 0x15, 1, 0x00, xd);
    neomagic_pci_write(0, 0x16, 1, 0x20, xd);
    neomagic_pci_write(0, 0x17, 1, 0x49, xd); /* BAR1 0x49200000 */
    neomagic_pci_write(0, 0x04, 1, 0x07, xd);
    gr_write(xd, 0x11, 0xc0);
    CHECK(xd->mmio_base == 0x49200000u);
    CHECK(xd->vram_size == 0x200000 && xd->vram_alloc == 0x200000);

    /* CPU LFB: both sides of 0x120000 and of 0x200000; last byte; crossing words and dwords. */
    clear_changed(s, xd->vram_alloc);
    neomagic_write_linear(0x000000, 0x11, s);
    neomagic_write_linear(0x11ffff, 0x22, s);
    neomagic_write_linear(0x120000, 0x33, s);
    neomagic_write_linear(0x1fffff, 0x44, s);
    CHECK(neomagic_read_linear(0x000000, s) == 0x11);
    CHECK(neomagic_read_linear(0x11ffff, s) == 0x22);
    CHECK(neomagic_read_linear(0x120000, s) == 0x33 && s->vram[0x120000] == 0x33);
    CHECK(neomagic_read_linear(0x1fffff, s) == 0x44 && s->vram[0x1fffff] == 0x44);
    CHECK(s->changedvram[0x11f] == 2 && s->changedvram[0x120] == 2 && s->changedvram[0x1ff] == 2);
    CHECK(neomagic_read_linear(0x200000, s) == 0x11);            /* folds [M] */
    CHECK(neomagic_read_linear(0x3fffff, s) == 0x44);
    neomagic_write_linear(0x200001, 0x5a, s);
    CHECK(s->vram[0x000001] == 0x5a);
    neomagic_writel_linear(0x11fffe, 0xa1b2c3d4u, s);           /* NM2093 gives 0xffffc3d4 here */
    CHECK(neomagic_readl_linear(0x11fffe, s) == 0xa1b2c3d4u);
    neomagic_writew_linear(0x11ffff, 0x89ab, s);
    CHECK(neomagic_readw_linear(0x11ffff, s) == 0x89ab && s->vram[0x11ffff] == 0xab && s->vram[0x120000] == 0x89);
    neomagic_writel_linear(0x1ffffc, 0x12345678u, s);
    CHECK(neomagic_readl_linear(0x1ffffc, s) == 0x12345678u && s->vram[0x1fffff] == 0x12);

    /* Banked: GR15 0x47/0x48 cross 0x120000, 0x7f ends at 0x1fffff, 0x80 folds to 0 [I]. */
    gr_write(xd, 0x15, 0x47);
    neomagic_write(0xa3fff, 0x21, s);
    CHECK(s->vram[0x11ffff] == 0x21);
    gr_write(xd, 0x15, 0x48);
    neomagic_write(0xa0000, 0x32, s);
    CHECK(neomagic_read(0xa0000, s) == 0x32 && s->vram[0x120000] == 0x32);
    gr_write(xd, 0x15, 0x7f);
    clear_changed(s, xd->vram_alloc);
    neomagic_write(0xa3fff, 0x43, s);
    CHECK(neomagic_read(0xa3fff, s) == 0x43 && s->vram[0x1fffff] == 0x43 && s->changedvram[0x1ff] == 2);
    neomagic_writew(0xa0fff, 0x1122, s);
    CHECK(s->vram[0x1fcfff] == 0x22 && s->vram[0x1fd000] == 0x11);
    CHECK(s->changedvram[0x1fc] == 2 && s->changedvram[0x1fd] == 2);
    s->vram[0x000000] = 0x19;
    gr_write(xd, 0x15, 0x80);
    CHECK(neomagic_read(0xa0000, s) == 0x19);
    gr_write(xd, 0x15, 0x00);

    /* Scanout: bottom rows of 800x600x24 (row 599 at 0x15f0a0) and 1024x768x16 (row 767 at 0x17f800),
     * written through the LFB with dirty tracking only. */
    static uint8_t row24[2400], row16[2048];
    for (uint32_t x = 0; x < 800; x++) {
        row24[3 * x]     = (uint8_t) (0x80 + (x & 0x7f));
        row24[3 * x + 1] = (uint8_t) (x >> 2);
        row24[3 * x + 2] = 0xee;
    }
    for (uint32_t x = 0; x < 1024; x++) {
        row16[2 * x]     = (uint8_t) x;
        row16[2 * x + 1] = (uint8_t) (0xf8 ^ (x >> 3));
    }
    gr_write(xd, 0x06, 0x01);
    gr_write(xd, 0x90, 0x04); /* 24bpp */
    cr_write(xd, 0x17, 0xc3); /* byte mode: linear scanout addresses */
    svga_recalctimings(s);
    s->x_add       = 8;
    s->y_add       = 16;
    s->scrblank    = 0;
    s->lowres      = 0;
    s->scrollcache = 0;
    clear_changed(s, xd->vram_alloc);
    s->fullchange = 0;
    write_linear_pattern_bytes(xd, 599u * 2400u, row24, 2400);
    s->hdisp = 800;
    render_row_check(s, 599, 2400, 1, row24, 800);
    clear_changed(s, xd->vram_alloc);
    write_linear_pattern_bytes(xd, 767u * 2048u, row16, 2048);
    s->hdisp = 1024;
    render_row_check(s, 767, 2048, 0, row16, 1024);
    s->fullchange = 1;
    /* Pitch overflow: a row starting 0x1ffc00 runs past 2 MiB and must not read outside VRAM. */
    s->displine = 0;
    s->memaddr  = 0x1ffc00u;
    svga_render_24bpp_highres(s);

    /* Cursor: default 0x1ff000 and the top 1 KiB (0x1ffc00, row 63 ends at 0x1fffff) draw. */
    CHECK(s->hwcursor.addr == 0x1ff000u);
    neomagic_mmio_writel(xd->mmio_base + 0x110, 0x00ff00u, xd);
    memset(&s->vram[0x1ff000], 0, 0x1000);
    s->vram[0x1ff000 + 8]           = 0x80;
    s->vram[0x1ffc00 + 63 * 16 + 8] = 0xc0;
    const uint32_t cbase[2] = { 0x1ff000u, 0x1ffc00u + 63u * 16u };
    for (int i = 0; i < 2; i++) {
        memset(mock_monitor.target_buffer->line[10], 0, 64 * sizeof(uint32_t));
        s->hwcursor_latch.addr = cbase[i];
        s->hwcursor_latch.x    = 16;
        s->x_add               = 0;
        neomagic_cursor_draw(s, 10);
        CHECK(mock_monitor.target_buffer->line[10][16] == 0x00ff00u);
        CHECK((mock_monitor.target_buffer->line[10][17] == 0x00ff00u) == (i == 1));
    }
    memset(mock_monitor.target_buffer->line[10], 0x5a, 64 * sizeof(uint32_t));
    s->hwcursor_latch.addr = 0x200000u;
    neomagic_cursor_draw(s, 10);
    CHECK(mock_monitor.target_buffer->line[10][16] == 0x5a5a5a5au);

    /* Overlay: RGB565 above 0x120000 and the last pixel at 0x1ffffe; YUY2 needs 4 bytes. */
    gr_write(xd, 0x90, 0x04);
    gr_write(xd, 0xb1, 0x00);
    gr_write(xd, 0xb2, 0x00);
    gr_write(xd, 0xb3, 0x03);
    gr_write(xd, 0xb4, 0x00);
    gr_write(xd, 0xb5, 10);
    gr_write(xd, 0xb6, 10);
    gr_write(xd, 0xba, 0x00);
    gr_write(xd, 0xbb, 0x08);
    gr_write(xd, 0xc0, 0x10);
    gr_write(xd, 0xc1, 0x00);
    gr_write(xd, 0xc2, 0x10);
    gr_write(xd, 0xc3, 0x00);
    s->vram[0x150000] = 0x00;
    s->vram[0x150001] = 0xf8;
    gr_write(xd, 0xb0, NM_OVERLAY_ENABLE | NM_OVERLAY_RGB);
    gr_write(xd, 0xb7, 0x0a); /* word address 0xa8000 -> 0x150000 */
    gr_write(xd, 0xb8, 0x80);
    gr_write(xd, 0xb9, 0x00);
    s->hdisp         = 1024; /* the GR writes recalculate timings */
    s->x_add         = 0;
    s->displine      = 10;
    s->overlay_latch = s->overlay;
    CHECK(s->overlay_latch.addr == 0x150000u);
    memset(mock_monitor.target_buffer->line[10], 0x77, 16 * sizeof(uint32_t));
    neomagic_overlay_draw(s, 10);
    CHECK(mock_monitor.target_buffer->line[10][0] == 0xff0000u);
    s->vram[0x1ffffe]       = 0x1f;
    s->vram[0x1fffff]       = 0x00;
    s->overlay_latch.addr   = 0x1ffffeu;
    memset(mock_monitor.target_buffer->line[10], 0x11, 16 * sizeof(uint32_t));
    neomagic_overlay_draw(s, 10);
    CHECK(mock_monitor.target_buffer->line[10][0] == 0x0000ffu);
    CHECK(mock_monitor.target_buffer->line[10][1] == 0x11111111u);
    gr_write(xd, 0xb0, NM_OVERLAY_ENABLE);
    s->overlay_latch.addr = 0x1ffffeu;
    memset(mock_monitor.target_buffer->line[10], 0x22, 16 * sizeof(uint32_t));
    neomagic_overlay_draw(s, 10);
    CHECK(mock_monitor.target_buffer->line[10][0] == 0x22222222u);
    gr_write(xd, 0xb0, 0x00);
    test_nm2160_overlay(xd);

    /* Blitter (NM2093 command format): fills at 0x11fffe, 0x120000 (rejected on the NM2093) and
     * 0x1ffffe are performed; 0x200000 folds to 0 by the decode mask [I]. */
    memset(&s->vram[0x000000], 0, 4);
    mmio_writel_off(xd, NM_BLT_CONTROL, 0x700c0208u);
    mmio_writel_off(xd, NM_BLT_FG, 0x00001234);
    mmio_writel_off(xd, NM_BLT_PITCH, 0x00040000u);
    mmio_writel_off(xd, NM_BLT_EXTENT, 0x00010001u);
    mmio_writel_off(xd, NM_BLT_DST, 0x0011fffeu);
    CHECK(s->vram[0x11fffe] == 0x34 && s->vram[0x11ffff] == 0x12);
    mmio_writel_off(xd, NM_BLT_DST, 0x00120000u);
    CHECK(s->vram[0x120000] == 0x34 && s->vram[0x120001] == 0x12);
    clear_changed(s, xd->vram_alloc);
    mmio_writel_off(xd, NM_BLT_DST, 0x001ffffeu);
    CHECK(s->vram[0x1ffffe] == 0x34 && s->vram[0x1fffff] == 0x12 && s->changedvram[0x1ff] == 2);
    mmio_writel_off(xd, NM_BLT_DST, 0x00200000u);
    CHECK(s->vram[0x000000] == 0x34 && s->vram[0x000001] == 0x12);

    neomagic_close(xd);
}

/* -------- Group 11: values read from an NM2160 on a ThinkPad 380XD (XDVID probe) -------- */
static void
test_group11_nm2160_measured(neomagic_t *nm20)
{
    static const uint8_t cr_reset[][2] = { { 0x1a, 0x44 }, { 0x1b, 0x01 }, { 0x1c, 0x03 }, { 0x2b, 0x01 }, { 0x85, 0x01 } };
    static const uint8_t gr_reset[][2] = { { 0x41, 0x08 }, { 0xa3, 0x20 }, { 0xa4, 0x0a }, { 0xbf, 0x01 } };

    static uint32_t dac6to8[256];
    for (unsigned c = 0; c < 256; c++)
        dac6to8[c] = ((c & 0x3f) << 2) | ((c & 0x3f) >> 4);
    video_6to8 = dac6to8;

    mock_cfg_panel = 3;
    neomagic_t *xd = neomagic_init(&neomagic_nm2160_onboard_device);
    CHECK(xd != NULL);
    svga_t *s = &xd->svga;
    setup_card_basic(xd, 1);
    neomagic_pci_write(0, 0x16, 1, 0x20, xd); /* BAR1 0x49200000 */
    neomagic_pci_write(0, 0x04, 1, 0x07, xd);
    gr_write(xd, 0x11, 0xc0);

    for (unsigned i = 0; i < sizeof(cr_reset) / 2; i++) {
        neomagic_out(0x3d4, cr_reset[i][0], xd);
        CHECK(neomagic_in(0x3d5, xd) == cr_reset[i][1]);
    }
    for (unsigned i = 0; i < sizeof(gr_reset) / 2; i++)
        CHECK(gr_read(xd, gr_reset[i][0]) == gr_reset[i][1]);
    xd->monitor = 0;
    neomagic_out(0x3d4, 0x25, xd);
    CHECK(neomagic_in(0x3d5, xd) == 0x60);
    neomagic_out(0x3d4, 0x69, xd);
    neomagic_out(0x3d5, 0x3d, xd);
    CHECK(neomagic_in(0x3d5, xd) == 0x1d);
    gr_write(xd, 0xbe, 0x5f);
    gr_write(xd, 0xe0, 0x55);
    CHECK(gr_read(xd, 0xbe) == 0x00 && gr_read(xd, 0xe0) == 0x00);

    /* Registers without a known function read zero, not FFh. */
    CHECK(neomagic_mmio_readl(xd->mmio_base + 0x28, xd) == 0 && neomagic_mmio_readl(xd->mmio_base + 0x34, xd) == 0);
    CHECK(neomagic_mmio_readl(xd->mmio_base + 0x08, xd) == 0 && neomagic_mmio_readl(xd->mmio_base + 0x11c, xd) == 0);

    /* GR44-47 are MMIO 04h-07h, both ways. */
    mmio_writel_off(xd, NM_BLT_CONTROL, 0x600c0d08u);
    CHECK(gr_read(xd, 0x44) == 0x08 && gr_read(xd, 0x45) == 0x0d && gr_read(xd, 0x46) == 0x0c && gr_read(xd, 0x47) == 0x60);
    gr_write(xd, 0x44, 0x40);
    gr_write(xd, 0x45, 0x0e);
    gr_write(xd, 0x46, 0x06);
    gr_write(xd, 0x47, 0x70);
    CHECK(neomagic_mmio_readl(xd->mmio_base + NM_BLT_CONTROL, xd) == 0x70060e40u);

    /* The palette registers read zero while the palette address source is on. */
    (void) neomagic_in(0x3da, xd);
    neomagic_out(0x3c0, 0x03, xd);
    neomagic_out(0x3c0, 0x2a, xd);
    neomagic_out(0x3c0, 0x03, xd);
    CHECK(neomagic_in(0x3c1, xd) == 0x2a);
    (void) neomagic_in(0x3da, xd);
    neomagic_out(0x3c0, 0x23, xd);
    CHECK(neomagic_in(0x3c1, xd) == 0x00);
    (void) neomagic_in(0x3da, xd);

    /* The 2 MiB repeat through the window, byte-swapped in the second and third 4 MiB. */
    neomagic_writel_linear(0x48000100, 0x11223344u, s);
    CHECK(neomagic_readl_linear(0x48200100, s) == 0x11223344u);
    CHECK(neomagic_readl_linear(0x48400100, s) == 0x22114433u);
    CHECK(neomagic_readl_linear(0x48800100, s) == 0x44332211u);
    CHECK(neomagic_readl_linear(0x48e00100, s) == 0x11223344u);
    CHECK(neomagic_readw_linear(0x48400100, s) == 0x4433 && neomagic_read_linear(0x48800100, s) == 0x11);
    neomagic_writel_linear(0x48200200, 0x99aabbccu, s);
    CHECK(neomagic_readl_linear(0x48000200, s) == 0x99aabbccu);
    neomagic_writel_linear(0x48800200, 0x01020304u, s);
    CHECK(neomagic_readl_linear(0x48000200, s) == 0x04030201u && neomagic_readl_linear(0x48800200, s) == 0x01020304u);
    neomagic_writel_linear(0x48000100, 0x11223344u, &nm20->svga); /* not on the NM2093 */
    CHECK(neomagic_readl_linear(0x48400100, &nm20->svga) == 0x11223344u);

    /* 8 bpp monochrome sources alternate the two low colour bytes by address. */
    s->vram[0x1dd800] = 0xa5;
    s->vram[0x1dd801] = 0xa5;
    mmio_writel_off(xd, NM_BLT_FG, 0x5aa55aa5u);
    mmio_writel_off(xd, NM_BLT_BG, 0xc33cc33cu);
    mmio_writel_off(xd, NM_BLT_PITCH, 0x03200008u);
    mmio_writel_off(xd, NM_BLT_BITOFF, 0);
    mmio_writel_off(xd, NM_BLT_SRC, 0x1dd800u);
    static const uint8_t mono[8] = { 0xa5, 0xc3, 0xa5, 0xc3, 0x3c, 0x5a, 0x3c, 0x5a };
    for (unsigned form = 0; form < 2; form++) {
        const uint32_t dst = 0x10000 + form * 0x1000;
        mmio_writel_off(xd, NM_BLT_CONTROL, form ? 0x600c0d60u : 0x600c0d40u);
        mmio_writel_off(xd, NM_BLT_DST, dst);
        mmio_writel_off(xd, NM_BLT_EXTENT, 0x00010008u);
        CHECK(!memcmp(&s->vram[dst], mono, 8));
    }
    /* So does the 8Bh coordinate fill: x = 17, y = 240 at 800 pixels. */
    mmio_writel_off(xd, NM_BLT_CONTROL, 0x8b0c0d08u);
    mmio_writel_off(xd, NM_BLT_DST, (240u << 16) | 17u);
    mmio_writel_off(xd, NM_BLT_EXTENT, 0x00010003u);
    CHECK(s->vram[240 * 800 + 17] == 0x5a && s->vram[240 * 800 + 18] == 0xa5 && s->vram[240 * 800 + 19] == 0x5a);

    /* The DAC is 8 bits wide at 24 bpp only; its entries keep the upper bits. */
    gr_write(xd, 0x90, 0x14);
    neomagic_out(0x3c8, 0x40, xd);
    neomagic_out(0x3c9, 0xc1, xd);
    neomagic_out(0x3c9, 0x40, xd);
    neomagic_out(0x3c9, 0xff, xd);
    neomagic_out(0x3c7, 0x40, xd);
    CHECK(neomagic_in(0x3c9, xd) == 0xc1 && neomagic_in(0x3c9, xd) == 0x40 && neomagic_in(0x3c9, xd) == 0xff);
    gr_write(xd, 0x90, 0x13);
    neomagic_out(0x3c7, 0x40, xd);
    CHECK(neomagic_in(0x3c9, xd) == 0x30 && neomagic_in(0x3c9, xd) == 0x10 && neomagic_in(0x3c9, xd) == 0x3f);

    neomagic_close(xd);
}

/* -------- Group 12: values read from an NM2160 on a ThinkPad 380XD (XDPAN probe) -------- */
static void
seq_write(neomagic_t *dev, uint8_t index, uint8_t val)
{
    neomagic_out(0x3c4, index, dev);
    neomagic_out(0x3c5, val, dev);
}

static void
test_group12_nm2160_reads(neomagic_t *nm20)
{
    mock_cfg_panel = 3;
    neomagic_t *xd = neomagic_init(&neomagic_nm2160_onboard_device);
    CHECK(xd != NULL);
    svga_t *s = &xd->svga;
    setup_card_basic(xd, 1);
    neomagic_pci_write(0, 0x16, 1, 0x20, xd); /* BAR1 0x49200000 */
    neomagic_pci_write(0, 0x04, 1, 0x07, xd);
    gr_write(xd, 0x11, 0xc0);

    /* GR70-79 follow the MMIO cursor registers; only the enable bit reads back there. */
    mmio_writel_off(xd, NM_CURSOR_X, 0x064u);
    mmio_writel_off(xd, NM_CURSOR_Y, 0x123u);
    mmio_writel_off(xd, NM_CURSOR_BG, 0x0000ffu);
    mmio_writel_off(xd, NM_CURSOR_FG, 0xff0000u);
    mmio_writel_off(xd, NM_CURSOR_CONTROL, 1);
    static const uint8_t alias[10] = { 0x64, 0x00, 0x23, 0x01, 0xff, 0x00, 0x00, 0x00, 0x00, 0xff };
    for (unsigned i = 0; i < 10; i++)
        CHECK(gr_read(xd, 0x70 + i) == alias[i]);
    CHECK(gr_read(xd, 0x82) == 1);
    CHECK(neomagic_mmio_readl(xd->mmio_base + NM_CURSOR_CONTROL, xd) == 1);
    for (unsigned o = NM_CURSOR_X; o <= NM_CURSOR_ADDRESS; o += 4)
        CHECK(neomagic_mmio_readl(xd->mmio_base + o, xd) == 0);

    /* GR05 bit 4 does not make graphics mode reads odd/even; GR06 bit 1 is needed as well [I]. */
    neomagic_t *both[2] = { xd, nm20 };
    for (unsigned i = 0; i < 2; i++) {
        svga_t *t = &both[i]->svga;
        seq_write(both[i], 4, 0x06);
        gr_write(both[i], 0x03, 0x00);
        gr_write(both[i], 0x06, 0x05);
        gr_write(both[i], 0x05, 0x10);
        CHECK(!!t->chain2_read == (i == 1));
        gr_write(both[i], 0x06, 0x0e);
        CHECK(t->chain2_read);
        gr_write(both[i], 0x06, 0x05);
        gr_write(both[i], 0x05, 0x00);
        CHECK(!t->chain2_read);
    }

    /* Read mode 1 compares colours in chain-4 too, also after a byte read has set the fast path up. */
    memset(s->vram, 0, 0x100);
    seq_write(xd, 4, 0x0e);
    gr_write(xd, 0x01, 0x00);
    gr_write(xd, 0x08, 0xff);
    s->read_bank = 0;
    gr_write(xd, 0x02, 0x06);
    gr_write(xd, 0x07, 0x00);
    gr_write(xd, 0x05, 0x08);
    CHECK(!s->fast && s->read(0xa0000, s) == 0xff);
    gr_write(xd, 0x02, 0x09);
    gr_write(xd, 0x07, 0x02);
    CHECK(s->read(0xa0000, s) == 0xff);
    gr_write(xd, 0x02, 0x0c);
    gr_write(xd, 0x07, 0x08);
    CHECK(s->read(0xa0000, s) == 0x00);
    gr_write(xd, 0x05, 0x00);
    s->vram[1] = 0x5a;
    CHECK(s->read(0xa0001, s) == 0x5a);

    /* On the LCD, text has 8 dots per character; the guest still reads the 9 it programmed. */
    gr_write(xd, 0x09, 0x26);
    gr_write(xd, 0x06, 0x0e);
    gr_write(xd, 0x20, 0x02);
    seq_write(xd, 1, 0x00);
    CHECK((s->seqregs[1] & 1) && neomagic_in(0x3c5, xd) == 0x00);
    gr_write(xd, 0x20, 0x01); /* external monitor only */
    CHECK(!(s->seqregs[1] & 1));
    gr_write(xd, 0x20, 0x02);
    CHECK(s->seqregs[1] & 1);
    gr_write(xd, 0x06, 0x05); /* graphics */
    CHECK(!(s->seqregs[1] & 1));
    seq_write(xd, 1, 0x21);
    CHECK(s->seqregs[1] == 0x21 && neomagic_in(0x3c5, xd) == 0x21);
    seq_write(xd, 1, 0x01);

    /* On an expanded 640-pixel line the cursor stays 64 panel pixels wide at panel X. */
    uint32_t *line = mock_monitor.target_buffer->line[10];
    xd->gr[0x20]      = 0x02;
    xd->gr[0x30]      = 0xc2;
    xd->panel_scaling = 1;
    s->hdisp          = 640;
    s->vdisp          = 480;
    s->dpms           = 0;
    s->scrblank       = 0;
    s->x_add          = 0;
    memset(&s->vram[0x1ff000], 0, 0x400);
    memset(&s->vram[0x1ff008], 0xff, 8);
    mmio_writel_off(xd, NM_CURSOR_FG, 0x00ff00u);
    memset(line, 0, 640 * sizeof(uint32_t));
    s->hwcursor_latch.addr = 0x1ff000u;
    s->hwcursor_latch.x    = 60;
    s->displine            = 10;
    neomagic_cursor_draw(s, 10);
    for (int x = 0; x < 640; x++)
        CHECK(line[x] == 0);
    /* Desktop line 10 is panel line 13. The cursor goes over the expanded picture, and over an overlay. */
    CHECK(xd->panel_layer && xd->panel_layer_used[13] && !xd->panel_layer_used[12] && !xd->panel_layer_used[14]);
    for (int x = 0; x < 800; x++)
        CHECK(xd->panel_layer[13 * 800 + x] == ((x >= 60 && x < 124) ? (NM_PANEL_LAYER_SET | 0x00ff00u) : 0));
    bitmap_t *shown = mock_monitor.target_buffer;
    memset(shown->line[13], 0, 800 * sizeof(uint32_t));
    neomagic_panel_layer_show(xd, shown, 800, 600, 1);
    CHECK(shown->line[13][59] == 0 && shown->line[13][60] == 0x00ff00u && shown->line[13][123] == 0x00ff00u && shown->line[13][124] == 0);
    CHECK(!xd->panel_layer_used[13]);
    xd->gr[0x30] = 0xd2;
    memset(line, 0, 640 * sizeof(uint32_t));
    s->hwcursor_latch.addr = 0x1ff000u;
    neomagic_cursor_draw(s, 10);
    for (int x = 0; x < 640; x++)
        CHECK((line[x] == 0x00ff00u) == (x >= 60 && x < 124));
    xd->panel_scaling = 0;

    /* 5-bit components reach the panel one 6-bit step short of full. */
    xd->gr[0x20] = 0x02;
    CHECK((s->conv_16to32(s, 0xffff, 16) & 0xffffff) == 0xfbfffb && (s->conv_16to32(s, 0x7fff, 15) & 0xffffff) == 0xfbfbfb);
    CHECK((s->conv_16to32(s, 0, 16) & 0xffffff) == 0);

    neomagic_close(xd);
}

int
main(void)
{
    init_bitmap();
    mock_cfg_panel = 0;
    neomagic_t *nm22 = neomagic_init(&neomagic_nm2200_onboard_device);
    CHECK(nm22 != NULL);
    setup_card_basic(nm22, 1);

    mock_cfg_panel = 6;
    neomagic_t *nm20 = neomagic_init(&neomagic_nm2093_onboard_device);
    CHECK(nm20 != NULL);
    mock_onboard_nm2093_priv = nm20;
    setup_card_basic(nm20, 0);

    test_group1_cpu_lfb(nm22, nm20);
    test_group2_banked(nm22);
    test_group3_scanout_xga24(nm22);
    test_group4_cursor(nm22);
    test_group5_overlay(nm22);
    test_group6_blitter(nm22, nm20);
    test_group7_pci_and_isolation(nm22);
    test_group8_b5_registers_and_device(nm22, nm20);
    test_group9_nm2160(nm20);
    test_group10_nm2160_addressing();
    test_group11_nm2160_measured(nm20);
    test_group12_nm2160_reads(nm20);

    neomagic_close(nm20);
    neomagic_close(nm22);
    free(mock_fb);
    printf("NeoMagic address tests passed (%d checks)\n", checks);
    return 0;
}
