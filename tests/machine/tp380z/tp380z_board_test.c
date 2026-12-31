/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Unit tests for ThinkPad 380Z (tp380z) paged Intel 28F004BXT flash
 *          and IBM ASIC (15E8h-15EFh) bank switching.
 *
 * Authors: Dizzy O'Malley-Morrison <dizzy@domad.science>
 *
 *          Copyright 2026 Dizzy O'Malley-Morrison.
 */
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define HAVE_STDARG_H
#include <86box/86box.h>
#include <86box/device.h>
#include <86box/io.h>
#include <86box/mem.h>
#include <86box/rom.h>
#include <86box/timer.h>
#include <86box/spd.h>
#include <86box/nvr.h>
#include <86box/flash.h>
#include <86box/sio.h>
#include <86box/video.h>
#include <86box/sound.h>
#include <86box/pcmcia.h>
#include <86box/keyboard.h>
#include <86box/chipset.h>
#include <86box/pci.h>
#include <86box/plat_unused.h>
#include "cpu.h"
#include <86box/machine.h>
#include <86box/acpi.h>
#include <86box/runctl.h>

/* -------- Minimal emulator stubs -------- */
int             bios_only              = 0;
int             machine                = 0;
int             gfxcard[GFXCARD_MAX]   = { 0 };
int             sound_card_current[4]  = { 0 };
int             pcmcia_enabled         = 0;
int             pcmcia_controller_type = 0;
uint32_t        biosmask               = 0x7ffff;
uint8_t        *rom                    = NULL;
mem_mapping_t   bios_mapping;
mem_mapping_t   bios_high_mapping;
int             flushmmucache_calls    = 0;

/* Satisfy unused extern declarations referenced by headers / init function. */
const device_t i440bx_no_agp_device           = { .name = "stub_440bx" };
const device_t piix4e_device                  = { .name = "stub_piix4e" };
const device_t pc873xx_device                 = { .name = "stub_pc873xx" };
const device_t i430tx_device                  = { .name = "stub_430tx" };
const device_t piix4_device                   = { .name = "stub_piix4" };
const device_t piix4_b0_device                = { .name = "stub_piix4_b0" };
int            pit_mode_word_keeps_count      = 0;

/* Recorded by the init-function stubs below (380XD board group). */
static int         stub_bios_ret;
static char        stub_bios_path[256];
static const char *added[16];
static int         added_count;
static int         slots[8][6];
static int         slot_count;
static uintptr_t   last_params;

static const char *stub_nvr_name = "tp380z_unit_test";

static int        mapped_count = 0;
static struct {
    mem_mapping_t *map;
    uint32_t       base;
    uint32_t       size;
    uint8_t       *exec;
    uint8_t      (*rb)(uint32_t, void *);
    void          *priv;
} mapped[32];

static uint16_t   io_base_reg = 0;
static int        io_len_reg  = 0;
static uint8_t  (*io_rb)(uint16_t, void *) = NULL;
static void     (*io_wb)(uint16_t, uint8_t, void *) = NULL;
static void      *io_priv     = NULL;

static void      *last_flash_priv = NULL;
static uint32_t   decode_hook_calls = 0;
static void     (*decode_hook_fn)(void *) = NULL;
static void      *decode_hook_priv = NULL;

uint32_t   mem_size = 32768;
uint64_t   tsc;
uint64_t   TIMER_USEC = 1ULL << 32;
uint8_t    spd_present;
spd_t     *spd_modules[SPD_MAX_SLOTS];

static pc_timer_t *ec_timer;
static int         ec_ports;
static void       *ec_priv;
static uint8_t   (*ec_rb)(uint16_t, void *);
static void      (*ec_wb)(uint16_t, uint8_t, void *);

void timer_add(pc_timer_t *timer, void (*callback)(void *), void *priv, int start)
{
    ec_timer        = timer;
    timer->callback = callback;
    timer->priv     = priv;
}
void timer_enable(pc_timer_t *timer) { timer->flags |= TIMER_ENABLED; }
void timer_disable(pc_timer_t *timer) { timer->flags &= ~TIMER_ENABLED; }
void timer_on_auto(pc_timer_t *timer, double period) { (void) period; timer->flags |= TIMER_ENABLED; }
int  acpi_sleeping = 0;
int (*keyboard_fn_handler)(int key) = NULL;
void device_context(const device_t *dev) { (void) dev; }
void device_context_restore(void) { }
int  machine_get_config_int(char *s) { (void) s; return 0; }
/* BIOS selection: the test picks the internal name; the file lookup walks the real device table. */
static const char *stub_bios_sel = "tp380xd_mmx";
const char *device_get_config_bios(const char *s) { (void) s; return stub_bios_sel; }
const char *device_get_bios_file(const device_t *dev, const char *internal_name, unsigned int file_no)
{
    for (const device_config_t *c = dev ? dev->config : NULL; c && c->type != CONFIG_END; c++) {
        if (c->type != CONFIG_BIOS)
            continue;
        for (const device_config_bios_t *b = c->bios; b->name && b->internal_name && b->files_no; b++)
            if (!strcmp(b->internal_name, internal_name))
                return (file_no < b->files_no) ? b->files[file_no] : NULL;
    }
    return NULL;
}
void runctl_call(void (*fn)(void *arg), void *arg) { fn(arg); }
void runctl_resume(run_pause_t reason) { (void) reason; }
uint32_t runctl_pause_reasons(void) { return 0; }

static int checks = 0;
static int fails  = 0;

#define CHECK(cond, msg)                                                \
    do {                                                                \
        checks++;                                                       \
        if (!(cond)) {                                                  \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, (msg));     \
            fails++;                                                    \
        }                                                               \
    } while (0)

int             dump_missing           = 0;
static int gpi_events = 0;
static int tp_present = -1, tp_wired = -1;
void
mouse_ps2_trackpoint_wire(int present, int connected)
{
    tp_present = present;
    tp_wired   = connected;
}

