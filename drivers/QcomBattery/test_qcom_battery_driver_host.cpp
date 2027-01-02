// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// Host unit test for the QcomBatteryDriver IOKit shell. Built with
// -std=c++17 -Wall -Wextra -Werror, once plain and once with ASan/UBSan.
// The driver translation unit is compiled unchanged against mock_iokit/.
//
// Case groups:
//   1  default-off gate (absent / zero / parse failure): zero allocation,
//      zero registration, zero log, zero SPMI callback
//   2  gate open: initial publish is the UNVERIFIED safe state, never 100 %
//   3  synthetic read-only snapshot -> powerd property zero-gap mapping
//   4  temperature / voltage fault protection (no fabricated values)
//   5  SPMI read failure, LBC failure, unbound callback: safe fallback
//   6  source scan: zero hardware-write symbol, no exceptions / RTTI,
//      no OSString::withCStringLen, no dynamic hot-path allocation
//   7  log budget and lifecycle

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/pwr_mgt/IOPM.h>
#include <IOKit/pwr_mgt/IOPMPowerSource.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/c++/OSString.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "QcomBatteryDriver.h"
#include "y35a_pm8916_battery_ro_v1.h"
#include "mock_iokit/mock_iokit_host.h"

namespace {

/* Declared by the driver (not in the public header). The mock helpers
 * mock_object_conforms / mock_register_meta are declared by the mock
 * headers already included above. */
extern "C" int qcom_battery_driver_gate_open_for_test();

int g_checks = 0;
int g_failures = 0;
const char *g_case = "";

#define CHECK(cond)                                                          \
  do {                                                                       \
    ++g_checks;                                                              \
    if (!(cond)) {                                                           \
      ++g_failures;                                                          \
      printf("FAIL [%s] %s:%d: %s\n", g_case, __FILE__, __LINE__, #cond);    \
    }                                                                        \
  } while (0)

#define CHECK_EQ_INT(a, b)                                                   \
  do {                                                                       \
    ++g_checks;                                                              \
    long long va_ = (long long)(a);                                          \
    long long vb_ = (long long)(b);                                          \
    if (va_ != vb_) {                                                        \
      ++g_failures;                                                          \
      printf("FAIL [%s] %s:%d: %s=%lld expected %s=%lld\n", g_case, __FILE__, \
             __LINE__, #a, va_, #b, vb_);                                    \
    }                                                                        \
  } while (0)

/* ------------------------------------------------------------------ */
/* Fake read-only SPMI: a 64 KB register image on SID 0, no write path */
/* ------------------------------------------------------------------ */

struct FakeSpmi {
  uint8_t mem[0x10000];
  uint32_t reads;
  uint32_t writes;
  uint32_t identity_reads;
  uint32_t ref_revision_reads;
  uint32_t ref_ocv_reads;
  uint32_t bad_vmbms_reads;
  uint32_t lbc_reads;
  int fail_bms;          /* return -1 on any VM_BMS (0x40xx) address */
  int fail_all;          /* return -1 on every address */
  int fail_lbc;          /* return -1 on any LBC (0x10xx) address */
  uint8_t online_byte;   /* value returned for LBC ONLINE (0x10) */
};

FakeSpmi g_spmi;

void fake_reset() {
  memset(&g_spmi, 0, sizeof(g_spmi));
  /* Peripheral identity at TYPE (0x04) / SUBTYPE (0x05) of each base:
   * VM_BMS 0x0b/0x0c (synthetic, unverified on PD1502), LBC 0x1a/0x00 (the same pair
   * the 16G102 powerd-verified snapshot carries). */
  g_spmi.mem[0x4004] = Y35A_PM8916_BATTERY_BMS_EXPECTED_TYPE;
  g_spmi.mem[0x4005] = Y35A_PM8916_BATTERY_BMS_EXPECTED_SUBTYPE;
  g_spmi.mem[0x1004] = 0x1a;
  g_spmi.mem[0x1005] = 0x00;
}

void fake_set_u16(uint16_t addr, uint16_t v) {
  g_spmi.mem[addr] = (uint8_t)(v & 0xffu);
  g_spmi.mem[addr + 1] = (uint8_t)((v >> 8) & 0xffu);
}

int fake_read(void *ctx, uint8_t sid, uint16_t addr, uint8_t *out) {
  FakeSpmi *s = (FakeSpmi *)ctx;
  if (s == nullptr || out == nullptr) return -1;
  s->reads++;
  if (sid == 0 && addr >= 0x4000 && addr < 0x4100) {
    uint16_t off = (uint16_t)(addr - 0x4000);
    if (off == 0x04 || off == 0x05) s->identity_reads++;
    else if (off == 0x00 || off == 0x01) s->ref_revision_reads++;
    else if (off == 0x6a || off == 0x6b) s->ref_ocv_reads++;
    else s->bad_vmbms_reads++;
  }
  if (sid == 0 && addr >= 0x1000 && addr < 0x1100) s->lbc_reads++;
  if (sid != 0) return -1;
  if (s->fail_all) return -1;
  if (s->fail_bms && addr >= 0x4000 && addr < 0x4100) return -1;
  if (s->fail_lbc && addr >= 0x1000 && addr < 0x1100) return -1;
  if (addr == 0x1010) {
    *out = s->online_byte;
    return 0;
  }
  *out = s->mem[addr];
  return 0;
}

/* A second callback that must never be called once the first is bound. */
uint32_t g_second_reads = 0;
int second_read(void *, uint8_t, uint16_t, uint8_t *) {
  g_second_reads++;
  return -1;
}

/* Values planted at the retired VM_BMS data offsets 0x08..0x0f. No v143
 * path may read them: fake_read counts every read outside the allowed set. */
void fake_good_snapshot() {
  fake_reset();
  fake_set_u16(0x4008, 73u);
  fake_set_u16(0x400a, 3950u);
  fake_set_u16(0x400c, 0x8000u);
  fake_set_u16(0x400e, 2800u); /* 28.00 C in the CENTI_C encoding */
  g_spmi.online_byte = 0x01u;
}

/* ------------------------------------------------------------------ */
/* helpers                                                             */
/* ------------------------------------------------------------------ */

y35a_iopm_ps_policy_t good_ps_policy() {
  y35a_iopm_ps_policy_t p;
  y35a_iopm_ps_policy_default(&p);
  p.temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_CENTI_C;
  return p;
}

const qcom_battery_driver::PublishedKey *findKey(
    const qcom_battery_driver::PublishedKey *keys, unsigned int n,
    const char *name) {
  for (unsigned int i = 0; i < n; ++i) {
    if (keys[i].name != nullptr && strcmp(keys[i].name, name) == 0) {
      return &keys[i];
    }
  }
  return nullptr;
}

int keyInt(KimitkBatteryPowerSource *d, const char *name) {
  qcom_battery_driver::PublishedKey keys[32];
  unsigned int n = d->readPublished(keys, 32);
  const qcom_battery_driver::PublishedKey *k = findKey(keys, n, name);
  if (k == nullptr || k->present == 0) return -999999;
  return (k->kind == Y35A_IOPM_PS_KEY_KIND_BOOL) ? k->bool_value : k->int_value;
}

bool keyPresent(KimitkBatteryPowerSource *d, const char *name) {
  qcom_battery_driver::PublishedKey keys[32];
  unsigned int n = d->readPublished(keys, 32);
  const qcom_battery_driver::PublishedKey *k = findKey(keys, n, name);
  return k != nullptr && k->present != 0;
}

/* The safe state as published: presence on, every measured value unknown,
 * never 100 %, IsCharging => ExternalConnected. The UNVERIFIED marker
 * (bring-up override bit + validator violation) is asserted separately by
 * checkUnverifiedMarker() on the explicit fallback path only. */
void checkSafeUnknown(KimitkBatteryPowerSource *d) {
  CHECK_EQ_INT(keyInt(d, "BatteryInstalled"), 1);
  CHECK(!keyPresent(d, "CurrentCapacity"));
  CHECK_EQ_INT(keyInt(d, "MaxCapacity"), 100);
  CHECK_EQ_INT(keyInt(d, "ExternalConnected"), 0);
  CHECK_EQ_INT(keyInt(d, "IsCharging"), 0);
  CHECK_EQ_INT(keyInt(d, "FullyCharged"), 0);
  CHECK_EQ_INT(keyInt(d, "AppleRawExternalConnected"), 0);
  CHECK_EQ_INT(keyInt(d, "ExternalChargeCapable"), 0);
  CHECK_EQ_INT(keyInt(d, "Temperature"), Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C);
  CHECK_EQ_INT(keyInt(d, "AtCriticalLevel"), 0);
  CHECK(!keyPresent(d, "AtWarnLevel"));
  CHECK(d->lastResult()->state == Y35A_IOPM_PS_STATE_UNKNOWN ||
        d->lastResult()->state == Y35A_IOPM_PS_STATE_NOT_INSTALLED);
  /* Never a fabricated 100 %. */
  CHECK(!keyPresent(d, "CurrentCapacity"));
  CHECK_EQ_INT(keyInt(d, "FullyCharged"), 0);
  /* IsCharging => ExternalConnected */
  CHECK(!(keyInt(d, "IsCharging") && !keyInt(d, "ExternalConnected")));
}

/* The explicit UNVERIFIED fallback: the status carries the bring-up
 * override bit and the validator reports Y35A_IOPM_PS_VIOL_BRINGUP_PRESENT,
 * so the result can never pass the production gate unnoticed. */
void checkUnverifiedMarker(KimitkBatteryPowerSource *d) {
  CHECK((d->lastStatus() & Y35A_IOPM_PS_STATUS_BRINGUP_PRESENT_OVERRIDE) != 0);
  CHECK((d->lastStatus() & Y35A_IOPM_PS_STATUS_BMS_READ_FAILED) != 0);
  CHECK((y35a_iopm_ps_validate_result(d->lastResult()) &
         Y35A_IOPM_PS_VIOL_BRINGUP_PRESENT) != 0);
}

KimitkBatteryPowerSource *newDriver() {
  return new KimitkBatteryPowerSource;
}

void freeDriver(KimitkBatteryPowerSource *d) {
  if (d == nullptr) return;
  if (d->started()) d->stop(nullptr);
  d->release();
}

/* ------------------------------------------------------------------ */
/* group 1: default-off gate                                           */
/* ------------------------------------------------------------------ */

void case_default_off() {
  g_case = "default-off";
  mock_reset_boot_arg();
  mock_reset_counters();
  mock_reset_lifecycle_counters();
  mock_log_clear();
  mock_reset_alloc_counters();
  qcom_battery_driver::resetLogBudgetsForTest();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};

  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 0);
  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  const uint32_t live_before = mock_new_live();
  const uint32_t alloc_before = mock_iomalloc_total();
  const uint32_t boot_calls_before = mock_boot_arg_calls();
  fake_reset();
  d->setSyntheticSourceForHostTest(fake_read, &g_spmi);

  const bool started = d->start(nullptr);
  CHECK(!started);
  CHECK(!d->started());
  CHECK(!d->gateOpen());
  /* Zero allocation, zero registration, zero super::start, zero log. */
  CHECK_EQ_INT(mock_new_live(), live_before);
  CHECK_EQ_INT(mock_iomalloc_total(), alloc_before);
  CHECK_EQ_INT(mock_register_calls(), 0);
  CHECK_EQ_INT(mock_super_start_calls(), 0);
  CHECK_EQ_INT(mock_log_count(), 0);
  CHECK_EQ_INT(g_spmi.reads, 0);
  CHECK_EQ_INT(g_spmi.writes, 0);
  /* The gate was consulted exactly once. */
  CHECK_EQ_INT(mock_boot_arg_calls(), boot_calls_before + 1);
  CHECK(strcmp(mock_last_boot_arg_key(), QCOM_BATTERY_BOOTARG) == 0);
  CHECK_EQ_INT(native_qcom_battery_stats.start_calls, 1);
  CHECK_EQ_INT(native_qcom_battery_stats.gate_closed, 1);
  CHECK_EQ_INT(native_qcom_battery_stats.registered, 0);
  /* No property was published. */
  CHECK_EQ_INT(d->readPublished(nullptr, 0), 0);
  qcom_battery_driver::PublishedKey keys[32];
  CHECK_EQ_INT(d->readPublished(keys, 32), 14);
  for (unsigned int i = 0; i < 14; ++i) CHECK_EQ_INT(keys[i].present, 0);
  freeDriver(d);
}

void case_gate_zero_value() {
  g_case = "gate-zero";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 0ull, 1);
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 0);
  mock_reset_lifecycle_counters();
  mock_reset_counters();
  mock_log_clear();
  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  const uint32_t live_before = mock_new_live();
  CHECK(!d->start(nullptr));
  CHECK_EQ_INT(mock_new_live(), live_before);
  CHECK_EQ_INT(mock_register_calls(), 0);
  CHECK_EQ_INT(mock_log_count(), 0);
  freeDriver(d);
}

