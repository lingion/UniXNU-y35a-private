/* Host register model for order 178. Nothing here is silicon evidence.
 * Addresses and writable bits are spelled out again on purpose: the test must
 * not take its lists from the header under test. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned int raw_loads;
static unsigned int raw_stores;
static unsigned int load32_model(unsigned long va);
static void store32_model(unsigned long va, unsigned int value);
#define Y35A_G56_LOAD32(va) load32_model((unsigned long)(va))
#define Y35A_G56_STORE32(va, v) store32_model((unsigned long)(va), (v))
#define Y35A_G56_GPU_ID_ENABLE 1
#include "y35a_live56_gpu_id_v1.h"

enum { CMD, CFG, BCR, GDSC, GFX3D, GMEM, AHB, HWVER, STATUS, REGS };

static const uint32_t addr[REGS] = {
    0x01859000u, 0x01859004u, 0x01859018u, 0x0185901cu, 0x01859020u,
    0x01859024u, 0x01859028u, 0x01c00000u, 0x01c000c0u};
/* bit a write may change, 0 for read-only registers */
static const uint32_t writable[REGS] = {2u, 0u, 0u, 1u, 1u, 1u, 1u, 0u, 0u};

#define MAX_LINES 6u
#define MAX_WRITES 16u

static struct {
    uint32_t value[REGS];
    unsigned int reads[REGS];
    unsigned int writes;
    int write_log[MAX_WRITES];
    int read_fail;
    int write_fail;
    int gdsc_never_on;
    int gdsc_never_off;
    int clock_stuck; /* register index of a branch that never starts */
    unsigned int gdsc_latency;
    unsigned int gdsc_wait;
    unsigned int us;
    unsigned int lines;
    char line[MAX_LINES][200];
} m;

static int index_of(uint32_t pa)
{
    int i;
    for (i = 0; i < REGS; ++i) {
        if (addr[i] == pa) return i;
    }
    return -1;
}

static int powered(void)
{
    return (m.value[GDSC] & 0x80000000u) != 0u && (m.value[GDSC] & 1u) == 0u;
}

static int running(int i)
{
    return (m.value[i] & 0x80000000u) == 0u && (m.value[i] & 1u) != 0u;
}

static int model_read32(void *ctx, uint32_t pa, uint32_t *value)
{
    const int i = index_of(pa);

    (void)ctx;
    assert(i >= 0); /* nothing outside the list is ever requested */
    if (i == HWVER || i == STATUS) {
        /* an unpowered or unclocked GPU load would hang the bus */
        assert(powered() && running(GFX3D) && running(GMEM) && running(AHB));
    }
    ++m.reads[i];
    if (i == m.read_fail) return -1;
    *value = m.value[i];
    return 0;
}

static int model_write32(void *ctx, uint32_t pa, uint32_t value)
{
    const int i = index_of(pa);

    (void)ctx;
    assert(i >= 0 && writable[i] != 0u);
    assert(((value ^ m.value[i]) & ~writable[i]) == 0u);
    if (i == CMD) assert((value & 1u) == 0u);
    assert(m.writes < MAX_WRITES);
    m.write_log[m.writes++] = i;
    if (i == m.write_fail) return -1;
    m.value[i] = value;
    if (i == CMD) {
        m.value[CMD] = (value & 2u) != 0u ? (value & ~0x80000000u) : (value | 0x80000000u);
    } else if (i == GDSC) {
        if ((value & 1u) == 0u) {
            m.value[GDSC] &= ~0x80000000u;
            m.gdsc_wait = m.gdsc_latency;
            if (m.gdsc_wait == 0u && !m.gdsc_never_on) m.value[GDSC] |= 0x80000000u;
        } else if (!m.gdsc_never_off) {
            m.value[GDSC] &= ~0x80000000u;
        }
    } else if ((value & 1u) != 0u && powered() && i != m.clock_stuck) {
        m.value[i] &= ~0x80000000u;
    } else {
        m.value[i] |= 0x80000000u;
    }
    return 0;
}

