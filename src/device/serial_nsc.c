/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Register banks of the National Semiconductor serial
 *          controllers in the PC87338 Super I/O (SCC1 and SCC2), from the
 *          PC87338/PC97338 data sheet, chapter 5.
 *
 *          Offset 3 is also the bank select register: a value with bit 7
 *          set picks a bank and leaves the line control register alone.
 *          Bank 0 is the 16550, with a few registers that change in the
 *          extended mode. SCC2 adds the infrared modes and banks 4 to 7.
 *
 *          Nothing is on the other end of the infrared link. The SIR and
 *          Sharp-IR modes send into the air and hear nothing back; the
 *          MIR, FIR and CEIR framing, DMA and pipelining are not done.
 *
 * Authors: Dizzy O'Malley-Morrison, <dizzy@domad.science>
 *
 *          Copyright 2026 Dizzy O'Malley-Morrison.
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define HAVE_STDARG_H
#include <86box/86box.h>
#include <86box/device.h>
#include <86box/timer.h>
#include <86box/fifo.h>
#include <86box/serial.h>
#include <86box/serial_nsc.h>

#define EXCR1_EXT_SL  0x01
#define EXCR1_LOOP    0x10
#define EXCR1_ETDLBK  0x20
#define EXCR1_BTEST   0x80
#define EXCR2_LOCK    0x80
#define MCR_DMA_EN    0x04
#define MCR_IR_PLS    0x10
#define MCR_MDSL      0xe0
#define IRCR1_TMR_EN  0x01
#define IRCR1_CTEST   0x02
#define IRCR1_IR_SL   0x0c
#define IRCR1_IR_SL1  0x08 /* Set for both Sharp-IR and SIR. */
#define IRCR2_IRMSSL  0x02

#define EV_RXHDL      0x01
#define EV_TXLDL      0x02
#define EV_LS         0x04
#define EV_MS         0x08
#define EV_TXEMP      0x20
#define EV_TMR        0x80

#define WARN_HIGH_SPEED 0x01
#define WARN_DMA        0x02
#define WARN_PIPELINE   0x04

#define TIMER_PERIOD_US 125.0

#ifdef ENABLE_SERIAL_NSC_LOG
int serial_nsc_do_log = ENABLE_SERIAL_NSC_LOG;

static void
serial_nsc_log(const char *fmt, ...)
{
    va_list ap;

    if (serial_nsc_do_log) {
        va_start(ap, fmt);
        pclog_ex(fmt, ap);
        va_end(ap);
    }
}
#else
#    define serial_nsc_log(fmt, ...)
#endif

static void
serial_nsc_warn(serial_nsc_t *nsc, uint8_t what, const char *feature)
{
    if (!(nsc->warned & what)) {
        nsc->warned |= what;
        pclog("PC87338 UART: %s is not emulated\n", feature);
    }
}

int
serial_nsc_extended(const serial_t *dev)
{
    return (dev->nsc != NULL) && (dev->nsc->excr1 & EXCR1_EXT_SL);
}

/* The mode comes from the MCR in extended mode and from IRCR1 otherwise, so
   that 16550 software writing the MCR cannot leave infrared by accident. */
int
serial_nsc_ir_mode(const serial_t *dev)
{
    const serial_nsc_t *nsc = dev->nsc;

    if ((nsc == NULL) || !nsc->has_ir)
        return 0;

    if (nsc->excr1 & EXCR1_EXT_SL)
        return !!(nsc->mcr_ext & MCR_MDSL);

    return !!(nsc->ircr1 & IRCR1_IR_SL1);
}

int
serial_nsc_msr_masked(const serial_t *dev)
{
    return serial_nsc_ir_mode(dev) && (dev->nsc->ircr2 & IRCR2_IRMSSL);
}

int
serial_nsc_tx_fifo_size(const serial_t *dev)
{
    return ((dev->nsc != NULL) && ((dev->nsc->excr2 & 0x03) == 0x01)) ? 32 : 16;
}

