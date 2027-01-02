/* Register model for the order 177 audio snapshot. Nothing here is silicon. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <stdint.h>

static uint32_t fake_load(uintptr_t va);
#define Y35A_A55_LOAD32(va) fake_load(va)
#define Y35A_L55_AUDIO_RO_ENABLE 1
#include "y35a_live55_audio_ro_probe_v1.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static uint32_t mem[Y35A_A55_COUNT];
static uint32_t log_pa[64];
static unsigned loads;
static int fail_index = -1;
static char emitted[256];
static unsigned lines;

static int index_of(uint32_t pa)
{
    int i;
    for (i = 0; i < Y35A_A55_COUNT; ++i) {
        if (y35a_a55_addr((uint32_t)i) == pa) return i;
    }
    return -1;
}

static int r32(void *ctx, uint32_t pa, uint32_t *value)
{
    const int i = index_of(pa);
    (void)ctx;
    CHECK(i >= 0); /* nothing outside the table is ever asked for */
    if (loads < 64u) log_pa[loads] = pa;
    ++loads;
    if (i < 0 || i == fail_index) return -1;
    *value = mem[i];
    return 0;
}

static void emit(void *ctx, const char *line)
{
    (void)ctx;
    ++lines;
    snprintf(emitted, sizeof(emitted), "%s", line);
}

static const y35a_a55_ops_t ops = {0, r32, emit};

static void reset(void)
{
    memset(mem, 0, sizeof(mem));
    loads = 0;
    lines = 0;
    fail_index = -1;
    emitted[0] = '\0';
}

static void clocks_on(void)
{
    mem[Y35A_A55_MPORT_CBCR] = 0x00000001u;
    mem[Y35A_A55_SWAY_CBCR] = 0x00000001u;
    mem[Y35A_A55_IXFAB_CBCR] = 0x00000001u;
}

static void fill_sample(void)
{
    mem[Y35A_A55_AUX_CBCR] = 0x80000000u;
    mem[Y35A_A55_AHB_CMD] = 0x80000002u;
    mem[Y35A_A55_AUX_CMD] = 0x80000000u;
    mem[Y35A_A55_AUX_CFG] = 0x00102001u;
    mem[Y35A_A55_AUX_M] = 0xffffff02u;
    mem[Y35A_A55_AUX_N] = 0xe8u;
    mem[Y35A_A55_AUX_D] = 0xe6u;
    mem[Y35A_A55_GPIO112] = 0x001u;
    mem[Y35A_A55_GPIO117] = 0x0c4u;
    mem[Y35A_A55_GPIO118] = 0x2c4u;
    mem[Y35A_A55_GPIO119] = 0x003u;
    mem[Y35A_A55_MUX_MIC] = 0x0002000eu;
    mem[Y35A_A55_MUX_SPKR] = 0x00000002u;
    mem[Y35A_A55_I2SCTL3] = 0x4400u;
    mem[Y35A_A55_RDMA0_CTL] = 0x084eu;
    mem[Y35A_A55_RDMA0_BASE] = 0x9abc0000u;
}

static int lpass_loads(void)
{
    unsigned i;
    int n = 0;
    for (i = 0; i < loads && i < 64u; ++i) n += (log_pa[i] >> 20) == 0x077u;
    return n;
}

/* ---- parser -------------------------------------------------------------- */
static unsigned parse_value = 1;
static unsigned parse_ok = 1;
static unsigned int parse_cb(const char *name, void *value, int max_value)
{
    CHECK(strcmp(name, "y35a_a55") == 0);
    CHECK(max_value == 4);
    if (!parse_ok) return 0;
    *(uint32_t *)value = parse_value;
    return 1;
}

static uint32_t mask_of(const char *line)
{
    char buf[256];
    memset(buf, 0, sizeof(buf));
    strncpy(buf, line, sizeof(buf) - 1);
    return y35a_a55_mask(buf, sizeof(buf));
}

static void test_parser(void)
{
    static const char *const closed[] = {
        "", "serial=3", "y35a_a55=0", "y35a_a55=2", "y35a_a55=3", "y35a_a55=01",
        "y35a_a55=0x1", "y35a_a55=", "y35a_a55", "y35a_a55=1x", "y35a_a55=-1",
        "y35a_a55=+1", "y35a_a55=1 y35a_a55=1", "y35a_a55=1 y35a_a55=0",
        "y35a_a55 y35a_a55=1", "y35a_a555=1", "xy35a_a55=1", "-y35a_a55=1",
        "y35a_a55=4", "y35a_a55=5", "y35a_a55=999", "y35a_a55=1001",
        "y35a_a55=4294967297", "y35a_g=1", "y35a_l53=975"};
    size_t i;
    char full[32];

    for (i = 0; i < sizeof(closed) / sizeof(closed[0]); ++i) {
        if (mask_of(closed[i]) != 0u) {
            printf("FAIL accepted: %s\n", closed[i]);
            ++failures;
        }
    }
    CHECK(mask_of("y35a_a55=1") == 1u);
    CHECK(mask_of("serial=3 y35a_l53=975 y35a_a55=1") == 1u);
    CHECK(mask_of("y35a_a55=1\ty35a_wdt_pet=240 ") == 1u);
    /* No terminator inside the buffer: not a boot line. */
    memcpy(full, "y35a_a55=1", 10);
    CHECK(y35a_a55_mask(full, 10) == 0u);
    CHECK(y35a_a55_mask(NULL, 256) == 0u);

    parse_value = 1;
    parse_ok = 1;
    CHECK(y35a_a55_mask_agreed("y35a_a55=1", 11, parse_cb) == 1u);
    CHECK(y35a_a55_mask_agreed("y35a_a55=1", 11, NULL) == 0u);
    parse_value = 3;
    CHECK(y35a_a55_mask_agreed("y35a_a55=1", 11, parse_cb) == 0u);
    parse_value = 1;
    parse_ok = 0;
    CHECK(y35a_a55_mask_agreed("y35a_a55=1", 11, parse_cb) == 0u);
}

