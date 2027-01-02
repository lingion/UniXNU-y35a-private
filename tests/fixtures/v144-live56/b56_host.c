/* Register model for the order 178 probe: PMIC arbiter v2 plus the PM8916
 * bytes the probe touches. The probe runs through its own MMIO adapter, with
 * the two access macros pointing here. A stand-in, not hardware evidence. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t model_load(uintptr_t pa);
static void model_store(uintptr_t pa, uint32_t value);
#define Y35A_B56_LOAD32(va) model_load(va)
#define Y35A_B56_STORE32(va, v) model_store((va), (v))
#define Y35A_B56_ENABLE 1
#include "y35a_live56_bms_vadc_v1.h"

#define CODE0 0x6000
#define C625 (CODE0 + 6400)
#define C1250 (CODE0 + 12800)

static const struct { uint32_t apid; uint32_t ppid; } periph[] = {
    {3u, 0x001u}, {17u, 0x012u}, {18u, 0x013u}, {40u, 0x031u}, {77u, 0x040u},
};

struct model {
    uint8_t pmic[0x10000];
    uint16_t channel_code[256];
    uint32_t version;
    uint32_t status[2][Y35A_B56_APIDS]; /* [0] observer, [1] write */
    uint32_t rdata[Y35A_B56_APIDS][2];
    uint32_t wdata[Y35A_B56_APIDS];
    /* write log */
    uint16_t waddr[512];
    uint8_t wvalue[512];
    unsigned writes, reads, loads, stores, conversions, maps;
    unsigned delay_us;
    /* fault injection */
    unsigned fail_read_at;  /* 1-based PMIC read that ends with FAILURE */
    unsigned deny_write_at; /* 1-based PMIC write that ends with DENIED */
    unsigned drop_next;     /* commands that complete as DONE|DROPPED */
    unsigned hang_read_at;  /* 1-based PMIC read that never reports DONE */
    int eoc_never;
    unsigned eoc_countdown;
    int map_fails;
    /* output */
    char line[4][200];
    unsigned lines;
    unsigned writes_at_first_line;
};
static struct model m;

static uint32_t apid_ppid(uint32_t apid)
{
    for (unsigned i = 0; i < sizeof(periph) / sizeof(periph[0]); ++i) {
        if (periph[i].apid == apid) return periph[i].ppid;
    }
    assert(!"command on an unmapped channel");
    return 0;
}

static void model_convert(void)
{
    if (m.pmic[0x3146] != 0x80) return;
    ++m.conversions;
    m.pmic[0x3108] = 0x02; /* request pending */
    m.eoc_countdown = 2;
}

static void model_pmic_write(uint16_t addr, uint8_t value)
{
    assert(m.writes < 512);
    m.waddr[m.writes] = addr;
    m.wvalue[m.writes] = value;
    ++m.writes;
    m.pmic[addr] = value;
    if (addr == 0x3152 && value == 0x80) model_convert();
}

static uint32_t model_load(uintptr_t va)
{
    const uint32_t pa = (uint32_t)va;
    ++m.loads;
    if (pa == Y35A_B56_CORE_PA) return m.version;
    if (pa >= Y35A_B56_CORE_PA + 0x800u && pa < Y35A_B56_CORE_PA + 0xa00u) {
        const uint32_t apid = (pa - Y35A_B56_CORE_PA - 0x800u) / 4u;
        for (unsigned i = 0; i < sizeof(periph) / sizeof(periph[0]); ++i) {
            if (periph[i].apid == apid && m.pmic[0xff00 + i] == 0) {
                return (periph[i].ppid << 8) | 1u;
            }
        }
        return 0u;
    }
    const int write_side = pa < Y35A_B56_OBS_PA;
    const uint32_t off = pa - (write_side ? Y35A_B56_CHNLS_PA : Y35A_B56_OBS_PA);
    const uint32_t apid = off / Y35A_B56_APID_STRIDE;
    const uint32_t reg = off % Y35A_B56_APID_STRIDE;
    assert(apid < Y35A_B56_APIDS);
    if (reg == Y35A_B56_CH_STATUS) return m.status[write_side][apid];
    assert(!write_side);
    if (reg == Y35A_B56_CH_RDATA0) return m.rdata[apid][0];
    assert(reg == Y35A_B56_CH_RDATA1);
    return m.rdata[apid][1];
}

