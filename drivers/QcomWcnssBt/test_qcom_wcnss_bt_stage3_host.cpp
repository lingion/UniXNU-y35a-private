// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host unit tests for the QcomWcnssBtStage3Core.h integration wrapper.
// Pure in-memory: no MMIO, no SMD, no file I/O, no hardware of any kind.
// Compiled and run once as C++17 under ASan+UBSan. The wrapped header's
// OWN tests (test_stage3.c, C11 and C++17) are re-run unchanged alongside
// this file as a regression gate; see the report for both result sets.
#ifndef BT_STAGE3_CORE_HEADER
#define BT_STAGE3_CORE_HEADER "QcomWcnssBtStage3Core.h"
#endif

#include BT_STAGE3_CORE_HEADER
#include <cstdio>
#include <cstring>
#include <limits>

static unsigned checks;
static unsigned failures;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
  ++failures; std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); \
} } while (0)

using namespace qcom_wcnss_bt_stage3;

// ---- gate: closed by default, open only at present!=0 && value==1 -----
static void test_gate_default_closed()
{
  CHECK(!gateOpen(0, 1));
  CHECK(!gateOpen(1, 0));
  CHECK(gateOpen(1, 1));
  for (uint32_t v = 2; v != 4096; ++v) CHECK(!gateOpen(1, v));
  CHECK(!gateOpen(1, std::numeric_limits<uint32_t>::max()));
  CHECK(!gateOpen(0, std::numeric_limits<uint32_t>::max()));
}

// ---- bringUp: closed gate never touches/inits the transport -----------
static void test_bringup_gate_closed()
{
  y35a_bt_stage3_transport_t t;
  Summary s;
  std::memset(&t, 0xa5, sizeof(t)); // poison: must stay untouched
  int rc = bringUp(0, 1, &t, &s);
  CHECK(rc == kGateClosed);
  CHECK(s.version == 1 && s.transport_inited == 0 && s.acl_state == 0);
  CHECK(s.cmd_state == 0 && s.holds == 0 && s.rejects == 0 && s.last_rc == 0);
  CHECK(s.role_mapping_confirmed == 0);
  // Poison pattern still present: bringUp() never called y35a_bt_stage3_init.
  unsigned char *raw = reinterpret_cast<unsigned char *>(&t);
  bool untouched = true;
  for (size_t i = 0; i < sizeof(t); ++i) if (raw[i] != 0xa5) untouched = false;
  CHECK(untouched);

  rc = bringUp(1, 0, &t, &s);
  CHECK(rc == kGateClosed && s.transport_inited == 0);
  CHECK(bringUp(0, 1, nullptr, &s) == kBadArgument);
  CHECK(bringUp(0, 1, &t, nullptr) == kBadArgument);
}

// ---- bringUp: open gate initializes both channels CLOSED --------------
static void test_bringup_gate_open()
{
  y35a_bt_stage3_transport_t t;
  Summary s;
  std::memset(&t, 0xa5, sizeof(t));
  int rc = bringUp(1, 1, &t, &s);
  CHECK(rc == Y35A_BT_STAGE3_OK);
  CHECK(s.last_rc == Y35A_BT_STAGE3_OK);
  CHECK(s.transport_inited == 1);
  CHECK(s.acl_state == Y35A_BT_STAGE3_SMD_CLOSED);
  CHECK(s.cmd_state == Y35A_BT_STAGE3_SMD_CLOSED);
  CHECK(s.holds == 0 && s.rejects == 0);
  CHECK(s.role_mapping_confirmed == 0);
}

