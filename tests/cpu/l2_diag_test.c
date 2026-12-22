/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box distribution.
 *
 *          Tests for the P6 L2 diagnostic stand-in (src/cpu/l2_diag.c).
 *
 * Authors: Dizzy O'Malley-Morrison <dizzy@domad.science>
 *
 *          Copyright 2026 Dizzy O'Malley-Morrison.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <86box/l2_diag.h>
#include <86box/plat_unused.h>

static int logged;

void
pclog_ex(UNUSED(const char *f), UNUSED(va_list a))
{
}

void
pclog(UNUSED(const char *f), ...)
{
    logged++;
}

static int failures;
static int checks;

#define CHECK(cond, ...)                                  \
    do {                                                  \
        checks++;                                         \
        if (!(cond)) {                                    \
            failures++;                                   \
            printf("FAIL line %d: ", __LINE__);           \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
        }                                                 \
    } while (0)

enum { TAG_READ = 0x02, TAG_WRITE = 0x03, DATA_READ = 0x0e, DATA_WRITE = 0x1c };

static uint64_t
run(uint64_t ctl, uint64_t *addr, uint64_t d[4])
{
    l2_diag_trigger(ctl, addr, d);
    return *addr;
}

static void
write_line(uint64_t addr, uint64_t pattern)
{
    uint64_t d[4] = { pattern, pattern, pattern, pattern };
    run(DATA_WRITE, &addr, d);
}

static int
read_matches(uint64_t addr, uint64_t pattern)
{
    uint64_t d[4] = { 0, 0, 0, 0 };
    run(DATA_READ, &addr, d);
    return d[0] == pattern && d[1] == pattern && d[2] == pattern && d[3] == pattern;
}

static void
test_off(void)
{
    uint64_t addr = 0x40;
    uint64_t d[4] = { 1, 2, 3, 4 };

    l2_diag_set_size(0);
    CHECK(!l2_diag_enabled(), "off by default");
    run(DATA_WRITE, &addr, d);
    d[0] = d[1] = d[2] = d[3] = 9;
    run(DATA_READ, &addr, d);
    CHECK(d[0] == 9 && d[1] == 9 && d[2] == 9 && d[3] == 9, "no size: data registers untouched");
    CHECK(addr == 0x40, "no size: address untouched");
    CHECK(logged == 0, "no size: nothing logged");
}

static void
test_sizes(void)
{
    l2_diag_set_size(0x8000);
    CHECK(!l2_diag_enabled(), "32 KiB is below the minimum");
    l2_diag_set_size(0x30000);
    CHECK(!l2_diag_enabled(), "not a power of two is refused");
    l2_diag_set_size(256 * 1024);
    CHECK(l2_diag_enabled(), "256 KiB accepted");
    l2_diag_set_size(0);
    CHECK(!l2_diag_enabled(), "0 turns it off");
}

static void
test_data(void)
{
    l2_diag_set_size(256 * 1024);

    write_line(0x0, 0xaaaaaaaaaaaaaaaaULL);
    CHECK(read_matches(0x0, 0xaaaaaaaaaaaaaaaaULL), "line 0 reads back");
    CHECK(read_matches(0x1f, 0xaaaaaaaaaaaaaaaaULL), "bytes within a 32-byte line share it");

    write_line(0x20, 0x1111111111111111ULL);
    CHECK(read_matches(0x20, 0x1111111111111111ULL), "line 1 holds its own data");
    CHECK(read_matches(0x0, 0xaaaaaaaaaaaaaaaaULL), "line 0 unchanged by line 1");

    /* The four registers hold different values. */
    uint64_t d[4] = { 1, 2, 3, 4 };
    uint64_t addr = 0x100;
    run(DATA_WRITE, &addr, d);
    memset(d, 0, sizeof(d));
    run(DATA_READ, &addr, d);
    CHECK(d[0] == 1 && d[1] == 2 && d[2] == 3 && d[3] == 4, "D0-D3 kept apart");

    CHECK(read_matches(0x5000, 0), "an unwritten line reads zero");
}