/* ---- gates --------------------------------------------------------------- */
static void test_mask_zero_and_reserved(void)
{
    uint32_t mask;
    for (mask = 0; mask <= 0xffu; ++mask) {
        reset();
        clocks_on();
        y35a_a55_run(&ops, mask);
        if (mask == 1u) {
            CHECK(loads == Y35A_A55_COUNT && lines == 1u);
        } else {
            CHECK(loads == 0u && lines == 0u);
        }
    }
}

static void test_clock_gate(void)
{
    static const uint32_t branch[3] = {
        Y35A_A55_MPORT_CBCR, Y35A_A55_SWAY_CBCR, Y35A_A55_IXFAB_CBCR};
    static const uint32_t bad[5] = {0x00000000u, 0x80000000u, 0x80000001u, 0x00000002u,
                                    0xffffffffu};
    unsigned b, v;

    for (b = 0; b < 3u; ++b) {
        for (v = 0; v < 5u; ++v) {
            reset();
            clocks_on();
            mem[branch[b]] = bad[v];
            y35a_a55_run(&ops, 1u);
            CHECK(lpass_loads() == 0);
            CHECK(loads == Y35A_A55_LPASS_FIRST && lines == 1u);
            CHECK(strstr(emitted, "s=1 ") != NULL && strstr(emitted, " lp=gated") != NULL);
        }
    }
    /* The AUX bit clock does not gate register access. */
    reset();
    clocks_on();
    mem[Y35A_A55_AUX_CBCR] = 0x80000000u;
    y35a_a55_run(&ops, 1u);
    CHECK(lpass_loads() == 5 && strstr(emitted, "s=0 ") != NULL);
}

static void test_order_and_failures(void)
{
    unsigned i;

    reset();
    clocks_on();
    y35a_a55_run(&ops, 1u);
    CHECK(loads == Y35A_A55_COUNT);
    for (i = 0; i < Y35A_A55_COUNT; ++i) CHECK(log_pa[i] == y35a_a55_addr(i));

    for (i = 0; i < Y35A_A55_COUNT; ++i) {
        reset();
        clocks_on();
        fail_index = (int)i;
        y35a_a55_run(&ops, 1u);
        CHECK(lines == 1u && strstr(emitted, "s=2 ") != NULL);
        CHECK(strstr(emitted, "-") != NULL);
        /* A failed GCC or TLMM load closes the LPASS block entirely. */
        if (i < Y35A_A55_LPASS_FIRST) CHECK(lpass_loads() == 0);
        else CHECK(loads == i + 1u);
    }
}

static void test_lines(void)
{
    unsigned i;

    reset();
    clocks_on();
    fill_sample();
    y35a_a55_run(&ops, 1u);
    CHECK(strcmp(emitted,
                 "Y35A-AUD55: s=0 cb=01010180 hc=802 ax=800/102001/02e8e6 "
                 "io=001,0c4,2c4,003 mx=0002000e,00000002 i=4400 d=084e,9abc0000") == 0);

    reset();
    fill_sample();
    mem[Y35A_A55_MPORT_CBCR] = 0x80000000u;
    mem[Y35A_A55_SWAY_CBCR] = 0x80000000u;
    mem[Y35A_A55_IXFAB_CBCR] = 0x80000000u;
    y35a_a55_run(&ops, 1u);
    CHECK(strcmp(emitted,
                 "Y35A-AUD55: s=1 cb=80808080 hc=802 ax=800/102001/02e8e6 "
                 "io=001,0c4,2c4,003 lp=gated") == 0);

    /* Widest values: every field still fits in the 120 character emit limit. */
    reset();
    for (i = 0; i < Y35A_A55_COUNT; ++i) mem[i] = 0xffffffffu;
    mem[Y35A_A55_MPORT_CBCR] = 0x7fffffffu;
    mem[Y35A_A55_SWAY_CBCR] = 0x7fffffffu;
    mem[Y35A_A55_IXFAB_CBCR] = 0x7fffffffu;
    y35a_a55_run(&ops, 1u);
    CHECK(strlen(emitted) <= 120u);
    CHECK(strstr(emitted, " d=ffff,ffffffff") != NULL);
    printf("widest line %zu chars\n", strlen(emitted));
    for (i = 0; emitted[i] != '\0'; ++i) CHECK(emitted[i] >= 0x20 && emitted[i] <= 0x7e);
}