void mouse_ps2_trackpoint_ram(const uint8_t *image) { (void) image; }
void kbc_at_set_tp380xd(int on) { (void) on; }
static uint8_t kbc_command_byte = 0x57;
const device_t kbc_at_device    = { .name = "KBC stub" };
void *device_get_priv(const device_t *dev) { return (dev == &kbc_at_device) ? &kbc_command_byte : NULL; }
uint8_t kbc_at_get_command_byte(void *priv) { return *(uint8_t *) priv; }
void kbc_at_set_command_byte(void *priv, uint8_t val) { *(uint8_t *) priv = val; }
void keyboard_at_set_id(uint8_t second) { (void) second; }
void kbc_at_dev_set_timing(uint8_t inst, const kbc_at_dev_timing_t *timing) { (void) inst; (void) timing; }

void
acpi_gpe_event(int source)
{
    if (source == ACPI_GPE_GPI)
        gpi_events++;
}

static int lid_level = -1;
static void (*lid_set)(void *priv, int closed);
static void *lid_priv;
void acpi_set_lid_level(int level) { lid_level = level; }
void
machine_set_lid(void (*set)(void *priv, int closed), void *priv)
{
    lid_set  = set;
    lid_priv = priv;
}

void pclog_ex(const char *fmt, va_list ap) { (void) fmt; (void) ap; }
void warning(const char *fmt, ...) { (void) fmt; }
void fatal(const char *fmt, ...) { (void) fmt; abort(); }
static int power_offs = 0;
void plat_power_off(void) { power_offs++; }
const char *machine_get_nvr_name_ex(int m) { (void) m; return stub_nvr_name; }
void machine_at_common_init(const machine_t *model) { (void) model; }
static uint32_t l2_diag_size;
void l2_diag_set_size(uint32_t bytes) { l2_diag_size = bytes; }
void machine_at_add_kbc(const machine_t *model) { (void) model; }
const device_t *machine_get_vid_device(int m) { (void) m; return NULL; }
const device_t *machine_get_snd_device(int m) { (void) m; return NULL; }
const device_t *machine_get_pcmcia_device(int m) { (void) m; return NULL; }
int pcmcia_controller_is_internal(int c) { (void) c; return 0; }
int bios_load(const char *fn1, const char *fn2, uint32_t addr, int sz, int flags, int off)
{
    (void) fn2; (void) addr; (void) sz; (void) flags; (void) off;
    snprintf(stub_bios_path, sizeof(stub_bios_path), "%s", fn1 ? fn1 : "");
    return stub_bios_ret;
}
void pci_init(int flags) { (void) flags; }
void pci_register_bus_slot(int bus, int card, int type, int inta, int intb, int intc, int intd)
{
    if (slot_count < 8) {
        const int v[6] = { bus, card, type, inta, intb, intc };
        memcpy(slots[slot_count], v, sizeof(v));
        slots[slot_count][5] = intd + (intc << 8);
        slot_count++;
    }
}
FILE *nvr_fopen(char *str, char *mode) { (void) str; (void) mode; errno = ENOENT; return NULL; }
void flushmmucache(void) { flushmmucache_calls++; }

/* CMOS through 70h/71h, for the SMI-port seed in tp380z_asic_reset(). */
static uint8_t stub_cmos[128];
static uint8_t stub_cmos_index;
void outb(uint16_t port, uint8_t val)
{
    if (port == 0x70)
        stub_cmos_index = val & 0x7f;
    else if (port == 0x71)
        stub_cmos[stub_cmos_index] = val;
}
uint8_t inb(uint16_t port) { return (port == 0x71) ? stub_cmos[stub_cmos_index] : 0xff; }

void mem_mapping_disable(mem_mapping_t *map) { map->enable = 0; }
void mem_mapping_set_addr(mem_mapping_t *map, uint32_t base, uint32_t size) { map->base = base; map->size = size; }
void mem_mapping_set_exec(mem_mapping_t *map, uint8_t *exec) { map->exec = exec; }
void mem_mapping_set_mask(mem_mapping_t *map, uint32_t mask) { map->mask = mask; }
void mem_mapping_add(mem_mapping_t *map, uint32_t base, uint32_t size,
                     uint8_t (*rb)(uint32_t, void *), uint16_t (*rw)(uint32_t, void *), uint32_t (*rl)(uint32_t, void *),
                     void (*wb)(uint32_t, uint8_t, void *), void (*ww)(uint32_t, uint16_t, void *), void (*wl)(uint32_t, uint32_t, void *),
                     uint8_t *exec, uint32_t flags, void *priv)
{
    (void) rw; (void) rl; (void) wb; (void) ww; (void) wl;
    map->base  = base;
    map->size  = size;
    map->exec  = exec;
    map->flags = flags;
    map->enable = 1;
    if (mapped_count < 32) {
        mapped[mapped_count].map  = map;
        mapped[mapped_count].base = base;
        mapped[mapped_count].size = size;
        mapped[mapped_count].exec = exec;
        mapped[mapped_count].rb   = rb;
        mapped[mapped_count].priv = priv;
        mapped_count++;
    }
}

int flash_bios_read_selected(uint32_t addr) { (void) addr; return 1; }
int flash_bios_write_selected(uint32_t addr) { (void) addr; return 0; }
void flash_bios_set_decode_hook(void (*hook)(void *priv), void *priv) { decode_hook_fn = hook; decode_hook_priv = priv; }
void flash_bios_mapping_update(mem_mapping_t *map, uint8_t *exec)
{
    map->exec = exec;
    for (int i = 0; i < mapped_count; i++) {
        if (mapped[i].map == map)
            mapped[i].exec = exec;
    }
    decode_hook_calls++;
}