static void model_store(uintptr_t va, uint32_t value)
{
    const uint32_t pa = (uint32_t)va;
    const int write_side = pa < Y35A_B56_OBS_PA;
    assert(pa >= Y35A_B56_CHNLS_PA);
    const uint32_t off = pa - (write_side ? Y35A_B56_CHNLS_PA : Y35A_B56_OBS_PA);
    const uint32_t apid = off / Y35A_B56_APID_STRIDE;
    const uint32_t reg = off % Y35A_B56_APID_STRIDE;
    ++m.stores;
    assert(apid < Y35A_B56_APIDS);
    if (write_side && reg == Y35A_B56_CH_WDATA0) {
        m.wdata[apid] = value;
        return;
    }
    assert(reg == Y35A_B56_CH_CMD);
    const uint32_t opcode = value >> 27;
    const uint16_t addr = (uint16_t)((apid_ppid(apid) << 8) | ((value >> 4) & 0xffu));
    const unsigned len = (value & 7u) + 1u;
    if (m.drop_next != 0u) {
        --m.drop_next;
        m.status[write_side][apid] = 0x9u;
        return;
    }
    if (write_side) {
        assert(opcode == 0u && len == 1u);
        assert(apid == 40u); /* the VADC channel is the only one written */
        if (m.deny_write_at != 0u && --m.deny_write_at == 0u) {
            m.status[1][apid] = 0x5u;
            return;
        }
        model_pmic_write(addr, (uint8_t)m.wdata[apid]);
        m.status[1][apid] = 0x1u;
        return;
    }
    assert(opcode == 1u);
    ++m.reads;
    if (m.hang_read_at != 0u && m.reads == m.hang_read_at) {
        m.status[0][apid] = 0x0u;
        return;
    }
    if (m.fail_read_at != 0u && m.reads == m.fail_read_at) {
        m.status[0][apid] = 0x3u;
        return;
    }
    if (addr == 0x3108 && m.eoc_countdown != 0u && !m.eoc_never &&
        --m.eoc_countdown == 0u) {
        const uint16_t code = m.channel_code[m.pmic[0x3148]];
        m.pmic[0x3160] = (uint8_t)(code & 0xffu);
        m.pmic[0x3161] = (uint8_t)(code >> 8);
        m.pmic[0x3108] = 0x01;
    }
    m.rdata[apid][0] = m.rdata[apid][1] = 0u;
    for (unsigned i = 0; i < len; ++i) {
        m.rdata[apid][i / 4u] |= (uint32_t)m.pmic[(uint16_t)(addr + i)] << (8u * (i % 4u));
    }
    m.status[0][apid] = 0x1u;
}

static void model_reset(void)
{
    static const uint8_t revid[6] = {0, 0, 0, 2, 0x51, 0x0b}; /* PM8916 v2.0 */
    memset(&m, 0, sizeof(m));
    m.version = 0x20010000u;
    memcpy(&m.pmic[0x0100], revid, sizeof(revid));
    m.pmic[0x1208] = 0x80;
    m.pmic[0x1310] = 0x02;
    m.pmic[0x3101] = 0x02;
    m.pmic[0x31e1] = 0x03; /* comp id on the flat part of the curve at 25 C */
    m.pmic[0x4046] = 0x80;
    m.pmic[0x4009] = 0x20; /* two FIFO samples */
    m.pmic[0x406a] = 0xab; /* 0x36ab: 4.100 V */
    m.pmic[0x406b] = 0x36;
    m.pmic[0x40b0] = 0x90;
    m.pmic[0x40b1] = 0x68; /* 4200 mV */
    m.pmic[0x40b2] = 0x10;
    m.pmic[0x40c0] = 0xab;
    m.pmic[0x40c1] = 0x36;
    m.pmic[0x40c2] = 0xad;
    m.pmic[0x40c3] = 0x36;
    m.channel_code[0x09] = C625;
    m.channel_code[0x0a] = C1250;
    m.channel_code[0x08] = 30682;  /* 25.0 C die */
    m.channel_code[0x06] = 38229;  /* 4000 mV battery */
    m.channel_code[0x00] = 29696;  /* 5000 mV USBIN */
    m.channel_code[0x0e] = CODE0;
    m.channel_code[0x0f] = 0xa800; /* 1.8 V */
    m.channel_code[0x30] = 32604;  /* 784 mV: 25.0 C battery */
}

