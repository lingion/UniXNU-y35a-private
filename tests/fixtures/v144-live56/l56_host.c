/* Host register model for order 178. Nothing here is silicon evidence.
 * Addresses are spelled out again on purpose: the test must not take its
 * allow list from the header under test. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned int loads;
static unsigned int load32_model(unsigned long va);
#define Y35A_L56_LOAD32(va) load32_model((unsigned long)(va))
#define Y35A_L56_TSENS_ENABLE 1
#include "y35a_live56_tsens_ro_v1.h"

enum { SROT, SEL, LO, HI, S0, S1, S2, S4, S5, REGS };

static const uint32_t addr[REGS] = {
    0x004a8000u, 0x0005c0ecu, 0x0005c0d0u, 0x0005c0d4u,
    0x004a9030u, 0x004a9034u, 0x004a9038u, 0x004a9040u, 0x004a9044u};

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
    (void)ctx;
    assert(m.lines < 4u);
    assert(strlen(line) <= 120u);
    strcpy(m.line[m.lines++], line);
}

static unsigned int load32_model(unsigned long va)
{
    ++loads;
    return (unsigned int)va;
}

static const y35a_l56_ops_t ops = {NULL, model_read32, model_emit};

static void reset(void)
{
    int i;
    memset(&m, 0, sizeof(m));
    m.fail = -1;
    m.value[SROT] = 1u;
    for (i = S0; i < REGS; ++i) m.value[i] = 500u;
}

static void run(void)
{
    y35a_l56_run(&ops);
}

static int has(unsigned int n, const char *text)
{
    return strstr(m.line[n], text) != NULL;
}

/* Mode 3, base1=60 and base2=100, all deltas zero: p1=480, p2=800,
 * slope=320000/90=3555, offset=480000-30*3555=373350. */
static void two_point_fuses(void)
{
    m.value[SEL] = 3u << 29;
    m.value[LO] = 60u;
    m.value[HI] = 100u << 25;
}

static void test_disabled_block(void)
{
    static const uint32_t words[3] = {0u, 0xfffffffeu, 0xffffffffu};
    int i;

    for (i = 0; i < 3; ++i) {
        reset();
        m.value[SROT] = words[i];
        run();
        assert(m.reads == 1u && m.count[SROT] == 1u);
        assert(m.lines == 1u && has(0, "Y35A-TSENS: rc=-5760 srot="));
    }
    reset();
    m.fail = SROT;
    run();
    assert(m.reads == 1u && m.lines == 1u && has(0, "rc=-5760 srot=--"));
}

static void test_temperatures(void)
{
    reset(); /* selector mode 0: fixed points, one fuse read, estimate */
    m.value[S5] = 595u;
    run();
    assert(m.count[SEL] == 1u && m.count[LO] == 0u && m.count[HI] == 0u);
    assert(m.lines == 2u);
    assert(has(0, "rc=0 srot=00000001 sel=00000000 lo=-- hi=-- q=2"));
    assert(has(1, "rc=0 raw=500,500,500,500,595 degC=~30,~30,~30,~30,~60"));
    assert(has(1, "max=60 lvl=T60"));

    reset();
    two_point_fuses();
    m.value[S2] = 600u;      /* (600000-373350)/3555 = 63.76 */
    m.value[S4] = 0x400u | 600u; /* bits above the code are ignored */
    run();
    assert(m.count[SEL] == 1u && m.count[LO] == 1u && m.count[HI] == 1u);
    assert(has(0, "sel=60000000 lo=0000003c hi=c8000000 q=4"));
    assert(has(1, "raw=500,500,600,600,500 degC=36,36,64,64,36 max=64 lvl=T60"));
}

static void test_faults(void)
{
    int i;

    reset(); /* one sensor on the bus-fault sentinel */
    two_point_fuses();
    m.value[S1] = 0xffffffffu;
    run();
    assert(has(1, "rc=-3008 raw=500,--,500,500,500 degC=36,--,36,36,36 max=36 lvl=OK"));

    for (i = SEL; i <= HI; ++i) { /* all-ones fuse word: raw only */
        reset();
        two_point_fuses();
        m.value[i] = 0xffffffffu;
        run();
        assert(has(0, "q=0"));
        assert(has(1, "raw=500,500,500,500,500 degC=--,--,--,--,-- max=-- lvl=--"));
    }

    for (i = SEL; i < REGS; ++i) { /* every single load failure */
        reset();
        two_point_fuses();
        m.fail = i;
        run();
        assert(m.lines == 2u);
        if (i < S0) {
            assert(has(0, "q=0") && has(1, "degC=--,--,--,--,--"));
        } else {
            assert(has(1, "rc=-3004 "));
        }
    }
}