void case_gate_other_key() {
  g_case = "gate-other-key";
  mock_set_boot_arg("some_other_bootarg", 1ull, 1);
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 0);
  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  CHECK(!d->start(nullptr));
  freeDriver(d);
}

void case_gate_nonzero_opens() {
  g_case = "gate-nonzero";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 1);
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 7ull, 1);
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 1);
}

/* Re-arm the snapshot identities after a case mutated them. */
void fake_confirm_identity() {
  g_spmi.mem[0x4004] = Y35A_PM8916_BATTERY_BMS_EXPECTED_TYPE;
  g_spmi.mem[0x4005] = Y35A_PM8916_BATTERY_BMS_EXPECTED_SUBTYPE;
  g_spmi.mem[0x1004] = 0x1a;
  g_spmi.mem[0x1005] = 0x00;
}

/* ------------------------------------------------------------------ */
/* group 2: gate open, initial UNVERIFIED safe state                   */
/* ------------------------------------------------------------------ */

void case_start_unverified() {
  g_case = "start-unverified";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  mock_reset_counters();
  mock_reset_lifecycle_counters();
  mock_log_clear();
  qcom_battery_driver::resetLogBudgetsForTest();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};
  fake_reset();

  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  mock_reset_counters();
  mock_register_meta(KimitkBatteryPowerSource::metaClass());
  mock_register_meta(IOPMPowerSource::metaClass());

  CHECK(d->start(nullptr));
  CHECK(d->started());
  CHECK(d->gateOpen());
  CHECK_EQ_INT(mock_super_start_calls(), 1);
  CHECK_EQ_INT(mock_register_calls(), 1);
  CHECK(strcmp(mock_last_registered_class(), "KimitkBatteryPowerSource") == 0);
  CHECK(mock_object_conforms(d, "IOPMPowerSource"));
  CHECK(mock_object_conforms(d, "IOService"));
  CHECK(mock_object_conforms(d, "KimitkBatteryPowerSource"));
  CHECK_EQ_INT(g_spmi.reads, 0);
  CHECK_EQ_INT(g_spmi.writes, 0);
  CHECK_EQ_INT(native_qcom_battery_stats.registered, 1);
  CHECK_EQ_INT(native_qcom_battery_stats.samples_unknown, 1);

  /* The first publish is the safe unknown state, never a percentage. */
  checkSafeUnknown(d);
  checkUnverifiedMarker(d);
  CHECK(mock_log_contains("UNVERIFIED"));
  CHECK(mock_log_contains("Y35A-BATT: "));
  CHECK(!mock_log_contains("100"));
  /* The explicit fallback is the UNKNOWN state (present, percentage is the
   * safe unknown value) with the bring-up override bit that marks it. */
  CHECK(d->lastResult()->state == Y35A_IOPM_PS_STATE_UNKNOWN);
  CHECK((d->lastStatus() & Y35A_IOPM_PS_STATUS_BMS_READ_FAILED) != 0);
  checkUnverifiedMarker(d);

  /* Every key has the exact OS type powerd expects. */
  OSObject *o = d->getProperty("BatteryInstalled");
  CHECK(OSDynamicCast(OSBoolean, o) != nullptr);
  CHECK(o == kOSBooleanTrue);
  o = d->getProperty("AppleRawExternalConnected");
  CHECK(OSDynamicCast(OSBoolean, o) != nullptr);
  CHECK(o == kOSBooleanFalse);
  o = d->getProperty("ExternalConnected");
  CHECK(OSDynamicCast(OSBoolean, o) != nullptr);
  o = d->getProperty("IsCharging");
  CHECK(OSDynamicCast(OSBoolean, o) != nullptr);
  o = d->getProperty("FullyCharged");
  CHECK(OSDynamicCast(OSBoolean, o) != nullptr);
  o = d->getProperty("Temperature");
  CHECK(OSDynamicCast(OSNumber, o) != nullptr);
  CHECK_EQ_INT(OSDynamicCast(OSNumber, o)->unsigned64BitValue(), 2000);
  o = d->getProperty("Voltage");
  CHECK(OSDynamicCast(OSNumber, o) != nullptr);
  o = d->getProperty("InstantAmperage");
  CHECK(OSDynamicCast(OSNumber, o) != nullptr);
  o = d->getProperty("CurrentCapacity");
  CHECK(o == nullptr);
  o = d->getProperty("MaxCapacity");
  CHECK(OSDynamicCast(OSNumber, o) != nullptr);
  CHECK(OSDynamicCast(OSNumber, o)->unsigned64BitValue() > 0);
  o = d->getProperty("ErrorCondition");
  CHECK(o != nullptr);
  /* The v2 published-key table is clean for the safe state. */
  qcom_battery_driver::PublishedKey keys[32];
  unsigned int n = d->readPublished(keys, 32);
  CHECK_EQ_INT(n, 14);
  y35a_iopm_ps_published_key_t pub[16];
  for (unsigned int i = 0; i < n; ++i) {
    pub[i].name = keys[i].name;
    pub[i].kind = keys[i].kind;
    pub[i].present = keys[i].present;
    pub[i].bool_value = keys[i].bool_value;
    pub[i].int_value = keys[i].int_value;
  }
  CHECK_EQ_INT(y35a_iopm_ps_validate_published(pub, n), 0);
  freeDriver(d);
}