static void model_delay(void *ctx, uint32_t us)
{
    (void)ctx;
    assert(us == 1u);
    ++m.us;
    assert(m.us < 20000u); /* every wait is bounded */
    if (m.gdsc_wait != 0u && --m.gdsc_wait == 0u && !m.gdsc_never_on &&
        (m.value[GDSC] & 1u) == 0u) {
        m.value[GDSC] |= 0x80000000u;
    }
}

static void model_emit(void *ctx, const char *line)
{
    size_t k;
    const size_t n = strlen(line);

    (void)ctx;
    assert(m.lines < MAX_LINES);
    assert(n > 0u && n <= 120u);
    for (k = 0u; k < n; ++k) assert(line[k] >= 0x20 && line[k] <= 0x7e);
    assert(strncmp(line, "Y35A-GPU56: ", 12u) == 0);
    strcpy(m.line[m.lines++], line);
}

static const y35a_g56_ops_t ops = {NULL, model_read32, model_write32, model_delay,
                                   model_emit};

/* The state live55 saw: GDSCR 0x00222001, everything else off. */
static void cold(void)
{
    memset(&m, 0, sizeof(m));
    m.read_fail = -1;
    m.write_fail = -1;
    m.clock_stuck = -1;
    m.value[CMD] = 0x80000000u;
    m.value[GDSC] = 0x00222001u;
    m.value[GFX3D] = 0x80000000u;
    m.value[GMEM] = 0x80000000u;
    m.value[AHB] = 0x80000000u;
    m.value[HWVER] = 0xa3060001u;
    m.value[STATUS] = 0x00000040u;
}

static void assert_cold_again(void)
{
    assert(m.value[CMD] == 0x80000000u);
    assert(m.value[GDSC] == 0x00222001u);
    assert(m.value[GFX3D] == 0x80000000u);
    assert(m.value[GMEM] == 0x80000000u);
    assert(m.value[AHB] == 0x80000000u);
}

static void assert_writes(const int *want, unsigned int n)
{
    unsigned int i;

    assert(m.writes == n);
    for (i = 0u; i < n; ++i) assert(m.write_log[i] == want[i]);
}

static const char *result_line(void)
{
    unsigned int i;
    const char *found = NULL;

    for (i = 0u; i < m.lines; ++i) {
        if (strncmp(m.line[i], "Y35A-GPU56: rc=", 15u) == 0) {
            assert(found == NULL); /* exactly one result line */
            found = m.line[i];
        }
    }
    assert(found != NULL);
    return found;
}

static int parse_value;
static int parse_result;
static int fake_parse(const char *name, void *value, int max_value)
{
    assert(strcmp(name, "y35a_g56") == 0 && max_value == 4);
    *(uint32_t *)value = (uint32_t)parse_value;
    return parse_result;
}

static void test_boot_token(void)
{
    static const char *const bad[] = {
        "", "y35a_g=177", "y35a_g=1", "y35a_g56", "y35a_g56=", "y35a_g56=0",
        "y35a_g56=2", "y35a_g56=4", "y35a_g56=5", "y35a_g56=01", "y35a_g56=11",
        "y35a_g56=0x1", "y35a_g56=-1", "y35a_g56=1 y35a_g56=1",
        "y35a_g56=1 y35a_g56", "y35a_g561=1", "y35a_g5=1", "xy35a_g56=1"};
    size_t k;

    for (k = 0u; k < sizeof(bad) / sizeof(bad[0]); ++k) {
        assert(y35a_g56_mode(bad[k], strlen(bad[k]) + 1u) == 0u);
    }
    assert(y35a_g56_mode("y35a_g=177 y35a_g56=1 y35a_ms=1", 32u) == 1u);
    assert(y35a_g56_mode("y35a_g56=3", 11u) == 3u);
    assert(y35a_g56_mode("y35a_g56=1", 10u) == 0u); /* unterminated */
    assert(y35a_g56_mode(NULL, 8u) == 0u);

    parse_value = 1;
    parse_result = 1;
    assert(y35a_g56_mode_agreed("y35a_g56=1", 11u, fake_parse) == 1u);
    assert(y35a_g56_mode_agreed("y35a_g56=3", 11u, fake_parse) == 0u);
    parse_result = 0;
    assert(y35a_g56_mode_agreed("y35a_g56=1", 11u, fake_parse) == 0u);
    assert(y35a_g56_mode_agreed("y35a_g56=1", 11u, NULL) == 0u);
}

