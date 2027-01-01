/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Implementation of the IBM ThinkPad 380Z (2635).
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
 *          (PIIX4E GPI1#) after each byte it consumes and for each queued
 *          event. The event sources are the lid switch and the Fn key with
 *          F1 to F12, which the optional Win key stand-in provides.
 *          Unmodelled ASIC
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
#include <86box/runctl.h>
#include <86box/plat_unused.h>
#include "cpu.h"
#include <86box/machine.h>
#include <86box/l2_diag.h>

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

#define EC_QUEUE_LEN        16
#define TP380Z_EV_FN        0x39 /* The DSDT has no _Q39; only the BIOS asks for it. */
#define TP380Z_EV_FN_F(n)   (0x0f + (n))
#define TP380Z_EV_UNBLANK   0x2f
#define TP380Z_EV_LID_OPEN  0x2a
#define TP380Z_EV_LID_CLOSE 0x2b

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
    pc_timer_t fn_timer;
    spd_t      onboard;
    spd_t      socket;
    uint8_t    status;
    uint8_t    input;
    uint8_t    output;
    uint8_t    state;
    uint8_t    addr;
    uint8_t    inhibit;
    uint8_t    event; /* Offered to the host with SCI_EVT; 0 = none. */
    uint8_t    head;
    uint8_t    tail;
    uint8_t    queue[EC_QUEUE_LEN];
    int        fn_keys; /* Machine option: the Win keys stand in for Fn. */
    int        lid_closed;
    uint8_t    regs[256];
    uint8_t    eeprom[256];
    int        dirty;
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
    edo->row_bits       = slot->row1 == 64 ? 13 : 12;
    edo->col_bits       = slot->row1 == 16 ? 9 : 10;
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
        /* [B] Command 04h as a block read (8A9C -> 98AA) returns 16 bytes:
           for each thermal zone 0-7 a little-endian word in 0.1 K,
           (T + 273.0) * 10, or 0 for an absent zone. The SMM thermal check
           reads it; an empty block left the 380XD's readings uninitialised
           and refused every resume. [I] One zone, at a fixed 40 C: the
           laptop's zones and temperatures are unmeasured. */
        if ((regs[0x53] == 0x04) && (protocol == 0x0b)) {
            const uint16_t temp = (40 + 273) * 10;

            memset(&regs[0x54], 0, 16);
            regs[0x54] = temp & 0xff;
            regs[0x55] = temp >> 8;
            regs[0x74] = 16;
            regs[0x51] = 0x80;
            regs[0x50] = 0;
            return;
        }
        /* The other internal commands are not modelled; they still fail
           as an absent device. */
        tp380z_log("TP380Z EC: unmodelled internal target command %02X protocol %02X\n",
                   regs[0x53], protocol);
    }

    if (regs[0x01] & 0x20)
        target = (target >> 1) | (target << 7);

    if (protocol == 0x0b) {
        /* [B] The SMM handler's block read (command 04h, EC[50]=0Bh, SMM
           B000:F4EE) returns early on any error status, leaving its byte
           count local uninitialised. E8DC then copies count/2 bytes into an
           8-byte buffer and the overflow overwrites a return address (#GP
           in SMM, hang). That read of the controller's own target is
           answered above; any other block read completes with an empty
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

/* IGHT05WW 880A pulses the EC's SCI output, which IGET30WW's DSDT puts
   on GPE 9: the PIIX4E's GPI1# and GPI_STS. */
static void
tp380z_ec_sci(const tp380z_ec_t *ec)
{
    if (!ec->inhibit)
        acpi_gpe_event(ACPI_GPE_GPI);
}

/* IGHT05WW 7E4E..7E72: between transactions the main loop takes the next
   queued event, sets SCI_EVT and pulses SCI. The host takes the event with
   command 84h; no further one is offered until then. */
static void
tp380z_ec_offer(tp380z_ec_t *ec)
{
    if (ec->event || (ec->head == ec->tail) || (ec->state != EC_IDLE) || (ec->status & EC_IBF))
        return;

    ec->event = ec->queue[ec->tail];
    ec->tail  = (ec->tail + 1) % EC_QUEUE_LEN;
    ec->status |= EC_SCI_EVT;
    tp380z_ec_sci(ec);
}

/* IGHT05WW 8F4E queues events 01h-7Fh while EC[00h] bit 1 is set, EC[35h]
   bit 3 is clear and the event's bit in the mask at EC[10h-1Fh] is set
   (8FB6). The BIOS narrows the mask before it suspends, so only the events
   it names wake the machine. A full queue loses its oldest entry.

   Not modelled: the second wake path for an ACPI sleep, where the EC drives
   the PIIX4E's LID input for events listed with internal command 0Eh. */
static void
tp380z_ec_event(tp380z_ec_t *ec, uint8_t code)
{
    if (!code || (code > 0x7f) || !(ec->regs[0x00] & 0x02) || (ec->regs[0x35] & 0x08)
        || !(ec->regs[0x10 + (code >> 3)] & (1 << (code & 7)))) {
        tp380z_log("TP380Z EC: event %02X masked\n", code);
        return;
    }

    ec->queue[ec->head] = code;
    ec->head            = (ec->head + 1) % EC_QUEUE_LEN;
    if (ec->head == ec->tail)
        ec->tail = (ec->tail + 1) % EC_QUEUE_LEN;
    tp380z_ec_offer(ec);
}

/* The keyboard code calls this from the UI thread; the timer hands the press
   to the emulation thread. Timers keep running while the guest sleeps. */
#define TP380Z_KEY_FN      0x0001
#define TP380Z_KEY_FN_F(n) (1 << (n))
#define TP380Z_KEY_OTHER   0x2000

static atomic_int tp380z_keys;

static int
tp380z_fn_key(int key)
{
    /* 0 is the Win key itself, 1 to 12 are Win+F1 to F12 and -1 is any other
       key, which also goes to the keyboard controller as usual. */
    if (key < 0) {
        atomic_fetch_or(&tp380z_keys, TP380Z_KEY_OTHER);
        return 0;
    }
    if (key > 12)
        return 0;
    atomic_fetch_or(&tp380z_keys, key ? TP380Z_KEY_FN_F(key) : TP380Z_KEY_FN);

    /* A press that wakes the machine is not also a Win tap. */
    return !key && acpi_sleeping;
}

static void
tp380z_fn_poll(void *priv)
{
    tp380z_ec_t *ec   = priv;
    const int    keys = atomic_exchange(&tp380z_keys, 0);

    if (keys & TP380Z_KEY_FN)
        tp380z_ec_event(ec, TP380Z_EV_FN);
    /* [B] IGHT05WW's keyboard scan (496E, 9130) posts 0Fh plus the key's
       place in the table at 48B8. The DSDT answers 11h-13h, 16h, 17h and 1Bh,
       which fits F1 to F12 in order. */
    for (int n = 1; n <= 12; n++)
        if (keys & TP380Z_KEY_FN_F(n))
            tp380z_ec_event(ec, TP380Z_EV_FN_F(n));
    /* [I] Fn+F3 blanks the screen and the BIOS then sets 3Ah bit 0. Event 2Fh
       brings the picture back; a 380XD does so on the next key [M]. */
    if ((keys & TP380Z_KEY_OTHER) && (ec->regs[0x3a] & 0x01))
        tp380z_ec_event(ec, TP380Z_EV_UNBLANK);
    timer_on_auto(&ec->fn_timer, 10000.0);
}

/* [B] The table at IGHT05WW 4408 turns a change of EC[36h] bit 2, the DSDT's
   HPLD, into event 2Ah (open) or 2Bh (closed). */
static void
tp380z_lid(void *priv, int closed)
{
    tp380z_ec_t *ec = priv;

    if (ec->lid_closed == closed)
        return;
    ec->lid_closed = closed;
    if (closed)
        ec->regs[0x36] &= ~0x04;
    else
        ec->regs[0x36] |= 0x04;
    tp380z_ec_event(ec, closed ? TP380Z_EV_LID_CLOSE : TP380Z_EV_LID_OPEN);
    if (!closed && acpi_sleeping)
        runctl_resume(RUN_PAUSE_SLEEP);
}

/* IGHT05WW 88DA and 8922 access RAM at FA7C + offset. Writes below
   E0h also schedule register-specific work via the table at 7F9E.
   [B] 0Ah is no RAM but the keyboard controller's command byte: 88EE reads it
   through 263C, and a write takes the path of KBC command 60h (2642, 1F6C).
   The BIOS disables the keyboard and the stick with it around a suspend and
   puts the saved byte back afterwards. */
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
        } else if (addr < 0x50 && addr != 0x00 && addr != 0x01 && addr != 0x3a && (addr & 0xf0) != 0x10) {
            tp380z_log("TP380Z EC: unmodelled RAM side effects %02X <- %02X\n", addr, ec->input);
        }
    }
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
                /* IGHT05WW 897A: answer the query with the offered event. */
                ec->output = ec->event;
                ec->event  = 0;
                ec->status &= ~EC_SCI_EVT;
                ec->status |= EC_OBF;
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
    tp380z_ec_offer(ec);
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
    ec->status = (ec->status & EC_SCI_EVT) | EC_IBF | ((port == EC_SC) ? EC_CMD : 0);
    ec->input  = val;
    timer_set_delay_u64(&ec->timer, 10 * TIMER_USEC); /* Unmeasured service interval. */
}