static uintptr_t model_map(uint32_t phys, uint32_t size)
{
    assert((phys & 0xfffu) == 0u && size == 0x1000u);
    ++m.maps;
    return m.map_fails ? 0u : (uintptr_t)phys;
}

static void model_delay(void *ctx, uint32_t us)
{
    (void)ctx;
    m.delay_us += us;
}

static void model_emit(void *ctx, const char *line)
{
    (void)ctx;
    assert(m.lines < 4u);
    assert(strlen(line) <= 120u);
    for (const char *c = line; *c != '\0'; ++c) assert(*c >= 0x20 && *c <= 0x7e);
    if (m.lines == 0u) m.writes_at_first_line = m.writes;
    strcpy(m.line[m.lines++], line);
}

static y35a_b56_mmio_t mmio;

static void run(void)
{
    static y35a_b56_ops_t ops;
    memset(&mmio, 0, sizeof(mmio));
    mmio.map = model_map;
    ops.ctx = &mmio;
    ops.load32 = y35a_b56_mmio_load32;
    ops.store32 = y35a_b56_mmio_store32;
    ops.delay_us = model_delay;
    ops.emit = model_emit;
    y35a_b56_run(&ops);
}

static const char *field(unsigned line, const char *key)
{
    static char out[8][40];
    static unsigned slot;
    const char *at = strstr(m.line[line], key);
    char *dst = out[slot++ % 8u];
    unsigned n = 0;
    assert(at != NULL);
    at += strlen(key);
    while (at[n] != '\0' && at[n] != ' ' && n < 39u) {
        dst[n] = at[n];
        ++n;
    }
    dst[n] = '\0';
    return dst;
}
#define IS(ln, key, want) do { \
        if (strcmp(field(ln, key), want) != 0) { \
            fprintf(stderr, "check at %d: %s is %s, want %s\n  %s\n", __LINE__, key, \
                    field(ln, key), want, m.line[ln]); \
            assert(0); \
        } \
    } while (0)

/* The EN register must end at 0, and every PMIC write must be a VADC pair. */
static void check_writes(void)
{
    for (unsigned i = 0; i < m.writes; ++i) {
        assert((m.waddr[i] & 0xff00u) == 0x3100u);
        assert(y35a_b56_write_allowed((uint8_t)(m.waddr[i] & 0xffu), m.wvalue[i]));
    }
    assert(m.pmic[0x3146] == 0u);
}

static void test_nominal(void)
{
    model_reset();
    run();
    assert(m.lines == 3u);
    assert(m.writes_at_first_line == 0u); /* the read-only line precedes any write */
    assert(strncmp(m.line[0], "Y35A-BMS56B: ", 13) == 0);
    assert(strncmp(m.line[1], "Y35A-BMS56R: ", 13) == 0);
    assert(strncmp(m.line[2], "Y35A-BMS56: ", 12) == 0);
    IS(0, "rev=", "00000002510b");
    IS(0, "apid=", "40,77");
    IS(0, "ocv=", "36ab");
    IS(0, "socs=", "90");
    IS(0, "ocvs=", "1068");
    IS(0, "fifo=", "2:36ac");
    IS(1, "rc=", "0");
    IS(1, "n=", "8");
    IS(1, "c625=", "7900");
    IS(1, "c1250=", "9200");
    IS(1, "drop=", "0");
    IS(2, "rc=", "0");
    IS(2, "vbat=", "4000mV");
    IS(2, "tbat=", "25.0C");
    IS(2, "die=", "25.0C");
    IS(2, "usb=", "1");
    IS(2, "usbv=", "5000mV");
    IS(2, "ocv=", "4100mV");
    IS(2, "src=", "ocv-est");
    {
        char want[16];
        const int atl = (int)y35a_pm_soc_from_ocv(Y35A_PM_BATT_ATL_DS, 250, 4100000);
        const int sony = (int)y35a_pm_soc_from_ocv(Y35A_PM_BATT_SONY_XWD, 250, 4100000);
        assert(atl > 75 && atl < 90 && sony > 75 && sony < 90);
        snprintf(want, sizeof(want), "%d%%", atl);
        IS(2, "atl=", want);
        snprintf(want, sizeof(want), "%d%%", sony);
        IS(2, "sony=", want);
    }
    check_writes();
    assert(m.conversions == 8u && m.writes == 8u * 9u);
    /* Stock order and values for each conversion, decimation 1 on references. */
    static const uint8_t channel[8] = {0x09, 0x0a, 0x08, 0x06, 0x00, 0x0e, 0x0f, 0x30};
    static const uint8_t dec[8] = {8, 8, 0, 0, 0, 8, 8, 0};
    static const uint16_t reg[9] = {0x3140, 0x3148, 0x3150, 0x3151, 0x315a, 0x3159,
                                    0x3146, 0x3152, 0x3146};
    for (unsigned c = 0; c < 8; ++c) {
        const uint8_t value[9] = {0x03, channel[c], dec[c], c == 7 ? 0x0b : 0x00,
                                  0x00, 0x00, 0x80, 0x80, 0x00};
        for (unsigned i = 0; i < 9; ++i) {
            assert(m.waddr[c * 9 + i] == reg[i]);
            assert(m.wvalue[c * 9 + i] == value[i]);
        }
    }
    assert(mmio.count == 7u);
}