/* ------------------------------------------------------------------ */
/* group 3: full read-only snapshot -> zero-gap mapping                */
/* ------------------------------------------------------------------ */

/* v143 fail-closed contract. read_bms reads TYPE/SUBTYPE and the reference
 * pairs 0x00..0x01 and 0x6A..0x6B only, then always fails closed, so no
 * sample reaches the mapping and no measured value is published. */

KimitkBatteryPowerSource *startSyntheticDriver(const y35a_iopm_ps_policy_t &policy) {
  static y35a_iopm_ps_policy_t ps;
  static y35a_bms_chg_policy_t cp;
  ps = policy;
  y35a_bms_chg_policy_default(&cp);
  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  d->setPolicy(&ps, &cp);
  y35a_iopm_ps_overrides_t ov;
  memset(&ov, 0, sizeof(ov));
  ov.present = 1;
  ov.location = Y35A_IOPM_PS_LOCATION_UNSPECIFIED;
  d->setOverrides(&ov);
  d->setSyntheticSourceForHostTest(fake_read, &g_spmi);
  fake_confirm_identity();
  CHECK(d->start(nullptr));
  return d;
}

/* One first sample with a bound source: must fail closed on every field. */
void checkFailClosedSample(KimitkBatteryPowerSource *d, int rc) {
  CHECK_EQ_INT(rc, 0);
  CHECK_EQ_INT(d->lastBms()->ok, 0);
  CHECK_EQ_INT(d->lastBms()->identity.error, Y35A_PM8916_BATTERY_ERR_UNVERIFIED);
  CHECK_EQ_INT(g_spmi.bad_vmbms_reads, 0);
  CHECK_EQ_INT(g_spmi.ref_revision_reads, 2);
  CHECK_EQ_INT(g_spmi.ref_ocv_reads, 2);
  checkSafeUnknown(d);
  checkUnverifiedMarker(d);
}

void case_full_snapshot() {
  g_case = "full-snapshot";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  mock_reset_counters();
  mock_reset_lifecycle_counters();
  mock_log_clear();
  qcom_battery_driver::resetLogBudgetsForTest();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};
  fake_good_snapshot();

  KimitkBatteryPowerSource *d = startSyntheticDriver(good_ps_policy());
  /* A second bind after start must be refused: its callback is never called. */
  d->setSyntheticSourceForHostTest(second_read, nullptr);
  const int rc = d->sampleAndPublish();
  checkFailClosedSample(d, rc);
  CHECK_EQ_INT(g_second_reads, 0);
  CHECK_EQ_INT(native_qcom_battery_stats.samples_failed, 1);
  /* start() publishes the UNVERIFIED state once; the fail-closed sample publishes it again. */
  CHECK_EQ_INT(native_qcom_battery_stats.samples_unknown, 2);
  CHECK_EQ_INT(native_qcom_battery_stats.samples_ok, 0);
  CHECK_EQ_INT(g_spmi.writes, 0);
  CHECK(d->lastResult()->state == Y35A_IOPM_PS_STATE_UNKNOWN);
  CHECK((d->lastStatus() & Y35A_IOPM_PS_STATUS_BMS_READ_FAILED) != 0);
  /* Planted 73 %, 3950 mV and 28.00 C never reach the published keys. */
  CHECK(!keyPresent(d, "CurrentCapacity"));
  CHECK_EQ_INT(keyInt(d, "Voltage"), 0);
  CHECK_EQ_INT(keyInt(d, "Temperature"), Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C);
  CHECK_EQ_INT(keyInt(d, "Voltage"), 0);
  CHECK(d->getProperty("BatteryInstalled") == kOSBooleanTrue);
  CHECK(d->getProperty("ExternalConnected") == kOSBooleanFalse);
  CHECK(d->getProperty("AppleRawExternalConnected") == kOSBooleanFalse);
  CHECK(OSDynamicCast(OSNumber, d->getProperty("Temperature")) != nullptr);
  CHECK(OSDynamicCast(OSNumber, d->getProperty("Voltage")) != nullptr);
  CHECK(OSDynamicCast(OSNumber, d->getProperty("InstantAmperage")) != nullptr);
  CHECK(d->getProperty("CurrentCapacity") == nullptr);
  CHECK(OSDynamicCast(OSNumber, d->getProperty("MaxCapacity")) != nullptr);
  CHECK(d->getProperty("ErrorCondition") != nullptr);
  qcom_battery_driver::PublishedKey keys[32];
  unsigned int n = d->readPublished(keys, 32);
  CHECK_EQ_INT(n, 14);
  y35a_iopm_ps_published_key_t pub[16];
  for (unsigned int i = 0; i < n; ++i) {
    pub[i].name = keys[i].name;
    pub[i].kind = keys[i].kind;
    pub[i].present = keys[i].present;
    pub[i].bool_value = keys[i].bool_value;
    pub[i].int_value = keys[i].int_value;
  }
  CHECK_EQ_INT(y35a_iopm_ps_validate_published(pub, n), 0);
  freeDriver(d);
}

void case_charger_online_charging() {
  g_case = "charger-online";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  fake_good_snapshot();
  fake_set_u16(0x4008, 42u);
  fake_set_u16(0x400a, 3810u);
  fake_set_u16(0x400c, 0x8000u + 1200u);

  y35a_iopm_ps_policy_t ps = good_ps_policy();
  ps.charger_online_charge_bit = 0u; /* LBC ONLINE bit 0 is the charger */
  KimitkBatteryPowerSource *d = startSyntheticDriver(ps);
  const int rc = d->sampleAndPublish();
  checkFailClosedSample(d, rc);
  /* The BMS gate fails first, so the LBC ONLINE byte is never read and the
   * charger can never be reported as connected. */
  CHECK_EQ_INT(g_spmi.lbc_reads, 0);
  CHECK_EQ_INT(keyInt(d, "ExternalConnected"), 0);
  CHECK_EQ_INT(keyInt(d, "AppleRawExternalConnected"), 0);
  CHECK_EQ_INT(keyInt(d, "ExternalChargeCapable"), 0);
  CHECK_EQ_INT(keyInt(d, "Amperage"), 0);
  CHECK_EQ_INT(keyInt(d, "InstantAmperage"), 0);
  CHECK_EQ_INT(keyInt(d, "Voltage"), 0);
  CHECK(!keyPresent(d, "CurrentCapacity"));
  CHECK(d->getProperty("ExternalConnected") == kOSBooleanFalse);
  CHECK(d->getProperty("AppleRawExternalConnected") == kOSBooleanFalse);
  freeDriver(d);
}

/* ------------------------------------------------------------------ */
/* group 4: temperature / voltage fault protection                     */
/* ------------------------------------------------------------------ */

void case_temp_fault_protection() {
  g_case = "temp-fault";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  fake_good_snapshot();
  fake_set_u16(0x400e, (uint16_t)(-5000 & 0xffff)); /* -50.00 C: below -40 */

  KimitkBatteryPowerSource *d = startSyntheticDriver(good_ps_policy());
  const int rc = d->sampleAndPublish();
  checkFailClosedSample(d, rc);
  CHECK_EQ_INT(d->lastResult()->temperature_known, 0);
  CHECK_EQ_INT(keyInt(d, "Temperature"), Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C);
  CHECK_EQ_INT(keyInt(d, "Temperature"), Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C);

  fake_set_u16(0x400e, 9500u);
  CHECK_EQ_INT(d->sampleAndPublish(), 0);
  CHECK_EQ_INT(keyInt(d, "Temperature"), Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C);
  CHECK_EQ_INT(keyInt(d, "Temperature"), Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C);

  fake_set_u16(0x400e, 2550u);
  CHECK_EQ_INT(d->sampleAndPublish(), 0);
  CHECK_EQ_INT(keyInt(d, "Temperature"), Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C);
  CHECK_EQ_INT(keyInt(d, "Temperature"), Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C);
  CHECK_EQ_INT(g_spmi.bad_vmbms_reads, 0);
  freeDriver(d);
}