typedef struct tp380z_asic_t {
    tp380z_ec_t ec;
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

static void
tp380z_asic_reset(void *priv)
{
    tp380z_asic_t *dev = (tp380z_asic_t *) priv;

    timer_disable(&dev->ec.timer);
    timer_disable(&dev->ec.smbus_timer);
    timer_disable(&dev->ec.mailbox_timer);
    dev->ec.status  = 0;
    dev->ec.state   = EC_IDLE;
    dev->ec.inhibit = 0;
    dev->ec.event   = 0;
    dev->ec.head    = 0;
    dev->ec.tail    = 0;
    memset(dev->ec.regs, 0, sizeof(dev->ec.regs));
    /* EC 36h bit 2 is HPLD in the DSDT, which _LID returns. The video
       BIOS turns the LCD off when it is clear.
       A 380Z on AC with the lid open reads 34h: bit 4 is the DSDT's HPAC, the
       AC adapter; bit 5 is unidentified. Running on battery is not modelled. */
    dev->ec.regs[0x36] = dev->ec.lid_closed ? 0x30 : 0x34;
    /* [B] E000:0D59 (POST error 192) clears CMOS 63h bit 3, polls EC[35] bit 2
       up to 64K times, then needs EC[34] bit 4 set and EC[35] bit 4 clear.
       H8 9C76..9CC0 sets FAB0 (EC[34]) bit 4 and FAB1 (EC[35]) bit 2 after a
       16-bit reading at FDF2 passes its range checks (4B0h, B54h, 2EE0h),
       and 9D9A sets FAB1 bit 4 on failure. [I] The reading looks like a
       voltage in mV; its source is unidentified. Model a passing result.
       The DSDT does not use these bits. */
    dev->ec.regs[0x34] = 0x10;
    dev->ec.regs[0x35] = 0x04;
    /* [B] IGHT05WW 7D2E copies the controller's identity from its own ROM
       into RAM at start-up; the host cannot write it. Easy-Setup shows
       E8h.E9h as the slave controller version. EBh is a counter and EEh is
       set later by the controller; neither is modelled. */
    memcpy(&dev->ec.regs[0xe0], "09/16/98", 8); /* ROM 007Ch */
    dev->ec.regs[0xe8] = 0x01;                  /* ROM 0078h..007Ah */
    dev->ec.regs[0xe9] = 0x05;
    dev->ec.regs[0xea] = 0x31;
    dev->ec.regs[0xec] = 0x10;
    dev->ec.regs[0xed] = 0x02;
    memcpy(&dev->ec.regs[0xf0], "IGHT05WW", 8); /* ROM 0090h */
    memcpy(&dev->ec.regs[0xf8], "13:31:32", 8); /* ROM 0085h */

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
    /* E1h answers FAh 01h 0Bh [M: 380Z]. IBM's Windows 98 TrackPoint driver
       leaves the stick dead behind soft transparent mode with an older ID. */
    mouse_ps2_trackpoint_firmware(0x0b);
    timer_add(&dev->ec.fn_timer, tp380z_fn_poll, &dev->ec, 0);
    timer_add(&dev->ec.smbus_timer, tp380z_ec_transfer, &dev->ec, 0);
    timer_add(&dev->ec.mailbox_timer, tp380z_ec_mailbox, &dev->ec, 0);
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
    timer_disable(&dev->ec.fn_timer);
    if (dev->ec.fn_keys)
        keyboard_fn_handler = NULL;
    tp380z_eeprom_save(&dev->ec);
    spd_present = 0;
    mouse_ps2_trackpoint_wire(0, 1);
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

static const device_config_t tp380z_config[] = {
    // clang-format off
    {
        .name           = "fn_keys",
        .description    = "Win keys act as Fn (resumes from Suspend)",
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

const device_t tp380z_device = {
    .name          = "IBM ThinkPad 380Z",
    .internal_name = "tp380z",
    .flags         = 0,
    .local         = 0,
    .init          = NULL,
    .close         = NULL,
    .reset         = NULL,
    .available     = NULL,
    .speed_changed = NULL,
    .force_redraw  = NULL,
    .config        = tp380z_config
};

int
machine_at_tp380z_init(const machine_t *model)
{
    tp380z_asic_t *asic;
    int            ret;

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
    if (pcmcia_controller_type == PCMCIA_CONTROLLER_INTERNAL)
        device_add(machine_get_pcmcia_device(machine));

    machine_at_add_kbc(model);
    device_add(&i440bx_no_agp_rev02_device);
    device_add(&piix4e_vrt_on_set_device);
    device_add_params(&pc873xx_device, (void *) (PC87338 | PCX730X_02E));
    asic = device_add(&tp380z_asic_device);
    device_context(model->device);
    asic->ec.fn_keys = machine_get_config_int("fn_keys");
    device_context_restore();
    machine_set_lid(tp380z_lid, &asic->ec);
    if (asic->ec.fn_keys) {
        atomic_store(&tp380z_keys, 0);
        keyboard_fn_handler = tp380z_fn_key;
        timer_on_auto(&asic->ec.fn_timer, 10000.0);
    }

    tp380z_log("TP380Z: PCI slots registered (00=440BX, 02=PCI1250A, 03=NM2200, 06=PIIX4E)\n");

    return ret;
}
