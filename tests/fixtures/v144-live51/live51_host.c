#include "y35a_live51_ro_probes_v144.h"
#include "y35a_live51_ro_probes_v144.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef LIVE51_JOINT
#include "y35a_smb358_status_ro_v144.h"
#include "y35a_pd1502_ocv_raw_probe_v143.h"
#include "y35a_pm8916_cdc_ro_probe_v144.h"
#include "y35a_sdcc2_gpio38_cd_ro_v144.h"
#include "y35a_sdcc2_gpio38_cd_ro_v144.h"
#include "y35a_pm8916_cdc_ro_probe_v144.h"
#include "y35a_pd1502_ocv_raw_probe_v143.h"
#include "y35a_smb358_status_ro_v144.h"
#endif

static size_t assertions;
#define CHECK(expr) do { \
    ++assertions; \
    if (!(expr)) { \
        fprintf(stderr, "CHECK line %d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); \
    } \
} while (0)

static const char token[] = "y35a_live51_ro=1";
typedef struct {
    unsigned calls[4];
    int last_group;
    int fail_group;
    unsigned fail_index;
    int error;
    int unstable;
    uint16_t pair;
    uint32_t gpio;
    int reenter;
    y35a_live51_ro_v144_capture_t *capture;
    y35a_live51_ro_v144_ops_t *ops;
} mock_t;

static int visit(mock_t *m, int group, unsigned index)
{
    CHECK(group >= m->last_group);
    m->last_group = group;
    ++m->calls[group];
    if (m->reenter != 0) {
        m->reenter = 0;
        CHECK(y35a_live51_ro_v144_run(m->ops, token, sizeof(token) - 1u, m->capture) ==
              Y35A_LIVE51_RO_V144_ALREADY);
    }
    return group == m->fail_group && index == m->fail_index ? m->error : 0;
}

static int mock_i2c(void *ctx, uint8_t bus, uint8_t addr, uint8_t reg, uint8_t *out)
{
    mock_t *m = (mock_t *)ctx;
    unsigned n = m->calls[0];
    int error;
    CHECK(bus == 4u && addr == 0x57u && n < 2u && reg == 0x3du + n);
    CHECK(out != NULL);
    error = visit(m, 0, n);
    *out = error != 0 ? 0xeeu : (n == 0u ? 0x06u : 0x04u);
    return error;
}

static int mock_spmi(void *ctx, uint8_t sid, uint16_t reg, uint8_t *out)
{
    static const uint16_t cdc_addr[4] = {0xf004u, 0xf005u, 0xf104u, 0xf105u};
    mock_t *m = (mock_t *)ctx;
    unsigned n;
    int error;
    CHECK(out != NULL);
    if (sid == 0u) {
        n = m->calls[1];
        CHECK(n < 6u && reg == 0x406au + n % 2u);
        error = visit(m, 1, n);
        *out = (uint8_t)(n % 2u == 0u ? m->pair & 255u : m->pair >> 8);
        if (m->unstable == (int)n) *out ^= 1u;
    } else {
        n = m->calls[2];
        CHECK(sid == 1u && n < 4u && reg == cdc_addr[n]);
        error = visit(m, 2, n);
        *out = (uint8_t)(n + 1u);
    }
    if (error != 0) *out = 0xeeu;
    return error;
}

static int mock_gpio(void *ctx, uint32_t *out)
{
    mock_t *m = (mock_t *)ctx;
    int error;
    CHECK(out != NULL && m->calls[3] == 0u);
    error = visit(m, 3, 0u);
    *out = error != 0 ? UINT32_MAX : m->gpio;
    return error;
}

static void reset(mock_t *m, y35a_live51_ro_v144_capture_t *c, y35a_live51_ro_v144_ops_t *ops)
{
    memset(m, 0, sizeof(*m)); memset(c, 0, sizeof(*c));
    m->last_group = -1; m->fail_group = -1; m->unstable = -1;
    m->error = INT_MIN; m->pair = 0x312cu;
    ops->ctx = m; ops->i2c_read8 = mock_i2c; ops->spmi_read8 = mock_spmi;
    ops->gpio38_read32 = mock_gpio; m->capture = c; m->ops = ops;
}

static void test_tokens_and_gates(void)
{
    static const char *const bad[] = {
        "", " ", "y35a_live51_ro", "y35a_live51_ro=", "y35a_live51_ro=0",
        "y35a_live51_ro=01", "y35a_live51_ro=+1", "y35a_live51_ro=-1",
        "y35a_live51_ro=2", "y35a_live51_ro=1x", "xy35a_live51_ro=1",
        "y35a_live51_ro=1,foo", "y35a_live51_ro =1", "Y35A_live51_ro=1",
        "y35a_live51_ro=1 y35a_live51_ro=1",
        "y35a_live51_ro=0 y35a_live51_ro=1",
        "y35a_live51_ro=1 y35a_live51_ro=0",
        "y35a_live51_ro=1 y35a_live51_ro",
        "y35a_live51_ro y35a_live51_ro=1", "\"y35a_live51_ro=1\""
    };
    static const char *const good[] = {
        "y35a_live51_ro=1", " y35a_live51_ro=1 ",
        "foo=2\ty35a_live51_ro=1\nbar=3", "\v\fy35a_live51_ro=1\r",
        "y35a_live51_ro_extra=0 y35a_live51_ro=1"
    };
    mock_t m; y35a_live51_ro_v144_capture_t c, before; y35a_live51_ro_v144_ops_t ops;
    size_t i;
    char exact[sizeof(token) - 1u];
    static const char nul_tail[] = "y35a_live51_ro=1\0other=1";
    CHECK(!y35a_live51_ro_v144_token(NULL, 0u));
    CHECK(!y35a_live51_ro_v144_token(token, 0u));
    memcpy(exact, token, sizeof(exact));
    CHECK(y35a_live51_ro_v144_token(exact, sizeof(exact)));
    CHECK(!y35a_live51_ro_v144_token(nul_tail, sizeof(nul_tail) - 1u));
    CHECK(!y35a_live51_ro_v144_token(token, sizeof(token)));
    for (i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        CHECK(!y35a_live51_ro_v144_token(bad[i], strlen(bad[i])));
        reset(&m, &c, &ops); memset(&c, 0xa5, sizeof(c)); memcpy(&before, &c, sizeof(c));
        CHECK(y35a_live51_ro_v144_run(&ops, bad[i], strlen(bad[i]), &c) == Y35A_LIVE51_RO_V144_GATED);
        CHECK(memcmp(&c, &before, sizeof(c)) == 0);
        CHECK(m.calls[0] + m.calls[1] + m.calls[2] + m.calls[3] == 0u);
    }
    for (i = 0u; i < sizeof(good) / sizeof(good[0]); ++i)
        CHECK(y35a_live51_ro_v144_token(good[i], strlen(good[i])));
    reset(&m, &c, &ops);
#if Y35A_LIVE51_RO_PROBES_V144_ENABLE == 0
    memset(&c, 0xa5, sizeof(c)); memcpy(&before, &c, sizeof(c));
    CHECK(y35a_live51_ro_v144_run(&ops, token, sizeof(token) - 1u, &c) == Y35A_LIVE51_RO_V144_GATED);
    CHECK(memcmp(&c, &before, sizeof(c)) == 0);
    CHECK(m.calls[0] + m.calls[1] + m.calls[2] + m.calls[3] == 0u);
    CHECK(y35a_live51_ro_v144_run(NULL, NULL, SIZE_MAX, NULL) == Y35A_LIVE51_RO_V144_GATED);
#else
    CHECK(y35a_live51_ro_v144_run(NULL, token, sizeof(token) - 1u, &c) == Y35A_LIVE51_RO_V144_BAD_ARGUMENT);
    CHECK(y35a_live51_ro_v144_run(&ops, token, sizeof(token) - 1u, NULL) == Y35A_LIVE51_RO_V144_BAD_ARGUMENT);
    CHECK(c.used == 0u && m.calls[0] == 0u);
#endif
}

#if Y35A_LIVE51_RO_PROBES_V144_ENABLE == 1
static void check_log(const y35a_live51_ro_v144_capture_t *c)
{
    size_t i; unsigned lines = 0u;
    CHECK(c->log_bytes == Y35A_LIVE51_RO_V144_LOG_BYTES && c->log_bytes < 384u);
    CHECK(strlen(c->log) == c->log_bytes && c->log[c->log_bytes] == '\0');
    for (i = 0u; i < c->log_bytes; ++i) {
        CHECK(c->log[i] == '\n' || (c->log[i] >= 32 && c->log[i] <= 126));
        if (c->log[i] == '\n') ++lines;
    }
    CHECK(lines == 4u);
}

static void emit(const char *name, const y35a_live51_ro_v144_capture_t *c)
{
    check_log(c); printf("CASE:%s\n", name);
    CHECK(fwrite(c->log, 1u, c->log_bytes, stdout) == c->log_bytes);
}

static void test_active(void)
{
    static const unsigned counts[4] = {2u, 6u, 4u, 1u};
    static const int errors[] = {INT_MIN, INT_MAX, -1, 1, -3905, -4005};
    mock_t m; y35a_live51_ro_v144_capture_t c, before; y35a_live51_ro_v144_ops_t ops;
    unsigned group, index; size_t e; uint32_t pair;
    reset(&m, &c, &ops); m.reenter = 1;
    CHECK(y35a_live51_ro_v144_run(&ops, token, sizeof(token) - 1u, &c) == Y35A_LIVE51_RO_V144_OK);
    CHECK(c.used == 1u && c.mask[0] == 3u && c.mask[1] == 63u && c.mask[2] == 15u && c.mask[3] == 1u);
    CHECK(c.ocv_le == 0x312cu && c.ocv_be == 0x2c31u);
    for (group = 0u; group < 4u; ++group) CHECK(m.calls[group] == counts[group] && c.status[group] == 0u);
    emit("success", &c); memcpy(&before, &c, sizeof(c));
    CHECK(y35a_live51_ro_v144_run(&ops, token, sizeof(token) - 1u, &c) == Y35A_LIVE51_RO_V144_ALREADY);
    CHECK(memcmp(&before, &c, sizeof(c)) == 0);
    for (group = 0u; group < 4u; ++group) CHECK(m.calls[group] == counts[group]);
    for (group = 0u; group < 4u; ++group) {
        for (index = 0u; index < counts[group]; ++index) {
            for (e = 0u; e < sizeof(errors) / sizeof(errors[0]); ++e) {
                unsigned g; char label[80];
                reset(&m, &c, &ops); m.fail_group = (int)group; m.fail_index = index; m.error = errors[e];
                CHECK(y35a_live51_ro_v144_run(&ops, token, sizeof(token) - 1u, &c) == Y35A_LIVE51_RO_V144_PARTIAL);
                CHECK(c.status[group] == Y35A_LIVE51_RO_V144_IO && c.error[group] == (uint32_t)errors[e]);
                CHECK(c.mask[group] == (1u << index) - 1u);
                for (g = 0u; g < 4u; ++g)
                    CHECK(m.calls[g] == (g == group ? index + 1u : counts[g]));
                if (group == 0u) CHECK(c.smb[index] == 0u);
                if (group == 1u) CHECK(c.ocv[index] == 0u && c.ocv_le == 0u && c.ocv_be == 0u);
                if (group == 2u) CHECK(c.cdc[index] == 0u);
                if (group == 3u) CHECK(c.gpio38_word == 0u);
                (void)snprintf(label, sizeof(label), "failure_%u_%u_%zu", group, index, e); emit(label, &c);
                CHECK(y35a_live51_ro_v144_run(&ops, token, sizeof(token) - 1u, &c) == Y35A_LIVE51_RO_V144_ALREADY);
            }
        }
    }
    for (index = 0u; index < 6u; ++index) {
        reset(&m, &c, &ops); m.unstable = (int)index;
        CHECK(y35a_live51_ro_v144_run(&ops, token, sizeof(token) - 1u, &c) == Y35A_LIVE51_RO_V144_PARTIAL);
        CHECK(c.status[1] == Y35A_LIVE51_RO_V144_UNSTABLE && c.mask[1] == 63u);
        CHECK(c.ocv_le == 0u && c.ocv_be == 0u && c.error[1] == 0u && m.calls[3] == 1u);
        emit("unstable", &c);
    }
    for (index = 0u; index < 8u; ++index) {
        reset(&m, &c, &ops);
        if ((index & 1u) == 0u) ops.i2c_read8 = NULL;
        if ((index & 2u) == 0u) ops.spmi_read8 = NULL;
        if ((index & 4u) == 0u) ops.gpio38_read32 = NULL;
        CHECK(y35a_live51_ro_v144_run(&ops, token, sizeof(token) - 1u, &c) ==
              (index == 7u ? Y35A_LIVE51_RO_V144_OK : Y35A_LIVE51_RO_V144_PARTIAL));
        CHECK(m.calls[0] == ((index & 1u) != 0u ? 2u : 0u));
        CHECK(m.calls[1] == ((index & 2u) != 0u ? 6u : 0u));
        CHECK(m.calls[2] == ((index & 2u) != 0u ? 4u : 0u));
        CHECK(m.calls[3] == ((index & 4u) != 0u ? 1u : 0u));
        if (ops.i2c_read8 == NULL) CHECK(c.status[0] == 4u && c.mask[0] == 0u);
        if (ops.spmi_read8 == NULL) CHECK(c.status[1] == 4u && c.status[2] == 4u);
        if (ops.gpio38_read32 == NULL) CHECK(c.status[3] == 4u && strstr(c.log, "l=x p=x") != NULL);
        emit("callbacks", &c);
    }
    for (pair = 0u; pair <= 65535u; ++pair) {
        reset(&m, &c, &ops); m.pair = (uint16_t)pair; m.gpio = (pair & 1u) != 0u ? UINT32_MAX : 0u;
        CHECK(y35a_live51_ro_v144_run(&ops, token, sizeof(token) - 1u, &c) == Y35A_LIVE51_RO_V144_OK);
        CHECK(c.ocv_le == pair && c.ocv_be == ((pair & 255u) << 8 | pair >> 8));
        CHECK(strstr(c.log, (pair & 1u) != 0u ? "l=1 p=0" : "l=0 p=1") != NULL);
    }
    emit("max_values", &c);
}
#endif

int main(void)
{
    test_tokens_and_gates();
#if Y35A_LIVE51_RO_PROBES_V144_ENABLE == 1
    test_active();
#endif
    printf("HOST_TESTS gate=%d assertions=%zu log_bytes=%zu\n",
           Y35A_LIVE51_RO_PROBES_V144_ENABLE, assertions, (size_t)Y35A_LIVE51_RO_V144_LOG_BYTES);
    return 0;
}
