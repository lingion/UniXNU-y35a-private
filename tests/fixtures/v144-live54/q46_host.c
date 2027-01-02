/* Host model tests for y35a_live54_qup46_ro_v144.h (ASan + UBSan).
 * The model is a register-level stand-in, not silicon. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define Y35A_L54_QUP46_ENABLE 1
#include "y35a_live54_qup46_ro_v144.h"
#define Y35A_LIVE53_ORDER174_GLUE_ENABLE 1
#include "y35a_live53_bsd_init_capture_v6.h"

/* The v6 header declares these; the parser tests never reach them. */
int y35a_earlylog_diag_set_gate(int open) { (void)open; return 0; }
int y35a_earlylog_diag_emit_line(const char *line) { (void)line; return 0; }

static int checks, failures;
#define CHECK(c) do { ++checks; if (!(c)) { ++failures; \
    fprintf(stderr, "FAIL %s:%d %s\n", __func__, __LINE__, #c); } } while (0)

#define WLOG 4096
#define XLOG 128

typedef struct {
    uint32_t config, state, io_mode, err_flags, status, clk_ctl, mx_read;
    uint32_t out[2];
    int nout;
    uint16_t in_byte[2];
    int in_ready;
} se_t;

typedef struct { uint8_t addr7, reg, len; uint32_t clk_ctl; } xfer_t;

typedef struct {
    uint32_t vote, ahb, q4cbcr, q4rcg, q6cbcr, q6cmd, q6cfg, tlmm[32];
    se_t se4, se6;
    /* knobs */
    int q6_never_on, rcg_never_update, stuck_pause, never_in, bus_busy, tfa_absent;
    int smb_nack_index; /* NACK the n-th SMB transfer (1-based), 0 = never */
    uint32_t hwver4, hwver6;
    uint16_t rev[2], sts;
    int all_ones_smb;
    /* fault injection, 1-based, 0 = never */
    int fail_read_at, ones_read_at, fail_write_at;
    /* observations */
    int reads, writes, violations, rev_reads, smb_xfers, intr_reads[5];
    uint32_t wpa[WLOG], wval[WLOG];
    xfer_t x[XLOG];
    int nx;
    char lines[4][256];
    int nlines;
} sim_t;

static void sim_init(sim_t *s)
{
    memset(s, 0, sizeof(*s));
    s->vote = 0x0001e400u;
    s->ahb = 0x2000cff0u;
    s->q4cbcr = 0x00000001u;
    s->q4rcg = 0x00000000u;
    s->q6cbcr = 0x80000000u;
    s->q6cmd = 0x80000000u; /* ROOT_OFF */
    s->q6cfg = 0x0000010bu; /* some non-XO source */
    s->tlmm[14] = s->tlmm[15] = 0x8u;
    s->tlmm[22] = s->tlmm[23] = 0x1u; /* GPIO, pull down */
    s->hwver4 = s->hwver6 = 0x20040000u;
    s->rev[0] = s->rev[1] = 0x1297u;
    s->sts = 0x8a5au;
}

static int se_clocked(const sim_t *s, int six)
{
    uint32_t apps = six ? s->q6cbcr : s->q4cbcr;
    return (s->vote & 0x400u) && !(s->ahb & 0x80000000u) &&
           (apps & 1u) && !(apps & 0x80000000u);
}

static uint8_t smb_value(sim_t *s, uint8_t reg)
{
    if (s->all_ones_smb) return 0xffu;
    if (reg >= 0x35u && reg <= 0x39u) {
        /* read-to-clear model: second read returns zero */
        return s->intr_reads[reg - 0x35u]++ == 0 ? (uint8_t)(0xa0u + reg - 0x35u) : 0u;
    }
    return (uint8_t)(reg * 7u + 3u);
}

static void run_transfer(sim_t *s, se_t *se, int six)
{
    uint32_t w0 = se->out[0], w1 = se->out[1];
    uint32_t a0 = w0 & 0xffffu, d0 = w0 >> 16, a1 = w1 & 0xffffu, d1 = w1 >> 16;
    uint8_t addr = (uint8_t)((a0 & 0xffu) >> 1);
    uint8_t reg = (uint8_t)d0, len = (uint8_t)d1;
    uint8_t want_addr = six ? 0x34u : 0x57u;
    int pins_ok;

    if (se->nout != 2 || (a0 & 0xff00u) != 0x100u || (a0 & 1u) || (d0 & 0xff00u) != 0x200u ||
        (a1 & 0xff00u) != 0x100u || a1 != (a0 | 1u) || (d1 & 0xff00u) != 0x400u ||
        addr != want_addr || len != se->mx_read || (len != 1u && len != 2u) ||
        (se->io_mode & 0xc000u) != 0xc000u) {
        ++s->violations;
        return;
    }
    if (s->nx < XLOG) {
        s->x[s->nx].addr7 = addr;
        s->x[s->nx].reg = reg;
        s->x[s->nx].len = len;
        s->x[s->nx].clk_ctl = se->clk_ctl;
        ++s->nx;
    }
    se->nout = 0;
    pins_ok = six ? ((s->tlmm[22] & 0x3cu) == 0x8u && (s->tlmm[23] & 0x3cu) == 0x8u)
                  : ((s->tlmm[14] & 0x3cu) == 0x8u && (s->tlmm[15] & 0x3cu) == 0x8u);
    if (!pins_ok || s->never_in) return;
    if (!six) {
        ++s->smb_xfers;
        if (s->smb_nack_index && s->smb_xfers == s->smb_nack_index) {
            se->status |= 1u << 3;
            return;
        }
        se->in_byte[0] = smb_value(s, reg);
        se->in_byte[1] = 0xeeu;
    } else {
        uint16_t v;
        if (s->tfa_absent) { se->status |= 1u << 3; return; }
        v = reg == 0x03u ? s->rev[s->rev_reads++ ? 1 : 0] : s->sts;
        se->in_byte[0] = (uint16_t)(v >> 8);
        se->in_byte[1] = (uint16_t)(v & 0xffu);
    }
    se->in_ready = 1;
}

static int sim_read(void *ctx, uint32_t pa, uint32_t *v)
{
    sim_t *s = ctx;
    ++s->reads;
    if (s->fail_read_at == s->reads) return -1;
    if (s->ones_read_at == s->reads) { *v = 0xffffffffu; return 0; }
    if (pa == 0x01845004u) { *v = s->vote; return 0; }
    if (pa == 0x01801008u) { *v = s->ahb; return 0; }
    if (pa == 0x01805004u) { *v = s->q4rcg; return 0; }
    if (pa == 0x01805020u) { *v = s->q4cbcr; return 0; }
    if (pa == 0x01807000u) { *v = s->q6cmd; return 0; }
    if (pa == 0x01807004u) { *v = s->q6cfg; return 0; }
    if (pa == 0x01807020u) { *v = s->q6cbcr; return 0; }
    if (pa >= 0x01000000u && pa < 0x01020000u && !(pa & 0xfffu)) {
        *v = s->tlmm[(pa - 0x01000000u) >> 12];
        return 0;
    }
    if ((pa & ~0xfffu) == 0x078b8000u || (pa & ~0xfffu) == 0x078ba000u) {
        int six = (pa & ~0xfffu) == 0x078ba000u;
        se_t *se = six ? &s->se6 : &s->se4;
        uint32_t off = pa & 0xfffu;
        if (!se_clocked(s, six)) { ++s->violations; *v = 0; return 0; }
        switch (off) {
        case 0x004: *v = se->state; return 0;
        case 0x018: *v = se->in_ready ? 1u << 5 : 0u; return 0;
        case 0x01c: *v = se->err_flags; return 0;
        case 0x030: *v = six ? s->hwver6 : s->hwver4; return 0;
        case 0x218:
            if (!se->in_ready) ++s->violations;
            *v = (uint32_t)(se->in_byte[0] & 0xffu) | 0x0500u |
                 ((uint32_t)(se->in_byte[1] & 0xffu) << 16) | 0x05000000u;
            if (s->all_ones_smb && !six) *v = 0xffffffffu;
            se->in_ready = 0;
            return 0;
        case 0x404: *v = se->status | (s->bus_busy ? 1u << 8 : 0u); return 0;
        default: break;
        }
    }
    ++s->violations;
    *v = 0;
    return 0;
}

static int sim_write(void *ctx, uint32_t pa, uint32_t val)
{
    sim_t *s = ctx;
    ++s->writes;
    if (s->fail_write_at == s->writes) return -1;
    if (s->writes <= WLOG) { s->wpa[s->writes - 1] = pa; s->wval[s->writes - 1] = val; }
    if (pa == 0x01807004u) { s->q6cfg = val; return 0; }
    if (pa == 0x01807000u) {
        s->q6cmd = (s->q6cmd & 0x80000000u) | (val & 2u);
        if (s->rcg_never_update) s->q6cmd |= 1u;
        return 0;
    }
    if (pa == 0x01807020u) {
        s->q6cbcr = (val & 1u) ? (s->q6_never_on ? 0x80000001u : 0x00000001u) : 0x80000000u;
        return 0;
    }
    if (pa == 0x01016000u || pa == 0x01017000u) {
        s->tlmm[(pa - 0x01000000u) >> 12] = val;
        return 0;
    }
    if ((pa & ~0xfffu) == 0x078b8000u || (pa & ~0xfffu) == 0x078ba000u) {
        int six = (pa & ~0xfffu) == 0x078ba000u;
        se_t *se = six ? &s->se6 : &s->se4;
        uint32_t off = pa & 0xfffu;
        if (!se_clocked(s, six)) { ++s->violations; return 0; }
        switch (off) {
        case 0x000:
            se->config = val;
            if (val) se->state |= 0x10u; else se->state &= ~0x10u;
            return 0;
        case 0x004:
            if (s->stuck_pause && (se->state & 3u) == 3u && val == 1u) return 0;
            se->state = (se->state & ~3u) | val;
            if (val == 1u && se->nout) run_transfer(s, se, six);
            return 0;
        case 0x008: se->io_mode = val; return 0;
        case 0x00c: memset(se, 0, sizeof(*se)); se->state = 0x4u; return 0;
        case 0x018: return 0;
        case 0x01c: se->err_flags &= ~val; return 0;
        case 0x020: return 0;
        case 0x110:
            if ((se->state & 3u) != 3u || se->nout >= 2) { ++s->violations; return 0; }
            se->out[se->nout++] = val;
            return 0;
        case 0x208: se->mx_read = val; return 0;
        case 0x400: se->clk_ctl = val; return 0;
        case 0x404: se->status &= ~val; return 0;
        default: break;
        }
    }
    ++s->violations; /* any store outside the expected set */
    return 0;
}

static void sim_delay(void *ctx, uint32_t us) { (void)ctx; (void)us; }

static void sim_emit(void *ctx, const char *line)
{
    sim_t *s = ctx;
    if (s->nlines < 4) snprintf(s->lines[s->nlines++], sizeof(s->lines[0]), "%s", line);
}

static y35a_q46_ops_t mkops(sim_t *s)
{
    y35a_q46_ops_t o = { s, sim_read, sim_write, sim_delay, sim_emit };
    return o;
}

static int count_writes(const sim_t *s, uint32_t pa)
{
    int i, n = 0;
    for (i = 0; i < s->writes && i < WLOG; ++i) n += s->wpa[i] == pa;
    return n;
}

static int writes_in(const sim_t *s, uint32_t lo, uint32_t hi)
{
    int i, n = 0;
    for (i = 0; i < s->writes && i < WLOG; ++i) n += s->wpa[i] >= lo && s->wpa[i] < hi;
    return n;
}

/* No chip ever gets anything but its address plus an allowed pointer. */
static void check_wire(const sim_t *s)
{
    int i;
    for (i = 0; i < s->nx; ++i) {
        const xfer_t *x = &s->x[i];
        if (x->addr7 == 0x57u) {
            CHECK(x->reg <= 0x0f || (x->reg >= 0x35 && x->reg <= 0x39) || x->reg == 0x3d);
            CHECK(x->len == 1);
        } else {
            CHECK(x->addr7 == 0x34);
            CHECK(x->reg == 0x03 || x->reg == 0x00);
            CHECK(x->reg != 0x0b && x->reg != 0x80 && x->reg != 0x62);
            CHECK(x->len == 2);
        }
    }
}

static int restored(const sim_t *s, const sim_t *before)
{
    return s->q6cbcr == before->q6cbcr && s->tlmm[22] == before->tlmm[22] &&
           s->tlmm[23] == before->tlmm[23];
}

/* ------------------------------------------------------------------------- */
static void test_mask_gates(void)
{
    static sim_t s;
    y35a_q46_ops_t o;
    const uint32_t off[] = {0u, 0x01u, 0x0fu, 0x1fu, 0x200u};
    unsigned i;
    for (i = 0; i < sizeof(off) / sizeof(off[0]); ++i) {
        sim_init(&s);
        o = mkops(&s);
        y35a_q46_run(&o, off[i]);
        CHECK(s.reads == 0 && s.writes == 0 && s.nlines == 0);
    }
}

static uint32_t pm_value;
static y35a_live53_bool_t pm_parse(const char *name, void *value, int max)
{
    if (strcmp(name, "y35a_l53") != 0 || max != 4) return 0;
    memcpy(value, &pm_value, 4);
    return 1;
}

static uint32_t mask_of(const char *args, uint32_t kernel_value)
{
    char buf[256];
    memset(buf, 0, sizeof(buf));
    snprintf(buf, sizeof(buf), "%s", args);
    pm_value = kernel_value;
    return y35a_live53_v6_mask_agreed(buf, sizeof(buf), pm_parse);
}

static void test_parser(void)
{
    uint32_t v;
    char buf[64];
    for (v = 1; v <= 1100; ++v) {
        uint32_t want = (v <= 1023 && !(v & 0x20u)) ? v : 0u;
        snprintf(buf, sizeof(buf), "serial=3 y35a_l53=%u x=1", v);
        CHECK(mask_of(buf, v) == want);
    }
    CHECK(mask_of("y35a_l53=463", 463) == 463);
    CHECK(mask_of("y35a_l53=975", 975) == 975);
    CHECK(mask_of("y35a_l53=15", 15) == 15);
    CHECK(mask_of("y35a_l53=0", 0) == 0);
    CHECK(mask_of("y35a_l53=0463", 463) == 0);
    CHECK(mask_of("y35a_l53=0x1cf", 463) == 0);
    CHECK(mask_of("y35a_l53=463 y35a_l53=463", 463) == 0);
    CHECK(mask_of("y35a_l53=10000", 10000) == 0);
    CHECK(mask_of("y35a_l53=4294967759", 463) == 0);
    CHECK(mask_of("y35a_l53=463", 15) == 0);
    CHECK(mask_of("y35a_l53=", 0) == 0);
    CHECK(mask_of("y35a_l53", 0) == 0);
    CHECK(mask_of("xy35a_l53=463", 463) == 0);
}

static void test_smb_happy(void)
{
    static sim_t s;
    static y35a_q46_smb_report_t rep;
    y35a_q46_run_t r;
    y35a_q46_ops_t o;
    y35a_q46_line_t line;
    int i;

    sim_init(&s);
    o = mkops(&s);
    CHECK(y35a_q46_run_smb358(&o, 0x100u, &rep, &r) == Y35A_Q46_OK);
    CHECK(s.violations == 0 && r.refused == 0);
    CHECK(rep.n == 27 && s.nx == 27);
    for (i = 0; i < 16; ++i) CHECK(s.x[i].reg == i);
    for (i = 0; i < 5; ++i) CHECK(s.x[16 + i].reg == 0x35 + i && s.x[21 + i].reg == 0x35 + i);
    CHECK(s.x[26].reg == 0x3d);
    CHECK(s.x[0].clk_ctl == ((3u << 8) | 93u));
    CHECK(rep.value[0] == 3 && rep.value[15] == (uint8_t)(15 * 7 + 3));
    CHECK(rep.value[16] == 0xa0 && rep.value[21] == 0x00);
    /* No store outside the QUP4 controller; no data-count register for writes. */
    CHECK(writes_in(&s, 0x078b8000u, 0x078b8600u) == s.writes);
    CHECK(count_writes(&s, 0x078b8100u) == 0);
    CHECK(count_writes(&s, 0x078b8110u) == 54);
    CHECK(s.wpa[s.writes - 1] == 0x078b800cu); /* ends with SW_RESET */
    check_wire(&s);
    y35a_q46_smb_format(&line, &rep);
    CHECK(strncmp(line.text, "Y35A-SMB358: rc=0 n=27 r00=030a11", 33) == 0);
    CHECK(strstr(line.text, " r35=a0a1a2a3a4/0000000000 r3d=") != NULL);
    CHECK(strlen(line.text) <= 120);

    /* An IN word of all ones is data, not a dead bus. */
    sim_init(&s);
    s.all_ones_smb = 1;
    o = mkops(&s);
    CHECK(y35a_q46_run_smb358(&o, 0x100u, &rep, &r) == Y35A_Q46_OK);
    CHECK(rep.n == 27 && rep.value[0] == 0xff && rep.value[26] == 0xff);

    /* 50 MHz or unknown root must never raise the bus above 100 kHz. */
    sim_init(&s);
    s.q4rcg = 0x0000010fu;
    o = mkops(&s);
    CHECK(y35a_q46_run_smb358(&o, 0x100u, &rep, &r) == Y35A_Q46_OK);
    CHECK(s.x[0].clk_ctl == ((3u << 8) | 247u));
}

static int smb_rc(sim_t *s, y35a_q46_smb_report_t *rep)
{
    y35a_q46_run_t r;
    y35a_q46_ops_t o = mkops(s);
    y35a_q46_line_t line;
    int rc = y35a_q46_run_smb358(&o, 0x100u, rep, &r);
    y35a_q46_smb_format(&line, rep);
    CHECK(strlen(line.text) <= 120);
    CHECK(strncmp(line.text, "Y35A-SMB358:", 12) == 0);
    CHECK(s->violations == 0);
    check_wire(s);
    return rc;
}

static void test_smb_failures(void)
{
    static sim_t s;
    static y35a_q46_smb_report_t rep;

    sim_init(&s); s.vote = 0;
    CHECK(smb_rc(&s, &rep) == Y35A_Q46_ERR_BUS_CLOCK && s.writes == 0 && s.reads == 1);
    sim_init(&s); s.ahb = 0x80000000u;
    CHECK(smb_rc(&s, &rep) == Y35A_Q46_ERR_BUS_CLOCK && s.writes == 0 && s.reads == 2);
    sim_init(&s); s.q4cbcr = 0x80000000u;
    CHECK(smb_rc(&s, &rep) == Y35A_Q46_ERR_APPS_CLOCK && s.writes == 0 && s.reads == 3);
    sim_init(&s); s.tlmm[14] = 0x1u;
    CHECK(smb_rc(&s, &rep) == Y35A_Q46_ERR_PINMUX && s.writes == 0 && rep.hw_version == 0);
    sim_init(&s); s.hwver4 = 0x10010000u;
    CHECK(smb_rc(&s, &rep) == Y35A_Q46_ERR_HW_VERSION && s.writes == 0);
    sim_init(&s); s.bus_busy = 1;
    CHECK(smb_rc(&s, &rep) == Y35A_Q46_ERR_BUS_BUSY && s.writes == 0);
    sim_init(&s); s.smb_nack_index = 1;
    CHECK(smb_rc(&s, &rep) == Y35A_Q46_ERR_NACK && rep.n == 0 && s.nx == 1);
    CHECK((rep.i2c_status & (1u << 3)) != 0);
    sim_init(&s); s.smb_nack_index = 20;
    CHECK(smb_rc(&s, &rep) == Y35A_Q46_ERR_NACK && rep.n == 19 && s.nx == 20);
    sim_init(&s); s.never_in = 1;
    CHECK(smb_rc(&s, &rep) == Y35A_Q46_ERR_IN_TIMEOUT && rep.n == 0 && s.nx == 1);
    /* A controller that stays PAUSEd must not pass as RUN. */
    sim_init(&s); s.stuck_pause = 1;
    CHECK(smb_rc(&s, &rep) == Y35A_Q46_ERR_STATE && rep.n == 0 && s.nx == 0);
}

static int tfa_rc(sim_t *s, uint32_t mask, y35a_q46_tfa_report_t *rep)
{
    y35a_q46_run_t r;
    y35a_q46_ops_t o = mkops(s);
    y35a_q46_line_t line;
    int rc = y35a_q46_run_tfa9897(&o, mask, rep, &r);
    y35a_q46_tfa_format(&line, rep, (mask & 0x80u) != 0u);
    CHECK(strlen(line.text) <= 120);
    CHECK(strncmp(line.text, "Y35A-TFA9897:", 13) == 0);
    CHECK(s->violations == 0);
    CHECK(count_writes(s, 0x078ba100u) == 0);
    check_wire(s);
    return rc;
}

static void test_tfa_clock_only(void)
{
    static sim_t s, before;
    static y35a_q46_tfa_report_t rep;

    sim_init(&s); before = s;
    CHECK(tfa_rc(&s, 0x40u, &rep) == Y35A_Q46_OK);
    CHECK(rep.hw_version == 0x20040000u && s.nx == 0);
    CHECK(rep.rcg_before == 0x10bu && rep.rcg_after == 1u && s.q6cfg == 1u);
    CHECK(rep.cbcr_before == 0x80000000u && rep.cbcr_on == 1u);
    CHECK(s.writes == 4); /* CFG, CMD, CBCR on, CBCR off */
    CHECK(s.wpa[0] == 0x01807004u && s.wval[0] == 1u);
    CHECK(s.wpa[1] == 0x01807000u && s.wval[1] == 1u);
    CHECK(s.wpa[2] == 0x01807020u && s.wval[2] == 1u);
    CHECK(s.wpa[3] == 0x01807020u && s.wval[3] == 0u);
    CHECK(restored(&s, &before));
    CHECK(strcmp(rep.stage, "done") == 0);

    /* Already on XO: the RCG is not written at all. */
    sim_init(&s); s.q6cfg = 0u; before = s;
    CHECK(tfa_rc(&s, 0x40u, &rep) == Y35A_Q46_OK);
    CHECK(count_writes(&s, 0x01807004u) == 0 && count_writes(&s, 0x01807000u) == 0);
    CHECK(s.writes == 2 && restored(&s, &before));

    /* Branch already on and on XO: use it, leave it on. */
    sim_init(&s); s.q6cfg = 1u; s.q6cbcr = 1u; s.q6cmd = 0u; before = s;
    CHECK(tfa_rc(&s, 0x40u, &rep) == Y35A_Q46_OK && s.writes == 0 && s.q6cbcr == 1u);

    /* Branch on but not on XO: somebody else's clock, no store. */
    sim_init(&s); s.q6cbcr = 1u;
    CHECK(tfa_rc(&s, 0x40u, &rep) == Y35A_Q46_ERR_RCG && s.writes == 0);

    sim_init(&s); s.rcg_never_update = 1; before = s;
    CHECK(tfa_rc(&s, 0x40u, &rep) == Y35A_Q46_ERR_RCG);
    CHECK(count_writes(&s, 0x01807020u) == 0 && restored(&s, &before));

    sim_init(&s); s.q6_never_on = 1; before = s;
    CHECK(tfa_rc(&s, 0x40u, &rep) == Y35A_Q46_ERR_CBCR);
    CHECK(s.q6cbcr == 0x80000000u && writes_in(&s, 0x078ba000u, 0x078ba600u) == 0);

    sim_init(&s); s.q6cbcr = 0x80004220u;
    CHECK(tfa_rc(&s, 0x40u, &rep) == Y35A_Q46_ERR_CBCR && s.writes == 0);
    sim_init(&s); s.vote = 0;
    CHECK(tfa_rc(&s, 0x40u, &rep) == Y35A_Q46_ERR_BUS_CLOCK && s.writes == 0);
    sim_init(&s); s.ahb = 0x80000000u;
    CHECK(tfa_rc(&s, 0x40u, &rep) == Y35A_Q46_ERR_BUS_CLOCK && s.writes == 0);
    sim_init(&s); s.hwver6 = 0x30000000u; before = s;
    CHECK(tfa_rc(&s, 0x40u, &rep) == Y35A_Q46_ERR_HW_VERSION && restored(&s, &before));

    sim_init(&s);
    CHECK(tfa_rc(&s, 0x80u, &rep) == Y35A_Q46_ERR_NEEDS_CLK && s.reads == 0 && s.writes == 0);
    sim_init(&s);
    CHECK(tfa_rc(&s, 0x280u, &rep) == Y35A_Q46_ERR_NEEDS_CLK && s.reads == 0 && s.writes == 0);
}

static void test_tfa_identity(void)
{
    static sim_t s, before;
    static y35a_q46_tfa_report_t rep;

    /* Without bit 0x200 the pads are never written. */
    sim_init(&s); before = s;
    CHECK(tfa_rc(&s, 0xc0u, &rep) == Y35A_Q46_ERR_PINMUX && s.nx == 0);
    CHECK(count_writes(&s, 0x01016000u) == 0 && count_writes(&s, 0x01017000u) == 0);
    CHECK(writes_in(&s, 0x078ba000u, 0x078ba600u) == 0 && restored(&s, &before));

    /* Pads already on I2C6: no bit 0x200 needed, and still no TLMM store. */
    sim_init(&s); s.tlmm[22] = s.tlmm[23] = 0x8u; before = s;
    CHECK(tfa_rc(&s, 0xc0u, &rep) == Y35A_Q46_OK);
    CHECK(count_writes(&s, 0x01016000u) == 0 && restored(&s, &before));
    CHECK(rep.rev1 == 0x1297u && rep.rev2 == 0x1297u && rep.status == 0x8a5au);
    CHECK(s.nx == 3 && s.x[0].reg == 3 && s.x[1].reg == 3 && s.x[2].reg == 0);
    CHECK(s.x[0].clk_ctl == ((3u << 8) | 93u));

    /* Pinmux allowed: mux, read, restore. */
    sim_init(&s); before = s;
    CHECK(tfa_rc(&s, 0x2c0u, &rep) == Y35A_Q46_OK && s.nx == 3);
    CHECK(count_writes(&s, 0x01016000u) == 2 && count_writes(&s, 0x01017000u) == 2);
    CHECK(rep.pins_written == 1 && restored(&s, &before));
    CHECK(rep.have_status == 1 && strcmp(rep.stage, "done") == 0);
    CHECK(s.wpa[s.writes - 1] == 0x01807020u && s.wval[s.writes - 1] == 0u);

    /* A pad that belongs to another function is left alone. */
    sim_init(&s); s.tlmm[22] = 0x4u; before = s;
    CHECK(tfa_rc(&s, 0x2c0u, &rep) == Y35A_Q46_ERR_PINMUX);
    CHECK(count_writes(&s, 0x01016000u) == 0 && restored(&s, &before));

    sim_init(&s); s.rev[0] = s.rev[1] = 0x1280u; before = s;
    CHECK(tfa_rc(&s, 0x2c0u, &rep) == Y35A_Q46_ERR_REV_MISMATCH);
    CHECK(s.nx == 2 && !rep.have_status && restored(&s, &before));
    sim_init(&s); s.rev[1] = 0x2297u; before = s;
    CHECK(tfa_rc(&s, 0x2c0u, &rep) == Y35A_Q46_ERR_REV_UNSTABLE);
    CHECK(s.nx == 2 && restored(&s, &before));
    sim_init(&s); s.tfa_absent = 1; before = s;
    CHECK(tfa_rc(&s, 0x2c0u, &rep) == Y35A_Q46_ERR_NACK && s.nx == 1 && restored(&s, &before));
    sim_init(&s); s.never_in = 1; before = s;
    CHECK(tfa_rc(&s, 0x2c0u, &rep) == Y35A_Q46_ERR_IN_TIMEOUT && restored(&s, &before));
    sim_init(&s); s.stuck_pause = 1; before = s;
    CHECK(tfa_rc(&s, 0x2c0u, &rep) == Y35A_Q46_ERR_STATE && s.nx == 0 && restored(&s, &before));
    sim_init(&s); s.bus_busy = 1; before = s;
    CHECK(tfa_rc(&s, 0x2c0u, &rep) == Y35A_Q46_ERR_BUS_BUSY && s.nx == 0);
    CHECK(count_writes(&s, 0x01016000u) == 0 && restored(&s, &before));
}

/* One fault at every access position, for every kind of fault. */
static void sweep(uint32_t mask, int kind)
{
    static sim_t s, clean, before;
    y35a_q46_ops_t o;
    y35a_q46_run_t r;
    static y35a_q46_smb_report_t smb;
    static y35a_q46_tfa_report_t tfa;
    int total, k, rc;
    const int six = (mask & 0x40u) != 0u;

    sim_init(&clean);
    o = mkops(&clean);
    rc = six ? y35a_q46_run_tfa9897(&o, mask, &tfa, &r)
             : y35a_q46_run_smb358(&o, mask, &smb, &r);
    CHECK(rc == Y35A_Q46_OK);
    total = kind == 2 ? clean.writes : clean.reads;

    for (k = 1; k <= total; ++k) {
        sim_init(&s);
        before = s;
        if (kind == 0) s.fail_read_at = k;
        else if (kind == 1) s.ones_read_at = k;
        else s.fail_write_at = k;
        o = mkops(&s);
        rc = six ? y35a_q46_run_tfa9897(&o, mask, &tfa, &r)
                 : y35a_q46_run_smb358(&o, mask, &smb, &r);
        CHECK(s.violations == 0);
        CHECK(r.refused == 0);
        check_wire(&s);
        if (six && rc == Y35A_Q46_OK) CHECK(restored(&s, &before));
        /* A read fault must never leave pads muxed or our branch enabled. */
        if (six && kind != 2) {
            CHECK(s.tlmm[22] == before.tlmm[22] && s.tlmm[23] == before.tlmm[23]);
            CHECK(s.q6cbcr == before.q6cbcr);
        }
        /* A single failed store can only stay dirty if it was the restore. */
        if (six && kind == 2 && !restored(&s, &before)) CHECK(rc != Y35A_Q46_OK);
    }
}

static void test_fault_sweeps(void)
{
    int kind;
    for (kind = 0; kind < 3; ++kind) {
        sweep(0x100u, kind);
        sweep(0x2c0u, kind);
        sweep(0x40u, kind);
    }
}

/* Drive the store and load choke points directly with forbidden accesses. */
static void test_allow_lists(void)
{
    static sim_t s;
    y35a_q46_ops_t o;
    y35a_q46_run_t r;
    const uint32_t bad_pa[] = {0x01845004u, 0x01801008u, 0x01805004u, 0x01805020u,
        0x01807000u, 0x01807004u, 0x01807020u, 0x01016000u, 0x01002000u, 0x0100e000u,
        0x078ba000u, 0x078b8100u, 0x078b8200u, 0x078b8030u, 0x0200f000u, 0x02c00000u};
    unsigned i, reg;
    uint8_t out[2];

    sim_init(&s);
    o = mkops(&s);
    memset(&r, 0, sizeof(r));
    r.ops = &o; r.probe = Y35A_Q46_PROBE_SMB358; r.base = 0x078b8000u; r.addr7 = 0x57;
    for (i = 0; i < sizeof(bad_pa) / sizeof(bad_pa[0]); ++i) {
        CHECK(y35a_q46_wr(&r, bad_pa[i], 1u) == Y35A_Q46_ERR_WRITE);
    }
    CHECK(s.writes == 0);

    /* FIFO guard: not armed, wrong shape, data bytes, third word. */
    CHECK(y35a_q46_wr(&r, 0x078b8110u, 0x020001aeu) == Y35A_Q46_ERR_WRITE);
    r.wire_armed = 1; r.len = 1; r.wire_word = 0;
    CHECK(!y35a_q46_fifo_allowed(&r, 0x030001aeu)); /* WRITE_LAST tag */
    CHECK(!y35a_q46_fifo_allowed(&r, 0x023001aeu)); /* pointer 0x30 */
    CHECK(!y35a_q46_fifo_allowed(&r, 0x020001afu)); /* read address first */
    CHECK(!y35a_q46_fifo_allowed(&r, 0x02000168u)); /* other chip */
    CHECK(y35a_q46_fifo_allowed(&r, 0x020001aeu));
    r.wire_word = 1;
    CHECK(!y35a_q46_fifo_allowed(&r, 0x025501aeu)); /* a data byte after the pointer */
    CHECK(!y35a_q46_fifo_allowed(&r, 0x030001afu));
    CHECK(!y35a_q46_fifo_allowed(&r, 0x040201afu)); /* longer than armed */
    CHECK(y35a_q46_fifo_allowed(&r, 0x040101afu));
    r.wire_word = 2;
    CHECK(!y35a_q46_fifo_allowed(&r, 0x040101afu));
    CHECK(!y35a_q46_fifo_allowed(&r, 0x020001aeu));

    /* Every pointer value through the transfer entry point. */
    memset(&r, 0, sizeof(r));
    r.ops = &o; r.probe = Y35A_Q46_PROBE_TFA9897; r.base = 0x078ba000u; r.addr7 = 0x34;
    for (reg = 0; reg < 256; ++reg) {
        int ok = reg == 0x03 || reg == 0x00;
        CHECK(y35a_q46_pointer_allowed(Y35A_Q46_PROBE_TFA9897, (uint8_t)reg) == ok);
        if (!ok) {
            CHECK(y35a_q46_read_reg(&r, (uint8_t)reg, 2u, 0x35du, out) == Y35A_Q46_ERR_WRITE);
        }
    }
    CHECK(s.writes == 0 && s.reads == 0);
    CHECK(!y35a_q46_pointer_allowed(Y35A_Q46_PROBE_TFA9897, 0x0b));
    CHECK(!y35a_q46_pointer_allowed(Y35A_Q46_PROBE_TFA9897, 0x80));
    CHECK(!y35a_q46_pointer_allowed(Y35A_Q46_PROBE_TFA9897, 0x62));

    /* TFA9897 side: only the exact clock words, pads only when allowed. */
    CHECK(y35a_q46_wr(&r, 0x01807004u, 0x10bu) == Y35A_Q46_ERR_WRITE);
    CHECK(y35a_q46_wr(&r, 0x01807004u, 0u) == Y35A_Q46_ERR_WRITE);
    CHECK(y35a_q46_wr(&r, 0x01807000u, 0u) == Y35A_Q46_ERR_WRITE);
    CHECK(y35a_q46_wr(&r, 0x01807020u, 3u) == Y35A_Q46_ERR_WRITE);
    CHECK(y35a_q46_wr(&r, 0x01801008u, 1u) == Y35A_Q46_ERR_WRITE);
    CHECK(y35a_q46_wr(&r, 0x01845004u, 0x400u) == Y35A_Q46_ERR_WRITE);
    CHECK(y35a_q46_wr(&r, 0x01016000u, 0x8u) == Y35A_Q46_ERR_WRITE);
    r.pinmux_allowed = 1;
    CHECK(y35a_q46_wr(&r, 0x01016000u, 0x8u) == Y35A_Q46_ERR_WRITE); /* not saved yet */
    r.pins_saved = 1; r.saved_cfg[0] = 1u; r.saved_cfg[1] = 2u;
    CHECK(y35a_q46_wr(&r, 0x01016000u, 0x200u) == Y35A_Q46_ERR_WRITE);
    CHECK(y35a_q46_wr(&r, 0x01002000u, 0x8u) == Y35A_Q46_ERR_WRITE); /* GPIO2 amp reset */
    CHECK(s.writes == 0);
    {
        uint32_t v;
        CHECK(y35a_q46_rd(&r, 0x01002000u, &v) == Y35A_Q46_ERR_READ);
        CHECK(y35a_q46_rd(&r, 0x078b8004u, &v) == Y35A_Q46_ERR_READ);
        CHECK(s.reads == 0);
    }
}

static void test_run_lines(void)
{
    static sim_t s;
    y35a_q46_ops_t o;

    sim_init(&s);
    o = mkops(&s);
    y35a_q46_run(&o, 463u);
    CHECK(s.nlines == 2 && s.violations == 0);
    CHECK(strncmp(s.lines[0], "Y35A-SMB358: rc=0 n=27 ", 23) == 0);
    CHECK(strncmp(s.lines[1], "Y35A-TFA9897: rc=-6206 st=pin ", 30) == 0);
    CHECK(strlen(s.lines[0]) <= 120 && strlen(s.lines[1]) <= 120);
    printf("  sample %s\n  sample %s\n", s.lines[0], s.lines[1]);

    sim_init(&s);
    o = mkops(&s);
    y35a_q46_run(&o, 975u);
    CHECK(s.nlines == 2 && strncmp(s.lines[1], "Y35A-TFA9897: rc=0 st=done ", 27) == 0);
    CHECK(strstr(s.lines[1], " rev=1297/1297 sts=8a5a") != NULL);
    CHECK(strlen(s.lines[1]) <= 120);
    printf("  sample %s\n", s.lines[1]);

    sim_init(&s); s.vote = 0;
    o = mkops(&s);
    y35a_q46_run(&o, 975u);
    CHECK(s.nlines == 2 && s.writes == 0);
    CHECK(strlen(s.lines[0]) <= 120 && strlen(s.lines[1]) <= 120);
    printf("  sample %s\n", s.lines[0]);
}

static uint32_t map_calls;
static uint8_t map_arena[Y35A_Q46_PAGES][0x1000];
static uintptr_t fake_map(uint32_t phys, uint32_t size)
{
    CHECK((phys & 0xfffu) == 0u && size == 0x1000u);
    return map_calls < Y35A_Q46_PAGES ? (uintptr_t)map_arena[map_calls++] : 0u;
}

static void test_mmio_adapter(void)
{
    y35a_q46_mmio_t m;
    uint32_t v = 0, i;
    memset(&m, 0, sizeof(m));
    m.map = fake_map;
    CHECK(y35a_q46_mmio_write32(&m, 0x01807020u, 0x1234u) == 0);
    CHECK(y35a_q46_mmio_read32(&m, 0x01807020u, &v) == 0 && v == 0x1234u && map_calls == 1);
    CHECK(y35a_q46_mmio_read32(&m, 0x01807022u, &v) != 0);
    for (i = 1; i < Y35A_Q46_PAGES; ++i) {
        CHECK(y35a_q46_mmio_read32(&m, 0x02000000u + i * 0x1000u, &v) == 0);
    }
    CHECK(y35a_q46_mmio_read32(&m, 0x03000000u, &v) != 0 && map_calls == Y35A_Q46_PAGES);
}

int main(void)
{
    test_mask_gates();
    test_parser();
    test_smb_happy();
    test_smb_failures();
    test_tfa_clock_only();
    test_tfa_identity();
    test_fault_sweeps();
    test_allow_lists();
    test_run_lines();
    test_mmio_adapter();
    printf("checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}