// ---- step/frame: explicit-role pass-through, never OK on accept -------
static void test_step_and_frame_pass_through()
{
  y35a_bt_stage3_transport_t t;
  Summary s;
  CHECK(bringUp(1, 1, &t, &s) == Y35A_BT_STAGE3_OK);

  int rc = step(&t, Y35A_BT_STAGE3_ROLE_ACL, Y35A_BT_STAGE3_SMD_EV_OPEN, &s);
  CHECK(rc == Y35A_BT_STAGE3_ERR_HARDWARE_HOLD && s.last_rc == rc);
  CHECK(s.acl_state == Y35A_BT_STAGE3_SMD_OPENING && s.holds == 1);
  rc = step(&t, Y35A_BT_STAGE3_ROLE_ACL, Y35A_BT_STAGE3_SMD_EV_OPENED, &s);
  CHECK(rc == Y35A_BT_STAGE3_ERR_HARDWARE_HOLD);
  CHECK(s.acl_state == Y35A_BT_STAGE3_SMD_OPENED && s.holds == 2);

  // CMD before ACL OPENED (already OPENED here) now succeeds-to-hold; the
  // cross-channel order itself is covered by the wrapped header's own
  // test_cmd_before_acl_ordering (test_stage3.c), re-run unchanged.
  rc = step(&t, Y35A_BT_STAGE3_ROLE_CMD, Y35A_BT_STAGE3_SMD_EV_OPEN, &s);
  CHECK(rc == Y35A_BT_STAGE3_ERR_HARDWARE_HOLD);
  rc = step(&t, Y35A_BT_STAGE3_ROLE_CMD, Y35A_BT_STAGE3_SMD_EV_OPENED, &s);
  CHECK(rc == Y35A_BT_STAGE3_ERR_HARDWARE_HOLD);
  CHECK(s.cmd_state == Y35A_BT_STAGE3_SMD_OPENED);

  uint8_t buf[16] = {};
  rc = frame(&t, Y35A_BT_STAGE3_ROLE_ACL, Y35A_BT_STAGE3_PKT_ACL, 7u, sizeof(buf), &s);
  CHECK(rc == Y35A_BT_STAGE3_ERR_HARDWARE_HOLD && s.last_rc == rc);
  CHECK(s.holds == 5); // 4 step holds above + this frame hold

  rc = frame(&t, Y35A_BT_STAGE3_ROLE_ACL, Y35A_BT_STAGE3_PKT_ACL, 0u, sizeof(buf), &s);
  CHECK(rc == Y35A_BT_STAGE3_ERR_ZERO_LEN);

  CHECK(step(nullptr, Y35A_BT_STAGE3_ROLE_ACL, Y35A_BT_STAGE3_SMD_EV_OPEN, &s)
        == kBadArgument);
  CHECK(step(&t, Y35A_BT_STAGE3_ROLE_ACL, Y35A_BT_STAGE3_SMD_EV_OPEN, nullptr)
        == kBadArgument);
  CHECK(frame(nullptr, Y35A_BT_STAGE3_ROLE_ACL, Y35A_BT_STAGE3_PKT_ACL, 7u,
              sizeof(buf), &s) == kBadArgument);
  CHECK(frame(&t, Y35A_BT_STAGE3_ROLE_ACL, Y35A_BT_STAGE3_PKT_ACL, 7u,
              sizeof(buf), nullptr) == kBadArgument);

  // Unknown role: wrapper does not pre-validate, delegates to the wrapped
  // header, which rejects it and increments its own reject counter.
  uint32_t rejects_before = s.rejects;
  rc = step(&t, 7, Y35A_BT_STAGE3_SMD_EV_OPEN, &s);
  CHECK(rc == Y35A_BT_STAGE3_ERR_ARG);
  CHECK(s.rejects == rejects_before + 1u);
}

// ---- uninitialized-transport send rejection (never this wrapper's OK) --
static void test_step_on_uninitialized_transport()
{
  y35a_bt_stage3_transport_t t;
  Summary s;
  std::memset(&t, 0, sizeof(t)); // inited == 0; bringUp() never called

  int rc = step(&t, Y35A_BT_STAGE3_ROLE_ACL, Y35A_BT_STAGE3_SMD_EV_OPEN, &s);
  CHECK(rc == Y35A_BT_STAGE3_ERR_NOT_INIT && s.last_rc == rc);
  CHECK(s.transport_inited == 0);

  uint8_t buf[16] = {};
  rc = frame(&t, Y35A_BT_STAGE3_ROLE_ACL, Y35A_BT_STAGE3_PKT_ACL, 7u, sizeof(buf), &s);
  CHECK(rc == Y35A_BT_STAGE3_ERR_NOT_INIT);
}

int main() {
  test_gate_default_closed();
  test_bringup_gate_closed();
  test_bringup_gate_open();
  test_step_and_frame_pass_through();
  test_step_on_uninitialized_transport();
  std::fprintf(stdout, "checks=%u failures=%u\n", checks, failures);
  if (failures != 0) {
    std::fprintf(stdout, "BT STAGE3 WRAPPER TESTS FAILED\n");
    return 1;
  }
  std::fprintf(stdout, "ALL BT STAGE3 WRAPPER TESTS PASSED\n");
  return 0;
}