void io_sethandler(uint16_t base, uint16_t size,
                   uint8_t (*inb)(uint16_t, void *), uint16_t (*inw)(uint16_t, void *), uint32_t (*inl)(uint16_t, void *),
                   void (*outb)(uint16_t, uint8_t, void *), void (*outw)(uint16_t, uint16_t, void *), void (*outl)(uint16_t, uint32_t, void *),
                   void *priv)
{
    (void) inw; (void) inl; (void) outw; (void) outl;
    if (size == 1 && (base == 0x62 || base == 0x66)) {
        ec_ports |= base == 0x62 ? 1 : 2;
        ec_rb     = inb;
        ec_wb     = outb;
        ec_priv   = priv;
        return;
    }
    io_base_reg = base;
    io_len_reg  = size;
    io_rb       = inb;
    io_wb       = outb;
    io_priv     = priv;
}

void io_removehandler(uint16_t base, uint16_t size,
                      uint8_t (*inb)(uint16_t, void *), uint16_t (*inw)(uint16_t, void *), uint32_t (*inl)(uint16_t, void *),
                      void (*outb)(uint16_t, uint8_t, void *), void (*outw)(uint16_t, uint16_t, void *), void (*outl)(uint16_t, uint32_t, void *),
                      void *priv)
{
    (void) inw; (void) inl; (void) outw; (void) outl;
    if (size == 1 && ec_rb == inb && ec_wb == outb && ec_priv == priv)
        ec_ports &= ~(base == 0x62 ? 1 : 2);
    if (io_base_reg == base && io_len_reg == size && io_rb == inb && io_wb == outb && io_priv == priv) {
        io_base_reg = 0;
        io_len_reg  = 0;
        io_rb       = NULL;
        io_wb       = NULL;
        io_priv     = NULL;
    }
}

void *device_add(const device_t *d)
{
    if (added_count < 16)
        added[added_count++] = d->name;
    void *p = d->init ? d->init(d) : NULL;
    if (d->local == 32) /* FLAG_PAGED */
        last_flash_priv = p;
    return p;
}

void *device_add_params(const device_t *d, void *params)
{
    if (added_count < 16)
        added[added_count++] = d->name;
    last_params = (uintptr_t) params;
    return NULL;
}

#include "../../../src/mem/intel_flash.c"
#include "../../../src/machine/m_at_thinkpad380z.c"

static uint8_t
read_mapped(uint32_t addr, int *found)
{
    for (int i = 0; i < mapped_count; i++) {
        if (addr >= mapped[i].base && (addr - mapped[i].base) < mapped[i].size) {
            *found = 1;
            return mapped[i].rb(addr, mapped[i].priv);
        }
    }
    *found = 0;
    return 0;
}

static uint8_t *
exec_mapped(uint32_t addr)
{
    for (int i = 0; i < mapped_count; i++) {
        if (addr >= mapped[i].base && (addr - mapped[i].base) < mapped[i].size)
            return mapped[i].exec ? mapped[i].exec + (addr - mapped[i].base) : NULL;
    }
    return NULL;
}

static void
check_bank(uint8_t bank, const char *label)
{
    const uint32_t base = (uint32_t) bank << 17;
    const uint32_t addrs[4] = { 0x000e0000u, 0x000ffff0u, 0xfffe0000u, 0xfffffff0u };
    const uint32_t offs[4]  = { 0x00000u,    0x1fff0u,    0x00000u,    0x1fff0u };

    for (int i = 0; i < 4; i++) {
        int found = 0;
        const uint8_t got = read_mapped(addrs[i], &found);
        const uint8_t exp = rom[base + offs[i]];
        const uint8_t *ex = exec_mapped(addrs[i]);
        CHECK(found, label);
        CHECK(got == exp, label);
        CHECK(ex != NULL && *ex == exp, label);
    }
}

static void
ec_send(uint16_t port, uint8_t val)
{
    ec_wb(port, val, ec_priv);
    CHECK(ec_rb(0x66, ec_priv) & 2, "EC input pending");
    CHECK(!!(ec_rb(0x66, ec_priv) & 8) == (port == 0x66), "command/data flag");
    CHECK(timer_is_enabled(ec_timer), "input timer active");
    timer_disable(ec_timer);
    ec_timer->callback(ec_timer->priv);
    CHECK(!(ec_rb(0x66, ec_priv) & 2), "EC consumed input");
}

static void
ec_write(uint8_t addr, uint8_t val)
{
    ec_send(0x66, 0x81);
    ec_send(0x62, addr);
    ec_send(0x62, val);
}

static uint8_t
ec_read(uint8_t addr)
{
    ec_send(0x66, 0x80);
    ec_send(0x62, addr);
    CHECK(ec_rb(0x66, ec_priv) & 1, "EC output ready");
    uint8_t val = ec_rb(0x62, ec_priv);
    CHECK(!(ec_rb(0x66, ec_priv) & 1), "read consumes output");
    return val;
}

static void
ec_complete(void)
{
    tp380z_ec_t *ec = ec_priv;

    CHECK(timer_is_enabled(&ec->smbus_timer), "transfer pending");
    timer_disable(&ec->smbus_timer);
    ec->smbus_timer.callback(ec);
}

/* IGHT05WW 8760..87D6 pulses SCI (880Ah) after consuming a host byte,
   unless the handler leaves carry set or D2 has inhibited the output. */
static void
test_ec_sci(void)
{
    if (ec_ports != 3 || !ec_timer)
        return;

    int before = gpi_events;
    (void) ec_read(0x3a);
    CHECK(gpi_events == before + 2, "read pulses for command and address");
    before = gpi_events;
    ec_write(0x3a, 0);
    CHECK(gpi_events == before + 3, "write pulses for command, address and data");
    before = gpi_events;
    ec_send(0x66, 0xd3);
    CHECK(gpi_events == before + 1, "D3 pulses when already released");
    ec_send(0x66, 0xd2);
    CHECK(gpi_events == before + 1, "D2 does not pulse");
    (void) ec_read(0x3a);
    CHECK(gpi_events == before + 1, "D2 inhibits later pulses");
    ec_send(0x66, 0xd3);
    CHECK(gpi_events == before + 1, "releasing D3 does not pulse");
    ec_send(0x66, 0x82);
    ec_send(0x66, 0xff);
    ec_send(0x62, 0x52);
    CHECK(gpi_events == before + 1, "unmodelled commands and stray data do not pulse");
}

