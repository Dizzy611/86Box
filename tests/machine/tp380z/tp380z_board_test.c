/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Unit tests for ThinkPad 380Z (tp380z) paged Intel 28F004BXT flash
 *          and IBM ASIC (15E8h-15EFh) bank switching, the EC transport
 *          and its event queue.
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
#include <86box/runctl.h>
#include "cpu.h"
#include <86box/machine.h>
#include <86box/acpi.h>

/* -------- Minimal emulator stubs -------- */
int             bios_only              = 0;
int             machine                = 0;
int             gfxcard[GFXCARD_MAX]   = { 0 };
int             sound_card_current[4]  = { 0 };
int             pcmcia_controller_type = 0;
uint32_t        biosmask               = 0x7ffff;
uint8_t        *rom                    = NULL;
mem_mapping_t   bios_mapping;
mem_mapping_t   bios_high_mapping;
int             flushmmucache_calls    = 0;

/* Satisfy unused extern declarations referenced by headers / init function. */
const device_t i440bx_no_agp_rev02_device     = { .name = "stub_440bx" };
const device_t piix4e_vrt_on_set_device       = { .name = "stub_piix4e" };
const device_t pc873xx_device                 = { .name = "stub_pc873xx" };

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

int acpi_sleeping = 0;
int (*keyboard_fn_handler)(int key) = NULL;
void device_context(const device_t *d) { (void) d; }
void device_context_restore(void) { }
int machine_get_config_int(char *str) { (void) str; return 0; }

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

static int tp_fw = -1;
void
mouse_ps2_trackpoint_firmware(uint8_t id)
{
    tp_fw = id;
}

static uint8_t kbc_command_byte = 0x57;
const device_t kbc_at_device    = { .name = "KBC stub" };
void *device_get_priv(const device_t *dev) { return (dev == &kbc_at_device) ? &kbc_command_byte : NULL; }
uint8_t kbc_at_get_command_byte(void *priv) { return *(uint8_t *) priv; }
void kbc_at_set_command_byte(void *priv, uint8_t val) { *(uint8_t *) priv = val; }

static int resumes = 0;
void runctl_resume(run_pause_t reason) { (void) reason; resumes++; }

void machine_set_lid(void (*set)(void *priv, int closed), void *priv) { (void) set; (void) priv; }

void
acpi_gpe_event(int source)
{
    if (source == ACPI_GPE_GPI)
        gpi_events++;
}

void pclog_ex(const char *fmt, va_list ap) { (void) fmt; (void) ap; }
void warning(const char *fmt, ...) { (void) fmt; }
void fatal(const char *fmt, ...) { (void) fmt; abort(); }
static int power_offs = 0;
void plat_power_off(void) { power_offs++; }
const char *machine_get_nvr_name_ex(int m) { (void) m; return stub_nvr_name; }
void machine_at_common_init(const machine_t *model) { (void) model; }
void machine_at_add_kbc(const machine_t *model) { (void) model; }
const device_t *machine_get_vid_device(int m) { (void) m; return NULL; }
const device_t *machine_get_snd_device(int m) { (void) m; return NULL; }
const device_t *machine_get_pcmcia_device(int m) { (void) m; return NULL; }
int bios_load(const char *fn1, const char *fn2, uint32_t addr, int sz, int flags, int off) { (void) fn1; (void) fn2; (void) addr; (void) sz; (void) flags; (void) off; return 0; }
void pci_init(int flags) { (void) flags; }
void pci_register_bus_slot(int bus, int card, int type, int inta, int intb, int intc, int intd) { (void) bus; (void) card; (void) type; (void) inta; (void) intb; (void) intc; (void) intd; }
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
    void *p = d->init ? d->init(d) : NULL;
    if (d->local == 32) /* FLAG_PAGED */
        last_flash_priv = p;
    return p;
}

void *device_add_params(const device_t *d, void *params) { (void) d; (void) params; return NULL; }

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

static uint8_t
ec_query(void)
{
    ec_send(0x66, 0x84);
    CHECK(ec_rb(0x66, ec_priv) & 1, "query answered");
    return ec_rb(0x62, ec_priv);
}

/* IGHT05WW 8F4E, 7E4E..7E72 and 897A: the event queue, SCI_EVT (status
   bit 5) and the query command. */