static int
serial_nsc_rx_fifo_size(const serial_nsc_t *nsc)
{
    return ((nsc->excr2 & 0x0c) == 0x04) ? 32 : 16;
}

/* In extended mode each bit is an event of its own, whatever the IER says. */
static uint8_t
serial_nsc_events(const serial_t *dev)
{
    static const uint8_t thresholds[2][4] = {
        { 1, 3,  9, 13 },
        { 1, 7, 17, 25 }
    };
    const int size = serial_nsc_tx_fifo_size(dev);
    uint8_t   ret  = 0x00;
    int       low;

    if (dev->int_status & (SERIAL_INT_RECEIVE | SERIAL_INT_TIMEOUT))
        ret |= EV_RXHDL;

    if (dev->fifo_enabled)
        low = fifo_get_count(dev->xmit_fifo) < thresholds[size == 32][(dev->fcr >> 4) & 0x03];
    else
        low = !!(dev->lsr & 0x20);
    if (low)
        ret |= EV_TXLDL;

    if (dev->int_status & SERIAL_INT_LSR)
        ret |= EV_LS;
    if ((dev->int_status & SERIAL_INT_MSR) && !serial_nsc_msr_masked(dev))
        ret |= EV_MS;
    if (dev->lsr & 0x40)
        ret |= EV_TXEMP;
    if (dev->nsc->tmr_event)
        ret |= EV_TMR;

    return ret;
}

int
serial_nsc_irq(const serial_t *dev)
{
    return !!(serial_nsc_events(dev) & (dev->nsc->ier_hi | (dev->ier & 0x0f)));
}

static void
serial_nsc_update_timer(serial_t *dev)
{
    serial_nsc_t *nsc = dev->nsc;

    if (serial_nsc_extended(dev) && (nsc->ircr1 & IRCR1_TMR_EN) && nsc->tmr_reload) {
        if (!nsc->tmr_count)
            nsc->tmr_count = nsc->tmr_reload;
        if (!timer_is_enabled(&nsc->timer))
            timer_on_auto(&nsc->timer, TIMER_PERIOD_US);
    } else
        timer_disable(&nsc->timer);
}

static void
serial_nsc_timer(void *priv)
{
    serial_t     *dev = (serial_t *) priv;
    serial_nsc_t *nsc = dev->nsc;

    timer_on_auto(&nsc->timer, TIMER_PERIOD_US);

    if (nsc->tmr_count && !--nsc->tmr_count) {
        nsc->tmr_count = nsc->tmr_reload;
        nsc->tmr_event = 1;
        serial_update_ints(dev);
    }
}

/* Applies the FIFO depths and the baud generator prescaler. */
static void
serial_nsc_apply_excr2(serial_t *dev)
{
    static const uint8_t triggers[2][4] = {
        { 1, 4,  8, 14 },
        { 1, 8, 16, 26 }
    };
    const serial_nsc_t *nsc   = dev->nsc;
    const int           rx    = serial_nsc_rx_fifo_size(nsc);
    double              clock = 0.0;

    fifo_set_len(dev->rcvr_fifo, rx);
    fifo_set_len(dev->xmit_fifo, serial_nsc_tx_fifo_size(dev));
    fifo_set_trigger_len(dev->rcvr_fifo, triggers[rx == 32][(dev->fcr >> 6) & 0x03]);
    fifo_set_trigger_len(dev->xmit_fifo, serial_nsc_tx_fifo_size(dev));

    switch ((nsc->excr2 >> 4) & 0x03) {
        case 0x00:
            clock = 1843200.0; /* 24 MHz / 13 */
            break;
        case 0x01:
            clock = 14745600.0; /* 24 MHz / 1.625 */
            break;
        case 0x03:
            clock = 24000000.0;
            break;
        default:
            break;
    }

    if ((clock > 0.0) && (clock != dev->clock_src))
        serial_set_clock_src(dev, clock);
}