static void test_closed_modes(void)
{
    static const uint32_t closed[] = {0u, 2u, 4u, 5u, 15u, 0xffffffffu};
    size_t k;
    int i;

    for (k = 0u; k < sizeof(closed) / sizeof(closed[0]); ++k) {
        cold();
        y35a_g56_run(&ops, closed[k]);
        for (i = 0; i < REGS; ++i) assert(m.reads[i] == 0u);
        assert(m.writes == 0u && m.lines == 0u);
    }
    y35a_g56_run(NULL, 1u);
}

static void test_read_and_restore(void)
{
    static const int order[] = {CMD, GDSC, AHB, GMEM, GFX3D,  /* up */
                                GFX3D, GMEM, AHB, GDSC, CMD}; /* down */

    cold();
    y35a_g56_run(&ops, 1u);
    assert(m.lines == 4u);
    assert(strcmp(m.line[0],
                  "Y35A-GPU56: pre mode=1 bcr=00000000 gdsc=00222001 "
                  "cbcr=80000000/80000000/80000000 rcg=80000000/00000000") == 0);
    assert(strcmp(m.line[1],
                  "Y35A-GPU56: on gdsc=80222000 cbcr=00000001/00000001/00000001 load=rbbm") == 0);
    assert(strcmp(m.line[2],
                  "Y35A-GPU56: rc=0 mode=1 gdsc=80222000 cbcr=00000001/00000001/00000001 "
                  "hwver=a3060001 status=00000040") == 0);
    assert(strcmp(m.line[3],
                  "Y35A-GPU56: back=ok gdsc=00222001 cbcr=80000000/80000000/80000000 "
                  "cmd=80000000") == 0);
    assert(m.reads[HWVER] == 1u && m.reads[STATUS] == 1u);
    assert_writes(order, 10u);
    assert_cold_again();
}

static void test_keep_on(void)
{
    static const int order[] = {CMD, GDSC, AHB, GMEM, GFX3D};

    cold();
    y35a_g56_run(&ops, 3u);
    assert(m.lines == 4u);
    assert(strstr(result_line(), "rc=0 mode=3 ") != NULL);
    assert(strcmp(m.line[3], "Y35A-GPU56: back=kept") == 0);
    assert_writes(order, 5u);
    assert(powered() && running(GFX3D) && running(GMEM) && running(AHB));
    assert((m.value[CMD] & 2u) != 0u);
}

static void test_already_on_is_left_alone(void)
{
    cold();
    m.value[CMD] = 2u;
    m.value[GDSC] = 0x80222000u;
    m.value[GFX3D] = m.value[GMEM] = m.value[AHB] = 1u;
    y35a_g56_run(&ops, 1u);
    assert(m.writes == 0u);
    assert(strstr(result_line(), "rc=0 ") != NULL);
    assert(strstr(m.line[m.lines - 1u], "back=ok gdsc=80222000") != NULL);
    assert(powered() && running(GFX3D));
}