void case_temp_unknown_policy() {
  g_case = "temp-unknown";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  fake_good_snapshot();
  fake_set_u16(0x400e, 280u);
  /* Default policy: TEMP scale UNKNOWN, so no raw byte is ever decoded. */
  y35a_iopm_ps_policy_t ps;
  y35a_iopm_ps_policy_default(&ps);
  KimitkBatteryPowerSource *d = startSyntheticDriver(ps);
  const int rc = d->sampleAndPublish();
  checkFailClosedSample(d, rc);
  CHECK_EQ_INT(d->lastResult()->temperature_known, 0);
  CHECK_EQ_INT(keyInt(d, "Temperature"), Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C);
  CHECK_EQ_INT(keyInt(d, "Temperature"), Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C);
  freeDriver(d);
}

void case_voltage_fault_protection() {
  g_case = "voltage-fault";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  fake_good_snapshot();
  fake_set_u16(0x400a, 5000u);

  y35a_iopm_ps_policy_t ps = good_ps_policy();
  ps.vbat_raw_min = 3000u;
  ps.vbat_raw_max = 4400u;
  KimitkBatteryPowerSource *d = startSyntheticDriver(ps);
  const int rc = d->sampleAndPublish();
  checkFailClosedSample(d, rc);
  CHECK_EQ_INT(d->lastResult()->voltage_known, 0);
  CHECK_EQ_INT(keyInt(d, "Voltage"), 0);

  fake_set_u16(0x400a, 2500u);
  CHECK_EQ_INT(d->sampleAndPublish(), 0);
  CHECK_EQ_INT(keyInt(d, "Voltage"), 0);

  fake_set_u16(0x400a, 3950u);
  CHECK_EQ_INT(d->sampleAndPublish(), 0);
  CHECK_EQ_INT(keyInt(d, "Voltage"), 0);
  CHECK_EQ_INT(keyInt(d, "Voltage"), 0);
  CHECK_EQ_INT(g_spmi.bad_vmbms_reads, 0);
  freeDriver(d);
}

void case_soc_out_of_range() {
  g_case = "soc-out-of-range";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  fake_good_snapshot();
  fake_set_u16(0x4008, 150u); /* planted > 100 % at a retired offset */

  KimitkBatteryPowerSource *d = startSyntheticDriver(good_ps_policy());
  const int rc = d->sampleAndPublish();
  checkFailClosedSample(d, rc);
  CHECK_EQ_INT(d->lastResult()->state, Y35A_IOPM_PS_STATE_UNKNOWN);
  CHECK_EQ_INT(d->lastBms()->soc_lsb, 0);
  CHECK(!keyPresent(d, "CurrentCapacity"));
  CHECK(!keyPresent(d, "CurrentCapacity"));
  CHECK_EQ_INT(keyInt(d, "FullyCharged"), 0);
  freeDriver(d);
}

/* ------------------------------------------------------------------ */
/* group 5: SPMI failure and unbound callback                          */
/* ------------------------------------------------------------------ */

void case_read_failure_fallback() {
  g_case = "read-failure";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};
  fake_good_snapshot();
  g_spmi.fail_bms = 1;

  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  d->setSyntheticSourceForHostTest(fake_read, &g_spmi);
  fake_confirm_identity();
  CHECK(d->start(nullptr));
  const int rc = d->sampleAndPublish();
  CHECK_EQ_INT(rc, 0);
  CHECK(g_spmi.reads > 0);
  CHECK_EQ_INT(g_spmi.writes, 0);
  CHECK_EQ_INT(d->lastBms()->ok, 0);
  /* The read helper stores the callback's return value verbatim (-1
   * here); the driver negates it into lastError(), which reads 1. */
  CHECK_EQ_INT(d->lastBms()->identity.error, -1);
  CHECK_EQ_INT(native_qcom_battery_stats.samples_failed, 1);
  CHECK_EQ_INT(static_cast<int>(d->lastError()), 1);
  /* The identity read failed first, so no reference byte was read. */
  CHECK_EQ_INT(g_spmi.ref_revision_reads, 0);
  CHECK_EQ_INT(g_spmi.ref_ocv_reads, 0);
  CHECK_EQ_INT(g_spmi.bad_vmbms_reads, 0);
  checkSafeUnknown(d);
  checkUnverifiedMarker(d);
  freeDriver(d);
}

void case_unbound_fallback() {
  g_case = "unbound";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  fake_good_snapshot();

  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  fake_confirm_identity();
  CHECK(d->start(nullptr));
  /* No callback bound: zero SPMI traffic, safe state again. */
  CHECK_EQ_INT(d->sampleAndPublish(), 0);
  CHECK_EQ_INT(g_spmi.reads, 0);
  checkSafeUnknown(d);
  checkUnverifiedMarker(d);
  freeDriver(d);
}

void case_lbc_failure_still_safe() {
  g_case = "lbc-failure";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};
  fake_good_snapshot();
  g_spmi.fail_lbc = 1;

  KimitkBatteryPowerSource *d = startSyntheticDriver(good_ps_policy());
  const int rc = d->sampleAndPublish();
  checkFailClosedSample(d, rc);
  /* The BMS gate fails first, so the LBC is never read at all. */
  CHECK_EQ_INT(g_spmi.lbc_reads, 0);
  CHECK_EQ_INT(d->lastLbc()->ok, 0);
  CHECK_EQ_INT(native_qcom_battery_stats.samples_failed, 1);
  CHECK_EQ_INT(keyInt(d, "ExternalConnected"), 0);
  CHECK_EQ_INT(keyInt(d, "IsCharging"), 0);
  CHECK(!keyPresent(d, "CurrentCapacity"));
  CHECK(!(keyInt(d, "IsCharging") && !keyInt(d, "ExternalConnected")));
  freeDriver(d);
}

void case_vmbms_offset_contract() {
  g_case = "vmbms-offset-contract";
  fake_good_snapshot();
  for (uint16_t off = 0x08; off <= 0x0f; ++off) {
    CHECK(!y35a_pm8916_battery_vmbms_ref_offset_ok(off));
  }
  for (uint16_t off = 0xb0; off <= 0xb2; ++off) {
    CHECK(!y35a_pm8916_battery_vmbms_ref_offset_ok(off));
  }
  CHECK(y35a_pm8916_battery_vmbms_ref_offset_ok(0x00));
  CHECK(y35a_pm8916_battery_vmbms_ref_offset_ok(0x01));
  CHECK(y35a_pm8916_battery_vmbms_ref_offset_ok(0x6a));
  CHECK(y35a_pm8916_battery_vmbms_ref_offset_ok(0x6b));
  CHECK(!y35a_pm8916_battery_vmbms_ref_offset_ok(0x02));
  CHECK(!y35a_pm8916_battery_vmbms_ref_offset_ok(0x6c));

  y35a_pm8916_bms_raw_t out;
  memset(&out, 0, sizeof(out));
  CHECK_EQ_INT(y35a_pm8916_battery_read_bms(fake_read, &g_spmi, &out), -1);
  CHECK_EQ_INT(out.ok, 0);
  CHECK_EQ_INT(out.identity.error, Y35A_PM8916_BATTERY_ERR_UNVERIFIED);
  CHECK_EQ_INT(out.soc_lsb, 0);
  CHECK_EQ_INT(out.vbat_lsb, 0);
  CHECK_EQ_INT(out.ibat_lsb, 0);
  CHECK_EQ_INT(out.temp_lsb, 0);
  CHECK_EQ_INT(g_spmi.bad_vmbms_reads, 0);
  CHECK_EQ_INT(g_spmi.ref_revision_reads, 2);
  CHECK_EQ_INT(g_spmi.ref_ocv_reads, 2);
  CHECK_EQ_INT(g_spmi.lbc_reads, 0);
}

void case_not_started_no_read() {
  g_case = "not-started";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  fake_good_snapshot();
  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  d->setSyntheticSourceForHostTest(fake_read, &g_spmi);
  CHECK_EQ_INT(d->sampleAndPublish(), 0);
  CHECK_EQ_INT(g_spmi.reads, 0);
  freeDriver(d);
}

/* ------------------------------------------------------------------ */
/* group 6: source scan (zero hardware-write symbol)                   */
/* ------------------------------------------------------------------ */

const char *g_src_dir = nullptr;

char *readAll(const char *path) {
  FILE *f = fopen(path, "rb");
  if (f == nullptr) return nullptr;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *buf = (char *)malloc((size_t)n + 1u);
  if (buf == nullptr) {
    fclose(f);
    return nullptr;
  }
  size_t got = fread(buf, 1u, (size_t)n, f);
  buf[got] = 0;
  fclose(f);
  return buf;
}

