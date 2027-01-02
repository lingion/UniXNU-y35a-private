/* Host register model for order 177. Nothing here is silicon evidence.
 * Addresses are spelled out again on purpose: the test must not take its
 * allow list from the header under test. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned int loads;
static unsigned int load32_model(unsigned long va);
#define Y35A_L55_LOAD32(va) load32_model((unsigned long)(va))
#define Y35A_L55_HW_PROBES_ENABLE 1
#include "y35a_live55_hw_probes_v1.h"

enum {
    SD_APPS, SD_AHB, CCI_CLK, CCI_AHB, CAM_TOP, CAM_AHB, CCI_HW,
    GDSC, GFX3D, GMEM, OXILI_AHB, RBBM, SD_CAPS, SD_PS, GPIO38, REGS
};

static const uint32_t addr[REGS] = {
    0x01843018u, 0x0184301cu, 0x01851018u, 0x0185101cu, 0x01856004u,
    0x0185a014u, 0x01b0c000u, 0x0185901cu, 0x01859020u, 0x01859024u,
    0x01859028u, 0x01c000c0u, 0x07864940u, 0x07864924u, 0x01026004u};

static struct {
    uint32_t value[REGS];
    unsigned int count[REGS];
    int fail; /* register index whose load fails, -1 for none */
    unsigned int reads;
    unsigned int lines;
    char line[4][200];
} m;

static int index_of(uint32_t pa)
{
    int i;
    for (i = 0; i < REGS; ++i) {
        if (addr[i] == pa) return i;
    }
    return -1;
}

static int model_read32(void *ctx, uint32_t pa, uint32_t *value)
{
    const int i = index_of(pa);

    (void)ctx;
    assert(i >= 0); /* nothing outside the list is ever requested */
    ++m.reads;
    ++m.count[i];
    if (i == m.fail) return -1;
    *value = m.value[i];
    return 0;
}

static void model_emit(void *ctx, const char *line)
{
    size_t k;
    const size_t n = strlen(line);

    (void)ctx;
    assert(m.lines < 4u);
    assert(n > 0u && n <= 120u);
    for (k = 0u; k < n; ++k) assert(line[k] >= 0x20 && line[k] <= 0x7e);
    strcpy(m.line[m.lines++], line);
}

static const y35a_l55_ops_t ops = {NULL, model_read32, model_emit};

static void all_on(void)
{
    static const int clocks[] = {SD_APPS, SD_AHB, CCI_CLK, CCI_AHB, CAM_TOP,
                                 CAM_AHB, GFX3D, GMEM, OXILI_AHB};
    size_t k;

    memset(&m, 0, sizeof(m));
    m.fail = -1;
    for (k = 0u; k < sizeof(clocks) / sizeof(clocks[0]); ++k) m.value[clocks[k]] = 1u;
    m.value[GDSC] = 0x80000000u;
    m.value[CCI_HW] = 0x10060000u;
    m.value[RBBM] = 0x00000040u;
    m.value[SD_CAPS] = 0x322dc8b2u;
    m.value[SD_PS] = 0x01f80000u;
    m.value[GPIO38] = 1u;
}

static void all_off(void)
{
    static const int clocks[] = {SD_APPS, SD_AHB, CCI_CLK, CCI_AHB, CAM_TOP,
                                 CAM_AHB, GFX3D, GMEM, OXILI_AHB};
    size_t k;

    all_on();
    for (k = 0u; k < sizeof(clocks) / sizeof(clocks[0]); ++k) {
        m.value[clocks[k]] = 0x80000000u;
    }
    m.value[GDSC] = 0x00000001u;
}

static void no_gated_load(void)
{
    assert(m.count[CCI_HW] == 0u);
    assert(m.count[SD_CAPS] == 0u && m.count[SD_PS] == 0u);
    assert(m.count[RBBM] == 0u);
}

static int parse_value;
static int parse_result;
static int fake_parse(const char *name, void *value, int max_value)
{
    assert(strcmp(name, "y35a_l55") == 0 && max_value == 4);
    *(uint32_t *)value = (uint32_t)parse_value;
    return parse_result;
}