static void test_table(void)
{
    /* Written out a second time, by register name, so a slipped digit in the
     * header does not pass on being merely inside the right block. */
    static const uint32_t expected[] = {
        0x0181c000u, /* GCC_ULTAUDIO_PCNOC_MPORT_CBCR */
        0x0181c004u, /* GCC_ULTAUDIO_PCNOC_SWAY_CBCR */
        0x0181c028u, /* GCC_ULTAUDIO_AHBFABRIC_IXFABRIC_CBCR */
        0x0181c098u, /* GCC_ULTAUDIO_LPAIF_AUX_I2S_CBCR */
        0x0181c010u, /* GCC_ULTAUDIO_AHBFABRIC_CMD_RCGR */
        0x0181c084u, /* GCC_ULTAUDIO_LPAIF_AUX_I2S_CMD_RCGR */
        0x0181c088u, /* ... CFG_RCGR */
        0x0181c08cu, /* ... M */
        0x0181c090u, /* ... N */
        0x0181c094u, /* ... D */
        0x01070000u, 0x01075000u, 0x01076000u, 0x01077000u, /* TLMM 112,117..119 */
        0x07702000u, /* mic-iomux */
        0x07702004u, /* spkr-iomux */
        0x0770c000u, /* LPAIF 0x07708000 + I2SCTL port 3 at 0x4000 */
        0x07710400u, /* LPAIF RDMA0 CTL at 0x8400 */
        0x07710404u  /* LPAIF RDMA0 BASE */
    };
    unsigned i, j;

    CHECK(sizeof(expected) / sizeof(expected[0]) == Y35A_A55_COUNT);
    for (i = 0; i < Y35A_A55_COUNT; ++i) CHECK(y35a_a55_addr(i) == expected[i]);

    for (i = 0; i < Y35A_A55_COUNT; ++i) {
        const uint32_t pa = y35a_a55_addr(i);
        const int gcc = pa >= 0x0181c000u && pa < 0x0181c100u;
        const int tlmm = pa == 0x01070000u || pa == 0x01075000u || pa == 0x01076000u ||
                         pa == 0x01077000u;
        const int mux = pa == 0x07702000u || pa == 0x07702004u;
        const int lpaif = pa >= 0x07708000u && pa < 0x07718000u;

        CHECK((pa & 3u) == 0u);
        CHECK(gcc + tlmm + mux + lpaif == 1);
        CHECK((i >= Y35A_A55_LPASS_FIRST) == (mux || lpaif));
        for (j = 0; j < i; ++j) CHECK(y35a_a55_addr(j) != pa);
    }
    CHECK(y35a_a55_addr(Y35A_A55_COUNT) == 0u);
}

/* ---- MMIO adapter -------------------------------------------------------- */
static uint32_t page_pa[16];
static unsigned maps;
static int map_fail;

static uintptr_t fake_map(uint32_t phys, uint32_t size)
{
    CHECK(size == 0x1000u && (phys & 0xfffu) == 0u);
    if (map_fail) return 0u;
    page_pa[maps] = phys;
    return (uintptr_t)(++maps) << 12;
}

static uint32_t fake_load(uintptr_t va)
{
    const uint32_t pa = page_pa[(va >> 12) - 1u] + (uint32_t)(va & 0xfffu);
    const int i = index_of(pa);
    CHECK(i >= 0);
    return i < 0 ? 0u : mem[i];
}

static void test_adapter(void)
{
    y35a_a55_mmio_t m;
    y35a_a55_ops_t o = {&m, y35a_a55_mmio_read32, emit};
    uint32_t v = 0;

    memset(&m, 0, sizeof(m));
    m.map = fake_map;
    reset();
    clocks_on();
    fill_sample();
    y35a_a55_run(&o, 1u);
    CHECK(maps == Y35A_A55_PAGES && lines == 1u && strstr(emitted, "s=0 ") != NULL);
    CHECK(y35a_a55_mmio_read32(&m, 0x0181c002u, &v) == -1);
    CHECK(y35a_a55_mmio_read32(&m, 0x0200f000u, &v) == -1); /* page budget spent */

    memset(&m, 0, sizeof(m));
    m.map = fake_map;
    map_fail = 1;
    reset();
    y35a_a55_run(&o, 1u);
    CHECK(strstr(emitted, "s=2 cb=-------- hc=--- ") != NULL);
    map_fail = 0;
}

int main(void)
{
    test_parser();
    test_mask_zero_and_reserved();
    test_clock_gate();
    test_order_and_failures();
    test_lines();
    test_table();
    test_adapter();
    printf("order177 audio host failures=%d\n", failures);
    return failures != 0;
}