/*
   The MCR is one register with two layouts. The extended one has no loopback
   bit, which is in EXCR1, and no interrupt enable: hand the 16550 core the
   equivalent of its own layout.
 */
static void
serial_nsc_apply_mcr(serial_t *dev)
{
    const serial_nsc_t *nsc = dev->nsc;
    uint8_t             val;

    if (nsc->excr1 & EXCR1_EXT_SL) {
        val = nsc->mcr_ext & 0x03;
        if (nsc->excr1 & EXCR1_LOOP) {
            /* DTR also drives RI, and RTS also drives DCD. */
            val |= EXCR1_LOOP | ((val & 0x03) << 2);
        }
    } else
        val = (nsc->mcr_ext & 0x0f) | (nsc->excr1 & EXCR1_LOOP);

    serial_16550_write(dev, 4, val);
}

/*
   An access to the divisor through bank 1 is how 16550 software shows
   itself: switch the extensions off.
 */
static void
serial_nsc_fallback(serial_t *dev)
{
    serial_nsc_t *nsc      = dev->nsc;
    const int     extended = serial_nsc_extended(dev);

    if (extended) {
        nsc->excr1 &= ~EXCR1_EXT_SL;
        nsc->mcr_ext &= 0x03;
        nsc->ircr1 &= ~IRCR1_IR_SL;
        nsc->ier_hi = 0x00;
    }

    nsc->excr1 &= ~(EXCR1_ETDLBK | EXCR1_BTEST);
    nsc->excr2 &= EXCR2_LOCK;
    serial_nsc_apply_excr2(dev);

    if (extended) {
        serial_nsc_apply_mcr(dev);
        serial_nsc_update_timer(dev);
        serial_update_ints(dev);
    }
}

/* The bank that the BSR selects, or -1 for a reserved encoding. */
static int
serial_nsc_bank(const serial_nsc_t *nsc)
{
    int bank;

    if (!(nsc->bsr & 0x80))
        return 0;
    if (!(nsc->bsr & 0x40) || (nsc->bsr & 0x03))
        return 1;
    if (!(nsc->bsr & 0x20))
        return -1;

    bank = 2 + ((nsc->bsr >> 2) & 0x07);

    return ((bank > 7) || (!nsc->has_ir && (bank > 3))) ? -1 : bank;
}

static void
serial_nsc_write_bank0(serial_t *dev, uint8_t reg, uint8_t val)
{
    serial_nsc_t *nsc = dev->nsc;
    uint8_t       old;

    switch (reg) {
        case 1:
            nsc->ier_hi = serial_nsc_extended(dev) ? (val & 0xf0) : 0x00;
            serial_16550_write(dev, reg, val);
            break;

        case 2:
            serial_16550_write(dev, reg, val);
            serial_nsc_apply_excr2(dev);
            serial_update_ints(dev);
            break;

        case 4:
            if (!serial_nsc_extended(dev)) {
                nsc->mcr_ext = val & 0x0f;
                nsc->excr1   = (nsc->excr1 & ~EXCR1_LOOP) | (val & EXCR1_LOOP);
                serial_16550_write(dev, reg, val);
                serial_update_ints(dev);
                break;
            }

            old          = nsc->mcr_ext;
            nsc->mcr_ext = val & ~MCR_IR_PLS; /* Clears itself once the pulse is sent. */
            if (val & MCR_DMA_EN)
                serial_nsc_warn(nsc, WARN_DMA, "DMA");
            if ((old ^ val) & MCR_MDSL) {
                if (nsc->has_ir && (val & 0x80))
                    serial_nsc_warn(nsc, WARN_HIGH_SPEED, "MIR, FIR or CEIR");
                /* A change of mode resets the transmitter and the receiver. */
                serial_soft_reset_fifos(dev);
            }
            serial_nsc_apply_mcr(dev);
            serial_update_ints(dev);
            break;

        case 7:
            if (serial_nsc_extended(dev)) {
                /* ASCR: only the timer event can be written here. */
                if (val & 0x80)
                    nsc->tmr_event = 0;
                serial_update_ints(dev);
            } else
                serial_16550_write(dev, reg, val);
            break;

        default:
            serial_16550_write(dev, reg, val);
            break;
    }
}