static void test_boot_token(void)
{
    static const char *const bad[] = {
        "", "y35a_l53=15", "y35a_l55", "y35a_l55=", "y35a_l55=0", "y35a_l55=16",
        "y35a_l55=015", "y35a_l55=1x", "y35a_l55=-1", "y35a_l55=100",
        "y35a_l55=3 y35a_l55=3", "y35a_l55=3 y35a_l55", "y35a_l55x=3",
        "xy35a_l55=3"};
    char buf[64];
    size_t k;
    int v;

    for (k = 0u; k < sizeof(bad) / sizeof(bad[0]); ++k) {
        assert(y35a_l55_mask(bad[k], strlen(bad[k]) + 1u) == 0u);
    }
    for (v = 1; v <= 15; ++v) {
        snprintf(buf, sizeof(buf), "serial=3 y35a_l55=%d cpus=4", v);
        assert(y35a_l55_mask(buf, strlen(buf) + 1u) == (uint32_t)v);
    }
    /* no terminator inside the window closes everything */
    assert(y35a_l55_mask("y35a_l55=3", 10u) == 0u);
    assert(y35a_l55_mask(NULL, 8u) == 0u);

    parse_value = 5;
    parse_result = 1;
    assert(y35a_l55_mask_agreed("y35a_l55=5", 11u, fake_parse) == 5u);
    assert(y35a_l55_mask_agreed("y35a_l55=6", 11u, fake_parse) == 0u);
    parse_result = 0;
    assert(y35a_l55_mask_agreed("y35a_l55=5", 11u, fake_parse) == 0u);
    assert(y35a_l55_mask_agreed("y35a_l55=5", 11u, NULL) == 0u);
}

static void test_closed_masks(void)
{
    all_on();
    y35a_l55_run(&ops, 0u);
    y35a_l55_run(&ops, 16u);
    y35a_l55_run(&ops, 0xffffffffu);
    y35a_l55_run(NULL, 15u);
    assert(m.reads == 0u && m.lines == 0u);
}

static void test_everything_on(void)
{
    all_on();
    y35a_l55_run(&ops, 15u);
    assert(m.lines == 3u);
    assert(strcmp(m.line[0],
                  "Y35A-CCI0: rc=-5423 reads=0 id=none top=00000001 cciahb=00000001 "
                  "cci=00000001 camahb=00000001 hw=10060000") == 0);
    assert(strcmp(m.line[1],
                  "Y35A-SDCC2: rc=0 ahb=00000001 apps=00000001 caps=322dc8b2 "
                  "ps=01f80000 gpio38=0 lvl=1") == 0);
    assert(strcmp(m.line[2],
                  "Y35A-GPU: rc=0 gdsc=80000000 core=00000001 mem=00000001 "
                  "iface=00000001 rbbm=00000040 dtid=03000600") == 0);
    assert(m.reads == REGS);
}

static void test_everything_off(void)
{
    all_off();
    y35a_l55_run(&ops, 15u);
    no_gated_load();
    assert(m.count[GFX3D] == 0u && m.count[GMEM] == 0u && m.count[OXILI_AHB] == 0u);
    assert(m.lines == 3u);
    assert(strstr(m.line[0], "hw=--") != NULL);
    assert(strstr(m.line[1], "rc=-5730") != NULL);
    assert(strstr(m.line[1], "caps=-- ps=--") != NULL);
    assert(strstr(m.line[2], "rc=-14504") != NULL);
    assert(strstr(m.line[2], "core=-- mem=-- iface=-- rbbm=--") != NULL);
}

static void test_each_missing_condition(void)
{
    static const int cci[] = {CCI_CLK, CCI_AHB, CAM_TOP, CAM_AHB};
    static const int sd[] = {SD_APPS, SD_AHB};
    static const int gpu[] = {GFX3D, GMEM, OXILI_AHB};
    static const uint32_t stopped[] = {0x00000000u, 0x80000000u, 0x80000001u, 0xffffffffu};
    static const uint32_t gdsc_bad[] = {0x00000000u, 0x80000001u, 0x80000002u, 0xffffffffu};
    size_t r;
    size_t s;

    for (s = 0u; s < 4u; ++s) {
        for (r = 0u; r < 4u; ++r) {
            all_on();
            m.value[cci[r]] = stopped[s];
            y35a_l55_run(&ops, Y35A_L55_MASK_CCI);
            assert(m.count[CCI_HW] == 0u && m.lines == 1u);
        }
        for (r = 0u; r < 2u; ++r) {
            all_on();
            m.value[sd[r]] = stopped[s];
            y35a_l55_run(&ops, Y35A_L55_MASK_SDCC2);
            assert(m.count[SD_CAPS] == 0u && m.count[SD_PS] == 0u);
            assert(strstr(m.line[0], "rc=-5730") != NULL);
        }
        for (r = 0u; r < 3u; ++r) {
            all_on();
            m.value[gpu[r]] = stopped[s];
            y35a_l55_run(&ops, Y35A_L55_MASK_GPU);
            assert(m.count[RBBM] == 0u);
            assert(strstr(m.line[0], "rc=-14505") != NULL);
        }
        all_on();
        m.value[GDSC] = gdsc_bad[s];
        y35a_l55_run(&ops, Y35A_L55_MASK_GPU);
        assert(m.reads == 1u && m.count[GDSC] == 1u);
    }
}