static void
test_ec_events(void)
{
    if (ec_ports != 3 || !ec_timer)
        return;

    tp380z_ec_t *ec = ec_priv;
    tp380z_asic_reset(io_priv);

    int before = gpi_events;
    tp380z_ec_event(ec, TP380Z_EV_FN);
    CHECK(gpi_events == before && !(ec_rb(0x66, ec_priv) & 0x20), "events are dropped until the host enables them");

    /* What IGET30WW leaves before an APM suspend: EC 00h = 96h, mask 15h =
       04h (2Ah) and 17h = 56h (39h, 3Ah, 3Ch, 3Eh). */
    ec_write(0x00, 0x96);
    ec_write(0x15, 0x04);
    ec_write(0x17, 0x56);
    before = gpi_events;
    tp380z_ec_event(ec, 0x13);
    tp380z_ec_event(ec, 0x2b);
    CHECK(gpi_events == before && !(ec_rb(0x66, ec_priv) & 0x20), "events outside the mask do not signal");

    tp380z_ec_event(ec, TP380Z_EV_FN);
    CHECK(gpi_events == before + 1 && ec_rb(0x66, ec_priv) == 0x20, "Fn sets SCI_EVT and pulses");
    tp380z_ec_event(ec, 0x2a);
    CHECK(gpi_events == before + 1, "one event is offered at a time");
    ec_wb(0x66, 0x80, ec_priv);
    CHECK(ec_rb(0x66, ec_priv) == 0x2a, "a host write keeps SCI_EVT");
    timer_disable(ec_timer);
    ec_timer->callback(ec_timer->priv);
    ec_send(0x62, 0x3a);
    (void) ec_rb(0x62, ec_priv);

    before = gpi_events;
    CHECK(ec_query() == TP380Z_EV_FN, "query returns Fn");
    CHECK(gpi_events == before + 2, "query pulses, then the next event is offered");
    CHECK(ec_rb(0x66, ec_priv) & 0x20, "SCI_EVT set for the second event");
    CHECK(ec_query() == 0x2a, "query returns lid open");
    CHECK(!(ec_rb(0x66, ec_priv) & 0x20), "SCI_EVT clears with the queue empty");
    CHECK(ec_query() == 0, "empty query returns 0");

    /* Nothing is offered in the middle of a transaction. */
    ec_send(0x66, 0x80);
    tp380z_ec_event(ec, TP380Z_EV_FN);
    CHECK(!(ec_rb(0x66, ec_priv) & 0x20), "event waits for the transaction");
    ec_send(0x62, 0x3a);
    CHECK(ec_rb(0x66, ec_priv) & 0x20, "offered when the transaction ends");
    (void) ec_rb(0x62, ec_priv);
    CHECK(ec_query() == TP380Z_EV_FN, "deferred event");

    ec_send(0x66, 0xd2);
    before = gpi_events;
    tp380z_ec_event(ec, TP380Z_EV_FN);
    CHECK(gpi_events == before && (ec_rb(0x66, ec_priv) & 0x20), "D2 inhibits the pulse, not SCI_EVT");
    ec_send(0x66, 0xd3);
    CHECK(ec_query() == TP380Z_EV_FN, "inhibited event still readable");

    ec_write(0x35, 0x0c);
    tp380z_ec_event(ec, TP380Z_EV_FN);
    CHECK(!(ec_rb(0x66, ec_priv) & 0x20), "EC 35h bit 3 drops events");
    ec_write(0x35, 0x04);

    /* One event offered and 15 queued; older entries are lost. */
    for (int i = 0x10; i < 0x20; i++)
        ec_write((uint8_t) i, 0xff);
    for (int i = 1; i <= 20; i++)
        tp380z_ec_event(ec, (uint8_t) i);
    CHECK(ec_query() == 1, "offered event is not overwritten");
    for (int i = 6; i <= 20; i++)
        CHECK(ec_query() == i, "queue keeps the newest 15");
    CHECK(ec_query() == 0, "queue drained");
    tp380z_ec_event(ec, 0);
    tp380z_ec_event(ec, 0x80);
    CHECK(!(ec_rb(0x66, ec_priv) & 0x20), "codes 0 and 80h are not events");

    /* The Win key stand-in. */
    CHECK(tp380z_fn_key(-1) == 0, "other keys are not Fn");
    tp380z_fn_poll(ec);
    CHECK(!(ec_rb(0x66, ec_priv) & 0x20), "no event without a press");
    for (int n = 1; n <= 12; n++) {
        (void) tp380z_fn_key(n);
        tp380z_fn_poll(ec);
        CHECK(ec_query() == 0x0f + n, "Win+F1 to F12 send Fn+F1 to F12");
    }
    ec_write(0x12, 0xf7);
    (void) tp380z_fn_key(4);
    tp380z_fn_poll(ec);
    CHECK(ec_query() == 0, "a masked hotkey sends nothing");
    ec_write(0x12, 0xff);
    ec_write(0x3a, 0x01);
    (void) tp380z_fn_key(-1);
    tp380z_fn_poll(ec);
    CHECK(ec_query() == 0x2f, "a key restores a screen blanked with Fn+F3");
    ec_write(0x3a, 0x00);

    /* The lid: EC 36h bit 2 and events 2Ah and 2Bh. */
    tp380z_lid(ec, 1);
    CHECK(ec_read(0x36) == 0x30 && ec_query() == 0x2b, "closed lid");
    tp380z_lid(ec, 1);
    CHECK(ec_query() == 0, "no event without a change");
    acpi_sleeping = 1;
    tp380z_lid(ec, 0);
    acpi_sleeping = 0;
    CHECK(ec_read(0x36) == 0x34 && ec_query() == 0x2a && resumes == 1, "opened lid resumes");
    CHECK(tp380z_fn_key(0) == 0, "awake, the Win tap still reaches the guest");
    tp380z_fn_poll(ec);
    CHECK(ec_query() == TP380Z_EV_FN, "a press sends Fn");
    CHECK(timer_is_enabled(&ec->fn_timer), "poll rearms");
    acpi_sleeping = 1;
    CHECK(tp380z_fn_key(0) == 1, "asleep, the press is consumed");
    acpi_sleeping = 0;
    tp380z_fn_poll(ec);

    tp380z_ec_event(ec, TP380Z_EV_FN);
    tp380z_lid(ec, 1);
    tp380z_asic_reset(io_priv);
    CHECK(ec_read(0x36) == 0x30, "the lid stays closed over a reset");
    tp380z_lid(ec, 0);
    CHECK(ec_rb(0x66, ec_priv) == 0 && !ec->event && (ec->head == ec->tail), "reset drops events");
    CHECK(ec_query() == 0, "nothing left to query");
}

