/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Host contract suite for the read-only wrapper. Builds as C11 and C++17.
 */
#include "y35a_camera_cci_stage3_ro_wrap_v1.h"
#include <stdio.h>

static unsigned long checks;
static unsigned long failures;

static void check(int condition, const char *expression, int line)
{
    ++checks;
    if (!condition) {
        if (failures < 12u)
            fprintf(stderr, "FAIL line %d: %s\n", line, expression);
        ++failures;
    }
}
#define CHECK(expression) check((expression) ? 1 : 0, #expression, __LINE__)

typedef struct {
    unsigned long reads;
} ledger_t;

static int mock_read(void *context, uint64_t address, uint32_t *value)
{
    ledger_t *ledger = (ledger_t *)context;
    (void)address;
    ++ledger->reads;
    *value = 0xffu;
    return 0;
}

static y35a_cam3_request_t sensor_request(uint32_t dt_raw)
{
    const y35a_cam3_request_t request = {1u, 2u, 0u, dt_raw,
        UINT64_C(0), UINT64_C(1)};
    return request;
}

static y35a_cam3_request_t mmio_request(void)
{
    const y35a_cam3_request_t request = {1u, 1u, 0u, 0u,
        UINT64_C(0x01b0c000), UINT64_C(4)};
    return request;
}

static y35a_cam3_wrap_t make_wrap(uint8_t enabled, uint8_t clk, uint8_t power,
                                  ledger_t *ledger)
{
    y35a_cam3_wrap_t wrap;
    wrap.config.enabled = enabled;
    wrap.config.cci_clk_prior = clk;
    wrap.config.sensor_power_prior = power;
    wrap.read = mock_read;
    wrap.context = ledger;
    return wrap;
}

static void test_defaults_closed(void)
{
    const y35a_cam3_wrap_config_t config = y35a_cam3_wrap_default_config();
    const y35a_cam3_attestation_t v142 = y35a_cam3_defaults();
    CHECK(config.enabled == 0u);
    CHECK(config.cci_clk_prior == 0u);
    CHECK(config.sensor_power_prior == 0u);
    CHECK(v142.gate_open == 0u);
    CHECK(v142.cci_clk_ready == 0u);
    CHECK(v142.sensor_power_ready == 0u);
    CHECK(v142.sensor_verified == 0u);
    CHECK(y35a_cam3_wrap_id_whitelist_count() == 0u);
    CHECK(y35a_cam3_approved_mmio_count() == 0u);
    CHECK(y35a_cam3_wrap_flash_access_allowed() == 0);
}

static void test_default_wrap_refuses_without_reads(void)
{
    ledger_t ledger = {0ul};
    y35a_cam3_wrap_t wrap = make_wrap(0u, 0u, 0u, &ledger);
    y35a_cam3_request_t request = sensor_request(0x5au);
    uint32_t value = 7u;
    CHECK(y35a_cam3_wrap_read_sensor_id(&wrap, &request, &value) ==
          Y35A_CAM3_ERR_GATE_CLOSED);
    CHECK(value == 0u);
    CHECK(ledger.reads == 0ul);
}

static void test_missing_priors_never_read(void)
{
    ledger_t ledger = {0ul};
    uint32_t value = 0u;
    y35a_cam3_request_t request = sensor_request(0x20u);
    y35a_cam3_wrap_t wrap = make_wrap(1u, 0u, 0u, &ledger);
    CHECK(y35a_cam3_wrap_read_sensor_id(&wrap, &request, &value) ==
          Y35A_CAM3_WRAP_ERR_PRIOR);
    wrap = make_wrap(1u, 1u, 0u, &ledger);
    CHECK(y35a_cam3_wrap_read_sensor_id(&wrap, &request, &value) ==
          Y35A_CAM3_WRAP_ERR_PRIOR);
    wrap = make_wrap(1u, 0u, 1u, &ledger);
    CHECK(y35a_cam3_wrap_read_sensor_id(&wrap, &request, &value) ==
          Y35A_CAM3_WRAP_ERR_PRIOR);
    CHECK(ledger.reads == 0ul);
}

