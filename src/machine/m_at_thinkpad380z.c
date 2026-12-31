/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Implementation of the IBM ThinkPad 380Z (2635) and of the
 *          ThinkPad 380XD (2635) Pentium MMX board, which shares its IBM
 *          ASIC, EC, PIIX4 and slot layout with the 380Z [B].
 *
 *          Board bring-up: Intel 440BX (no AGP, 8086:7192),
 *          Intel PIIX4E (00:06.0..3), onboard NeoMagic NM2200 (00:03.0),
 *          PCI1250A CardBus bridge (00:02.0..1), NS PC87338 Super I/O
 *          at 02Eh (the BIOS programs that register set; the exact part
 *          is unread), onboard
 *          Crystal CS4237B (no EEPROM), and the IBM ASIC at 15E8h-15EFh
 *          paging the unmodified 512 KiB IGET30WW flash through 128 KiB
 *          windows at 0E0000h and FFFE0000h.
 *
 *          The EC at 62h/66h handles RAM access and SMBus byte data
 *          for expansion memory and the board EEPROM, and pulses SCI
 *          (PIIX4E GPI1#) after each byte it consumes. Unmodelled ASIC
 *          ports 15E8h-15EBh return FFh. The SCIO reset inputs are unread:
 *          register 04h starts at a provisional 08h.
 *
 * Authors: Dizzy O'Malley-Morrison <dizzy@domad.science>
 *
 *          Copyright 2026 Dizzy O'Malley-Morrison.
 */
#include <errno.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define HAVE_STDARG_H
#include <86box/86box.h>
#include <86box/mem.h>
#include <86box/io.h>
#include <86box/rom.h>
#include <86box/device.h>
#include <86box/chipset.h>
#include <86box/flash.h>
#include <86box/spd.h>
#include <86box/timer.h>
#include <86box/pit.h>
#include <86box/nvr.h>
#include <86box/acpi.h>
#include <86box/sio.h>
#include <86box/video.h>
#include <86box/sound.h>
#include <86box/pcmcia.h>
#include <86box/keyboard.h>
#include <86box/mouse.h>
#include <86box/pci.h>
#include <86box/plat.h>
#include <86box/plat_unused.h>
#include "cpu.h"
#include <86box/machine.h>
#include <86box/l2_diag.h>
#include <86box/runctl.h>

#ifdef ENABLE_TP380Z_LOG
int tp380z_do_log = ENABLE_TP380Z_LOG;

static void
tp380z_log(const char *fmt, ...)
{
    va_list ap;

    if (tp380z_do_log) {
        va_start(ap, fmt);
        pclog_ex(fmt, ap);
        va_end(ap);
    }
}
#else
#    define tp380z_log(fmt, ...)
#endif

#define TP380Z_ASIC_BASE 0x15e8
#define TP380Z_ASIC_LEN  8
#define TP380Z_I2CB_ACI  0x7f

#define EC_DATA          0x62
#define EC_SC            0x66
#define EC_OBF           0x01
#define EC_IBF           0x02
#define EC_CMD           0x08
#define EC_SCI_EVT       0x20

enum {
    EC_IDLE,
    EC_READ_ADDR,
    EC_WRITE_ADDR,
    EC_WRITE_DATA
};

typedef struct tp380z_ec_t {
    pc_timer_t timer;
    pc_timer_t smbus_timer;
    pc_timer_t mailbox_timer;
    spd_t      onboard;
    spd_t      socket;
    uint8_t    status;
    uint8_t    input;
    uint8_t    output;
    uint8_t    state;
    uint8_t    addr;
    uint8_t    inhibit;
    uint8_t    regs[256];
    uint8_t    eeprom[256];
    int        dirty;
    int        xd_mmx; /* Use the values read from the 380XD MMX unit. */
    int        lid_closed;
    uint8_t    events[16];
    uint8_t    event_count;
    char       path[1024];
} tp380z_ec_t;

/* The onboard descriptor at IGET30WW E000:2E5A is read from ROM. The
   expansion EEPROM is behind the EC, invisible on the PIIX4 SMBus.
   Supply the same ranks to spd_write_drbs without registering EEPROMs. */
static void
tp380z_memory_init(tp380z_ec_t *ec)
{
    spd_t     *slot = &ec->socket;
    spd_edo_t *edo  = &slot->edo_data;

    memset(slot, 0, sizeof(*slot));
    ec->onboard.size = ec->onboard.row1 = 32;
    memset(spd_modules, 0, sizeof(spd_modules));
    spd_modules[0] = &ec->onboard;
    spd_present    = 1;

    /* Provisional 3.3V 60 ns 64-bit EDO geometry. No module dump yet. */
    switch (mem_size) {
        case 40 * 1024:
        case 48 * 1024:
        case 64 * 1024:
        case 96 * 1024:
        case 160 * 1024:
            break;
        default:
            return;
    }

    slot->slot          = 1;
    slot->size          = (mem_size >> 10) - 32;
    slot->row1          = slot->size > 32 ? slot->size / 2 : slot->size;
    slot->row2          = slot->size - slot->row1;
    edo->bytes_used     = 128;
    edo->spd_size       = 8;
    edo->mem_type       = SPD_TYPE_EDO;
    edo->row_bits       = (slot->row1 == 64) ? 13 : ((slot->row1 == 8) ? 11 : 12);
    edo->col_bits       = (slot->row1 == 16 || slot->row1 == 8) ? 9 : 10;
    edo->banks          = slot->row2 ? 2 : 1;
    edo->data_width_lsb = 64;
    edo->signal_level   = SPD_SIGNAL_LVTTL;
    edo->trac           = 60;
    edo->tcac           = 15;
    edo->dram_width     = 8;
    for (int i = 0; i < 63; i++)
        edo->checksum += slot->data[i];
    spd_modules[1] = slot;
}

/* IGHT05WW 8C4E..8CC9. Each set bit of EC[49h] masks a range of
   the board EEPROM. Reads in a masked range return zero, writes are
   discarded. Read and write ranges differ for four of the bits. */
static int
tp380z_eeprom_masked(uint8_t mask, uint8_t offset, int read)
{
    static const struct {
        uint8_t base;
        uint8_t length;
        int     write_only;
    } ranges[] = {
        { 0x10, 16, 1 },
        { 0x30, 8,  0 },
        { 0x38, 8,  0 },
        { 0x40, 8,  0 },
        { 0x48, 8,  1 },
        { 0x0e, 2,  0 },
        { 0x20, 16, 1 },
        { 0x50, 2,  1 }
    };

    for (unsigned i = 0; i < sizeof(ranges) / sizeof(ranges[0]); i++) {
        if (!(mask & (1 << i)) || (read && ranges[i].write_only))
            continue;
        if (offset >= ranges[i].base && offset - ranges[i].base < ranges[i].length)
            return 1;
    }

    return 0;
}

/* F000:745D/747E use byte data cycles on EC channel 0, address 57h.
   Keep the byte-addressable window separate from both flash and CMOS.
   The factory contents and any higher address bits are unknown.

   An erased part cannot pass POST. A new image is zeroed, which leaves no
   password set, with 50h bits 1:0 set so that POST computes the CRC at 0Eh
   itself and clears them (IGET30WW E000:26A0). This is a stand-in until a
   real part has been read. */
static void
tp380z_eeprom_init(tp380z_ec_t *ec)
{
    FILE *fp;

    snprintf(ec->path, sizeof(ec->path), "%s.eeprom", machine_get_nvr_name_ex(machine));
    memset(ec->eeprom, 0x00, sizeof(ec->eeprom));
    ec->eeprom[0x50] = 0x03;
    /* [B] The startup sequence is the four bytes at 48h: E000:2786 reads
       them with INT 15h D202h BX=24h CX=4, whose BX counts 16-bit words.
       E000:2FBF makes 00h/01h a diskette (DH=80h) and any other byte a
       drive number (80h hard disk, 7Fh end). Zeros give A: four times and
       no hard disk. A first byte of 7Fh makes E000:27B5 use the BIOS's own
       list: A:, 80h, 7Dh, 80h. [I] A new image asks for that list; what a
       factory part holds has not been read. 48h-4Fh is under the CRC at
       0Eh, which POST computes because of 50h. */
    ec->eeprom[0x48] = 0x7f;
    /* INT 15h D204h BL=3 only verifies this CRC (same polynomial and start
       value), over 02h-0Dh and 52h-7Fh, stored low byte first. This is its
       value for those bytes all zero. */
    ec->eeprom[0x00] = 0x76;
    ec->eeprom[0x01] = 0xe6;
    fp = nvr_fopen(ec->path, "rb");
    if (fp) {
        if (fread(ec->eeprom, 1, sizeof(ec->eeprom), fp) != sizeof(ec->eeprom) || fgetc(fp) != EOF || ferror(fp)) {
            warning("TP380Z: invalid EEPROM image %s, leaving device disconnected\n", ec->path);
            ec->path[0] = 0;
        }
        fclose(fp);
    } else if (errno != ENOENT) {
        warning("TP380Z: cannot open EEPROM %s\n", ec->path);
        ec->path[0] = 0;
    }
}

static void
tp380z_eeprom_save(tp380z_ec_t *ec)
{
    if (ec->dirty) {
        FILE *fp = nvr_fopen(ec->path, "wb");
        int   ok = 0;

        if (fp) {
            ok = fwrite(ec->eeprom, 1, sizeof(ec->eeprom), fp) == sizeof(ec->eeprom);
            if (fclose(fp))
                ok = 0;
        }
        if (!ok)
            warning("TP380Z: failed to save EEPROM %s\n", ec->path);
    }
}

/* IGHT05WW 8334..850C, 85A0. The EC SMBus is separate from the
   PIIX4 host. The status high bit means complete even on an error. */
static void
tp380z_ec_transfer(void *priv)
{
    tp380z_ec_t  *ec       = priv;
    uint8_t      *regs     = ec->regs;
    const uint8_t protocol = regs[0x50];
    const uint8_t channel  = (regs[0x3a] >> 4) & 3;
    uint8_t       target   = regs[0x52];
    uint8_t       error    = 0;

    /* [B] IGHT05WW 8334: before any bus cycle, an address equal to EC[0Fh]
       (compared as written, before the rotate below) selects a target
       inside the EC. 89F4 dispatches its command byte EC[53h] through the
       table at 8A0E. Command 05h, sent as protocol 04h (send byte), runs
       8B08 -> 0542: P6DR bit 0 low with its DDR bit set, then 02CE sets
       the power state F810 to 0Eh and returns to the main loop without
       completing the transfer. The APM power-off handler in IGET30WW sends
       it after parking the disk (EC[52h]=02h = EC[0Fh]). [I] P6.0 holds
       the main supply on. */
    if (regs[0x0f] && (target == regs[0x0f])) {
        if ((regs[0x53] == 0x05) && (protocol == 0x04)) {
            tp380z_log("TP380Z EC: internal target power off\n");
            plat_power_off();
            return;
        }
        /* The other internal commands are not modelled; they still fail
           as an absent device. */
        tp380z_log("TP380Z EC: unmodelled internal target command %02X protocol %02X\n",
                   regs[0x53], protocol);
    }

    if (regs[0x01] & 0x20)
        target = (target >> 1) | (target << 7);

    if (regs[0x0f] && (regs[0x52] == regs[0x0f]) && (regs[0x53] == 0x04) && (protocol == 0x0b)) {
        /* [B] IGHT05WW 8334 answers a target equal to EC[0Fh] itself (the
           BIOS sets it) through its command table at 89F4. Command 04h as a
           block read (8A9C -> 98AA) returns 16 bytes: for each thermal zone
           0-7 a little-endian word in 0.1 K, (T + 273.0) * 10, from the
           sensor's half-degree reading, or 0 for an absent zone (FF37 bit
           clear). The SMM thermal check (ICET31WW 1000:B22A, AA64) refuses a
           resume from suspend above the zone's critical threshold (71 C);
           an empty block left its readings uninitialised. [I] One zone, at
           a fixed 40 C: the laptop's zones and temperatures are unmeasured.
           The H8 also posts event 35h on completion; the event queue is not
           modelled. */
        /* [M] The 380XD MMX read 23.0 C on an idle machine after a cold
           boot, one zone; one reading, not a thermal model. */
        const uint16_t temp = ((ec->xd_mmx ? 23 : 40) + 273) * 10;

        memset(&regs[0x54], 0, 16);
        regs[0x54] = temp & 0xff;
        regs[0x55] = temp >> 8;
        regs[0x74] = 16;
    } else if (protocol == 0x0b) {
        /* [B] The SMM handler's block read (command 04h, EC[50]=0Bh, SMM
           B000:F4EE) returns early on any error status, leaving its byte
           count local uninitialised. E8DC then copies count/2 bytes into an
           8-byte buffer and the overflow overwrites a return address (#GP
           in SMM, hang). [I] No device is known. Complete with an empty
           block so the handler survives. */
        regs[0x74] = 0;
    } else if (protocol < 2 || protocol > 10) {
        error = 0x19;
    } else if (!channel && target == 0x57 && ec->path[0]) {
        const uint8_t offset = regs[0x53];
        const int     read   = protocol & 1;

        if ((protocol >> 1) != 3)
            error = 0x12;
        else if (tp380z_eeprom_masked(regs[0x49], offset, read))
            regs[0x54] = 0;
        else if (read)
            regs[0x54] = ec->eeprom[offset];
        else if (ec->eeprom[offset] != regs[0x54]) {
            ec->eeprom[offset] = regs[0x54];
            ec->dirty          = 1;
        }
    } else if ((channel != 2) || (target != SPD_BASE_ADDR) || !ec->socket.size) {
        error = 0x10;
    } else if (((protocol >> 1) != 3) || !(protocol & 1)) {
        /* Only byte data reads are modelled. Never modify the EEPROM. */
        error = 0x07;
    } else {
        regs[0x54] = ec->socket.data[regs[0x53]];
    }

    regs[0x51] = 0x80 | error;
    regs[0x50] = 0;
    tp380z_log("TP380Z EC: SMBus channel %u target %02X protocol %02X status %02X\n",
               channel, target, protocol, regs[0x51]);
}

/* IGHT05WW 85D0 is the handler the dispatcher at 7DC8 runs for a write to
   EC RAM 29h. The written value is a command: below 8 it jumps through the
   table at 85EA (the commands 0 to 7 run 85E8, 85FA, 8604, 8608, 860C, 8610,
   2852 and 2868), and whatever the value was the handler then clears 29h
   (85E2, mov.b #0, @FAA5). The host polls 29h until it reads 0: the SMM
   suspend handler in IGET30WW (1000:F5AE) does it after the APM suspend call
   and spins for ever on a byte that stays set. None of the commands' effects
   are modelled; only the acknowledgement is. The service time is unmeasured. */
static void
tp380z_ec_mailbox(void *priv)
{
    tp380z_ec_t *ec = priv;

    tp380z_log("TP380Z EC: command %02X in RAM 29h acknowledged (effects not modelled)\n", ec->regs[0x29]);
    ec->regs[0x29] = 0;
}

/* IGHT05WW 88DA and 8922 access RAM at FA7C + offset. Writes below
   E0h also schedule register-specific work via the table at 7F9E.
   [B] 0Ah is no RAM but the keyboard controller's command byte: 88EE reads it
   through 263C, and a write takes the path of KBC command 60h (2642, 1F6C).
   The BIOS disables the keyboard and the stick with it around a suspend or a
   hibernation and puts the saved byte back afterwards. [M] A 380XD has the
   same command byte, 57h, before and after a hibernation. */
static void
tp380z_ec_register(tp380z_ec_t *ec, int write)
{
    const uint8_t addr = ec->addr;

    if (!write) {
        void *kbc = (addr == 0x0a) ? device_get_priv(&kbc_at_device) : NULL;

        if (addr == 0x4e) {
            tp380z_log("TP380Z EC: unmodelled special read %02X\n", addr);
            return;
        }
        ec->output = (kbc != NULL) ? kbc_at_get_command_byte(kbc) : ec->regs[addr];
        ec->status |= EC_OBF;
        tp380z_log("TP380Z EC: RAM %02X -> %02X\n", addr, ec->output);
        return;
    }

    if (addr >= 0xe0 || (ec->regs[0x50] && (addr >= 0x50 && addr <= 0x54))) {
        tp380z_log("TP380Z EC: blocked write %02X <- %02X\n", addr, ec->input);
        return;
    }

    if (addr == 0x0a) {
        void *kbc = device_get_priv(&kbc_at_device);

        ec->regs[addr] = ec->input;
        if (kbc != NULL)
            kbc_at_set_command_byte(kbc, ec->input);
        tp380z_log("TP380Z EC: KBC command byte <- %02X\n", ec->input);
    } else if (addr == 0x49) {
        /* 856A merges the new mask with the previous one. */
        ec->regs[addr] |= ec->input;
    } else {
        ec->regs[addr] = ec->input;
        if (addr == 0x50) {
            ec->regs[0x51] = 0;
            timer_set_delay_u64(&ec->smbus_timer, 100 * TIMER_USEC);
        } else if (addr == 0x29) {
            timer_set_delay_u64(&ec->mailbox_timer, 1000 * TIMER_USEC); /* Unmeasured. */
        } else if (addr < 0x50 && addr != 0x01 && addr != 0x3a) {
            tp380z_log("TP380Z EC: unmodelled RAM side effects %02X <- %02X\n", addr, ec->input);
        }
    }
}

/* IGHT05WW 880A pulses the EC's SCI output, which IGET30WW's DSDT puts
   on GPE 9: the PIIX4E's GPI1# and GPI_STS. */
static void
tp380z_ec_sci(const tp380z_ec_t *ec)
{
    if (!ec->inhibit)
        acpi_gpe_event(ACPI_GPE_GPI);
}

/* [B] IGHT05WW 8F4E posts an event when EC[00h] bit 1 is set, EC[35h] bit 3
   is clear and the event's bit is set in the mask at EC[10h-1Fh] (code =
   byte * 8 + bit). It sets SCI_EVT and pulses SCI, and the query command
   returns the codes in order, then 00h. [I] The 380XD's controller, whose
   firmware is unread, does the same; the mask its BIOS writes fits. */
static void
tp380z_ec_post(tp380z_ec_t *ec, uint8_t code)
{
    if (!(ec->regs[0x00] & 0x02) || (ec->regs[0x35] & 0x08)
        || !(ec->regs[0x10 + (code >> 3)] & (1 << (code & 7)))
        || (ec->event_count >= sizeof(ec->events)))
        return;
    tp380z_log("TP380Z EC: event %02X\n", code);
    ec->events[ec->event_count++] = code;
    ec->status |= EC_SCI_EVT;
    tp380z_ec_sci(ec);
}

static void
tp380z_ec_query(tp380z_ec_t *ec)
{
    ec->output = 0x00;
    if (ec->event_count) {
        ec->output = ec->events[0];
        memmove(&ec->events[0], &ec->events[1], --ec->event_count);
    }
    if (!ec->event_count)
        ec->status &= ~EC_SCI_EVT;
    ec->status |= EC_OBF;
}

/* The host interface interrupt at 8760 pulses SCI after consuming a byte
   whose handler leaves carry clear. Unmodelled commands do not pulse. */
static void
tp380z_ec_consume(void *priv)
{
    tp380z_ec_t *ec    = priv;
    int          pulse = 1;

    ec->status &= ~EC_IBF;
    if (ec->status & EC_CMD) {
        ec->state = EC_IDLE;
        switch (ec->input) {
            case 0x80:
                ec->state = EC_READ_ADDR;
                break;
            case 0x81:
                ec->state = EC_WRITE_ADDR;
                break;
            case 0x84:
                /* [B] IGHT05WW's query command. */
                if (ec->xd_mmx)
                    tp380z_ec_query(ec);
                else {
                    pulse = 0;
                    tp380z_log("TP380Z EC: query not modelled\n");
                }
                break;
            case 0xd2:
                /* IGHT05WW 89AC. */
                ec->inhibit = 1;
                break;
            case 0xd3:
                /* IGHT05WW 89BA returns the old inhibit bit in carry, so
                   the releasing command itself does not pulse. */
                pulse       = !ec->inhibit;
                ec->inhibit = 0;
                break;
            default:
                pulse = 0;
                tp380z_log("TP380Z EC: unknown command %02X\n", ec->input);
                break;
        }
    } else if (ec->state == EC_WRITE_ADDR) {
        ec->addr  = ec->input;
        ec->state = EC_WRITE_DATA;
    } else {
        if (ec->state == EC_READ_ADDR) {
            ec->addr = ec->input;
            tp380z_ec_register(ec, 0);
        } else if (ec->state == EC_WRITE_DATA)
            tp380z_ec_register(ec, 1);
        else {
            pulse = 0;
            tp380z_log("TP380Z EC: unexpected data %02X\n", ec->input);
        }
        ec->state = EC_IDLE;
    }

    if (pulse)
        tp380z_ec_sci(ec);
}

static uint8_t
tp380z_ec_read(uint16_t port, void *priv)
{
    tp380z_ec_t *ec = priv;

    if (port == EC_SC)
        return ec->status;
    if (!(ec->status & EC_OBF))
        return 0xff;
    ec->status &= ~EC_OBF;
    return ec->output;
}

static void
tp380z_ec_write(uint16_t port, uint8_t val, void *priv)
{
    tp380z_ec_t *ec = priv;

    if (ec->status & (EC_IBF | EC_OBF)) {
        tp380z_log("TP380Z EC: busy write %04X <- %02X\n", port, val);
        return;
    }
    ec->status = EC_IBF | ((port == EC_SC) ? EC_CMD : 0);
    ec->input  = val;
    timer_set_delay_u64(&ec->timer, 10 * TIMER_USEC); /* Unmeasured service interval. */
}

typedef struct tp380z_asic_t {
    tp380z_ec_t ec;
    pc_timer_t fn_timer;
    int      fn_keys; /* Machine option: Win stands in for Fn. */
    void    *flash;
    uint8_t  i2cb_index;
    uint8_t  aci;
    uint8_t  index;
    uint8_t  regs[256];
} tp380z_asic_t;

static void
tp380z_asic_set_page(tp380z_asic_t *dev)
{
    /* [B] R:E065-E07E: selector bits 1:0 choose FL1 base (3 - sel) * 20000h.
       Selector 0 maps bank 1 (60000h-7FFFFh) at reset. */
    const uint32_t page = 3u - (dev->regs[0] & 0x03u);

    intel_flash_bios_set_page(dev->flash, page << 17);
}

/* [M] The battery window of the 380XD MMX unit at the DOS prompt on AC with no
   main pack, indexes 00h-07h: what the APM BIOS reads for the main battery.
   00h is a status (00h: good); 01h bit 7 is valid, bit 6 the AC adapter and
   bit 5 a fitted battery, here clear. With these the BIOS reports AC and no
   system battery, as on the laptop. Indexes 08h-0Fh, the second battery's
   block, read FFh like the rest of the window. A fitted pack is not modelled. */
static const uint8_t tp380xd_mmx_battery[8] = { 0x00, 0xc7, 0x00, 0xff, 0x7f, 0xff, 0xff, 0x00 };

static uint8_t
tp380z_asic_read(uint16_t port, void *priv)
{
    tp380z_asic_t *dev = (tp380z_asic_t *) priv;
    uint8_t        ret = 0xff;

    switch (port - TP380Z_ASIC_BASE) {
        /* IGET30WW AML I2CB defines IND0/DAT0 and ACI at index 7Fh.
           POST E000:0C05 and _Q7F pulse ACI bit 0. Model the local
           latch only. No external transaction or busy interval is known. */
        case 4: /* 15ECh */
            ret = dev->i2cb_index;
            tp380z_log("TP380Z I2CB: index -> %02X\n", ret);
            break;
        case 5: /* 15EDh */
            if (dev->i2cb_index == TP380Z_I2CB_ACI) {
                ret = dev->aci;
                tp380z_log("TP380Z I2CB: ACI -> %02X\n", ret);
            } else if (dev->ec.xd_mmx && (dev->i2cb_index < sizeof(tp380xd_mmx_battery))) {
                ret = tp380xd_mmx_battery[dev->i2cb_index];
                tp380z_log("TP380Z I2CB: battery %02X -> %02X\n", dev->i2cb_index, ret);
            } else {
                tp380z_log("TP380Z I2CB: unmodelled read idx %02X -> FF\n", dev->i2cb_index);
            }
            break;
        case 6: /* 15EEh: index */
            ret = dev->index;
            break;
        case 7: /* 15EFh: data */
            ret = dev->regs[dev->index];
            tp380z_log("TP380Z ASIC: read idx %02X -> %02X\n", dev->index, ret);
            break;
        default:
            tp380z_log("TP380Z ASIC: unmodelled read port %04X -> FF\n", port);
            break;
    }

    return ret;
}

static void
tp380z_asic_write(uint16_t port, uint8_t val, void *priv)
{
    tp380z_asic_t *dev = (tp380z_asic_t *) priv;

    switch (port - TP380Z_ASIC_BASE) {
        case 4: /* 15ECh */
            dev->i2cb_index = val;
            tp380z_log("TP380Z I2CB: index <- %02X\n", val);
            break;
        case 5: /* 15EDh */
            if (dev->i2cb_index == TP380Z_I2CB_ACI) {
                dev->aci = val;
                tp380z_log("TP380Z I2CB: ACI <- %02X\n", val);
            } else {
                tp380z_log("TP380Z I2CB: unmodelled write idx %02X <- %02X\n", dev->i2cb_index, val);
            }
            break;
        case 6: /* 15EEh: index */
            dev->index = val;
            break;
        case 7: /* 15EFh: data */
            tp380z_log("TP380Z ASIC: write idx %02X <- %02X (was %02X)\n",
                       dev->index, val, dev->regs[dev->index]);
            dev->regs[dev->index] = val;
            if (dev->index == 0x00)
                tp380z_asic_set_page(dev);
            break;
        default:
            tp380z_log("TP380Z ASIC: unmodelled write port %04X <- %02X\n", port, val);
            break;
    }
}

/* Fn while the machine is suspended to RAM wakes it [I]: the H8 sees the
   key on standby power and wakes the system on GPI1#, the EC's SCI output
   (tp380z_ec_sci()), so the BIOS finds GPI_STS. Which event code, if any,
   the H8 leaves in RAM 3Ch for it is unread; with none the resume SMI takes
   its default and resumes (ICET31WW SYS event map, DS:2924).

   On the 380XD MMX board Win+F1 to F12 also stand for Fn+F1 to F12: the
   controller posts events 10h to 1Bh and the BIOS's mask decides which it
   sees. [B] IGHT05WW numbers its Fn keys that way (49B0h, 9130h: 0Fh plus the
   position in the table at 48B8h); [I] the 380XD's controller does the same.
   [E] Event 12h makes ICET18WW blank the screen and set 3Ah, 4Dh and 16h as
   the laptop's Fn+F3 did [M]; event 2Fh then brings it back and clears 3Ah,
   as Shift did there. [I] So the controller posts 2Fh for a key while 3Ah
   bit 0 is set.

   keyboard_fn_handler() runs on the UI thread: it decides there whether Win
   is consumed, and hands the wake to the CPU thread, which also runs while
   the emulator is paused for the sleep. Keys for the running controller are
   left for the next tick on the CPU thread. */
#define TP380Z_KEY_OTHER 0x0001
#define TP380Z_KEY_FN_F(n) (1 << (n))

static atomic_int tp380z_asleep;
static atomic_int tp380z_keys;

static void
tp380z_fn_wake(UNUSED(void *priv))
{
    if (!acpi_sleeping)
        return;
    acpi_gpe_event(ACPI_GPE_GPI);
    runctl_resume(RUN_PAUSE_SLEEP);
}

static int
tp380z_fn_key(int key)
{
    if (!atomic_load(&tp380z_asleep) && !(runctl_pause_reasons() & RUN_PAUSE_SLEEP)) {
        if ((key >= 1) && (key <= 12))
            atomic_fetch_or(&tp380z_keys, TP380Z_KEY_FN_F(key));
        else if (key < 0)
            atomic_fetch_or(&tp380z_keys, TP380Z_KEY_OTHER);
        return 0;
    }
    if (!key)
        runctl_call(tp380z_fn_wake, NULL);
    return 1;
}

static void
tp380z_fn_tick(void *priv)
{
    tp380z_asic_t *dev = (tp380z_asic_t *) priv;

    atomic_store(&tp380z_asleep, !!acpi_sleeping);
    const int keys = atomic_exchange(&tp380z_keys, 0);

    if (dev->ec.xd_mmx) {
        for (int n = 1; n <= 12; n++)
            if (keys & TP380Z_KEY_FN_F(n))
                tp380z_ec_post(&dev->ec, 0x0f + n);
        if ((keys & TP380Z_KEY_OTHER) && (dev->ec.regs[0x3a] & 0x01))
            tp380z_ec_post(&dev->ec, 0x2f);
    }
    timer_on_auto(&dev->fn_timer, 4000.0);
}

/* [M] The 380XD MMX unit's controller (EWET05WW), read from its RAM at the
   DOS prompt on AC with no battery: the identity it keeps at E0h-FFh, and 36h
   with the lid open. [I] The meaning of 36h bits 4 and 5 is unread; bit 4 is
   the AC input on the 380Z's controller. EBh, a counter, is not modelled. */
static void
tp380xd_mmx_ec_reset(tp380z_ec_t *ec)
{
    memcpy(&ec->regs[0xe0], "11/22/97", 8);
    ec->regs[0xe8] = 0x01;
    ec->regs[0xe9] = 0x05;
    ec->regs[0xea] = 0x28;
    ec->regs[0xec] = 0x10;
    ec->regs[0xed] = 0x00;
    memcpy(&ec->regs[0xf0], "EWET05WW", 8);
    memcpy(&ec->regs[0xf8], "16:09:32", 8);
    ec->regs[0x36] = ec->lid_closed ? 0x30 : 0x34;
}

/* The 380XD MMX board's lid switch. [B] ICET18WW ignores the controller's lid
   events (2Ah and 2Bh on the 380Z); it enables the PIIX4's LID input instead
   and takes a low level as closed. [M] The controller clears 36h bit 2 too
   while the lid is closed. */
static void
tp380xd_mmx_lid(void *priv, int closed)
{
    tp380z_ec_t *ec = (tp380z_ec_t *) priv;

    ec->lid_closed = closed;
    if (closed)
        ec->regs[0x36] &= ~0x04;
    else
        ec->regs[0x36] |= 0x04;
    acpi_set_lid_level(!closed);
    if (!closed && acpi_sleeping)
        runctl_resume(RUN_PAUSE_SLEEP);
}

static void
tp380z_asic_reset(void *priv)
{
    tp380z_asic_t *dev = (tp380z_asic_t *) priv;

    timer_disable(&dev->ec.timer);
    timer_disable(&dev->ec.smbus_timer);
    timer_disable(&dev->ec.mailbox_timer);
    dev->ec.status  = 0;
    dev->ec.state   = EC_IDLE;
    dev->ec.inhibit     = 0;
    dev->ec.event_count = 0;
    memset(dev->ec.regs, 0, sizeof(dev->ec.regs));
    /* EC 36h bit 2 is HPLD in the DSDT, which _LID returns. The video
       BIOS turns the LCD off when it is clear. Only the 380XD MMX board's lid
       can be closed. */
    dev->ec.regs[0x36] = 0x04;
    /* [B] E000:0D59 (POST error 192) clears CMOS 63h bit 3, polls EC[35] bit 2
       up to 64K times, then needs EC[34] bit 4 set and EC[35] bit 4 clear.
       H8 9C76..9CC0 sets FAB0 (EC[34]) bit 4 and FAB1 (EC[35]) bit 2 after a
       16-bit reading at FDF2 passes its range checks (4B0h, B54h, 2EE0h),
       and 9D9A sets FAB1 bit 4 on failure. [I] The reading looks like a
       voltage in mV; its source is unidentified. Model a passing result.
       The DSDT does not use these bits. */
    dev->ec.regs[0x34] = 0x10;
    dev->ec.regs[0x35] = 0x04;
    if (dev->ec.xd_mmx)
        tp380xd_mmx_ec_reset(&dev->ec);

    dev->i2cb_index = 0;
    dev->aci        = 0;
    dev->index      = 0x00;
    memset(dev->regs, 0x00, sizeof(dev->regs));
    /* The BIOS reads these as strap inputs early in POST. With 00h it takes
       its service utility path; 08h POSTs. The value on a real board has
       not been read. */
    dev->regs[0x04] = 0x08;
    tp380z_asic_set_page(dev);

    /* [B] E000:477A, via F000:0C6A (R:7802): the POST SMI self-test and later
       software SMIs take their command port from CMOS 7Eh (low) and 7Fh (high)
       and write 5380h to it, expecting the SMM handler to clear AH. A blank
       NVRAM leaves port 0000h, no SMI happens and POST reports error 191.
       [I] 00B2h, the APM command port the first SMI already uses. Only a
       blank pair is seeded; a saved NVRAM is left alone. The value a real
       unit holds has not been read. */
    outb(0x70, 0x7e);
    if (inb(0x71) == 0x00) {
        outb(0x70, 0x7f);
        if (inb(0x71) == 0x00) {
            outb(0x70, 0x7e);
            outb(0x71, 0xb2);
        }
    }
}

/* [M] Reply latencies of the 380XD's keyboard and stick (2635-8AU), in 100 us
   polls beyond the emulation's own: the stick takes 5.7 ms to its first byte
   (4.6 ms to the FAh of a reset), 2.5 ms between bytes and 57 ms over its self
   test; the keyboard 0.66 ms between bytes and 1.3 ms to echo EEh. The
   keyboard's reset was not timed. [I] Stream packets, not measured, keep the
   emulation's timing. */
static const kbc_at_dev_timing_t tp380xd_kbd_timing = {
    .first = 0, .next = 5, .bat = 0, .special = 0xee, .special_first = 9
};
static const kbc_at_dev_timing_t tp380xd_stick_timing = {
    .first = 53, .next = 23, .bat = 562, .special = 0xff, .special_first = 43
};

/* [M] TrackPoint RAM of the 380XD (2635-8AU), read with E2h 80h at the DOS
   prompt after POST; 90h-FFh read 00h. [I] Taken as the power-on contents. */
static const uint8_t tp380xd_trackpoint_ram[256] = {
    0x00, 0x01, 0xf9, 0xfa, 0x00, 0x00, 0x00, 0xfa, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x7c, 0x06, 0x00, 0x80, 0x7c, 0x01,
    0x20, 0x54, 0x00, 0x04, 0xb0, 0x00, 0x08, 0x08, 0x02, 0x0b, 0x00, 0x00, 0x08, 0xfa, 0x00, 0x00,
    0x89, 0x8d, 0x80, 0x00, 0x01, 0x89, 0x8c, 0x00, 0x15, 0x89, 0x89, 0x8c, 0x80, 0x89, 0x00, 0x01,
    0x00, 0x22, 0x00, 0x00, 0x80, 0x00, 0x01, 0x64, 0x69, 0x8d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x64, 0x64, 0x74, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xe2, 0x00, 0x0c, 0x04, 0x25, 0x06, 0xe0, 0x04, 0x80, 0x04, 0xe0, 0x04, 0x80, 0x02, 0x01, 0xbf
};

static void *
tp380z_asic_init(UNUSED(const device_t *info))
{
    tp380z_asic_t *dev = (tp380z_asic_t *) calloc(1, sizeof(tp380z_asic_t));

    if (dev == NULL)
        return NULL;

    dev->flash = device_add(&intel_flash_bxt_paged_device);
    /* The stick is soldered to the AUX channel. POST resets it with E2h 7Fh
       and reports 8611 without it. No disconnect control is known here. */
    mouse_ps2_trackpoint_wire(1, 1);
    timer_add(&dev->ec.smbus_timer, tp380z_ec_transfer, &dev->ec, 0);
    timer_add(&dev->ec.mailbox_timer, tp380z_ec_mailbox, &dev->ec, 0);
    timer_add(&dev->fn_timer, tp380z_fn_tick, dev, 0);
    timer_add(&dev->ec.timer, tp380z_ec_consume, &dev->ec, 0);
    tp380z_memory_init(&dev->ec);
    tp380z_eeprom_init(&dev->ec);
    tp380z_asic_reset(dev);
    io_sethandler(EC_DATA, 1, tp380z_ec_read, NULL, NULL, tp380z_ec_write, NULL, NULL, &dev->ec);
    io_sethandler(EC_SC, 1, tp380z_ec_read, NULL, NULL, tp380z_ec_write, NULL, NULL, &dev->ec);
    io_sethandler(TP380Z_ASIC_BASE, TP380Z_ASIC_LEN,
                  tp380z_asic_read, NULL, NULL,
                  tp380z_asic_write, NULL, NULL, dev);

    return dev;
}

static void
tp380z_asic_close(void *priv)
{
    tp380z_asic_t *dev = (tp380z_asic_t *) priv;

    io_removehandler(TP380Z_ASIC_BASE, TP380Z_ASIC_LEN,
                     tp380z_asic_read, NULL, NULL,
                     tp380z_asic_write, NULL, NULL, dev);
    io_removehandler(EC_DATA, 1, tp380z_ec_read, NULL, NULL, tp380z_ec_write, NULL, NULL, &dev->ec);
    io_removehandler(EC_SC, 1, tp380z_ec_read, NULL, NULL, tp380z_ec_write, NULL, NULL, &dev->ec);
    timer_disable(&dev->ec.timer);
    timer_disable(&dev->ec.smbus_timer);
    timer_disable(&dev->ec.mailbox_timer);
    timer_disable(&dev->fn_timer);
    if (dev->fn_keys)
        keyboard_fn_handler = NULL;
    tp380z_eeprom_save(&dev->ec);
    spd_present = 0;
    mouse_ps2_trackpoint_wire(0, 1);
    mouse_ps2_trackpoint_ram(NULL);
    kbc_at_set_tp380xd(0);
    kbc_at_dev_set_timing(0, NULL);
    kbc_at_dev_set_timing(1, NULL);
    keyboard_at_set_id(0);
    spd_modules[0] = spd_modules[1] = NULL;
    free(dev);
}

static const device_t tp380z_asic_device = {
    .name          = "IBM ThinkPad 380Z ASIC",
    .internal_name = "tp380z_asic",
    .flags         = 0,
    .local         = 0,
    .init          = tp380z_asic_init,
    .close         = tp380z_asic_close,
    .reset         = tp380z_asic_reset,
    .available     = NULL,
    .speed_changed = NULL,
    .force_redraw  = NULL,
    .config        = NULL
};

int
machine_at_tp380z_init(const machine_t *model)
{
    int ret;

    /* Unmodified 512 KiB IGET30WW flash; file offset = flash offset [B]. */
    ret = bios_load_linear("roms/machines/tp380z/iget30ww.bin",
                           0x00080000, 524288, 0);

    if (bios_only || !ret)
        return ret;

    machine_at_common_init(model);

    /* [I] The BIOS self-tests the processor module's 256 KB L2 through the
       BBL_CR MSRs (error 127 without it). No cache is modelled. */
    l2_diag_set_size(256 * 1024);

    /* [B] The speed calibration at E000:CF7A rewrites counter 2's mode word
       (B8h, no count) before each read of port 42h and waits for the count to
       move by 500. [I] The PIIX4 timer must keep counting over such a mode
       word, since the unmodified BIOS runs on the laptop; every 86Box timer
       model stops instead, so this board asks for the PIIX4 behaviour. */
    pit_mode_word_keeps_count = 1;

    /* [X]/[B] Bus 0 topology: 00.0 440BX no-AGP, 02.0/.1 CardBus (A/B),
       03.0 NM2200 (A), 06.0..3 PIIX4E (A--D). */
    pci_init(PCI_CONFIG_TYPE_1);
    pci_register_slot(0x00, PCI_CARD_NORTHBRIDGE, 0, 0, 0, 0);
    pci_register_slot(0x02, PCI_CARD_NORMAL,      1, 2, 0, 0);
    pci_register_slot(0x03, PCI_CARD_VIDEO,       1, 0, 0, 0);
    pci_register_slot(0x06, PCI_CARD_SOUTHBRIDGE, 1, 0, 0, 4);

    if (gfxcard[0] == VID_INTERNAL)
        device_add(machine_get_vid_device(machine));
    if (sound_card_current[0] == SOUND_INTERNAL)
        device_add(machine_get_snd_device(machine));
    if (pcmcia_enabled && pcmcia_controller_is_internal(pcmcia_controller_type))
        device_add(machine_get_pcmcia_device(machine));

    machine_at_add_kbc(model);
    device_add(&i440bx_no_agp_device);
    device_add(&piix4e_device);
    device_add_params(&pc873xx_device, (void *) (PC87338 | PCX730X_02E));
    device_add(&tp380z_asic_device);

    tp380z_log("TP380Z: PCI slots registered (00=440BX, 02=PCI1250A, 03=NM2200, 06=PIIX4E)\n");

    return ret;
}

/* The 380XD boards' ASIC/EC, with the optional Win-as-Fn key: a PC keyboard
   has no Fn key, and Fn is what wakes the laptop from suspend. */
static tp380z_asic_t *
tp380xd_add_asic(const machine_t *model)
{
    tp380z_asic_t *asic = device_add(&tp380z_asic_device);

    device_context(model->device);
    asic->fn_keys = machine_get_config_int("fn_keys");
    device_context_restore();
    if (asic->fn_keys) {
        keyboard_fn_handler = tp380z_fn_key;
        timer_on_auto(&asic->fn_timer, 4000.0);
    }

    return asic;
}

/* IBM ThinkPad 380XD, Pentium MMX board (ICET31WW, planar ID 2Ch). The MMC-1
   module carries the 430TX; the system board is the 380Z's family [B]: IBM ASIC
   at 15E8h-15EFh with the same flash paging (E065, index 00h), EC at 62h/66h
   with the same SPD-over-EC code, PIIX4 at 00:06 (PM base EF00h). The EC and
   ASIC reset values are the 380Z's, derived from its H8 (IGHT05WW); the XD's H8
   is a different image and has not been read, and ASIC index 04h on an XD is
   unread (ledger XD14, XD22). */
int
machine_at_tp380xd_mmx_init(const machine_t *model)
{
    int         ret;
    const char *fn;

    /* Unmodified 512 KiB flash image of the selected BIOS: ICET31WW
       ($0028000.FL1, the default) or the ICET18WW the delivered unit runs;
       file offset = flash offset [B, M]. */
    device_context(model->device);
    fn  = device_get_bios_file(model->device, device_get_config_bios("bios"), 0);
    ret = bios_load_linear(fn, 0x00080000, 524288, 0);
    device_context_restore();

    if (bios_only || !ret)
        return ret;

    machine_at_common_init(model);

    /* [I] PIIX4 behaviour, as on the 380Z: a counter keeps counting over a
       mode word with no count. */
    pit_mode_word_keeps_count = 1;

    /* [B] Bus 0 topology and routing from the runtime $PIR table (F000 module
       50890, built at B270h): 02.0/.1 CardBus INTA/INTB on links 60h/61h,
       03.0 NM2160 INTA on 60h, 06.x PIIX4 (USB INTD on 63h). Device 07 (CB70/71
       in the DSDT, links 60h/61h) is not populated on the system board. */
    pci_init(PCI_CONFIG_TYPE_1);
    pci_register_slot(0x00, PCI_CARD_NORTHBRIDGE, 0, 0, 0, 0);
    pci_register_slot(0x02, PCI_CARD_NORMAL,      1, 2, 0, 0);
    pci_register_slot(0x03, PCI_CARD_VIDEO,       1, 0, 0, 0);
    pci_register_slot(0x06, PCI_CARD_SOUTHBRIDGE, 1, 0, 0, 4);

    if (gfxcard[0] == VID_INTERNAL)
        device_add(machine_get_vid_device(machine));
    if (sound_card_current[0] == SOUND_INTERNAL)
        device_add(machine_get_snd_device(machine));
    if (pcmcia_enabled && pcmcia_controller_is_internal(pcmcia_controller_type))
        device_add(machine_get_pcmcia_device(machine));

    machine_at_add_kbc(model);
    /* [B] The MMX phase-1 host table (FL1 402EEh) programs an 82439TX. [I] PIIX4
       (82371AB) is the TX's partner; its revision is unread (XD03). [B] The SMI
       handler reads the function 0 revision: 00h takes a path it tags A1h and
       reads its I/O bases from function 3 20h/24h, anything else from PMBA 40h
       and SMBBA 90h; POST skips its SMM setup when the function 3 revision is
       00h. [I] So a nonzero stepping; 01h until the laptop is read. */
    device_add(&i430tx_device);
    device_add(&piix4_b0_device);
    /* [B] POST writes the PC97338 configuration (index 52h first, then
       double writes) as on the 380Z; the PC87338 model stands in (ledger XD10). */
    device_add_params(&pc873xx_device, (void *) (PC87338 | PCX730X_02E));
    tp380z_asic_t *asic = tp380xd_add_asic(model);
    asic->ec.xd_mmx     = 1;
    tp380xd_mmx_ec_reset(&asic->ec);
    machine_set_lid(tp380xd_mmx_lid, &asic->ec);
    acpi_set_lid_level(1);
    /* [M] Controller, keyboard ID (AB 84) and stick of the MMX unit. */
    kbc_at_set_tp380xd(1);
    keyboard_at_set_id(0x84);
    mouse_ps2_trackpoint_ram(tp380xd_trackpoint_ram);
    kbc_at_dev_set_timing(0, &tp380xd_kbd_timing);
    kbc_at_dev_set_timing(1, &tp380xd_stick_timing);

    tp380z_log("TP380XD: PCI slots registered (00=430TX, 02=PCI1250A, 03=NM2160, 06=PIIX4)\n");

    return ret;
}

/* IBM ThinkPad 380XD, Pentium II board (IFET19WW, planar ID 35h). [B] The
   firmware is the 380Z's direct predecessor: the same 82443BX host table
   (7190h/7192h), PIIX4 tables, GPI4/GPI3 onboard-memory reads (E000:186C and
   E000:2115, as the 380Z's IGET30WW) and flash/ASIC/EC code, and a $PIR template
   (F000 module 51540, B150h) identical to the MMX board's. The EC, ASIC and
   PIIX4 values are the 380Z's; the XD's H8 and the PII board's silicon
   revisions are unread (ledger XD03, XD14, XD22). */
int
machine_at_tp380xd_pii_init(const machine_t *model)
{
    int ret;

    /* Unmodified 512 KiB IFET19WW flash ($0032000.FL1); file offset = flash offset [B]. */
    ret = bios_load_linear("roms/machines/tp380xd/ifet19ww.bin",
                           0x00080000, 524288, 0);

    if (bios_only || !ret)
        return ret;

    machine_at_common_init(model);

    /* [S] The Mobile Pentium II module carries 512 KiB of L2 (Intel 243887,
       descriptor 43h). [I] The BIOS shares the 380Z's BBL_CR self-test, which
       needs the stand-in to answer. No cache is modelled. */
    l2_diag_set_size(512 * 1024);

    /* [I] PIIX4 behaviour, as on the 380Z. */
    pit_mode_word_keeps_count = 1;

    /* [B] Bus 0 as on the MMX board: 02.0/.1 CardBus on links 60h/61h, 03.0
       NM2160 on 60h, 06.x PIIX4 (USB INTD on 63h); device 07 not populated. */
    pci_init(PCI_CONFIG_TYPE_1);
    pci_register_slot(0x00, PCI_CARD_NORTHBRIDGE, 0, 0, 0, 0);
    pci_register_slot(0x02, PCI_CARD_NORMAL,      1, 2, 0, 0);
    pci_register_slot(0x03, PCI_CARD_VIDEO,       1, 0, 0, 0);
    pci_register_slot(0x06, PCI_CARD_SOUTHBRIDGE, 1, 0, 0, 4);

    if (gfxcard[0] == VID_INTERNAL)
        device_add(machine_get_vid_device(machine));
    if (sound_card_current[0] == SOUND_INTERNAL)
        device_add(machine_get_snd_device(machine));
    if (pcmcia_enabled && pcmcia_controller_is_internal(pcmcia_controller_type))
        device_add(machine_get_pcmcia_device(machine));

    machine_at_add_kbc(model);
    /* [I] The MMC-1 module has no AGP connector, so the no-AGP 82443BX
       (7192h), as on the 380Z; the BIOS takes the same path for 7190h (XD03).
       PIIX4E as on the 380Z: the SMI handler's revision test (MMX board, d2)
       takes the PMBA/SMBBA path for any nonzero revision. */
    device_add(&i440bx_no_agp_device);
    device_add(&piix4e_device);
    device_add_params(&pc873xx_device, (void *) (PC87338 | PCX730X_02E));
    tp380xd_add_asic(model);

    tp380z_log("TP380XD: PCI slots registered (00=440BX, 02=PCI1250A, 03=NM2160, 06=PIIX4E)\n");

    return ret;
}

static const device_config_t tp380xd_config[] = {
    // clang-format off
    {
        .name           = "fn_keys",
        .description    = "Win acts as Fn (resume from suspend)",
        .type           = CONFIG_BINARY,
        .default_string = NULL,
        .default_int    = 0,
        .file_filter    = NULL,
        .spinner        = { 0 },
        .selection      = { { 0 } },
        .bios           = { { 0 } }
    },
    { .name = "", .description = "", .type = CONFIG_END }
    // clang-format on
};

/* The MMX board has two BIOS images: the ICET31WW the 380Z line was built from,
   and the ICET18WW (97H4595, 01/22/98) read from the delivered unit's flash
   (ledger XD33, XD41). The device keeps the name of tp380xd_device so that the
   Fn setting stays in the same configuration section. The BIOS entry must
   come first for machine_device_available(). The saved CMOS, EEPROM and flash
   files are named after the selected BIOS, so the ICET31WW entry keeps the
   machine's own name and existing machines keep their saved state. */
static const device_config_t tp380xd_mmx_config[] = {
    // clang-format off
    {
        .name           = "bios",
        .description    = "BIOS Version",
        .type           = CONFIG_BIOS,
        .default_string = "tp380xd_mmx",
        .default_int    = 0,
        .file_filter    = NULL,
        .spinner        = { 0 },
        .selection      = { { 0 } },
        .bios           = {
            {
                .name          = "ICET31WW (12/03/99)",
                .internal_name = "tp380xd_mmx",
                .bios_type     = BIOS_NORMAL,
                .files_no      = 1,
                .local         = 0,
                .size          = 524288,
                .files         = { "roms/machines/tp380xd/icet31ww.bin", "" }
            },
            {
                .name          = "ICET18WW (01/22/98)",
                .internal_name = "icet18ww",
                .bios_type     = BIOS_NORMAL,
                .files_no      = 1,
                .local         = 0,
                .size          = 524288,
                .files         = { "roms/machines/tp380xd/icet18ww.bin", "" }
            },
            { .files_no = 0 }
        },
    },
    {
        .name           = "fn_keys",
        .description    = "Win acts as Fn (resume from suspend)",
        .type           = CONFIG_BINARY,
        .default_string = NULL,
        .default_int    = 0,
        .file_filter    = NULL,
        .spinner        = { 0 },
        .selection      = { { 0 } },
        .bios           = { { 0 } }
    },
    { .name = "", .description = "", .type = CONFIG_END }
    // clang-format on
};

const device_t tp380xd_mmx_device = {
    .name          = "IBM ThinkPad 380XD",
    .internal_name = "tp380xd_mmx",
    .flags         = 0,
    .local         = 0,
    .init          = NULL,
    .close         = NULL,
    .reset         = NULL,
    .available     = NULL,
    .speed_changed = NULL,
    .force_redraw  = NULL,
    .config        = tp380xd_mmx_config
};

const device_t tp380xd_device = {
    .name          = "IBM ThinkPad 380XD",
    .internal_name = "tp380xd",
    .flags         = 0,
    .local         = 0,
    .init          = NULL,
    .close         = NULL,
    .reset         = NULL,
    .available     = NULL,
    .speed_changed = NULL,
    .force_redraw  = NULL,
    .config        = tp380xd_config
};