static void test_no_write_preconditions(void)
{
    static const struct { uint16_t addr; uint8_t value; const char *rc; } bad[] = {
        {0x0105, 0x0a, "-6569"}, /* not a PM8916 */
        {0x3101, 0x00, "-6570"}, /* VADC version 0 */
        {0x3108, 0x02, "-6571"}, /* a request already pending */
    };
    for (unsigned i = 0; i < 3; ++i) {
        model_reset();
        m.pmic[bad[i].addr] = bad[i].value;
        run();
        assert(m.lines == 3u && m.writes == 0u);
        IS(1, "rc=", bad[i].rc);
        IS(2, "vbat=", "--");
        IS(2, "atl=", "--");
        IS(2, "src=", "none");
    }
    model_reset();
    m.pmic[0xff03] = 1; /* the VADC peripheral is missing from the APID table */
    run();
    assert(m.writes == 0u);
    IS(1, "rc=", "-6563");
    IS(0, "apid=", "-1,77");
    IS(2, "vbat=", "--");

    model_reset();
    m.version = 0x10000000u;
    run();
    assert(m.stores == 0u && m.loads == 1u && m.lines == 3u);
    IS(2, "rc=", "-6562");
    IS(2, "usb=", "-");

    model_reset();
    m.map_fails = 1;
    run();
    assert(m.loads == 0u && m.stores == 0u);
    IS(2, "rc=", "-6561");
}

static void test_arbiter_faults(void)
{
    model_reset();
    m.drop_next = 2;
    run();
    IS(1, "rc=", "0");
    IS(1, "drop=", "2");
    IS(2, "vbat=", "4000mV");

    model_reset();
    m.drop_next = 100000;
    run();
    assert(m.writes == 0u);
    IS(2, "rc=", "-6567");
    IS(2, "vbat=", "--");
    IS(2, "ocv=", "--");

    /* DENIED on each of the nine writes of the first two conversions. The
     * ninth is the disable write, which is sent once more and recovers. */
    for (unsigned at = 1; at <= 18; ++at) {
        model_reset();
        m.deny_write_at = at;
        run();
        check_writes();
        if (at % 9u == 0u) {
            IS(1, "rc=", "0");
            IS(2, "vbat=", "4000mV");
            continue;
        }
        IS(1, "rc=", "-6565");
        IS(2, "vbat=", "--");
        IS(2, "usbv=", "--");
        IS(2, "atl=", "--");
        assert(m.writes <= 18u);
    }

    /* A FAILURE on every PMIC read in turn: no crash, no invented value, the
     * VADC is left disabled, and a percentage needs every input. */
    model_reset();
    run();
    const unsigned total = m.reads;
    assert(total > 30u);
    for (unsigned at = 1; at <= total; ++at) {
        model_reset();
        m.fail_read_at = at;
        run();
        assert(m.lines == 3u);
        IS(1, "rc=", "-6566");
        check_writes();
        if (strcmp(field(2, "atl="), "--") != 0) {
            IS(2, "src=", "ocv-est");
            assert(strcmp(field(2, "tbat="), "--") != 0);
            assert(strcmp(field(2, "ocv="), "--") != 0);
        }
    }

    /* A read that never completes during a conversion: disable is still sent. */
    model_reset();
    m.hang_read_at = 20;
    run();
    IS(1, "rc=", "-6564");
    check_writes();
    assert(m.delay_us < 20000u);

    model_reset();
    m.eoc_never = 1;
    run();
    IS(1, "rc=", "-6572");
    IS(1, "n=", "0");
    IS(2, "vbat=", "--");
    assert(m.conversions == 1u && m.writes == 9u);
    assert(m.delay_us >= 100u * 1000u && m.delay_us < 200u * 1000u);
    check_writes();
}