static void test_each_failed_load(void)
{
    int r;

    for (r = 0; r < REGS; ++r) {
        all_on();
        m.fail = r;
        y35a_l55_run(&ops, 15u);
        assert(m.lines == 3u);
        if (r == CCI_CLK || r == CCI_AHB || r == CAM_TOP || r == CAM_AHB) {
            assert(m.count[CCI_HW] == 0u);
        }
        if (r == SD_APPS || r == SD_AHB) {
            assert(m.count[SD_CAPS] == 0u && m.count[SD_PS] == 0u);
        }
        if (r == GDSC || r == GFX3D || r == GMEM || r == OXILI_AHB) {
            assert(m.count[RBBM] == 0u);
        }
        if (r == RBBM) assert(strstr(m.line[2], "rbbm=--") != NULL);
    }
}

static void test_one_group_per_bit(void)
{
    all_on();
    y35a_l55_run(&ops, Y35A_L55_MASK_CCI);
    assert(m.lines == 1u && m.reads == 5u);

    all_on();
    y35a_l55_run(&ops, Y35A_L55_MASK_SDCC2);
    assert(m.lines == 1u && m.reads == 4u && m.count[GPIO38] == 0u);
    assert(strstr(m.line[0], "gpio38=-14500 lvl=-") != NULL);

    all_on();
    y35a_l55_run(&ops, Y35A_L55_MASK_GPIO38);
    assert(m.lines == 1u && m.reads == 1u && m.count[GPIO38] == 1u);
    assert(strstr(m.line[0], "rc=-14500 ahb=-- apps=--") != NULL);

    all_on();
    y35a_l55_run(&ops, Y35A_L55_MASK_GPU);
    assert(m.lines == 1u && m.reads == 5u);
}

/* ---- MMIO adapter: one page per mapping, refused addresses never mapped -- */
static uint32_t mapped_pa[32];
static unsigned int maps;

static uintptr_t fake_map(uint32_t phys, uint32_t size)
{
    assert(size == 0x1000u && (phys & 0xfffu) == 0u && maps < 32u);
    mapped_pa[maps] = phys;
    ++maps;
    return (uintptr_t)maps << 20;
}

static unsigned int load32_model(unsigned long va)
{
    ++loads;
    return mapped_pa[(va >> 20) - 1u] + (unsigned int)(va & 0xfffu);
}

static void test_mmio_adapter(void)
{
    y35a_l55_mmio_t mmio;
    uint32_t value = 0u;
    int r;

    memset(&mmio, 0, sizeof(mmio));
    mmio.map = fake_map;
    for (r = 0; r < REGS; ++r) {
        assert(y35a_l55_mmio_read32(&mmio, addr[r], &value) == 0);
        assert(value == addr[r]);
    }
    assert(maps == 9u && loads == REGS);
    assert(y35a_l55_mmio_read32(&mmio, 0x01843000u, &value) != 0);
    assert(y35a_l55_mmio_read32(&mmio, 0x07864040u, &value) != 0);
    assert(y35a_l55_mmio_read32(&mmio, 0x01c00000u, &value) != 0);
    assert(maps == 9u && loads == REGS);
}

int main(void)
{
    test_boot_token();
    test_closed_masks();
    test_everything_on();
    test_everything_off();
    test_each_missing_condition();
    test_each_failed_load();
    test_one_group_per_bit();
    test_mmio_adapter();
    puts("L55_HOST_OK");
    return 0;
}
