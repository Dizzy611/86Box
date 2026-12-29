/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Register banks of the National Semiconductor serial
 *          controllers in the PC87338 Super I/O (SCC1 and SCC2).
 *
 * Authors: Dizzy O'Malley-Morrison, <dizzy@domad.science>
 *
 *          Copyright 2026 Dizzy O'Malley-Morrison.
 */
#ifndef EMU_SERIAL_NSC_H
#define EMU_SERIAL_NSC_H

/* The UART core's pending interrupt causes, in serial_t.int_status. */
enum {
    SERIAL_INT_LSR       = 1,
    SERIAL_INT_TIMEOUT   = 2,
    SERIAL_INT_RECEIVE   = 4,
    SERIAL_INT_TRANSMIT  = 8,
    SERIAL_INT_MSR       = 16,
    SERIAL_INT_RX_DMA_TC = 32,
    SERIAL_INT_TX_DMA_TC = 64
};

typedef struct serial_nsc_s {
    uint8_t has_ir; /* SCC2: banks 4 to 7 and the infrared modes. */

    uint8_t bsr;
    uint8_t ier_hi;  /* IER bits 4 to 7, extended mode only. */
    uint8_t mcr_ext; /* The MCR as the extended mode reads it. */
    uint8_t excr1;
    uint8_t excr2;
    uint8_t lbgd_scratch[2];

    /* Bank 4 */
    uint8_t  ircr1;
    uint16_t tmr_reload;
    uint16_t tmr_count;
    uint8_t  tmr_latch;
    uint8_t  tmr_event;
    uint16_t tfrl;
    uint16_t rfrml;

    /* Banks 5 to 7: kept and read back */
    uint8_t p_bgd[2];
    uint8_t p_mdr;
    uint8_t ircr2;
    uint8_t ircr3;
    uint8_t mir_pw;
    uint8_t sir_pw;
    uint8_t bfpl;
    uint8_t irrxdc;
    uint8_t irtxmc;
    uint8_t rccfg;
    uint8_t ircfg[4];

    uint8_t warned;

    pc_timer_t timer;
} serial_nsc_t;

/* Called by the UART core. */
extern serial_nsc_t *serial_nsc_init(serial_t *dev, int has_ir);
extern void          serial_nsc_reset(serial_t *dev);
extern void          serial_nsc_close(serial_nsc_t *nsc);
extern void          serial_nsc_write(serial_t *dev, uint8_t reg, uint8_t val);
extern uint8_t       serial_nsc_read(serial_t *dev, uint8_t reg);

/* Whether the extended mode, which has its own interrupt logic, is selected. */
extern int serial_nsc_extended(const serial_t *dev);
/* The level of the interrupt output in extended mode. */
extern int serial_nsc_irq(const serial_t *dev);
/* An infrared mode is selected, so nothing goes through the wired port. */
extern int serial_nsc_ir_mode(const serial_t *dev);
/* The modem status interrupt is off in an infrared mode. */
extern int serial_nsc_msr_masked(const serial_t *dev);
extern int serial_nsc_tx_fifo_size(const serial_t *dev);

/* The 16550 registers and helpers that the banks are built on. */
extern void    serial_16550_write(serial_t *dev, uint8_t reg, uint8_t val);
extern uint8_t serial_16550_read(serial_t *dev, uint8_t reg);
extern void    serial_update_ints(serial_t *dev);
extern void    serial_set_divisor(serial_t *dev, uint16_t divisor);
extern void    serial_soft_reset_fifos(serial_t *dev);

#endif /*EMU_SERIAL_NSC_H*/