static void test_values_never_defaulted(void)
{
    model_reset();
    m.channel_code[0x30] = 0xa800; /* open thermistor */
    run();
    IS(2, "tbat=", "--");
    IS(2, "atl=", "--");
    IS(2, "sony=", "--");
    IS(2, "vbat=", "4000mV");
    IS(2, "ocv=", "4100mV");
    IS(2, "src=", "none");

    model_reset();
    m.pmic[0x406a] = m.pmic[0x406b] = 0; /* no hardware OCV */
    run();
    IS(2, "ocv=", "--");
    IS(2, "atl=", "--");
    IS(2, "vbat=", "4000mV"); /* the terminal voltage never becomes a percentage */

    model_reset();
    m.pmic[0x1208] = 0;
    run();
    IS(2, "atl=", "--");

    model_reset();
    m.channel_code[0x0a] = C625; /* references unusable */
    run();
    IS(2, "rc=", "-6573");
    IS(2, "vbat=", "--");
    IS(2, "die=", "--");
    IS(2, "usbv=", "--");
    IS(2, "ocv=", "--");

    model_reset();
    m.pmic[0x1310] = 0;
    m.channel_code[0x00] = CODE0;
    run();
    IS(2, "usb=", "0");
    IS(2, "usbv=", "0mV");

    model_reset();
    m.pmic[0x4046] = 0;
    run();
    IS(0, "fifo=", "--:--");
}

static void test_line_limit_at_extremes(void)
{
    y35a_b56_report_t r;
    y35a_b56_bus_t bus;
    char line[Y35A_B56_LINE_CAP];

    memset(&r, 0xff, sizeof(r));
    memset(&bus, 0, sizeof(bus));
    r.rc = -6573;
    r.have = 0xffffu;
    r.conversions = 8u;
    r.fifo_count = 8u;
    bus.apid[Y35A_B56_P_VADC] = bus.apid[Y35A_B56_P_BMS] = 127;
    bus.drops = 0xffffffffu;
    r.has_vbat = r.has_die = r.has_tbat = r.has_usbv = r.has_ocv = r.has_soc = 1u;
    r.vbat_uv = r.ocv_uv = 4600000;
    r.usbv_uv = 20000000;
    r.tbat_decic = -300;
    r.die_mc = -40000;
    r.soc_atl = r.soc_sony = 100;
    y35a_b56_line_state(&bus, &r, line, sizeof(line));
    assert(strlen(line) < 120u && strstr(line, "fifo=8:ffff") != NULL);
    y35a_b56_line_codes(&bus, &r, line, sizeof(line));
    assert(strlen(line) < 120u && strstr(line, "drop=99") != NULL);
    y35a_b56_line_summary(&r, line, sizeof(line));
    assert(strlen(line) < 120u && strstr(line, "src=ocv-est") != NULL);
    assert(strstr(line, "tbat=-30.0C die=-40.0C") != NULL);
}