/* Removes // and block comments so a comment mentioning a forbidden word
 * does not trip the scan. */
char *stripComments(const char *src) {
  size_t n = strlen(src);
  char *out = (char *)malloc(n + 1u);
  size_t o = 0;
  bool line = false, block = false;
  for (size_t i = 0; i < n; ++i) {
    char c = src[i];
    char next = (i + 1 < n) ? src[i + 1] : 0;
    if (line) {
      if (c == '\n') {
        line = false;
        out[o++] = c;
      }
      continue;
    }
    if (block) {
      if (c == '*' && next == '/') {
        block = false;
        ++i;
      }
      continue;
    }
    if (c == '/' && next == '/') {
      line = true;
      out[o++] = ' ';
      ++i;
      continue;
    }
    if (c == '/' && next == '*') {
      block = true;
      out[o++] = ' ';
      ++i;
      continue;
    }
    out[o++] = c;
  }
  out[o] = 0;
  return out;
}

/* Substring match that respects C identifier boundaries on both sides, so
 * "try" does not match "entry" and "MMIO" does not match "MMIOxxx". */
bool containsWord(const char *hay, const char *needle) {
  const size_t nl = strlen(needle);
  if (nl == 0) return false;
  const char *p = hay;
  while ((p = strstr(p, needle)) != nullptr) {
    const char before = (p == hay) ? ' ' : p[-1];
    const char after = p[nl];
    const bool b_ok = !(isalnum((unsigned char)before) || before == '_');
    const bool a_ok = !(isalnum((unsigned char)after) || after == '_');
    if (b_ok && a_ok) return true;
    p += nl;
  }
  return false;
}

void scanOne(const char *file, const char *const *forbidden, size_t nf) {
  char path[1024];
  snprintf(path, sizeof(path), "%s/%s", g_src_dir, file);
  char *src = readAll(path);
  CHECK(src != nullptr);
  if (src == nullptr) return;
  char *code = stripComments(src);
  for (size_t i = 0; i < nf; ++i) {
    if (containsWord(code, forbidden[i])) {
      printf("FAIL [source-scan] %s contains forbidden token: %s\n", file,
             forbidden[i]);
      ++g_failures;
    }
    ++g_checks;
  }
  free(code);
  free(src);
}

/* ------------------------------------------------------------------ */
/* group: stage4 SMB358/VM_BMS real-read diagnostics                    */
/* ------------------------------------------------------------------ */

static int stage4_fake_i2c_ok(void *ctx, uint8_t bus, uint8_t addr7,
                              uint8_t reg, uint8_t *out_byte) {
  (void)ctx;
  if (bus != Y35A_PD1502_SMB358_I2C_BUS_ALIAS ||
      addr7 != Y35A_PD1502_SMB358_I2C_ADDR7) {
    return -1;
  }
  *out_byte = (uint8_t)(reg ^ 0x5au);
  return 0;
}

static int stage4_fake_vmbms_ok(void *ctx, uint8_t sid, uint16_t addr,
                                uint8_t *out_byte) {
  (void)ctx;
  if (sid != Y35A_PM8916_BATTERY_VM_BMS_SID) {
    return -1;
  }
  if (addr == (uint16_t)(Y35A_PM8916_BATTERY_VM_BMS_BASE +
                        Y35A_PM8916_BATTERY_TYPE_OFF)) {
    *out_byte = 0x0bu;
    return 0;
  }
  if (addr == (uint16_t)(Y35A_PM8916_BATTERY_VM_BMS_BASE +
                        Y35A_PM8916_BATTERY_SUBTYPE_OFF)) {
    *out_byte = 0x0cu;
    return 0;
  }
  return -1;
}

static int stage4_fake_i2c_never_called(void *ctx, uint8_t bus,
                                        uint8_t addr7, uint8_t reg,
                                        uint8_t *out_byte) {
  (void)ctx; (void)bus; (void)addr7; (void)reg; (void)out_byte;
  CHECK(false);
  return -1;
}

void case_stage4_diagnostics() {
  g_case = "stage4-diagnostics";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  fake_good_snapshot();

  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  fake_confirm_identity();
  CHECK(d->start(nullptr));

  const uint8_t regs[3] = {0x03u, 0x3bu, 0x3cu};
  CHECK(d->setSmb358ProbeRegisters(regs, 3u));
  d->setSmb358ReadSource(stage4_fake_i2c_ok, nullptr, stage4_fake_vmbms_ok,
                         nullptr);

  /* Binding and probing a real SMB358/VM_BMS source never changes what is
   * published: the four keys this task names stay exactly the unbound
   * UNVERIFIED fallback, because y35a_pd1502_battery_sampling_ready() is
   * unchanged by this patch. */
  CHECK_EQ_INT(d->sampleAndPublish(), 0);
  checkSafeUnknown(d);
  checkUnverifiedMarker(d);

  const y35a_batt_stage4_snapshot_t *snap = d->lastStage4();
  CHECK_EQ_INT((int)snap->smb358_probe_count, 3);
  CHECK(snap->smb358_probe[0].ok == 1 && snap->smb358_probe[0].reg == 0x03u);
  CHECK(snap->smb358_probe[1].ok == 1 && snap->smb358_probe[1].reg == 0x3bu);
  CHECK(snap->smb358_probe[2].ok == 1 && snap->smb358_probe[2].reg == 0x3cu);
  CHECK(snap->vmbms_identity.real_bus_reached == 1);
  CHECK(snap->vmbms_identity.identity.type == 0x0bu);
  CHECK(snap->vmbms_identity.identity.subtype == 0x0cu);

  /* Fixed once: a second bind attempt with a callback that must never be
   * invoked is silently refused, exactly like setReadSource. */
  d->setSmb358ReadSource(stage4_fake_i2c_never_called, nullptr,
                         stage4_fake_vmbms_ok, nullptr);
  CHECK_EQ_INT(d->sampleAndPublish(), 0);
  CHECK_EQ_INT((int)d->lastStage4()->smb358_probe_count, 3);

  freeDriver(d);
}

void case_stage4_unbound_stays_not_reached() {
  g_case = "stage4-unbound";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  fake_good_snapshot();

  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  fake_confirm_identity();
  CHECK(d->start(nullptr));

  /* No stage4 source bound at all: never invents a byte or a reached bus,
   * distinct from a bound-but-failing source. */
  CHECK_EQ_INT(d->sampleAndPublish(), 0);
  const y35a_batt_stage4_snapshot_t *snap = d->lastStage4();
  CHECK_EQ_INT((int)snap->smb358_probe_count, 0);
  CHECK(snap->smb358_probe[0].ok == 0);
  CHECK(snap->vmbms_identity.real_bus_reached == 0);

  freeDriver(d);
}

void case_stage4_probe_registers_reject_oversize() {
  g_case = "stage4-probe-oversize";
  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  const uint8_t regs[5] = {1u, 2u, 3u, 4u, 5u};
  CHECK_EQ_INT(d->setSmb358ProbeRegisters(regs, 5u) ? 1 : 0, 0);
  freeDriver(d);
}

void case_source_scan() {
  g_case = "source-scan";
  const char *const kForbidden[] = {
      "spmi_write", "spmi_pmic_write", "spmi_pmic_masked_write",
      "writel", "writeb", "writew", "readl", "readb", "readw",
      "volatile", "MMIO", "mmio", "outl", "outb", "iowrite",
      "OSString::withCStringLen", "withCStringLen",
      "try", "catch", "throw", "dynamic_cast", "typeid", "type_info",
      "IOMalloc", "IOFree", "OSMalloc", "OSFree", "malloc(", "calloc(",
      "realloc("};
  /* `new ` is allowed exactly once: newDriver() constructs the test object.
   * The driver file itself must not allocate. */
  scanOne("QcomBatteryDriver.cpp", kForbidden,
          sizeof(kForbidden) / sizeof(kForbidden[0]));
  scanOne("QcomBatteryDriver.h", kForbidden,
          sizeof(kForbidden) / sizeof(kForbidden[0]));
  /* Positive control: the two v2 cores must be included, the read-only
   * header must be the only hardware access point. */
  char path[1024];
  snprintf(path, sizeof(path), "%s/QcomBatteryDriver.cpp", g_src_dir);
  char *src = readAll(path);
  CHECK(src != nullptr);
  if (src != nullptr) {
    CHECK(strstr(src, "y35a_pm8916_battery_read_bms") != nullptr);
    CHECK(strstr(src, "y35a_pm8916_battery_read_lbc") != nullptr);
    CHECK(strstr(src, "y35a_bms_chg_step") != nullptr);
    CHECK(strstr(src, "y35a_bms_chg_to_iopm") != nullptr);
    CHECK(strstr(src, "y35a_iopm_ps_validate_result") != nullptr);
    CHECK(strstr(src, "y35a_iopm_ps_validate_published") != nullptr);
    CHECK(strstr(src, "PE_parse_boot_argn") != nullptr);
    CHECK(strstr(src, "registerService") != nullptr);
    CHECK(strstr(src, "OSDefineMetaClassAndStructors") != nullptr);
    CHECK(strstr(src, "setReadSource") != nullptr);
    free(src);
  }
}

