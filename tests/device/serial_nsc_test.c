/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Tests of the PC87338 serial controllers' register banks. The
 *          UART core is the real one; timers, interrupts and the I/O bus
 *          are replaced here.
 *
 * Authors: Dizzy O'Malley-Morrison, <dizzy@domad.science>
 *
 *          Copyright 2026 Dizzy O'Malley-Morrison.
 */
#include "../../src/device/serial_ns8250.c"
#include <86box/plat_unused.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

#define COM1 0x3f8

/* Bank select values */
#define BANK1 0x80
#define BANK2 0xe0
#define BANK3 0xe4
#define BANK4 0xe8
#define BANK5 0xec
#define BANK6 0xf0
#define BANK7 0xf4

static pc_timer_t *timers[16];
static int         timer_count;
static uint16_t    irqs;
static uint8_t     sent[64];
static int         sent_count;
static uint8_t     host[64];
static int         host_count;
static int         host_pos;
static int         host_baud;

uint64_t    TIMER_USEC = 1ULL << 32; /* one tick per microsecond */
uint64_t    tsc;
int         isa_cycles;
cpu_state_t cpu_state;
ser_port_t  com_ports[SERIAL_PORTS];
int         serial_board_type;

const device_t robotron_ask_device;
const device_t ibm_mca_serial_device;

void timer_enable(pc_timer_t *timer) { timer->flags |= TIMER_ENABLED; }
void timer_disable(pc_timer_t *timer) { timer->flags &= ~TIMER_ENABLED; }
void timer_process(void) { }
void acpi_gpe_event(UNUSED(int gpe)) { }

void
fatal(const char *fmt, ...)
{
    fprintf(stderr, "%s", fmt);
    exit(1);
}

/* tsc counts microseconds here. */
void
timer_on_auto(pc_timer_t *timer, double period)
{
    timer->ts_integer = tsc + (uint64_t) (period + 0.5);
    timer->flags |= TIMER_ENABLED;
}

void
timer_add(pc_timer_t *timer, void (*callback)(void *priv), void *priv, UNUSED(int start))
{
    CHECK(timer_count < 16);
    memset(timer, 0, sizeof(*timer));
    timer->callback       = callback;
    timer->priv           = priv;
    timers[timer_count++] = timer;
}

void
picint_common(uint16_t num, UNUSED(int level), int set, UNUSED(uint8_t *irq_state))
{
    if (set)
        irqs |= num;
    else
        irqs &= ~num;
    if (irq_state != NULL)
        *irq_state = !!set;
}

void
io_sethandler(UNUSED(uint16_t base), UNUSED(uint16_t size),
              UNUSED(uint8_t (*rb)(uint16_t, void *)), UNUSED(uint16_t (*rw)(uint16_t, void *)),
              UNUSED(uint32_t (*rl)(uint16_t, void *)), UNUSED(void (*wb)(uint16_t, uint8_t, void *)),
              UNUSED(void (*ww)(uint16_t, uint16_t, void *)), UNUSED(void (*wl)(uint16_t, uint32_t, void *)),
              UNUSED(void *priv))
{
}

void
io_removehandler(UNUSED(uint16_t base), UNUSED(uint16_t size),
                 UNUSED(uint8_t (*rb)(uint16_t, void *)), UNUSED(uint16_t (*rw)(uint16_t, void *)),
                 UNUSED(uint32_t (*rl)(uint16_t, void *)), UNUSED(void (*wb)(uint16_t, uint8_t, void *)),
                 UNUSED(void (*ww)(uint16_t, uint16_t, void *)), UNUSED(void (*wl)(uint16_t, uint32_t, void *)),
                 UNUSED(void *priv))
{
}

void
serial_endpoint_init(serial_endpoint_t *ep, void *chip, const serial_port_ops_t *ops)
{
    memset(ep, 0, sizeof(*ep));
    ep->chip = chip;
    ep->ops  = ops;
}

void serial_endpoint_detach(UNUSED(serial_endpoint_t *ep)) { }
void serial_device_attach(UNUSED(int port)) { }
void *device_add_inst(const device_t *dev, UNUSED(int inst)) { return dev->init(dev); }
void *device_add(UNUSED(const device_t *dev)) { return NULL; }
int device_is_valid(UNUSED(const device_t *dev), UNUSED(int mch)) { return 0; }
const device_t *serial_board_get_device(UNUSED(int board)) { return NULL; }
const device_t *serial_board_get_uart(UNUSED(int board)) { return NULL; }
int machine;

void
pclog(const char *fmt, ...)
{
    (void) fmt;
}

/* Host side */
static int host_read(UNUSED(void *priv)) { return (host_pos < host_count) ? host[host_pos++] : -1; }

static void
host_write(UNUSED(void *priv), uint8_t val)
{
    CHECK(sent_count < 64);
    sent[sent_count++] = val;
}

static void
host_format(UNUSED(void *priv), int baud, UNUSED(int bits), UNUSED(int parity), UNUSED(int stop))
{
    host_baud = baud;
}

static const serial_backend_t backend = {
    .read_byte  = host_read,
    .write_byte = host_write,
    .set_format = host_format
};