static void
serial_nsc_write_bank2(serial_t *dev, uint8_t reg, uint8_t val)
{
    serial_nsc_t *nsc = dev->nsc;
    uint8_t       old;

    switch (reg) {
        case 0:
            serial_set_divisor(dev, (dev->dlab & 0xff00) | val);
            break;
        case 1:
            serial_set_divisor(dev, (dev->dlab & 0x00ff) | (val << 8));
            break;
        case 2:
            old        = nsc->excr1;
            nsc->excr1 = val;
            if (!(val & EXCR1_EXT_SL))
                nsc->ier_hi = 0x00;
            if ((old ^ val) & (EXCR1_EXT_SL | EXCR1_LOOP))
                serial_nsc_apply_mcr(dev);
            serial_nsc_update_timer(dev);
            serial_update_ints(dev);
            break;
        case 4:
            nsc->excr2 = val;
            serial_nsc_apply_excr2(dev);
            serial_update_ints(dev);
            break;
        default:
            serial_nsc_log("PC87338 UART: write %02X to reserved bank 2 register %i\n", val, reg);
            break;
    }
}

static void
serial_nsc_write_ir(serial_t *dev, int bank, uint8_t reg, uint8_t val)
{
    serial_nsc_t *nsc = dev->nsc;

    switch ((bank << 4) | reg) {
        case 0x40:
            nsc->tmr_reload = (nsc->tmr_reload & 0x0f00) | val;
            break;
        case 0x41:
            /* The upper half loads the counter. */
            nsc->tmr_reload = (nsc->tmr_reload & 0x00ff) | ((val & 0x0f) << 8);
            nsc->tmr_count  = nsc->tmr_reload;
            serial_nsc_update_timer(dev);
            break;
        case 0x42:
            nsc->ircr1 = val & 0x0f;
            serial_nsc_update_timer(dev);
            serial_update_ints(dev);
            break;
        case 0x44:
            nsc->tfrl = (nsc->tfrl & 0x1f00) | val;
            break;
        case 0x45:
            nsc->tfrl = (nsc->tfrl & 0x00ff) | ((val & 0x1f) << 8);
            break;
        case 0x46:
            nsc->rfrml = (nsc->rfrml & 0x1f00) | val;
            break;
        case 0x47:
            nsc->rfrml = (nsc->rfrml & 0x00ff) | ((val & 0x1f) << 8);
            break;

        case 0x50:
        case 0x51:
            nsc->p_bgd[reg] = val;
            break;
        case 0x52:
            nsc->p_mdr = val;
            if (val & 0x01)
                serial_nsc_warn(nsc, WARN_PIPELINE, "pipelining");
            break;
        case 0x54:
            nsc->ircr2 = val & 0x7f;
            serial_update_ints(dev);
            break;

        case 0x60:
            nsc->ircr3 = val;
            break;
        case 0x61:
            nsc->mir_pw = val & 0x0f;
            break;
        case 0x62:
            nsc->sir_pw = val & 0x0f;
            break;
        case 0x64:
            nsc->bfpl = val;
            break;

        case 0x70:
            nsc->irrxdc = val;
            break;
        case 0x71:
            nsc->irtxmc = val;
            break;
        case 0x72:
            nsc->rccfg = val;
            break;
        case 0x74:
        case 0x75:
        case 0x76:
        case 0x77:
            nsc->ircfg[reg - 4] = val;
            break;

        default:
            serial_nsc_log("PC87338 UART: write %02X to reserved bank %i register %i\n", val, bank, reg);
            break;
    }
}