/* ------------------------------------------------------------------ */
/* group 7: log budget and lifecycle                                   */
/* ------------------------------------------------------------------ */

void case_log_budget() {
  g_case = "log-budget";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  mock_log_clear();
  qcom_battery_driver::resetLogBudgetsForTest();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};
  fake_good_snapshot();
  g_spmi.fail_bms = 1;

  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  d->setSyntheticSourceForHostTest(fake_read, &g_spmi);
  CHECK(d->start(nullptr));
  const uint32_t after_start = mock_log_count();
  CHECK_EQ_INT(after_start, 2); /* start ok + one gate-override UNVERIFIED */
  for (int i = 0; i < 20; ++i) (void)d->sampleAndPublish();
  /* The first unbound sample is the first occurrence of its own event kind
   * (unbound, distinct from the start gate override), so it prints once;
   * every repeat of an event kind is counted as suppressed, not printed
   * again. After 20 samples: 19 per-sample dedup hits + 1 budget refusal
   * for the first unbound line would be 20, but the budget is per boot and
   * still has room, so the first unbound line is written and the 19
   * remaining samples are dedup-suppressed. */
  CHECK_EQ_INT(mock_log_count(), after_start + 1);
  CHECK_EQ_INT(native_qcom_battery_stats.logs_suppressed, 39);
  CHECK_EQ_INT(native_qcom_battery_stats.unverified_logs, 2);
  CHECK_EQ_INT(native_qcom_battery_stats.logs_written, 3);
  freeDriver(d);

  /* A fresh budget allows a fresh line for a new object. */
  qcom_battery_driver::resetLogBudgetsForTest();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};
  mock_log_clear();
  KimitkBatteryPowerSource *d2 = newDriver();
  CHECK(d2->init(nullptr));
  CHECK(d2->start(nullptr));
  CHECK(mock_log_contains("UNVERIFIED"));
  freeDriver(d2);
}

void case_lifecycle() {
  g_case = "lifecycle";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  mock_reset_counters();
  mock_reset_lifecycle_counters();
  mock_log_clear();
  qcom_battery_driver::resetLogBudgetsForTest();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};

  /* Interned OSSymbols are global and intentionally outlive one object: a
   * symbol the first start() ever interned stays in the table with the
   * table's own reference. Warm the table once so the live counter below
   * measures the object, not symbol-table growth. */
  {
    KimitkBatteryPowerSource *warm = newDriver();
    CHECK(warm->init(nullptr));
    CHECK(warm->start(nullptr));
    warm->stop(nullptr);
    warm->release();
  }
  mock_reset_lifecycle_counters();
  const uint32_t live_before = mock_new_live();
  KimitkBatteryPowerSource *d = newDriver();
  /* newDriver() allocates the object itself (+1) and init() allocates its
   * property dictionary (+1). init() may be called once per object: a
   * second init would leak the first dictionary. */
  CHECK(d->init(nullptr));
  CHECK_EQ_INT(mock_new_live(), live_before + 2);
  CHECK_EQ_INT(d->start(nullptr), 1);
  d->stop(nullptr);
  CHECK(!d->started());
  CHECK(!d->deferredWaiting());
  CHECK(!d->refreshArmed());
  CHECK_EQ_INT(mock_batt_notifier_live(), 0);
  CHECK_EQ_INT(mock_batt_timer_live(), 0);
  CHECK_EQ_INT(mock_batt_workloop_live(), 0);
  CHECK_EQ_INT(mock_super_stop_calls(), 1);
  d->release();
  /* The object is gone, the counter is back. */
  CHECK_EQ_INT(mock_new_live(), live_before);
}

void case_refresh_timer() {
  g_case = "refresh-timer";
  /* Gate closed: zero notifier, zero timer, zero work loop. */
  mock_reset_boot_arg();
  mock_batt_reset_timer_counters();
  mock_batt_reset_notifier_counters();
  mock_log_clear();
  qcom_battery_driver::resetLogBudgetsForTest();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};
  {
    KimitkBatteryPowerSource *off = newDriver();
    CHECK(off->init(nullptr));
    CHECK(!off->start(nullptr));
    CHECK(!off->deferredWaiting());
    CHECK(!off->refreshArmed());
    CHECK_EQ_INT(mock_batt_notifier_live(), 0);
    CHECK_EQ_INT(mock_batt_timer_total(), 0);
    CHECK_EQ_INT(mock_batt_timer_live(), 0);
    CHECK_EQ_INT(mock_batt_workloop_live(), 0);
    freeDriver(off);
  }

  /* Stop before IOBlockStorageDriver matches: removes notifier, never creates
   * an early-boot work loop or timer. */
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  mock_batt_reset_timer_counters();
  mock_batt_reset_notifier_counters();
  mock_log_clear();
  qcom_battery_driver::resetLogBudgetsForTest();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};
  {
    KimitkBatteryPowerSource *early = newDriver();
    CHECK(early->init(nullptr));
    CHECK(early->start(nullptr));
    CHECK(early->deferredWaiting());
    CHECK(!early->refreshArmed());
    CHECK_EQ_INT(mock_batt_notifier_live(), 1);
    CHECK_EQ_INT(mock_batt_timer_total(), 0);
    CHECK_EQ_INT(mock_batt_workloop_live(), 0);
    CHECK(strcmp(mock_batt_notifier_type(), "IOServiceMatched") == 0);
    CHECK(strcmp(mock_batt_notifier_match_class(), "IOBlockStorageDriver") == 0);
    early->stop(nullptr);
    CHECK(!early->deferredWaiting());
    CHECK_EQ_INT(mock_batt_notifier_live(), 0);
    CHECK_EQ_INT(mock_batt_notifier_removed(), 1);
    CHECK_EQ_INT(mock_batt_timer_total(), 0);
    early->release();
  }

  /* Gate open: start() defers work loop/timer behind IOServiceMatched for
   * IOBlockStorageDriver. Firing boot-ready arms stepped 5s -> 15s -> 30s ->
   * 60s -> 60s exactly once, logs inst/ext/cap/err (8-line cap), zero SPMI
   * writes, clean cancel/release on stop(). */
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  mock_batt_reset_timer_counters();
  mock_batt_reset_notifier_counters();
  mock_log_clear();
  qcom_battery_driver::resetLogBudgetsForTest();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};
  fake_reset();

  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  d->setSyntheticSourceForHostTest(fake_read, &g_spmi);
  CHECK(d->start(nullptr));
  CHECK(d->deferredWaiting());
  CHECK(!d->refreshArmed());
  CHECK_EQ_INT(mock_batt_notifier_live(), 1);
  CHECK_EQ_INT(mock_batt_timer_live(), 0);
  CHECK_EQ_INT(mock_batt_workloop_live(), 0);
  CHECK_EQ_INT(native_qcom_battery_stats.refresh_started, 0);
  CHECK_EQ_INT(mock_batt_update_status_flushes(), 1);

  CHECK_EQ_INT(mock_batt_fire_boot_ready(), 1);
  CHECK_EQ_INT(mock_batt_fire_boot_ready(), 0); /* notifier disabled after first match */
  CHECK(d->refreshArmed());
  CHECK_EQ_INT(mock_batt_timer_live(), 1);
  CHECK_EQ_INT(mock_batt_workloop_live(), 1);
  CHECK_EQ_INT(mock_batt_timer_armed(), 1);
  CHECK_EQ_INT(mock_batt_timer_last_ms(), 5000);
  CHECK_EQ_INT(mock_batt_update_status_flushes(), 1);
  CHECK_EQ_INT(native_qcom_battery_stats.refresh_started, 1);

  const uint32_t expect_next[5] = {15000u, 30000u, 60000u, 60000u, 60000u};
  for (uint32_t i = 0; i < 5u; ++i) {
    CHECK_EQ_INT(mock_batt_timer_fire(), 1);
    CHECK_EQ_INT(mock_batt_timer_last_ms(), expect_next[i]);
    CHECK_EQ_INT(mock_batt_timer_armed(), 1);
    CHECK_EQ_INT(d->refreshTicks(), i + 1u);
    CHECK_EQ_INT(mock_batt_update_status_flushes(), i + 2u);
  }
  for (uint32_t i = 5u; i < 12u; ++i) {
    CHECK_EQ_INT(mock_batt_timer_fire(), 1);
    CHECK_EQ_INT(mock_batt_timer_last_ms(), 60000);
  }
  CHECK_EQ_INT(d->refreshTicks(), 12);
  CHECK_EQ_INT(native_qcom_battery_stats.refresh_ticks, 12);
  CHECK_EQ_INT(mock_batt_update_status_flushes(), 13);
  CHECK_EQ_INT(mock_log_contains("Y35A-BATT: refresh "), 8);
  CHECK_EQ_INT(mock_log_contains("inst=1 ext=0 "), 8);
  CHECK_EQ_INT(mock_log_contains("err=Y35aBmsReadFailed"), 8);
  CHECK_EQ_INT(mock_log_contains("err=<none>"), 0);
  CHECK_EQ_INT(mock_log_contains("cap=50"), 0);
  CHECK(!keyPresent(d, "CurrentCapacity"));
  CHECK_EQ_INT(g_spmi.writes, 0);
  CHECK_EQ_INT(g_spmi.reads, 0);

  d->stop(nullptr);
  CHECK(!d->deferredWaiting());
  CHECK(!d->refreshArmed());
  CHECK_EQ_INT(mock_batt_notifier_live(), 0);
  CHECK_EQ_INT(mock_batt_notifier_removed(), 1);
  CHECK_EQ_INT(mock_batt_timer_cancel_calls(), 1);
  CHECK_EQ_INT(mock_batt_timer_remove_calls(), 1);
  CHECK_EQ_INT(mock_batt_timer_live(), 0);
  CHECK_EQ_INT(mock_batt_workloop_live(), 0);
  CHECK_EQ_INT(native_qcom_battery_stats.refresh_stopped, 1);
  d->release();
}