static serial_t *uart;

static void out(int reg, uint8_t val) { serial_write(COM1 + reg, val, uart); }
static uint8_t in(int reg) { return serial_read(COM1 + reg, uart); }

static void
run_us(uint64_t us)
{
    while (us--) {
        tsc++;
        for (int i = 0; i < timer_count; i++) {
            if (timer_is_enabled(timers[i]) && ((int64_t) (tsc - timers[i]->ts_integer) >= 0)) {
                timer_disable(timers[i]);
                timers[i]->callback(timers[i]->priv);
            }
        }
    }
}

static void
start(const device_t *info)
{
    timer_count = sent_count = host_count = host_pos = 0;
    irqs        = 0;
    for (int i = 0; i < SERIAL_MAX; i++) {
        com_ports[i].enabled = 1;
        com_ports[i].ep      = NULL;
    }
    serial_set_next_inst(0);
    uart         = (serial_t *) info->init(info);
    uart->ep.be  = &backend;
}

static void
stop(const device_t *info)
{
    info->close(uart);
}

/* 9600 8N1, with OUT2 as a driver sets it. */
static void
setup_9600(void)
{
    out(3, 0x83);
    out(0, 12);
    out(1, 0);
    out(3, 0x03);
    out(4, 0x0b);
}

static void
test_bank_select(void)
{
    start(&pc87338_scc2_device);
    setup_9600();

    /* A bank select leaves the line format alone, and offset 3 reads back the BSR. */
    CHECK(in(3) == 0x03);
    out(3, BANK3);
    CHECK(in(3) == BANK3);
    CHECK((in(0) & 0xf0) == 0x20); /* MRID */
    CHECK(in(1) == 0x03);          /* SH_LCR */
    out(3, 0x03);

    /* 83h selects bank 1, where the divisor is. */
    out(3, 0x83);
    CHECK(in(0) == 12);
    CHECK(in(1) == 0);
    out(3, 0x03);
    CHECK(host_baud == 9600);

    stop(&pc87338_scc2_device);
}

/* What the Windows 98 IBM infrared driver writes. None of it may land in the
   16550 registers: the interrupt enable and OUT2 stay as they were. */
static void
test_bank_writes_stay_in_their_banks(void)
{
    start(&pc87338_scc2_device);
    setup_9600();
    out(1, 0x0d);

    out(3, BANK4);
    out(2, 0x0c); /* IRCR1: SIR */
    out(4, 0x03);
    out(5, 0x08);
    out(6, 0x08);
    out(7, 0x08);
    out(3, BANK5);
    out(4, 0x40);
    out(3, BANK6);
    out(0, 0x20);
    out(2, 0x00);
    out(3, BANK7);
    out(4, 0x06);
    out(7, 0x28);
    out(3, BANK2);
    out(2, 0x03);
    out(4, 0x05);
    out(2, 0x02);
    out(3, 0x03);

    CHECK(in(1) == 0x0d);
    CHECK(in(4) == 0x0b);
    CHECK(in(3) == 0x03);
    CHECK(sent_count == 0);

    /* They are kept in the banks. */
    out(3, BANK4);
    CHECK(in(2) == 0x0c);
    out(3, BANK5);
    CHECK(in(4) == 0x40);
    out(3, BANK6);
    CHECK(in(0) == 0x20);
    out(3, BANK7);
    CHECK(in(4) == 0x06);
    CHECK(in(7) == 0x28);
    out(3, BANK2);
    CHECK(in(2) == 0x02);
    CHECK(in(4) == 0x05);

    stop(&pc87338_scc2_device);
}

/* SCC1 has no infrared, so banks 4 to 7 are not there. */
static void
test_scc1_has_no_infrared(void)
{
    start(&pc87338_scc1_device);
    setup_9600();
    out(1, 0x05);

    out(3, BANK4);
    out(2, 0x0c);
    CHECK(in(2) == 0x00);
    out(3, 0x03);
    CHECK(in(1) == 0x05);
    CHECK(!serial_nsc_ir_mode(uart));

    stop(&pc87338_scc1_device);
}

static void
test_sir_mode_is_off_the_wire(void)
{
    start(&pc87338_scc2_device);
    setup_9600();

    out(0, 'A');
    run_us(3000);
    CHECK((sent_count == 1) && (sent[0] == 'A'));

    out(3, BANK4);
    out(2, 0x0c); /* SIR */
    out(3, 0x03);
    out(0, 'B');
    run_us(3000);
    CHECK(sent_count == 1);  /* sent into the air */
    CHECK(in(5) & 0x40);     /* but the transmitter emptied */

    host[0]    = 'x';
    host_count = 1;
    run_us(3000);
    CHECK(!(in(5) & 0x01));  /* nothing from the wired port */
    CHECK(in(6) == 0x30);    /* IRMSSL is set at reset */

    out(3, BANK4);
    out(2, 0x00);
    out(3, 0x03);
    run_us(3000);
    CHECK(!(in(5) & 0x01));  /* what arrived meanwhile is gone */
    host_pos = 0;
    run_us(3000);
    CHECK((in(5) & 0x01) && (in(0) == 'x'));

    stop(&pc87338_scc2_device);
}