void
serial_nsc_write(serial_t *dev, uint8_t reg, uint8_t val)
{
    serial_nsc_t *nsc  = dev->nsc;
    const int     bank = serial_nsc_bank(nsc);

    if (reg == 3) {
        nsc->bsr = val;
        if (!(val & 0x80))
            serial_16550_write(dev, reg, val);
        return;
    }

    switch (bank) {
        case 0:
            serial_nsc_write_bank0(dev, reg, val);
            break;

        case 1:
            if (reg > 1) {
                serial_nsc_log("PC87338 UART: write %02X to reserved bank 1 register %i\n", val, reg);
                break;
            }
            if (!serial_nsc_extended(dev) && (nsc->excr2 & EXCR2_LOCK)) {
                nsc->lbgd_scratch[reg] = val;
                break;
            }
            serial_nsc_fallback(dev);
            serial_set_divisor(dev, reg ? ((dev->dlab & 0x00ff) | (val << 8)) : ((dev->dlab & 0xff00) | val));
            break;

        case 2:
            serial_nsc_write_bank2(dev, reg, val);
            break;

        case 4:
        case 5:
        case 6:
        case 7:
            serial_nsc_write_ir(dev, bank, reg, val);
            break;

        default:
            serial_nsc_log("PC87338 UART: write %02X to register %i, BSR %02X\n", val, reg, nsc->bsr);
            break;
    }
}

static uint8_t
serial_nsc_read_bank0(serial_t *dev, uint8_t reg)
{
    const serial_nsc_t *nsc      = dev->nsc;
    const int           extended = serial_nsc_extended(dev);
    uint8_t             ret;

    if (extended) {
        switch (reg) {
            case 2:
                return serial_nsc_events(dev);
            case 4:
                return nsc->mcr_ext;
            case 7: /* ASCR */
                return !!(dev->int_status & SERIAL_INT_TIMEOUT);
            default:
                break;
        }
    }

    ret = serial_16550_read(dev, reg);

    if ((reg == 1) && extended)
        ret |= nsc->ier_hi;
    else if ((reg == 6) && serial_nsc_msr_masked(dev))
        ret = 0x30;

    return ret;
}

static uint8_t
serial_nsc_read_ir(serial_t *dev, int bank, uint8_t reg)
{
    serial_nsc_t *nsc   = dev->nsc;
    const int     ctest = !!(nsc->ircr1 & IRCR1_CTEST);
    uint16_t      count;
    uint8_t       ret = 0x00;

    switch ((bank << 4) | reg) {
        case 0x40:
            count          = ctest ? nsc->tmr_reload : nsc->tmr_count;
            nsc->tmr_latch = count >> 8;
            ret            = count & 0xff;
            break;
        case 0x41:
            ret = nsc->tmr_latch;
            break;
        case 0x42:
            ret = nsc->ircr1;
            break;
        /* No frame is ever sent or received, so the current counts are 0. */
        case 0x44:
            ret = ctest ? (nsc->tfrl & 0xff) : 0x00;
            break;
        case 0x45:
            ret = ctest ? (nsc->tfrl >> 8) : 0x00;
            break;
        case 0x46:
            ret = ctest ? (nsc->rfrml & 0xff) : 0x00;
            break;
        case 0x47:
            ret = ctest ? (nsc->rfrml >> 8) : 0x00;
            break;

        case 0x50:
        case 0x51:
            ret = nsc->p_bgd[reg];
            break;
        case 0x52:
            ret = nsc->p_mdr;
            break;
        case 0x54:
            ret = nsc->ircr2;
            break;
        case 0x55: /* The status FIFO is empty. */
        case 0x56:
        case 0x57:
            break;

        case 0x60:
            ret = nsc->ircr3;
            break;
        case 0x61:
            ret = nsc->mir_pw;
            break;
        case 0x62:
            ret = nsc->sir_pw;
            break;
        case 0x64:
            ret = nsc->bfpl;
            break;

        case 0x70:
            ret = nsc->irrxdc;
            break;
        case 0x71:
            ret = nsc->irtxmc;
            break;
        case 0x72:
            ret = nsc->rccfg;
            break;
        case 0x74:
        case 0x75:
        case 0x76:
        case 0x77:
            ret = nsc->ircfg[reg - 4];
            break;

        default:
            serial_nsc_log("PC87338 UART: read of reserved bank %i register %i\n", bank, reg);
            break;
    }

    return ret;
}