static void
test_ec(void)
{
    CHECK(ec_ports == 3 && ec_rb && ec_wb && ec_timer, "EC data and status handlers installed");
    if (ec_ports != 3 || !ec_timer)
        return;
    CHECK(ec_rb(0x66, ec_priv) == 0, "idle EC");
    /* DSDT _LID and the video BIOS read HPLD, EC 36h bit 2: 1 is open. */
    CHECK(ec_read(0x36) == 0x04, "lid reports open at reset");
    tp380z_ec_t *ec = ec_priv;
    ec_send(0x66, 0xd2);
    CHECK(ec->inhibit, "D2 inhibits EC pulse");
    ec_write(0x3a, 0x20);
    ec_write(0x52, 0x50);
    ec_write(0x53, 2);
    ec_write(0x54, 0xaa);
    ec_write(0x50, 7);
    CHECK(ec_read(0x50) == 7 && ec_read(0x51) == 0, "busy until completion");
    ec_complete();
    CHECK(ec_read(0x50) == 0 && ec_read(0x51) == 0x90, "empty socket NACK");
    CHECK(ec_read(0x54) == 0xaa, "NACK preserves data");
    /* IGHT05WW 263C/2642: 0Ah is the keyboard controller's command byte. */
    CHECK(ec_read(0x0a) == 0x57, "EC 0A reads the KBC command byte");
    ec_write(0x0a, 0x34);
    CHECK(kbc_command_byte == 0x34, "EC 0A writes the KBC command byte");
    kbc_command_byte = 0x57;
    CHECK(ec_read(0x0a) == 0x57, "EC 0A follows the KBC");
    /* IGHT05WW 85D0: a write to RAM 29h is a command the EC clears when done,
       whatever the value; the SMM suspend handler polls it until it reads 0. */
    for (uint8_t cmd = 0; cmd < 3; cmd++) {
        const uint8_t val = (cmd == 0) ? 7 : (cmd == 1) ? 0 : 0x55;

        ec_write(0x29, val);
        CHECK(ec_read(0x29) == val && timer_is_enabled(&ec->mailbox_timer), "mailbox command pending");
        timer_disable(&ec->mailbox_timer);
        ec->mailbox_timer.callback(ec);
        CHECK(ec_read(0x29) == 0, "EC clears the mailbox command");
    }
    ec_send(0x66, 0xd3);
    CHECK(!ec->inhibit, "D3 releases EC pulse");
    ec_send(0x66, 0xff);
    ec_send(0x62, 0x52);
    CHECK(!(ec_rb(0x66, ec_priv) & 1), "unknown command cannot reply");
    ec_send(0x66, 0xc8);
    CHECK(!(ec_rb(0x66, ec_priv) & 1), "no C8 ACK in IGHT05WW");
    ec_write(0x3a, 0);
    ec_write(0x52, 0x57);
    ec_write(0x53, 0x30);
    ec_write(0x50, 7);
    ec_complete();
    CHECK(ec_read(0x51) == 0x80 && ec_read(0x54) == 0, "new board EEPROM is zeroed");
    ec_write(0x53, 0x50);
    ec_write(0x50, 7);
    ec_complete();
    CHECK(ec_read(0x54) == 0x03, "new board EEPROM asks POST for a checksum");
    ec_write(0x53, 0x00);
    ec_write(0x50, 7);
    ec_complete();
    CHECK(ec_read(0x54) == 0x76, "new board EEPROM second CRC, low byte");
    ec_write(0x53, 0x01);
    ec_write(0x50, 7);
    ec_complete();
    CHECK(ec_read(0x54) == 0xe6, "new board EEPROM second CRC, high byte");
    ec_write(0x53, 0x30);
    ec_write(0x54, 0x35);
    ec_write(0x50, 6);
    ec_complete();
    CHECK(ec_read(0x51) == 0x80, "board byte write");
    ec_write(0x49, 2);
    ec_write(0x50, 7);
    ec_complete();
    CHECK(ec_read(0x54) == 0, "masked EEPROM read");
    ec_write(0x54, 0x55);
    ec_write(0x50, 6);
    ec_complete();
    tp380z_asic_reset(io_priv);
    ec_write(0x52, 0x57);
    ec_write(0x53, 0x30);
    ec_write(0x50, 7);
    ec_complete();
    CHECK(ec_read(0x54) == 0x35, "masked write ignored, EEPROM retained across reset");
    ec_write(0x3a, 0x20);
    ec_write(0x52, 0x50);
    ec_write(0x49, 1);
    ec_write(0x49, 4);
    CHECK(ec_read(0x49) == 5, "EC mask writes accumulate");
    ec_write(0xe0, 1);
    CHECK(ec_read(0xe0) == 0, "EC upper RAM ignores writes");
    ec_send(0x66, 0x80);
    ec_send(0x62, 0x49);
    ec_wb(0x66, 0x81, ec_priv);
    CHECK(ec_rb(0x62, ec_priv) == 5, "pending output survives a busy write");
    for (int mb = 8; mb <= 128; mb *= 2) {
        mem_size = (32 + mb) * 1024;
        tp380z_memory_init(ec);
        CHECK(spd_modules[0]->row1 == 32 && spd_modules[0]->row2 == 0, "single onboard rank");
        CHECK(spd_modules[1]->row1 + spd_modules[1]->row2 == mb, "socket rank total");
        uint8_t sum = 0;
        for (int i = 0; i < 64; i++) {
            ec_write(0x53, i);
            ec_write(0x50, 7);
            ec_complete();
            CHECK(ec_read(0x51) == 0x80, "populated SPD read");
            uint8_t data = ec_read(0x54);
            if (i < 63)
                sum += data;
            else
                CHECK(sum == data, "SPD checksum");
        }
        CHECK((1 << (ec->socket.data[3] + ec->socket.data[4] + 3 - 20)) * ec->socket.data[5] == mb,
              "EDO rows, columns and banks describe installed capacity");
    }
    ec_write(0x01, 0x20);
    ec_write(0x52, 0xa0);
    ec_write(0x53, 2);
    ec_write(0x50, 7);
    ec_complete();
    CHECK(ec_read(0x54) == SPD_TYPE_EDO && ec_read(0x51) == 0x80, "rotated address");
    ec_write(0x50, 6);
    ec_complete();
    CHECK(ec_read(0x51) == 0x87, "unsupported EEPROM write");
    ec_write(0x50, 0x87);
    ec_complete();
    CHECK(ec_read(0x51) == 0x99, "invalid protocol");
    ec_write(0x3a, 0x30);
    ec_write(0x50, 7);
    ec_complete();
    CHECK(ec_read(0x51) == 0x90, "unpopulated channel");
    ec_write(0x50, 7);
    ec_wb(0x66, 0x80, ec_priv);
    tp380z_asic_reset(io_priv);
    CHECK(!timer_is_enabled(ec_timer) && !timer_is_enabled(&ec->smbus_timer) && !timer_is_enabled(&ec->mailbox_timer), "reset cancels all timers");
    CHECK(ec_rb(0x66, ec_priv) == 0 && ec_read(0x50) == 0, "reset drops pending input and transfer");

    /* Board seeds that let IGET30WW finish POST and boot (ledger Z26, Z27, Z29, Z30). */
    CHECK(stub_cmos[0x7e] == 0xb2 && stub_cmos[0x7f] == 0x00, "blank CMOS gets SMI command port 00B2h");
    stub_cmos[0x7e] = 0x34;
    stub_cmos[0x7f] = 0x12;
    tp380z_asic_reset(io_priv);
    CHECK(stub_cmos[0x7e] == 0x34 && stub_cmos[0x7f] == 0x12, "saved SMI command port is kept");
    stub_cmos[0x7e] = 0x00;
    stub_cmos[0x7f] = 0x80;
    tp380z_asic_reset(io_priv);
    CHECK(stub_cmos[0x7e] == 0x00 && stub_cmos[0x7f] == 0x80, "half-set SMI command port is kept");
    CHECK(ec_read(0x34) == 0x10 && ec_read(0x35) == 0x04, "error 192 handshake reads as passed");
    ec_write(0x74, 0x55);
    ec_write(0x50, 0x0b);
    ec_complete();
    CHECK(ec_read(0x51) == 0x80 && ec_read(0x74) == 0, "block read completes with an empty block");
    /* IGHT05WW 8334/98AA: the H8's own device (target = EC[0Fh]), command
       04h block read: per zone a word in 0.1 K, 0 for an absent zone. */
    ec_write(0x0f, 0x02);
    ec_write(0x52, 0x02);
    ec_write(0x53, 0x04);
    ec_write(0x50, 0x0b);
    ec_complete();
    CHECK(ec_read(0x51) == 0x80 && ec_read(0x74) == 16, "H8 thermal block read returns 16 bytes");
    CHECK(ec_read(0x54) == 0x3a && ec_read(0x55) == 0x0c && ec_read(0x56) == 0 && ec_read(0x63) == 0,
          "zone 0 reads 313.0 K, zones 1-7 absent");
    ec_write(0x0f, 0x00);
    {
        const int gpi = gpi_events;

        tp380z_fn_tick(io_priv);
        CHECK(!tp380z_fn_key(0) && gpi_events == gpi, "Win passes through while awake");
        acpi_sleeping = 1;
        tp380z_fn_tick(io_priv);
        CHECK(tp380z_fn_key(0) && gpi_events == gpi + 1, "Win wakes a suspended machine on GPI1#");
        CHECK(tp380z_fn_key(3) && gpi_events == gpi + 1, "Win + F3 while suspended is consumed");
        acpi_sleeping = 0;
        tp380z_fn_tick(io_priv);
    }
    /* Win + F4 is Fn+F4: event 13h, held back while the BIOS masks it. */
    ((tp380z_ec_t *) ec_priv)->xd_mmx = 1;
    ec_write(0x00, 0x02);
    ec_write(0x12, 0x00);
    tp380z_fn_key(4);
    tp380z_fn_tick(io_priv);
    ec_send(0x66, 0x84);
    CHECK(ec_rb(0x62, ec_priv) == 0x00, "masked Fn+F4 posts nothing");
    ec_write(0x12, 0x08);
    tp380z_fn_key(4);
    tp380z_fn_tick(io_priv);
    ec_send(0x66, 0x84);
    CHECK(ec_rb(0x62, ec_priv) == 0x13, "Fn+F4 posts event 13h");
    ec_write(0x00, 0x00);
    ec_write(0x12, 0x00);
    ((tp380z_ec_t *) ec_priv)->xd_mmx = 0;
    ec_write(0x3a, 0);
    ec_write(0x52, 0x57);
    ec_write(0x53, 0x48);
    ec_write(0x50, 7);
    ec_complete();
    CHECK(ec_read(0x51) == 0x80 && ec_read(0x54) == 0x7f, "new EEPROM startup list selects the BIOS default");

    /* IGHT05WW 8334 / 8B08: the EC's own address (EC[0Fh], set by the
       BIOS) with send byte 05h powers off; the address is compared before
       the rotate. Anything else at that address is still an absent device. */
    ec_write(0x01, 0x20);
    ec_write(0x0f, 0x02);
    ec_write(0x52, 0x02);
    ec_write(0x53, 0x06);
    ec_write(0x50, 0x07);
    ec_complete();
    CHECK(power_offs == 0 && ec_read(0x51) == 0x90, "other internal command does not power off");
    ec_write(0x53, 0x05);
    ec_write(0x50, 0x06);
    ec_complete();
    CHECK(power_offs == 0 && ec_read(0x51) == 0x90, "command 05h needs send byte");
    ec_write(0x50, 0x04);
    ec_complete();
    CHECK(power_offs == 1, "send byte 05h to the EC powers off");
    tp380z_asic_reset(io_priv);
    ec_write(0x52, 0x00);
    ec_write(0x53, 0x05);
    ec_write(0x50, 0x04);
    ec_complete();
    CHECK(power_offs == 1 && ec_read(0x51) == 0x90, "no internal target while EC[0Fh] is zero");
    mem_size = 32768;
}