static void test_all_priors_open_still_refused(void)
{
    ledger_t ledger = {0ul};
    uint32_t value = 0u;
    y35a_cam3_wrap_t wrap = make_wrap(1u, 1u, 1u, &ledger);
    y35a_cam3_request_t mmio = mmio_request();
    y35a_cam3_request_t s5k3 = sensor_request(0x5au);
    y35a_cam3_request_t s5k5 = sensor_request(0x20u);
    y35a_cam3_request_t cm9461 = sensor_request(0x6cu);
    y35a_cam3_request_t unknown = sensor_request(0x10u);
    y35a_cam3_request_t flash = sensor_request(0x66u);
    CHECK(y35a_cam3_wrap_read_sensor_id(&wrap, &s5k3, &value) ==
          Y35A_CAM3_ERR_ID_UNCONFIRMED);
    CHECK(y35a_cam3_wrap_read_sensor_id(&wrap, &s5k5, &value) ==
          Y35A_CAM3_ERR_ID_UNCONFIRMED);
    CHECK(y35a_cam3_wrap_read_sensor_id(&wrap, &cm9461, &value) ==
          Y35A_CAM3_ERR_ID_UNCONFIRMED);
    CHECK(y35a_cam3_wrap_read_sensor_id(&wrap, &unknown, &value) ==
          Y35A_CAM3_ERR_SLAVE);
    CHECK(y35a_cam3_wrap_read_sensor_id(&wrap, &flash, &value) ==
          Y35A_CAM3_ERR_FLASH);
    CHECK(y35a_cam3_wrap_read_sensor_id(&wrap, &mmio, &value) ==
          Y35A_CAM3_ERR_DOMAIN);
    CHECK(ledger.reads == 0ul);
}

static void test_v142_preflight_gate_preserved(void)
{
    y35a_cam3_request_t mmio = mmio_request();
    y35a_cam3_request_t flash = sensor_request(0x66u);
    CHECK(y35a_cam3_preflight(&mmio) == Y35A_CAM3_ERR_GATE_CLOSED);
    CHECK(y35a_cam3_preflight(&flash) == Y35A_CAM3_ERR_FLASH);
}

static void test_whitelist_empty(void)
{
    static const uint32_t raws[] = {0x00u, 0x5au, 0x20u, 0x6cu, 0x66u};
    size_t i;
    CHECK(y35a_cam3_wrap_id_whitelist_count() == 0u);
    for (i = 0u; i < sizeof(raws) / sizeof(raws[0]); ++i) {
        CHECK(y35a_cam3_wrap_sensor_id_allowed(raws[i], 0u, 1u, 0u) == 0);
        CHECK(y35a_cam3_wrap_sensor_id_allowed(raws[i], 0u, 1u, 0xffu) == 0);
    }
}

static void test_flash_parent_and_refusal(void)
{
    CHECK(y35a_cam3_wrap_verify_flash_parent(UINT64_C(0x078b7000), 0x66u) ==
          Y35A_CAM3_METADATA_MATCH);
    CHECK(y35a_cam3_wrap_verify_flash_parent(UINT64_C(0x078ba000), 0x66u) ==
          Y35A_CAM3_WRAP_ERR_PARENT);
    CHECK(y35a_cam3_wrap_verify_flash_parent(UINT64_C(0), 0x66u) ==
          Y35A_CAM3_WRAP_ERR_PARENT);
    CHECK(y35a_cam3_wrap_verify_flash_parent(UINT64_C(0x078b7000), 0x67u) ==
          Y35A_CAM3_ERR_FLASH);
    CHECK(y35a_cam3_wrap_flash_access_allowed() == 0);
}

int main(void)
{
    test_defaults_closed();
    test_default_wrap_refuses_without_reads();
    test_missing_priors_never_read();
    test_all_priors_open_still_refused();
    test_v142_preflight_gate_preserved();
    test_whitelist_empty();
    test_flash_parent_and_refusal();
    printf("camera CCI stage3 RO wrap: %lu checks, %lu failures\n",
           checks, failures);
    return failures == 0u ? 0 : 1;
}