static void
test_ec(void)
{
    CHECK(ec_ports == 3 && ec_rb && ec_wb && ec_timer, "EC data and status handlers installed");
    if (ec_ports != 3 || !ec_timer)
        return;
    CHECK(ec_rb(0x66, ec_priv) == 0, "idle EC");
    /* DSDT _LID and the video BIOS read HPLD, EC 36h bit 2: 1 is open. */
    CHECK(ec_read(0x36) == 0x34, "lid open and AC present at reset");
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
    /* IGHT05WW 7D2E: E0h-FFh hold the controller's identity. */
    CHECK(ec_read(0xe0) == '0' && ec_read(0xe9) == 0x05 && ec_read(0xf0) == 'I', "EC upper RAM holds the identity and ignores writes");
    ec_send(0x66, 0x80);
    ec_send(0x62, 0x49);
    ec_wb(0x66, 0x81, ec_priv);
    CHECK(ec_rb(0x62, ec_priv) == 5, "pending output survives a busy write");
    for (int mb = 16; mb <= 128; mb *= 2) {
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

    /* IGHT05WW 98AA: command 04h block read, a word per thermal zone. */
    ec_write(0x52, 0x02);
    ec_write(0x53, 0x04);
    ec_write(0x50, 0x0b);
    ec_complete();
    CHECK(ec_read(0x51) == 0x80 && ec_read(0x74) == 16, "thermal block read returns 16 bytes");
    CHECK(ec_read(0x54) == 0x3a && ec_read(0x55) == 0x0c && ec_read(0x56) == 0 && ec_read(0x63) == 0,
          "zone 0 reads 313.0 K, zones 1-7 absent");
    ec_write(0x53, 0x05);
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
    test_ec_events();
    CHECK(tp_present == 1 && tp_wired == 1, "soldered TrackPoint is wired to the AUX channel");
    CHECK(tp_fw == 0x0b, "TrackPoint firmware ID");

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
    free(rom);

    if (fails) {
        fprintf(stderr, "TP380Z board tests FAILED (%d/%d)\n", fails, checks);
        return 1;
    }
    printf("TP380Z board tests passed (%d checks)\n", checks);
    return 0;
}