static void
test_extended_mode(void)
{
    start(&pc87338_scc2_device);
    setup_9600();
    out(4, 0x03); /* OUT2 off: no 16550 interrupts */

    CHECK(in(2) == 0x01);
    out(1, 0x02);
    CHECK(!irqs);

    out(3, BANK2);
    out(2, 0x01); /* EXT_SL */
    out(3, 0x03);
    /* Event flags: transmitter low and empty, whatever the IER says. */
    CHECK((in(2) & 0x22) == 0x22);
    /* The interrupt output does not go through OUT2 now. */
    CHECK(irqs & (1 << 4));
    out(1, 0x00);
    CHECK(!irqs);

    /* ASCR replaces the scratch pad. */
    out(7, 0x55);
    CHECK(in(7) == 0x00);
    CHECK(in(4) == 0x03);

    /* Loopback is EXCR1's here, and MCR bit 4 is not it. */
    out(4, 0x13);
    CHECK(!(uart->mctrl & 0x10));

    out(3, BANK2);
    out(2, 0x00);
    out(3, 0x03);
    CHECK(in(2) == 0x01);
    out(7, 0x55);
    CHECK(in(7) == 0x55);

    stop(&pc87338_scc2_device);
}

static void
test_timer(void)
{
    start(&pc87338_scc2_device);
    setup_9600();

    out(3, BANK2);
    out(2, 0x01);
    out(3, BANK4);
    out(0, 8); /* 8 x 125 us */
    out(1, 0);
    out(2, 0x01); /* TMR_EN */
    out(3, 0x03);
    out(1, 0x80); /* TMR_IE */

    run_us(900);
    CHECK(!(in(2) & 0x80) && !irqs);
    run_us(200);
    CHECK((in(2) & 0x80) && (irqs & (1 << 4)));
    out(7, 0x80); /* CTE */
    CHECK(!(in(2) & 0x80) && !irqs);

    stop(&pc87338_scc2_device);
}

/* The divisor through bank 1 drops the extensions; through bank 2 it does not. */
static void
test_fallback(void)
{
    start(&pc87338_scc2_device);
    setup_9600();

    out(3, BANK2);
    out(2, 0x01);
    out(4, 0x15); /* prescaler 1.625, 32-level FIFOs */
    out(0, 4);    /* BGD */
    CHECK(serial_nsc_extended(uart));
    CHECK(host_baud == 230400);
    CHECK(serial_nsc_tx_fifo_size(uart) == 32);

    out(3, BANK1);
    out(0, 12); /* LBGD */
    out(3, 0x03);
    CHECK(!serial_nsc_extended(uart));
    CHECK(serial_nsc_tx_fifo_size(uart) == 16);
    CHECK(host_baud == 9600);

    /* With LOCK set, LBGD is a pair of scratch registers. */
    out(3, BANK2);
    out(4, 0x80);
    out(3, BANK1);
    out(0, 0x5a);
    CHECK(in(0) == 0x5a);
    out(3, 0x03);
    CHECK(host_baud == 9600);

    stop(&pc87338_scc2_device);
}

static void
test_32_level_fifo(void)
{
    start(&pc87338_scc2_device);
    setup_9600();

    out(3, BANK2);
    out(4, 0x05); /* 32 levels each way */
    out(3, 0x03);
    out(2, 0x07);
    for (int i = 0; i < 24; i++)
        out(0, i);
    out(3, BANK2);
    CHECK(in(6) == 24);
    out(3, 0x03);
    run_us(40000);
    CHECK(sent_count == 24);
    CHECK(sent[23] == 23);

    stop(&pc87338_scc2_device);
}

static void
test_reset(void)
{
    start(&pc87338_scc2_device);
    setup_9600();
    out(3, BANK2);
    out(2, 0x01);
    out(3, BANK4);
    out(2, 0x0c);

    /* A machine reset clears the banks even with nothing on the port. */
    uart->ep.be = NULL;
    pc87338_scc2_device.reset(uart);
    CHECK(in(3) == 0x00);
    CHECK(!serial_nsc_extended(uart));
    CHECK(!serial_nsc_ir_mode(uart));
    out(3, BANK5);
    CHECK(in(4) == 0x02);

    stop(&pc87338_scc2_device);
}

/* The plain 16550 is as it was. */
static void
test_ns16550_has_no_banks(void)
{
    start(&ns16550_device);
    setup_9600();

    out(3, BANK4);
    CHECK(in(3) == BANK4);
    CHECK(in(0) == 12); /* bit 7 is DLAB */
    out(3, 0x03);
    CHECK(uart->nsc == NULL);

    stop(&ns16550_device);
}

int
main(void)
{
    test_bank_select();
    test_bank_writes_stay_in_their_banks();
    test_scc1_has_no_infrared();
    test_sir_mode_is_off_the_wire();
    test_extended_mode();
    test_timer();
    test_fallback();
    test_32_level_fifo();
    test_reset();
    test_ns16550_has_no_banks();

    return 0;
}