static void test_longest_line_is_not_cut(void)
{
    int i;

    reset(); /* a one-step span gives the widest temperatures: slope 88 */
    m.value[SEL] = 3u << 29;
    m.value[LO] = 1u;
    m.value[HI] = 2u << 25;
    for (i = S0; i < REGS; ++i) m.value[i] = 1023u;
    run();
    assert(m.lines == 2u);
    assert(has(1, "raw=1023,1023,1023,1023,1023 degC=11564,11564,11564,11564,11564"));
    assert(has(1, "max=11564 lvl=C94"));
}

/* The read wrapper itself refuses anything off the list. */
static void test_read_wrapper_allow_list(void)
{
    static const uint32_t off[] = {0x004a8004u, 0x004a903cu, 0x0005c0d8u, 0x00058000u};
    y35a_l56_io_t io = {&ops, 0u, {0u, 0u, 0u, 0u}};
    uint32_t value = 0u;
    size_t i;

    reset();
    for (i = 0u; i < sizeof(off) / sizeof(off[0]); ++i) {
        assert(y35a_l56_read32(&io, off[i], &value) == -1);
    }
    assert(m.reads == 0u && io.seen == 0u);
}

static int agree_value = 1;

static int model_parse(const char *name, void *value, int max_value)
{
    assert(strcmp(name, "y35a_t56") == 0 && max_value == 4);
    *(uint32_t *)value = (uint32_t)agree_value;
    return 1;
}

static void test_token(void)
{
    static const char *const off[] = {
        "", "y35a_t56", "y35a_t56=", "y35a_t56=0", "y35a_t56=2", "y35a_t56=01",
        "y35a_t56=11", "y35a_t56=1x", "y35a_t560=1", "xy35a_t56=1",
        "y35a_t56=1 y35a_t56=1", "y35a_t56=0 y35a_t56=1", "y35a_t56=1 y35a_t56=0"};
    static const char on[] = "serial=3 y35a_t56=1 cpus=4";
    size_t i;

    for (i = 0u; i < sizeof(off) / sizeof(off[0]); ++i) {
        assert(!y35a_l56_requested(off[i], strlen(off[i]) + 1u));
    }
    assert(y35a_l56_requested(on, sizeof(on)));
    assert(!y35a_l56_requested(on, sizeof(on) - 1u)); /* unterminated */
    assert(!y35a_l56_requested(NULL, 8u));
    assert(y35a_l56_requested_agreed(on, sizeof(on), model_parse));
    agree_value = 2;
    assert(!y35a_l56_requested_agreed(on, sizeof(on), model_parse));
}

static uintptr_t model_map(uint32_t phys, uint32_t size)
{
    assert(size == 0x1000u);
    return (uintptr_t)phys;
}

static void test_mmio_adapter(void)
{
    static y35a_l56_mmio_t mmio;
    uint32_t value = 0u;
    int i;

    mmio.map = model_map;
    for (i = 0; i < REGS; ++i) {
        assert(y35a_l56_mmio_read32(&mmio, addr[i], &value) == 0);
        assert(value == addr[i]);
    }
    assert(mmio.count == 3u && loads == REGS);
    assert(y35a_l56_mmio_read32(&mmio, 0x004a8004u, &value) == -1);
    assert(y35a_l56_mmio_read32(&mmio, 0x004a903cu, &value) == -1);
    assert(y35a_l56_mmio_read32(&mmio, 0x00058000u, &value) == -1);
    assert(mmio.count == 3u && loads == REGS);
}

int main(void)
{
    test_disabled_block();
    test_temperatures();
    test_faults();
    test_longest_line_is_not_cut();
    test_read_wrapper_allow_list();
    test_token();
    test_mmio_adapter();
    puts("L56_HOST_OK");
    return 0;
}