void case_refresh_timer_planted_soc() {
  g_case = "refresh-timer-planted-soc";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  mock_batt_reset_timer_counters();
  mock_batt_reset_notifier_counters();
  mock_log_clear();
  qcom_battery_driver::resetLogBudgetsForTest();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};
  fake_good_snapshot();
  fake_set_u16(0x4008, 64u);

  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  d->setSyntheticSourceForHostTest(fake_read, &g_spmi);
  CHECK(d->start(nullptr));
  CHECK_EQ_INT(mock_batt_fire_boot_ready(), 1);
  CHECK_EQ_INT(mock_batt_timer_fire(), 1);
  CHECK_EQ_INT(mock_log_contains("err=Y35aBmsReadFailed"), 1);
  CHECK_EQ_INT(mock_log_contains("cap=64"), 0);
  CHECK_EQ_INT(mock_log_contains("cap=-"), 1);
  CHECK_EQ_INT(mock_log_contains("cap=0/100"), 0);
  CHECK(!keyPresent(d, "CurrentCapacity"));
  CHECK_EQ_INT(g_spmi.writes, 0);
  d->stop(nullptr);
  CHECK_EQ_INT(mock_batt_timer_live(), 0);
  d->release();
}

void case_all_failure_snapshot() {
  g_case = "all-fail";
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  fake_good_snapshot();
  g_spmi.fail_all = 1;
  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  d->setSyntheticSourceForHostTest(fake_read, &g_spmi);
  fake_confirm_identity();
  CHECK(d->start(nullptr));
  CHECK_EQ_INT(d->sampleAndPublish(), 0);
  CHECK(g_spmi.reads > 0);
  CHECK_EQ_INT(g_spmi.writes, 0);
  checkSafeUnknown(d);
  checkUnverifiedMarker(d);
  freeDriver(d);
}

/* SMB358 source stand-in: raw bytes in read order, run through the real
 * decode. read order: 39 30 35 36 37 38 3d 3e 00 01 39. */
struct FakeCharger {
  uint8_t raw[Y35A_SMB358_RO_READS];
  int fail;
  int calls;
};

void fake_charger_sample(void *ctx, y35a_smb358_ro_state_t *out,
                         y35a_smb358_live_diag_t *diag) {
  FakeCharger *f = static_cast<FakeCharger *>(ctx);
  ++f->calls;
  y35a_smb358_ro_clear(out);
  if (f->fail != 0) {
    out->status = Y35A_SMB358_RO_IO_ERROR;
    diag->rc = f->fail;
    return;
  }
  memcpy(out->raw, f->raw, sizeof(f->raw));
  out->reads_done = Y35A_SMB358_RO_READS;
  out->status = y35a_smb358_ro_decode(out);
}

bool errorConditionIs(KimitkBatteryPowerSource *d, const char *want) {
  OSString *s = OSDynamicCast(OSString, d->getProperty("ErrorCondition"));
  OSSymbol *y = OSDynamicCast(OSSymbol, d->getProperty("ErrorCondition"));
  const char *got = y != nullptr ? y->getCStringNoCopy()
                    : s != nullptr ? s->getCStringNoCopy()
                                   : nullptr;
  return got != nullptr && strcmp(got, want) == 0;
}

void case_smb358_publish() {
  g_case = "smb358-publish";
  mock_reset_boot_arg();
  mock_set_boot_arg(QCOM_BATTERY_BOOTARG, 1ull, 1);
  mock_batt_reset_timer_counters();
  mock_batt_reset_notifier_counters();
  mock_log_clear();
  qcom_battery_driver::resetLogBudgetsForTest();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};

  /* Fast charge on USB: CMD_A charge enable, STATUS_C phase 2. */
  FakeCharger f = {{0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x86,
                    0x14, 0x00},
                   0, 0};
  KimitkBatteryPowerSource *d = newDriver();
  CHECK(d->init(nullptr));
  d->setChargerSource(fake_charger_sample, &f);
  CHECK(d->start(nullptr));
  checkSafeUnknown(d);
  CHECK_EQ_INT(mock_batt_fire_boot_ready(), 1);
  CHECK_EQ_INT(f.calls, 0);

  /* Tick 1 never samples: the boot-time QUP4 probe may still be running. */
  CHECK_EQ_INT(mock_batt_timer_fire(), 1);
  CHECK_EQ_INT(f.calls, 0);
  checkSafeUnknown(d);

  CHECK_EQ_INT(mock_batt_timer_fire(), 1);
  CHECK_EQ_INT(f.calls, 1);
  CHECK_EQ_INT(keyInt(d, "ExternalConnected"), 1);
  CHECK_EQ_INT(keyInt(d, "AppleRawExternalConnected"), 1);
  CHECK_EQ_INT(keyInt(d, "ExternalChargeCapable"), 1);
  CHECK_EQ_INT(keyInt(d, "IsCharging"), 1);
  CHECK_EQ_INT(keyInt(d, "FullyCharged"), 0);
  CHECK_EQ_INT(keyInt(d, "BatteryInstalled"), 1);
  CHECK(!keyPresent(d, "CurrentCapacity"));
  CHECK(errorConditionIs(d, "Y35aSocUnknown"));
  CHECK((d->lastStatus() & Y35A_IOPM_PS_STATUS_BMS_READ_FAILED) == 0);
  CHECK((d->lastStatus() & Y35A_IOPM_PS_STATUS_NO_USABLE_SOC) != 0);
  CHECK(d->lastResult()->state == Y35A_IOPM_PS_STATE_UNKNOWN);

  /* Terminated charge (bytes of live54: 37=01, 3d=21). */
  f.raw[1] = 0x00;
  f.raw[4] = 0x01;
  f.raw[5] = 0x50;
  f.raw[6] = 0x21;
  CHECK_EQ_INT(mock_batt_timer_fire(), 1);
  CHECK_EQ_INT(keyInt(d, "ExternalConnected"), 1);
  CHECK_EQ_INT(keyInt(d, "IsCharging"), 0);
  CHECK_EQ_INT(keyInt(d, "FullyCharged"), 1);
  CHECK(!keyPresent(d, "CurrentCapacity"));

  /* A failed sample drops every flag of the previous one. */
  f.fail = -6211;
  CHECK_EQ_INT(mock_batt_timer_fire(), 1);
  checkSafeUnknown(d);
  CHECK(errorConditionIs(d, "Y35aBmsReadFailed"));

  /* Unplugged (0x39 bit0), then back. */
  f.fail = 0;
  f.raw[0] = 0x01;
  f.raw[10] = 0x01;
  CHECK_EQ_INT(mock_batt_timer_fire(), 1);
  CHECK_EQ_INT(keyInt(d, "ExternalConnected"), 0);
  CHECK_EQ_INT(keyInt(d, "IsCharging"), 0);
  CHECK_EQ_INT(keyInt(d, "FullyCharged"), 0);
  CHECK(errorConditionIs(d, "Y35aSocUnknown"));

  for (int i = 0; i < 8; ++i) CHECK_EQ_INT(mock_batt_timer_fire(), 1);
  CHECK_EQ_INT(native_qcom_battery_stats.charger_samples, 12);
  CHECK_EQ_INT(native_qcom_battery_stats.charger_ok, 11);
  CHECK_EQ_INT(mock_log_contains("Y35A-BATT: smb358 n="), 8);
  CHECK_EQ_INT(mock_log_contains("Y35A-BATT: smb358 raw="), 8);
  CHECK_EQ_INT(mock_log_contains("cap=50"), 0);
  freeDriver(d);

  /* y35a_batt_smb=0 keeps the source silent. */
  mock_reset_boot_arg();
  mock_set_boot_line("y35a_g=10");
  mock_set_boot_arg("y35a_batt_smb", 0ull, 1);
  mock_batt_reset_timer_counters();
  mock_batt_reset_notifier_counters();
  native_qcom_battery_stats = qcom_battery_driver::DriverStats{};
  FakeCharger off = f;
  off.calls = 0;
  KimitkBatteryPowerSource *q = newDriver();
  CHECK(q->init(nullptr));
  q->setChargerSource(fake_charger_sample, &off);
  CHECK(q->start(nullptr));
  CHECK_EQ_INT(mock_batt_fire_boot_ready(), 1);
  for (int i = 0; i < 4; ++i) CHECK_EQ_INT(mock_batt_timer_fire(), 1);
  CHECK_EQ_INT(off.calls, 0);
  CHECK_EQ_INT(native_qcom_battery_stats.charger_samples, 0);
  checkSafeUnknown(q);
  freeDriver(q);
  mock_reset_boot_arg();
}