static void test_gdsc_budget(void)
{
    static const uint32_t modes[] = {1u, 3u};
    size_t k;

    cold();
    m.gdsc_latency = 1500u; /* the mainline timeout still succeeds */
    y35a_g56_run(&ops, 1u);
    assert(strstr(result_line(), "rc=0 ") != NULL);
    assert_cold_again();

    for (k = 0u; k < 2u; ++k) {
        cold();
        m.gdsc_never_on = 1;
        y35a_g56_run(&ops, modes[k]);
        assert(strstr(result_line(), "rc=-5803 ") != NULL);
        assert(strstr(result_line(), "hwver=-- status=--") != NULL);
        assert(m.reads[HWVER] == 0u && m.reads[STATUS] == 0u);
        assert(m.writes == 4u); /* root on, uncollapse, collapse, root off */
        assert(strstr(m.line[m.lines - 1u], "back=ok") != NULL);
        assert_cold_again();
    }
}

static void test_each_stuck_clock(void)
{
    static const int clocks[] = {GFX3D, GMEM, AHB};
    static const uint32_t modes[] = {1u, 3u};
    size_t c;
    size_t k;

    for (c = 0u; c < 3u; ++c) {
        for (k = 0u; k < 2u; ++k) {
            cold();
            m.clock_stuck = clocks[c];
            y35a_g56_run(&ops, modes[k]);
            assert(strstr(result_line(), "rc=-5804 ") != NULL);
            assert(m.reads[HWVER] == 0u && m.reads[STATUS] == 0u);
            assert(strstr(m.line[m.lines - 1u], "back=ok") != NULL);
            assert_cold_again();
        }
    }
}

static void test_refusals_write_nothing(void)
{
    static const uint32_t hw_mode[] = {0x00222003u, 0x00222005u};
    size_t k;

    cold();
    m.value[BCR] = 1u;
    y35a_g56_run(&ops, 3u);
    assert(strstr(result_line(), "rc=-5801 ") != NULL);
    assert(m.writes == 0u && m.lines == 2u);

    for (k = 0u; k < 2u; ++k) {
        cold();
        m.value[GDSC] = hw_mode[k];
        y35a_g56_run(&ops, 1u);
        assert(strstr(result_line(), "rc=-5802 ") != NULL);
        assert(m.writes == 0u && m.lines == 2u);
    }
}

static void test_failed_loads(void)
{
    static const int before_write[] = {BCR, GDSC, GFX3D, GMEM, AHB, CMD, CFG};
    size_t k;

    for (k = 0u; k < sizeof(before_write) / sizeof(before_write[0]); ++k) {
        cold();
        m.read_fail = before_write[k];
        y35a_g56_run(&ops, 1u);
        assert(strstr(result_line(), "rc=-5805 ") != NULL);
        assert(m.writes == 0u && m.lines == 1u);
    }
    cold();
    m.read_fail = HWVER;
    y35a_g56_run(&ops, 3u);
    assert(strstr(result_line(), "rc=-5805 ") != NULL);
    assert(m.reads[STATUS] == 0u);
    assert_cold_again();

    cold();
    m.read_fail = STATUS;
    y35a_g56_run(&ops, 1u);
    assert(strstr(result_line(), "hwver=a3060001 status=--") != NULL);
    assert_cold_again();
}

static void test_failed_stores(void)
{
    static const int stores[] = {CMD, GDSC, AHB, GMEM, GFX3D};
    size_t k;

    for (k = 0u; k < 5u; ++k) {
        cold();
        m.write_fail = stores[k];
        y35a_g56_run(&ops, 3u);
        assert(strstr(result_line(), "rc=-5806 ") != NULL);
        assert(m.reads[HWVER] == 0u);
        assert_cold_again();
    }
}

static void test_restore_failure_is_reported(void)
{
    cold();
    m.gdsc_never_off = 1;
    y35a_g56_run(&ops, 1u);
    assert(strstr(result_line(), "rc=0 ") != NULL);
    assert(strstr(m.line[m.lines - 1u], "back=bad") != NULL);
}