static void test_adapter_and_allowlists(void)
{
    uint32_t word = 0;
    model_reset();
    memset(&mmio, 0, sizeof(mmio));
    mmio.map = model_map;
    /* Outside the three windows, or unaligned: neither mapped nor accessed. */
    assert(y35a_b56_mmio_load32(&mmio, 0x0200a000u, &word) != 0);
    assert(y35a_b56_mmio_load32(&mmio, Y35A_B56_CORE_PA + 1u, &word) != 0);
    assert(y35a_b56_mmio_load32(&mmio, Y35A_B56_CHNLS_PA - 4u, &word) != 0);
    assert(y35a_b56_mmio_load32(&mmio, Y35A_B56_OBS_PA + 0x400000u, &word) != 0);
    assert(y35a_b56_mmio_store32(&mmio, Y35A_B56_CORE_PA, 0) != 0);
    /* Observer CMD takes a read only. */
    assert(y35a_b56_mmio_store32(&mmio, Y35A_B56_OBS_PA, 0x00000400u) != 0);
    assert(y35a_b56_mmio_store32(&mmio, Y35A_B56_OBS_PA + 0x10u, 0x08000000u) != 0);
    /* Write channel: extended write of one byte, or one byte of data. */
    assert(y35a_b56_mmio_store32(&mmio, Y35A_B56_CHNLS_PA, 0x08000000u) != 0);
    assert(y35a_b56_mmio_store32(&mmio, Y35A_B56_CHNLS_PA, 0x00000461u) != 0);
    assert(y35a_b56_mmio_store32(&mmio, Y35A_B56_CHNLS_PA + 0x10u, 0x100u) != 0);
    assert(y35a_b56_mmio_store32(&mmio, Y35A_B56_CHNLS_PA + 0x14u, 0u) != 0);
    assert(m.maps == 0u && m.loads == 0u && m.stores == 0u);

    /* Exhaustive over the whole 16-bit PMIC space: reads stay in five pages and
     * never include the charger or BMS control writes. */
    for (uint32_t addr = 0; addr <= 0xffffu; ++addr) {
        for (unsigned len = 0; len <= 8; ++len) {
            if (y35a_b56_read_allowed((uint16_t)addr, (uint8_t)len)) {
                assert(y35a_b56_peripheral((uint16_t)addr) >= 0);
                assert(y35a_b56_peripheral((uint16_t)(addr + len - 1)) ==
                       y35a_b56_peripheral((uint16_t)addr));
            }
        }
    }
    /* Exactly these (register, value) pairs can be written. */
    unsigned pairs = 0;
    for (unsigned reg = 0; reg < 256; ++reg) {
        for (unsigned value = 0; value < 256; ++value) {
            pairs += (unsigned)y35a_b56_write_allowed((uint8_t)reg, (uint8_t)value);
        }
    }
    assert(pairs == 1u + 8u + 2u + 2u + 1u + 1u + 2u + 1u);
}

static int parse_result = 1;
static uint32_t parse_value = 1;
static int model_parse(const char *name, void *value, int max_value)
{
    assert(strcmp(name, "y35a_b56") == 0 && max_value == 4);
    if (parse_result) memcpy(value, &parse_value, 4);
    return parse_result;
}

static void test_boot_token(void)
{
    static const char *const on[] = {"y35a_b56=1", "a=1 y35a_b56=1 b=2", "\ty35a_b56=1\n"};
    static const char *const off[] = {
        "", "y35a_b56=0", "y35a_b56=2", "y35a_b56=15", "y35a_b56=01", "y35a_b56=0x1",
        "y35a_b56", "y35a_b56=", "y35a_b56=1 y35a_b56=1", "y35a_b56=1 y35a_b56=0",
        "y35a_b56=1 y35a_b56", "xy35a_b56=1", "y35a_b561=1", "Y35A_B56=1",
    };
    char buf[64];
    for (unsigned i = 0; i < sizeof(on) / sizeof(on[0]); ++i) {
        snprintf(buf, sizeof(buf), "%s", on[i]);
        assert(y35a_b56_enabled(buf, sizeof(buf), model_parse) == 1);
    }
    for (unsigned i = 0; i < sizeof(off) / sizeof(off[0]); ++i) {
        snprintf(buf, sizeof(buf), "%s", off[i]);
        assert(y35a_b56_enabled(buf, sizeof(buf), model_parse) == 0);
    }
    assert(y35a_b56_enabled(NULL, 64, model_parse) == 0);
    assert(y35a_b56_enabled("y35a_b56=1", 10, model_parse) == 0); /* unterminated */
    assert(y35a_b56_enabled("y35a_b56=1", 11, NULL) == 0);
    parse_value = 3;
    assert(y35a_b56_enabled("y35a_b56=1", 11, model_parse) == 0);
    parse_value = 1;
    parse_result = 0;
    assert(y35a_b56_enabled("y35a_b56=1", 11, model_parse) == 0);
    parse_result = 1;
}

int main(void)
{
    test_nominal();
    test_no_write_preconditions();
    test_arbiter_faults();
    test_values_never_defaulted();
    test_line_limit_at_extremes();
    test_adapter_and_allowlists();
    test_boot_token();
    puts("b56_host ok");
    return 0;
}