void case_bitmap_gate() {
  g_case = "bitmap-gate";
  mock_reset_boot_arg();
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 0);
  mock_set_boot_line("y35a_g=10");
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 1);
  mock_set_boot_line("y35a_g=20");
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 0);
  mock_set_boot_line("y35a_g=10 y35a_batt_ro=0");
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 0);
  mock_set_boot_line("y35a_g=0 y35a_batt_ro=1");
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 1);
  mock_set_boot_line("y35a_g=10 y35a_g=20");
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 0);
  mock_set_boot_line("y35a_g=10 y35a_batt_ro=1 y35a_batt_ro=0");
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 0);
  mock_set_boot_line("y35a_g=xyz");
  CHECK_EQ_INT(qcom_battery_driver_gate_open_for_test(), 0);
  mock_set_boot_line("");
  mock_reset_boot_arg();
}

}  // namespace

void case_pd1502_vmbms_gate_closed() {
  g_case = "pd1502-vmbms-gate";
  CHECK_EQ_INT(Y35A_PD1502_VM_BMS_FIELDS_VERIFIED, 0);
  CHECK_EQ_INT(y35a_pd1502_battery_sampling_ready(), 0);
  char path[1024];
  snprintf(path, sizeof(path), "%s/y35a_pm8916_battery_ro_v1.h", g_src_dir);
  char *hdr = readAll(path);
  CHECK(hdr != nullptr);
  if (hdr != nullptr) {
    CHECK(strstr(hdr, "Y35A_PD1502_VM_BMS_FIELDS_VERIFIED = 0,") != nullptr);
    free(hdr);
  }
}

static int pd1502_header_pins(const char *hdr, const char *name, int value)
{
  char needle[160];
  snprintf(needle, sizeof(needle), "%s = %d", name, value);
  const char *hit = strstr(hdr, needle);
  if (hit == nullptr) {
    return 0;
  }
  char after = hit[strlen(needle)];
  return (after == ',' || after == '\n' || after == '\0') ? 1 : 0;
}

void case_pd1502_all_gates_pinned() {
  g_case = "pd1502-all-gates";
  CHECK_EQ_INT(Y35A_PD1502_DT_MAP_VERIFIED, 1);
  CHECK_EQ_INT(Y35A_PD1502_RUNTIME_MAP_VERIFIED, 0);
  CHECK_EQ_INT(Y35A_PD1502_SPMI_TRANSPORT_VERIFIED, 0);
  CHECK_EQ_INT(Y35A_PD1502_VM_BMS_FIELDS_VERIFIED, 0);
  CHECK_EQ_INT(Y35A_PD1502_I2C_TRANSPORT_VERIFIED, 0);
  CHECK_EQ_INT(Y35A_PD1502_SMB358_FIELDS_VERIFIED, 0);
  CHECK_EQ_INT(Y35A_PD1502_CHARGE_SOURCE_VERIFIED, 0);
  CHECK_EQ_INT(y35a_pd1502_battery_sampling_ready(), 0);
  char path[1024];
  snprintf(path, sizeof(path), "%s/y35a_pm8916_battery_ro_v1.h", g_src_dir);
  char *hdr = readAll(path);
  CHECK(hdr != nullptr);
  if (hdr != nullptr) {
    CHECK(pd1502_header_pins(hdr, "Y35A_PD1502_DT_MAP_VERIFIED", 1));
    CHECK(pd1502_header_pins(hdr, "Y35A_PD1502_RUNTIME_MAP_VERIFIED", 0));
    CHECK(pd1502_header_pins(hdr, "Y35A_PD1502_SPMI_TRANSPORT_VERIFIED", 0));
    CHECK(pd1502_header_pins(hdr, "Y35A_PD1502_VM_BMS_FIELDS_VERIFIED", 0));
    CHECK(pd1502_header_pins(hdr, "Y35A_PD1502_I2C_TRANSPORT_VERIFIED", 0));
    CHECK(pd1502_header_pins(hdr, "Y35A_PD1502_SMB358_FIELDS_VERIFIED", 0));
    CHECK(pd1502_header_pins(hdr, "Y35A_PD1502_CHARGE_SOURCE_VERIFIED", 0));
    const char *gate = strstr(hdr, "static inline int y35a_pd1502_battery_sampling_ready(void)");
    CHECK(gate != nullptr);
    if (gate != nullptr) {
      const char *end = strstr(gate, "\n}");
      CHECK(end != nullptr);
      if (end != nullptr) {
        char body[1024];
        size_t len = (size_t)(end - gate);
        if (len > sizeof(body) - 1) {
          len = sizeof(body) - 1;
        }
        memcpy(body, gate, len);
        body[len] = '\0';
        CHECK(strstr(body, "Y35A_PD1502_DT_MAP_VERIFIED") != nullptr);
        CHECK(strstr(body, "Y35A_PD1502_RUNTIME_MAP_VERIFIED") != nullptr);
        CHECK(strstr(body, "Y35A_PD1502_SPMI_TRANSPORT_VERIFIED") != nullptr);
        CHECK(strstr(body, "Y35A_PD1502_VM_BMS_FIELDS_VERIFIED") != nullptr);
        CHECK(strstr(body, "Y35A_PD1502_I2C_TRANSPORT_VERIFIED") != nullptr);
        CHECK(strstr(body, "Y35A_PD1502_SMB358_FIELDS_VERIFIED") != nullptr);
        CHECK(strstr(body, "Y35A_PD1502_CHARGE_SOURCE_VERIFIED") != nullptr);
      }
    }
    free(hdr);
  }
}

int main(int argc, char **argv) {
  g_src_dir = (argc > 1) ? argv[1] : ".";
  mock_register_meta(OSObject::metaClass());
  mock_register_meta(OSBoolean::metaClass());
  mock_register_meta(OSNumber::metaClass());
  mock_register_meta(OSSymbol::metaClass());
  mock_register_meta(OSString::metaClass());
  mock_register_meta(IOService::metaClass());
  mock_register_meta(IOPMPowerSource::metaClass());
  mock_register_meta(KimitkBatteryPowerSource::metaClass());

  case_default_off();
  case_gate_zero_value();
  case_gate_other_key();
  case_gate_nonzero_opens();
  case_start_unverified();
  case_full_snapshot();
  case_charger_online_charging();
  case_temp_fault_protection();
  case_temp_unknown_policy();
  case_voltage_fault_protection();
  case_soc_out_of_range();
  case_read_failure_fallback();
  case_unbound_fallback();
  case_lbc_failure_still_safe();
  case_vmbms_offset_contract();
  case_not_started_no_read();
  case_all_failure_snapshot();
  case_stage4_diagnostics();
  case_stage4_unbound_stays_not_reached();
  case_stage4_probe_registers_reject_oversize();
  case_source_scan();
  case_log_budget();
  case_lifecycle();
  case_refresh_timer();
  case_refresh_timer_planted_soc();
  case_bitmap_gate();
  case_smb358_publish();
  case_pd1502_vmbms_gate_closed();
  case_pd1502_all_gates_pinned();

  printf("checks=%d failures=%d\n", g_checks, g_failures);
  return (g_failures == 0) ? 0 : 1;
}