static int
added_has(const char *name)
{
    for (int i = 0; i < added_count; i++)
        if (!strcmp(added[i], name))
            return 1;
    return 0;
}

/* Group 3: 380XD Pentium MMX board. Its own ROM, the 430TX and PIIX4, the
   $PIR slot routing and the shared ASIC/EC; a missing ROM adds nothing. */
static void
test_tp380xd_mmx(void)
{
    machine_t model = { 0 };

    model.device = &tp380xd_mmx_device;
    added_count = slot_count = 0;
    stub_bios_ret = 0;
    pit_mode_word_keeps_count = 0;
    CHECK(machine_at_tp380xd_mmx_init(&model) == 0, "380XD MMX: missing ROM fails");
    CHECK(!strcmp(stub_bios_path, "roms/machines/tp380xd/icet31ww.bin"), "380XD MMX loads ICET31WW");
    CHECK(added_count == 0 && slot_count == 0, "380XD MMX: missing ROM adds no devices");

    /* The BIOS option: ICET18WW (the delivered unit's) is selectable, the BIOS entry comes first
       (machine_device_available() only looks at the first entry) and the Fn setting keeps the
       section name of the board's other device. */
    stub_bios_sel = "icet18ww";
    CHECK(machine_at_tp380xd_mmx_init(&model) == 0, "380XD MMX: missing ICET18WW fails");
    CHECK(!strcmp(stub_bios_path, "roms/machines/tp380xd/icet18ww.bin"), "380XD MMX loads ICET18WW when selected");
    stub_bios_sel = "tp380xd_mmx";
    CHECK(tp380xd_mmx_device.config[0].type == CONFIG_BIOS && !strcmp(tp380xd_mmx_device.config[0].default_string, "tp380xd_mmx"),
          "380XD MMX: BIOS option first, ICET31WW (keeping the machine's state file name) the default");
    CHECK(!strcmp(tp380xd_mmx_device.config[1].name, "fn_keys") && !strcmp(tp380xd_mmx_device.name, tp380xd_device.name),
          "380XD MMX: Fn setting stays in the board's config section");

    bios_only = 1;
    stub_bios_ret = 1;
    CHECK(machine_at_tp380xd_mmx_init(&model) == 1 && added_count == 0, "380XD MMX: bios_only stops after the ROM");
    bios_only = 0;

    mapped_count    = 0;
    last_flash_priv = NULL;
    CHECK(machine_at_tp380xd_mmx_init(&model) == 1, "380XD MMX init");
    CHECK(added_has("stub_430tx") && added_has("stub_piix4_b0") && !added_has("stub_piix4"),
          "380XD MMX: 430TX and PIIX4 rev. 01");
    CHECK(!added_has("stub_440bx") && !added_has("stub_piix4e"), "380XD MMX: no 440BX or PIIX4E");
    CHECK(added_has("stub_pc873xx") && last_params == (uintptr_t) (PC87338 | PCX730X_02E), "380XD MMX: Super I/O at 2Eh");
    CHECK(added_has("IBM ThinkPad 380Z ASIC") && io_base_reg == 0x15e8, "380XD MMX: shared IBM ASIC at 15E8h");
    CHECK(pit_mode_word_keeps_count == 1, "380XD MMX: PIIX4 counter keeps counting over a mode word");
    CHECK(slot_count == 4, "380XD MMX: four bus 0 slots");
    {
        static const int exp[4][6] = {
            { 0, 0x00, PCI_CARD_NORTHBRIDGE, 0, 0, 0 },
            { 0, 0x02, PCI_CARD_NORMAL,      1, 2, 0 },
            { 0, 0x03, PCI_CARD_VIDEO,       1, 0, 0 },
            { 0, 0x06, PCI_CARD_SOUTHBRIDGE, 1, 0, 4 }
        };
        for (int i = 0; i < 4 && i < slot_count; i++) {
            CHECK(slots[i][1] == exp[i][1] && slots[i][2] == exp[i][2], "380XD MMX: slot device and type");
            CHECK(slots[i][3] == exp[i][3] && slots[i][4] == exp[i][4] && slots[i][5] == exp[i][5],
                  "380XD MMX: slot routing follows $PIR");
        }
    }
    check_bank(3, "380XD MMX: reset maps flash bank 60000h");
    io_wb(0x15ee, 0x00, io_priv);
    io_wb(0x15ef, 0x01, io_priv);
    check_bank(2, "380XD MMX: E065 selector 1 maps bank 40000h");
    CHECK(ec_ports, "380XD MMX: EC at 62h/66h");

    /* The lid: 36h bit 2 [M] and the PIIX4's LID input, low when closed [B]. */
    CHECK(lid_set != NULL && lid_level == 1 && ec_read(0x36) == 0x34, "380XD MMX: lid open at power-on");
    lid_set(lid_priv, 1);
    CHECK(lid_level == 0 && ec_read(0x36) == 0x30, "380XD MMX: closed lid");
    tp380z_asic_device.reset(io_priv);
    CHECK(ec_read(0x36) == 0x30, "380XD MMX: the lid stays closed over a reset");
    lid_set(lid_priv, 0);
    CHECK(lid_level == 1 && ec_read(0x36) == 0x34, "380XD MMX: lid opened");

    /* The battery window as the 380XD read it on AC with no main pack [M]. */
    {
        static const uint8_t no_pack[16] = { 0x00, 0xc7, 0x00, 0xff, 0x7f, 0xff, 0xff, 0x00,
                                             0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
        for (int i = 0; i < 16; i++) {
            io_wb(0x15ec, (uint8_t) i, io_priv);
            CHECK(io_rb(0x15ec, io_priv) == i, "380XD MMX: battery window index, never busy");
            io_wb(0x15ed, 0x5a, io_priv);
            CHECK(io_rb(0x15ed, io_priv) == no_pack[i], "380XD MMX: AC and no battery pack");
        }
    }

    tp380z_asic_device.close(io_priv);
    intel_flash_bxt_paged_device.close(last_flash_priv);
    CHECK(!ec_ports && io_rb == NULL, "380XD MMX: board devices released");
}

/* Group 4: 380XD Pentium II board. Its own ROM, the no-AGP 440BX and PIIX4E,
   the 512 KiB L2 stand-in, the MMX board's $PIR routing and the shared ASIC/EC. */
static void
test_tp380xd_pii(void)
{
    machine_t model = { 0 };

    added_count = slot_count = 0;
    stub_bios_ret = 0;
    pit_mode_word_keeps_count = 0;
    l2_diag_size = 0;
    CHECK(machine_at_tp380xd_pii_init(&model) == 0, "380XD PII: missing ROM fails");
    CHECK(!strcmp(stub_bios_path, "roms/machines/tp380xd/ifet19ww.bin"), "380XD PII loads IFET19WW");
    CHECK(added_count == 0 && slot_count == 0 && l2_diag_size == 0, "380XD PII: missing ROM adds no devices");

    bios_only = 1;
    stub_bios_ret = 1;
    CHECK(machine_at_tp380xd_pii_init(&model) == 1 && added_count == 0, "380XD PII: bios_only stops after the ROM");
    bios_only = 0;

    mapped_count    = 0;
    last_flash_priv = NULL;
    CHECK(machine_at_tp380xd_pii_init(&model) == 1, "380XD PII init");
    CHECK(added_has("stub_440bx") && added_has("stub_piix4e"), "380XD PII: no-AGP 440BX and PIIX4E");
    CHECK(!added_has("stub_430tx") && !added_has("stub_piix4_b0") && !added_has("stub_piix4"),
          "380XD PII: no 430TX or PIIX4");
    CHECK(added_has("stub_pc873xx") && last_params == (uintptr_t) (PC87338 | PCX730X_02E), "380XD PII: Super I/O at 2Eh");
    CHECK(added_has("IBM ThinkPad 380Z ASIC") && io_base_reg == 0x15e8, "380XD PII: shared IBM ASIC at 15E8h");
    CHECK(l2_diag_size == 512 * 1024, "380XD PII: 512 KiB L2 for the BBL_CR self-test");
    CHECK(pit_mode_word_keeps_count == 1, "380XD PII: PIIX4 counter keeps counting over a mode word");
    CHECK(slot_count == 4, "380XD PII: four bus 0 slots");
    {
        static const int exp[4][6] = {
            { 0, 0x00, PCI_CARD_NORTHBRIDGE, 0, 0, 0 },
            { 0, 0x02, PCI_CARD_NORMAL,      1, 2, 0 },
            { 0, 0x03, PCI_CARD_VIDEO,       1, 0, 0 },
            { 0, 0x06, PCI_CARD_SOUTHBRIDGE, 1, 0, 4 }
        };
        for (int i = 0; i < 4 && i < slot_count; i++) {
            CHECK(slots[i][1] == exp[i][1] && slots[i][2] == exp[i][2], "380XD PII: slot device and type");
            CHECK(slots[i][3] == exp[i][3] && slots[i][4] == exp[i][4] && slots[i][5] == exp[i][5],
                  "380XD PII: slot routing follows $PIR");
        }
    }
    check_bank(3, "380XD PII: reset maps flash bank 60000h");
    io_wb(0x15ee, 0x00, io_priv);
    io_wb(0x15ef, 0x01, io_priv);
    check_bank(2, "380XD PII: E065 selector 1 maps bank 40000h");
    CHECK(ec_ports, "380XD PII: EC at 62h/66h");

    tp380z_asic_device.close(io_priv);
    intel_flash_bxt_paged_device.close(last_flash_priv);
    CHECK(!ec_ports && io_rb == NULL, "380XD PII: board devices released");
}

int
main(void)
{
    rom = (uint8_t *) calloc(1, 0x80000);
    if (!rom)
        return 1;

    /* Stamp distinct signatures in all four 128 KiB banks. */
    for (uint32_t b = 0; b < 4; b++) {
        uint32_t base = b << 17;
        rom[base + 0x00000] = (uint8_t) (0x10u + b);
        rom[base + 0x1fff0] = (uint8_t) (0xa0u + b);
        rom[base + 0x0e087] = (uint8_t) (0x50u + b);
    }

    /* Group 1: Paged Intel 28F004BXT standalone tests. */
    mapped_count        = 0;
    flushmmucache_calls = 0;
    decode_hook_calls   = 0;
    void *flash = intel_flash_bxt_paged_device.init(&intel_flash_bxt_paged_device);
    CHECK(flash != NULL, "paged flash init");
    CHECK(mapped_count == 4, "paged flash registers 4x64K windows (low E/F + high E/F)");
    check_bank(3, "reset defaults to top bank 0x60000");

    /* Same-page call is a no-op (no unnecessary flushmmucache). */
    intel_flash_bios_set_page(flash, 0x60000u);
    CHECK(flushmmucache_calls == 0, "same-page set_page skips flush");

    /* Unaligned/out-of-range offsets mask cleanly to 128 KiB bank within 512 KiB. */
    intel_flash_bios_set_page(flash, 0x80000u + 0x41234u);
    CHECK(flushmmucache_calls == 1, "page switch triggers flushmmucache");
    check_bank(2, "masked bank 0x40000");

    intel_flash_bios_set_page(flash, 0x20000u);
    check_bank(1, "bank 0x20000");
    intel_flash_bios_set_page(flash, 0x00000u);
    check_bank(0, "bank 0x00000");
    intel_flash_bios_set_page(flash, 0x60000u);
    check_bank(3, "return to bank 0x60000");
    CHECK(decode_hook_fn == intel_flash_decode_hook, "decode hook registered");
    CHECK(decode_hook_calls > 0, "decode hook invoked on switches");

    intel_flash_bxt_paged_device.close(flash);
    CHECK(decode_hook_fn == NULL, "decode hook cleared on close");

    /* Group 2: tp380z ASIC 15E8h-15EFh bank switching & fail-closed unmodelled ports. */
    mapped_count        = 0;
    flushmmucache_calls = 0;
    last_flash_priv     = NULL;
    void *asic = tp380z_asic_device.init(&tp380z_asic_device);
    CHECK(asic != NULL && last_flash_priv != NULL, "asic init creates paged flash");
    CHECK(io_base_reg == 0x15e8 && io_len_reg == 8, "asic maps 15E8h-15EFh");
    check_bank(3, "asic reset selects selector 0 -> bank 0x60000");

    test_ec();
    test_ec_sci();
    CHECK(tp_present == 1 && tp_wired == 1, "soldered TrackPoint is wired to the AUX channel");

    /* Provisional reset strap: index 04h reads 08h so POST runs. */
    io_wb(0x15ee, 0x04, io_priv);
    CHECK(io_rb(0x15ee, io_priv) == 0x04, "15EEh reads back index 04h");
    CHECK(io_rb(0x15ef, io_priv) == 0x08, "index 04h resets to the provisional strap 08h");

    /* Unmodelled 15E8h-15EBh fail closed to 0xFF. */
    for (uint16_t p = 0x15e8; p <= 0x15eb; p++) {
        io_wb(p, 0x5a, io_priv);
        CHECK(io_rb(p, io_priv) == 0xff, "unmodelled ASIC port returns FFh");
    }

    /* POST 0C05 pulses ACI. AML _Q7F does the same via read/modify/write. */
    io_wb(0x15ec, 0x7f, io_priv);
    io_wb(0x15ed, 0x01, io_priv);
    CHECK(io_rb(0x15ed, io_priv) == 0x01, "ACI bit 0 set");
    io_wb(0x15ed, 0x00, io_priv);
    CHECK(io_rb(0x15ec, io_priv) == 0x7f, "POST reads idle I2CB index after pulse");
    CHECK(io_rb(0x15ed, io_priv) == 0x00, "ACI bit 0 cleared");
    CHECK(io_rb(0x15ee, io_priv) == 0x04, "I2CB independent of ASIC index");
    io_wb(0x15ed, 0xa4, io_priv);
    io_wb(0x15ec, 0x7e, io_priv);
    io_wb(0x15ed, 0x11, io_priv);
    CHECK(io_rb(0x15ed, io_priv) == 0xff, "unknown I2CB data fails closed");
    io_wb(0x15ec, 0x7f, io_priv);
    io_wb(0x15ed, io_rb(0x15ed, io_priv) | 1, io_priv);
    CHECK(io_rb(0x15ed, io_priv) == 0xa5, "ACI preserves unrelated bits");
    io_wb(0x15ed, io_rb(0x15ed, io_priv) & 0xfe, io_priv);
    CHECK(io_rb(0x15ed, io_priv) == 0xa4, "ACI pulse preserves unrelated bits");

    /* The window's battery bytes are measured on the MMX unit only. */
    io_wb(0x15ec, 0x01, io_priv);
    CHECK(io_rb(0x15ed, io_priv) == 0xff, "380XD PII: battery window unmodelled");
    io_wb(0x15ec, 0x7f, io_priv);

    /* Switch selector via index 00h preserving upper bits 7:2 (e.g. VDPW/CBPW). */
    const uint8_t upper = 0x30u;
    io_wb(0x15ee, 0x00, io_priv);
    for (uint8_t sel = 0; sel < 4; sel++) {
        io_wb(0x15ef, (uint8_t) (upper | sel), io_priv);
        CHECK(io_rb(0x15ef, io_priv) == (uint8_t) (upper | sel), "index 00h preserves bits 7:2");
        check_bank((uint8_t) (3u - sel), "selector maps bank 3-sel");
    }

    /* Index isolation across 00h..FFh. */
    for (uint16_t idx = 1; idx < 256; idx++) {
        io_wb(0x15ee, (uint8_t) idx, io_priv);
        io_wb(0x15ef, (uint8_t) (idx ^ 0xa5u), io_priv);
    }
    io_wb(0x15ee, 0x00, io_priv);
    CHECK(io_rb(0x15ef, io_priv) == (uint8_t) (upper | 3u), "index 00h untouched by 01h..FFh");
    for (uint16_t idx = 1; idx < 256; idx++) {
        io_wb(0x15ee, (uint8_t) idx, io_priv);
        CHECK(io_rb(0x15ef, io_priv) == (uint8_t) (idx ^ 0xa5u), "index 01h..FFh isolated");
    }

    /* Reset restores index 00h, regs 00h, and bank 0x60000. */
    tp380z_asic_device.reset(asic);
    CHECK(io_rb(0x15ee, io_priv) == 0x00, "reset clears index");
    CHECK(io_rb(0x15ef, io_priv) == 0x00, "reset clears index 00h data");
    CHECK(io_rb(0x15ed, io_priv) == 0xff, "reset deselects ACI");
    io_wb(0x15ec, 0x7f, io_priv);
    CHECK(io_rb(0x15ed, io_priv) == 0, "reset clears ACI latch");
    check_bank(3, "reset restores bank 0x60000");

    tp380z_asic_device.close(asic);
    CHECK(!ec_ports && !spd_present, "EC ports and row layout released");
    CHECK(io_rb == NULL && io_wb == NULL, "asic close removes IO handler");
    intel_flash_bxt_paged_device.close(last_flash_priv);

    test_tp380xd_mmx();
    test_tp380xd_pii();
    free(rom);

    if (fails) {
        fprintf(stderr, "TP380Z board tests FAILED (%d/%d)\n", fails, checks);
        return 1;
    }
    printf("TP380Z board tests passed (%d checks)\n", checks);
    return 0;
}