uint8_t
serial_nsc_read(serial_t *dev, uint8_t reg)
{
    serial_nsc_t *nsc  = dev->nsc;
    const int     bank = serial_nsc_bank(nsc);
    uint8_t       ret  = 0x00;

    if (reg == 3)
        return nsc->bsr;

    switch (bank) {
        case 0:
            ret = serial_nsc_read_bank0(dev, reg);
            break;

        case 1:
            if (reg > 1) {
                serial_nsc_log("PC87338 UART: read of reserved bank 1 register %i\n", reg);
                break;
            }
            if (!serial_nsc_extended(dev) && (nsc->excr2 & EXCR2_LOCK)) {
                ret = nsc->lbgd_scratch[reg];
                break;
            }
            serial_nsc_fallback(dev);
            ret = reg ? (dev->dlab >> 8) : (dev->dlab & 0xff);
            break;

        case 2:
            if (reg <= 1)
                ret = reg ? (dev->dlab >> 8) : (dev->dlab & 0xff);
            else if (reg == 2)
                ret = nsc->excr1;
            else if (reg == 4)
                ret = nsc->excr2;
            else if (reg == 6)
                ret = fifo_get_count(dev->xmit_fifo);
            else if (reg == 7)
                ret = fifo_get_count(dev->rcvr_fifo);
            else
                serial_nsc_log("PC87338 UART: read of reserved bank 2 register %i\n", reg);
            break;

        case 3:
            if (reg == 0)
                ret = 0x20; /* MRID: 2Xh, the revision */
            else if (reg == 1)
                ret = dev->lcr;
            else if (reg == 2)
                ret = dev->fcr & 0xf9; /* The two reset bits clear themselves. */
            else
                serial_nsc_log("PC87338 UART: read of reserved bank 3 register %i\n", reg);
            break;

        case 4:
        case 5:
        case 6:
        case 7:
            ret = serial_nsc_read_ir(dev, bank, reg);
            break;

        default:
            serial_nsc_log("PC87338 UART: read of register %i, BSR %02X\n", reg, nsc->bsr);
            break;
    }

    return ret;
}

void
serial_nsc_reset(serial_t *dev)
{
    serial_nsc_t *nsc    = dev->nsc;
    const uint8_t has_ir = nsc->has_ir;
    const uint8_t warned = nsc->warned;

    timer_disable(&nsc->timer);

    /* Everything up to the timer, which stays registered. */
    memset(nsc, 0, offsetof(serial_nsc_t, timer));

    nsc->has_ir = has_ir;
    nsc->warned = warned;
    nsc->tfrl   = 0x0800;
    nsc->rfrml  = 0x0800;
    nsc->ircr2  = 0x02;
    nsc->ircr3  = 0x20;
    nsc->mir_pw = 0x0a;
    nsc->bfpl   = 0x2a;
    nsc->irrxdc = 0x29;
    nsc->irtxmc = 0x69;

    dev->clock_src = 1843200.0;
    fifo_set_len(dev->rcvr_fifo, 16);
    fifo_set_len(dev->xmit_fifo, 16);
}

serial_nsc_t *
serial_nsc_init(serial_t *dev, int has_ir)
{
    serial_nsc_t *nsc = (serial_nsc_t *) calloc(1, sizeof(serial_nsc_t));

    nsc->has_ir = !!has_ir;
    timer_add(&nsc->timer, serial_nsc_timer, dev, 0);

    return nsc;
}

void
serial_nsc_close(serial_nsc_t *nsc)
{
    if (nsc == NULL)
        return;

    timer_disable(&nsc->timer);
    free(nsc);
}
