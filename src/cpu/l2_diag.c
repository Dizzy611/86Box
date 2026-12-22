/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          P6 L2 cache diagnostic interface (BBL_CR_ADDR, BBL_CR_D0-3,
 *          BBL_CR_CTL and BBL_CR_TRIG): a register-level stand-in.
 *
 *          Some BIOSes self-test the L2 by writing tag and data lines
 *          through these registers and reading them back. 86Box does not
 *          keep a cache, so the registers were plain storage and the
 *          readback failed. Nothing here touches memory timing or the
 *          memory map.
 *
 *          A board whose firmware does this opts in with l2_diag_set_size();
 *          with no size set l2_diag_trigger() returns at once and the
 *          registers stay plain storage.
 *
 *          The commands are decoded by the low five bits of BBL_CR_CTL.
 *          Those seen from the ThinkPad 380Z BIOS (IGET30WW) are 02h read
 *          tag, 03h write tag, 0Eh read data line and 1Ch write data line.
 *          A tag is the eight bits at 28:21 of BBL_CR_ADDR, kept per set
 *          (bits 20:5). A data line is 32 bytes, the four BBL_CR_Dn
 *          registers, and aliases at the L2 size, because the BIOS sizes
 *          the cache by finding the address at which a write wraps. Any
 *          other command is logged and ignored. All of this is inferred
 *          from that one BIOS.
 *
 * Authors: Dizzy O'Malley-Morrison <dizzy@domad.science>
 *
 *          Copyright 2026 Dizzy O'Malley-Morrison.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <86box/86box.h>
#include <86box/l2_diag.h>

#define L2_DIAG_LINE_SHIFT 5
#define L2_DIAG_TAG_SHIFT  21

static struct {
    uint32_t  size;
    uint64_t (*line)[4];
    uint8_t  *tag;
} l2_diag;

void
l2_diag_set_size(uint32_t bytes)
{
    free(l2_diag.line);
    free(l2_diag.tag);
    memset(&l2_diag, 0, sizeof(l2_diag));

    if ((bytes < 0x10000) || (bytes & (bytes - 1)))
        return;

    l2_diag.line = calloc(bytes >> L2_DIAG_LINE_SHIFT, sizeof(*l2_diag.line));
    l2_diag.tag  = calloc(1u << 16, 1);
    if ((l2_diag.line != NULL) && (l2_diag.tag != NULL))
        l2_diag.size = bytes;
    else {
        free(l2_diag.line);
        free(l2_diag.tag);
        memset(&l2_diag, 0, sizeof(l2_diag));
    }
}

int
l2_diag_enabled(void)
{
    return l2_diag.size != 0;
}

void
l2_diag_trigger(uint64_t ctl, uint64_t *addr, uint64_t data[4])
{
    if (!l2_diag.size)
        return;

    const uint32_t a    = (uint32_t) *addr;
    const uint32_t line = (a & (l2_diag.size - 1)) >> L2_DIAG_LINE_SHIFT;
    const uint32_t set  = (a >> L2_DIAG_LINE_SHIFT) & 0xffff;

    switch (ctl & 0x1f) {
        case 0x02:
            *addr = (*addr & ~(0xffULL << L2_DIAG_TAG_SHIFT)) | ((uint64_t) l2_diag.tag[set] << L2_DIAG_TAG_SHIFT);
            break;
        case 0x03:
            l2_diag.tag[set] = (a >> L2_DIAG_TAG_SHIFT) & 0xff;
            break;
        case 0x0e:
            for (int i = 0; i < 4; i++)
                data[i] = l2_diag.line[line][i];
            break;
        case 0x1c:
            for (int i = 0; i < 4; i++)
                l2_diag.line[line][i] = data[i];
            break;
        default:
            pclog("BBL_CR: unhandled command %02X (CTL %08X, ADDR %08X)\n",
                  (unsigned) (ctl & 0x1f), (unsigned) ctl, a);
            break;
    }
}
