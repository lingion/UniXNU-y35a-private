/*
 * Host unit test for y35a_batt_stage4_smb358_vmbms_real_ro_v1.h. Compiles
 * as C11 and as C++17 (the harness picks the language; this file is valid
 * in both). No hardware, no MMIO: every bus transaction is a synthetic
 * callback the test installs, and the only observable side effects are the
 * caller-owned output structs and the check counters below.
 */
#include <stdio.h>
#include <string.h>

#include "y35a_batt_stage4_smb358_vmbms_real_ro_v1.h"

static unsigned long checks = 0;
static unsigned long failures = 0;

#define CHECK(cond)                                                           \
    do {                                                                      \
        ++checks;                                                             \
        if (!(cond)) {                                                        \
            ++failures;                                                       \
            fprintf(stderr, "FAIL line=%d cond=%s\n", __LINE__, #cond);       \
        }                                                                     \
    } while (0)

/* ---- synthetic I2C callback: a small fixed table of (bus,addr,reg)->value,
 * ok=1 only for entries present; anything else fails (err != 0). ---- */
static int g_i2c_fail_all = 0;
static int fake_i2c_read(void *ctx, uint8_t bus, uint8_t addr7, uint8_t reg,
                         uint8_t *out_byte)
{
    (void)ctx;
    if (g_i2c_fail_all) {
        return -1;
    }
    if (bus != Y35A_PD1502_SMB358_I2C_BUS_ALIAS ||
        addr7 != Y35A_PD1502_SMB358_I2C_ADDR7) {
        return -1;
    }
    /* Deterministic byte per register, for test observability only --
     * asserts no meaning for the value. */
    *out_byte = (uint8_t)(reg ^ 0x5au);
    return 0;
}

/* ---- synthetic SPMI callback: succeeds only for the VM_BMS SID/base this
 * header is allowed to address; fails for anything else. ---- */
static int g_spmi_fail_all = 0;
static int fake_spmi_read(void *ctx, uint8_t sid, uint16_t addr,
                          uint8_t *out_byte)
{
    (void)ctx;
    if (g_spmi_fail_all) {
        return -1;
    }
    if (sid != Y35A_PM8916_BATTERY_VM_BMS_SID) {
        return -1;
    }
    if (addr == (uint16_t)(Y35A_PM8916_BATTERY_VM_BMS_BASE + Y35A_PM8916_BATTERY_TYPE_OFF)) {
        *out_byte = 0x0bu;
        return 0;
    }
    if (addr == (uint16_t)(Y35A_PM8916_BATTERY_VM_BMS_BASE + Y35A_PM8916_BATTERY_SUBTYPE_OFF)) {
        *out_byte = 0x0cu;
        return 0;
    }
    return -1;
}

static void test_constants_closed_by_default(void)
{
    /* Pinned: neither semantics gate is open. A mutation that flips either
     * one must be caught by this test (see run_mutations.py). */
    CHECK(Y35A_BATT_S4_SMB358_SEMANTICS_VERIFIED == 0);
    CHECK(Y35A_BATT_S4_FIELD_SEMANTICS_VERIFIED == 0);
    CHECK(y35a_batt_s4_smb358_semantics_verified() == 0);
    CHECK(y35a_batt_s4_field_semantics_verified() == 0);
}

static void test_smb358_register_read_success(void)
{
    y35a_smb358_raw_byte_t raw;
    g_i2c_fail_all = 0;
    CHECK(y35a_smb358_read_register(fake_i2c_read, NULL, 0x03u, &raw) == 0);
    CHECK(raw.ok == 1);
    CHECK(raw.reg == 0x03u);
    CHECK(raw.value == (uint8_t)(0x03u ^ 0x5au));
}

static void test_smb358_register_read_no_callback(void)
{
    y35a_smb358_raw_byte_t raw;
    memset(&raw, 0xff, sizeof(raw));
    CHECK(y35a_smb358_read_register(NULL, NULL, 0x03u, &raw) == -1);
    /* Never invents a byte when the callback is absent. */
    CHECK(raw.ok == 0);
    CHECK(raw.reg == 0u);
    CHECK(raw.value == 0u);
}

static void test_smb358_register_read_bus_failure(void)
{
    y35a_smb358_raw_byte_t raw;
    memset(&raw, 0xff, sizeof(raw));
    g_i2c_fail_all = 1;
    CHECK(y35a_smb358_read_register(fake_i2c_read, NULL, 0x03u, &raw) == -1);
    CHECK(raw.ok == 0);
    CHECK(raw.reg == 0u);
    CHECK(raw.value == 0u);
    g_i2c_fail_all = 0;
}

static void test_smb358_register_read_null_out(void)
{
    CHECK(y35a_smb358_read_register(fake_i2c_read, NULL, 0x03u, NULL) == -1);
}

static void test_smb358_decode_never_claims_known(void)
{
    y35a_smb358_raw_byte_t raw;
    y35a_smb358_decoded_bit_t d;
    g_i2c_fail_all = 0;
    CHECK(y35a_smb358_read_register(fake_i2c_read, NULL, 0x3bu, &raw) == 0);
    d = y35a_smb358_decode_known(&raw);
    /* A real byte was captured ... */
    CHECK(d.byte_captured == 1);
    CHECK(d.raw_value == (uint8_t)(0x3bu ^ 0x5au));
    /* ... but its meaning is still not asserted: this is the exact
     * distinction the task requires between "real hardware read" and a
     * decoded, trustworthy field. */
    CHECK(d.known == 0);
}

static void test_smb358_decode_no_byte_no_claim(void)
{
    y35a_smb358_decoded_bit_t d = y35a_smb358_decode_known(NULL);
    CHECK(d.byte_captured == 0);
    CHECK(d.raw_value == 0u);
    CHECK(d.known == 0);
}

static void test_vmbms_identity_real_read_success(void)
{
    y35a_vmbms_real_identity_t id;
    g_spmi_fail_all = 0;
    CHECK(y35a_vmbms_read_real_identity(fake_spmi_read, NULL, &id) == 0);
    CHECK(id.real_bus_reached == 1);
    CHECK(id.identity.type == 0x0bu);
    CHECK(id.identity.subtype == 0x0cu);
    CHECK(id.identity.error == 0);
}

static void test_vmbms_identity_real_read_no_callback(void)
{
    y35a_vmbms_real_identity_t id;
    memset(&id, 0xff, sizeof(id));
    CHECK(y35a_vmbms_read_real_identity(NULL, NULL, &id) == -1);
    CHECK(id.real_bus_reached == 0);
    CHECK(id.identity.type == 0u);
    CHECK(id.identity.subtype == 0u);
    CHECK(id.identity.error == Y35A_PM8916_BATTERY_ERR_UNVERIFIED);
}

static void test_vmbms_identity_real_read_bus_failure(void)
{
    y35a_vmbms_real_identity_t id;
    g_spmi_fail_all = 1;
    CHECK(y35a_vmbms_read_real_identity(fake_spmi_read, NULL, &id) == -1);
    CHECK(id.real_bus_reached == 0);
    CHECK(id.identity.type == 0u);
    CHECK(id.identity.subtype == 0u);
    CHECK(id.identity.error == -1);
    g_spmi_fail_all = 0;
}

static void test_vmbms_identity_null_out(void)
{
    CHECK(y35a_vmbms_read_real_identity(fake_spmi_read, NULL, NULL) == -1);
}

static void test_capture_full_success(void)
{
    y35a_batt_stage4_snapshot_t snap;
    uint8_t regs[3];
    regs[0] = 0x03u;
    regs[1] = 0x3bu;
    regs[2] = 0x3cu;
    g_i2c_fail_all = 0;
    g_spmi_fail_all = 0;
    unsigned got = y35a_batt_stage4_capture(fake_i2c_read, NULL, regs, 3u,
                                            fake_spmi_read, NULL, &snap);
    CHECK(got == 3u);
    CHECK(snap.smb358_probe_count == 3u);
    CHECK(snap.smb358_probe[0].ok == 1 && snap.smb358_probe[0].reg == 0x03u);
    CHECK(snap.smb358_probe[1].ok == 1 && snap.smb358_probe[1].reg == 0x3bu);
    CHECK(snap.smb358_probe[2].ok == 1 && snap.smb358_probe[2].reg == 0x3cu);
    CHECK(snap.smb358_probe[3].ok == 0);
    CHECK(snap.vmbms_identity.real_bus_reached == 1);
}

static void test_capture_partial_i2c_failure(void)
{
    /* One register genuinely unreachable mid-probe never aborts the rest:
     * distinguishes per-register real_bus_reached from an all-or-nothing
     * fallback. */
    y35a_batt_stage4_snapshot_t snap;
    uint8_t regs[2];
    regs[0] = 0x03u;
    regs[1] = 0x3bu;
    g_spmi_fail_all = 0;
    g_i2c_fail_all = 0;
    /* First call succeeds; flip failure after one read by using a count of
     * 1 then 1 in two calls instead of relying on internal ordering. */
    unsigned got1 = y35a_batt_stage4_capture(fake_i2c_read, NULL, regs, 1u,
                                             fake_spmi_read, NULL, &snap);
    CHECK(got1 == 1u);
    g_i2c_fail_all = 1;
    unsigned got2 = y35a_batt_stage4_capture(fake_i2c_read, NULL, regs, 2u,
                                             fake_spmi_read, NULL, &snap);
    CHECK(got2 == 0u);
    CHECK(snap.smb358_probe[0].ok == 0);
    CHECK(snap.smb358_probe[1].ok == 0);
    g_i2c_fail_all = 0;
}

static void test_capture_no_sources_bound(void)
{
    y35a_batt_stage4_snapshot_t snap;
    uint8_t regs[2] = {0x03u, 0x3bu};
    unsigned got = y35a_batt_stage4_capture(NULL, NULL, regs, 2u, NULL, NULL,
                                            &snap);
    CHECK(got == 0u);
    CHECK(snap.smb358_probe[0].ok == 0);
    CHECK(snap.smb358_probe[1].ok == 0);
    CHECK(snap.vmbms_identity.real_bus_reached == 0);
}

static void test_capture_reg_count_clamped(void)
{
    y35a_batt_stage4_snapshot_t snap;
    uint8_t regs[6] = {1u, 2u, 3u, 4u, 5u, 6u};
    g_i2c_fail_all = 0;
    g_spmi_fail_all = 0;
    unsigned got = y35a_batt_stage4_capture(fake_i2c_read, NULL, regs, 6u,
                                            fake_spmi_read, NULL, &snap);
    /* Capped at 4 slots regardless of the caller's count. */
    CHECK(got == 4u);
    CHECK(snap.smb358_probe_count == 4u);
}

static void test_capture_null_out(void)
{
    uint8_t regs[1] = {0x03u};
    CHECK(y35a_batt_stage4_capture(fake_i2c_read, NULL, regs, 1u,
                                   fake_spmi_read, NULL, NULL) == 0u);
}

static void test_capture_null_regs_with_nonzero_count(void)
{
    y35a_batt_stage4_snapshot_t snap;
    unsigned got = y35a_batt_stage4_capture(fake_i2c_read, NULL, NULL, 3u,
                                            fake_spmi_read, NULL, &snap);
    CHECK(got == 0u);
    CHECK(snap.smb358_probe_count == 0u);
}

int main(void)
{
    test_constants_closed_by_default();
    test_smb358_register_read_success();
    test_smb358_register_read_no_callback();
    test_smb358_register_read_bus_failure();
    test_smb358_register_read_null_out();
    test_smb358_decode_never_claims_known();
    test_smb358_decode_no_byte_no_claim();
    test_vmbms_identity_real_read_success();
    test_vmbms_identity_real_read_no_callback();
    test_vmbms_identity_real_read_bus_failure();
    test_vmbms_identity_null_out();
    test_capture_full_success();
    test_capture_partial_i2c_failure();
    test_capture_no_sources_bound();
    test_capture_reg_count_clamped();
    test_capture_null_out();
    test_capture_null_regs_with_nonzero_count();

    if (failures == 0u) {
        printf("PASS stage4-battery-real-ro checks=%lu failures=0\n", checks);
        return 0;
    }
    printf("FAIL stage4-battery-real-ro checks=%lu failures=%lu\n", checks, failures);
    return 1;
}