static void test_widest_lines(void)
{
    int i;

    cold();
    m.value[CFG] = 0xffffffffu;
    m.value[CMD] = 0xfffffffcu;
    m.value[GDSC] = 0xfffffff9u;
    m.value[HWVER] = m.value[STATUS] = 0xffffffffu;
    for (i = GFX3D; i <= AHB; ++i) m.value[i] = 0xfffffffeu;
    y35a_g56_run(&ops, 1u); /* model_emit asserts the 120 character limit */
    assert(m.lines == 4u);

    cold();
    m.value[GDSC] = 0xfffffff9u;
    m.gdsc_never_on = 1;
    y35a_g56_run(&ops, 3u);
    assert(m.lines == 3u);
}

static void test_update_refuses_other_bits(void)
{
    cold();
    assert(y35a_g56_update(&ops, addr[GDSC], 2u, 0u) != 0);
    assert(y35a_g56_update(&ops, addr[GFX3D], 0u, 0x80000000u) != 0);
    assert(y35a_g56_update(&ops, addr[CMD], 1u, 0u) != 0);
    assert(y35a_g56_update(&ops, addr[BCR], 1u, 0u) != 0);
    assert(y35a_g56_update(&ops, addr[CFG], 1u, 0u) != 0);
    assert(y35a_g56_update(&ops, addr[HWVER], 1u, 0u) != 0);
    assert(y35a_g56_update(&ops, addr[GDSC], 0u, 0u) != 0);
    assert(m.writes == 0u);
}

/* ---- MMIO adapter: two pages, refused addresses never mapped ------------- */
static uint32_t mapped_pa[8];
static unsigned int maps;
static uint32_t stored_pa;
static uint32_t stored_value;

static uintptr_t fake_map(uint32_t phys, uint32_t size)
{
    assert(size == 0x1000u && (phys & 0xfffu) == 0u && maps < 8u);
    mapped_pa[maps] = phys;
    ++maps;
    return (uintptr_t)maps << 20;
}

static unsigned int load32_model(unsigned long va)
{
    ++raw_loads;
    return mapped_pa[(va >> 20) - 1u] + (unsigned int)(va & 0xfffu);
}

static void store32_model(unsigned long va, unsigned int value)
{
    ++raw_stores;
    stored_pa = mapped_pa[(va >> 20) - 1u] + (uint32_t)(va & 0xfffu);
    stored_value = value;
}

static void test_mmio_adapter(void)
{
    y35a_g56_mmio_t mmio;
    uint32_t value = 0u;
    int i;

    memset(&mmio, 0, sizeof(mmio));
    mmio.map = fake_map;
    assert(y35a_g56_mmio_read32(&mmio, 0x01859010u, &value) != 0);
    assert(y35a_g56_mmio_read32(&mmio, 0x01c00060u, &value) != 0);
    assert(y35a_g56_mmio_write32(&mmio, addr[HWVER], 1u) != 0);
    assert(maps == 0u && raw_loads == 0u && raw_stores == 0u);
    for (i = 0; i < REGS; ++i) {
        assert(y35a_g56_mmio_read32(&mmio, addr[i], &value) == 0 && value == addr[i]);
    }
    assert(maps == 2u && raw_loads == REGS);
    for (i = 0; i < REGS; ++i) {
        const int rc = y35a_g56_mmio_write32(&mmio, addr[i], (uint32_t)i);

        if (writable[i] != 0u) {
            assert(rc == 0 && stored_pa == addr[i] && stored_value == (uint32_t)i);
        } else {
            assert(rc != 0);
        }
    }
    assert(raw_stores == 5u && maps == 2u);
}

int main(void)
{
    test_boot_token();
    test_closed_modes();
    test_read_and_restore();
    test_keep_on();
    test_already_on_is_left_alone();
    test_gdsc_budget();
    test_each_stuck_clock();
    test_refusals_write_nothing();
    test_failed_loads();
    test_failed_stores();
    test_restore_failure_is_reported();
    test_widest_lines();
    test_update_refuses_other_bits();
    test_mmio_adapter();
    puts("G56_HOST_OK");
    return 0;
}