/* The BIOS finds the L2 size by writing at 64 KiB << n and reading address 0. */
static void
test_aliasing(void)
{
    l2_diag_set_size(256 * 1024);
    write_line(0x0, 0xaaaaaaaaaaaaaaaaULL);
    write_line(0x10000, 0x5555555555555555ULL);
    CHECK(read_matches(0x0, 0xaaaaaaaaaaaaaaaaULL), "64 KiB does not alias in 256 KiB");
    write_line(0x20000, 0x5555555555555555ULL);
    CHECK(read_matches(0x0, 0xaaaaaaaaaaaaaaaaULL), "128 KiB does not alias in 256 KiB");
    write_line(0x40000, 0x5555555555555555ULL);
    CHECK(read_matches(0x0, 0x5555555555555555ULL), "256 KiB aliases onto line 0");
    CHECK(read_matches(0x40000, 0x5555555555555555ULL), "and reads back at the alias");

    l2_diag_set_size(512 * 1024);
    write_line(0x0, 0xaaaaaaaaaaaaaaaaULL);
    write_line(0x40000, 0x5555555555555555ULL);
    CHECK(read_matches(0x0, 0xaaaaaaaaaaaaaaaaULL), "256 KiB does not alias in 512 KiB");
    write_line(0x80000, 0x5555555555555555ULL);
    CHECK(read_matches(0x0, 0x5555555555555555ULL), "512 KiB aliases in 512 KiB");
}

static void
test_tags(void)
{
    l2_diag_set_size(256 * 1024);

    /* Write tag 0xA5 at set 4, read it back from an address with no tag. */
    uint64_t d[4] = { 0 };
    uint64_t addr = (0xa5ULL << 21) | (4 << 5);
    run(TAG_WRITE, &addr, d);

    addr = 4 << 5;
    run(TAG_READ, &addr, d);
    CHECK(((addr >> 21) & 0xff) == 0xa5, "tag read returns the tag, got %02X", (unsigned) ((addr >> 21) & 0xff));
    CHECK((addr & 0x1fffff) == (4 << 5), "tag read keeps the low address bits");

    addr = 5 << 5;
    run(TAG_READ, &addr, d);
    CHECK(((addr >> 21) & 0xff) == 0, "another set is separate");

    /* Writing a tag does not touch data, and data does not touch tags. */
    write_line(4 << 5, 0x7777777777777777ULL);
    addr = 4 << 5;
    run(TAG_READ, &addr, d);
    CHECK(((addr >> 21) & 0xff) == 0xa5, "a data write leaves the tag");
    CHECK(read_matches(4 << 5, 0x7777777777777777ULL), "a tag write left the data");

    /* A write overwrites the whole byte. */
    addr = (0x01ULL << 21) | (4 << 5);
    run(TAG_WRITE, &addr, d);
    addr = 4 << 5;
    run(TAG_READ, &addr, d);
    CHECK(((addr >> 21) & 0xff) == 0x01, "rewritten tag");

    /* Bits above 28 of the address survive a tag read. */
    addr = (1ULL << 40) | (4 << 5);
    run(TAG_READ, &addr, d);
    CHECK((addr >> 40) == 1, "high address bits kept");
}

static void
test_commands(void)
{
    l2_diag_set_size(256 * 1024);
    write_line(0x0, 0x1234567812345678ULL);

    uint64_t d[4] = { 9, 9, 9, 9 };
    uint64_t addr = 0;
    const int before = logged;
    run(0x1f, &addr, d);
    CHECK(logged == before + 1, "an unknown command is logged");
    CHECK(d[0] == 9 && addr == 0, "and changes nothing");
    CHECK(read_matches(0x0, 0x1234567812345678ULL), "stored data survives it");

    /* Other bits of CTL do not change the command. */
    addr = 0x0;
    memset(d, 0, sizeof(d));
    run(0x40000 | DATA_READ, &addr, d);
    CHECK(d[0] == 0x1234567812345678ULL, "bits above 4 do not select a command");
    run(0x300 | DATA_READ, &addr, d);
    CHECK(d[0] == 0x1234567812345678ULL, "bits 9:8 do not select a command");
}

static void
test_reset(void)
{
    l2_diag_set_size(256 * 1024);
    write_line(0x0, 0xaaaaaaaaaaaaaaaaULL);
    l2_diag_set_size(0);
    l2_diag_set_size(256 * 1024);
    CHECK(read_matches(0x0, 0), "turning it off and on again clears the lines");
    l2_diag_set_size(0);
}

int
main(void)
{
    test_off();
    test_sizes();
    test_data();
    test_aliasing();
    test_tags();
    test_commands();
    test_reset();

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
