/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          P6 L2 cache diagnostic interface (BBL_CR_*): the stand-in.
 *
 * Authors: Dizzy O'Malley-Morrison <dizzy@domad.science>
 *
 *          Copyright 2026 Dizzy O'Malley-Morrison.
 */
#ifndef EMU_L2_DIAG_H
#define EMU_L2_DIAG_H

#include <stdint.h>

/* Opt in with a power-of-two size of 64 KiB or more (0 turns it off). */
extern void l2_diag_set_size(uint32_t bytes);
extern int  l2_diag_enabled(void);

/* Run the command in BBL_CR_CTL against BBL_CR_ADDR and BBL_CR_D0-3. */
extern void l2_diag_trigger(uint64_t ctl, uint64_t *addr, uint64_t data[4]);

#endif /*EMU_L2_DIAG_H*/
