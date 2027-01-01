// SPDX-License-Identifier: BSD-2-Clause-Patent
// Runs the production core. No IOKit replacements and no hardware emulation.
#include "QcomWcnssRoCore.h"
#include <cstdio>
#include <cstring>
#include <limits>

static unsigned checks;
static unsigned failures;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
  ++failures; std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); \
} } while (0)

using namespace qcom_wcnss_ro;

int main() {
  CHECK(!gateOpen(0, 1));
  CHECK(!gateOpen(1, 0));
  CHECK(gateOpen(1, 1));
  for (uint32_t v = 2; v != 4096; ++v) CHECK(!gateOpen(1, v));
  CHECK(!gateOpen(1, std::numeric_limits<uint32_t>::max()));

  {
    int present = 0;
    uint32_t value = 0;
    gateResolve(&present, &value, "");
    CHECK(!gateOpen(present, value));
    gateResolve(&present, &value, "y35a_g=1");
    CHECK(gateOpen(present, value));
    present = 1;
    value = 0;
    gateResolve(&present, &value, "y35a_g=1 y35a_wifi_ro=0");
    CHECK(!gateOpen(present, value));
    present = 0;
    value = 0;
    gateResolve(&present, &value, "y35a_g=0 y35a_wifi_ro=1");
    CHECK(gateOpen(present, value));
    present = 0;
    value = 0;
    gateResolve(&present, &value, "y35a_g=1 y35a_g=0");
    CHECK(!gateOpen(present, value));
    present = 0;
    value = 0;
    gateResolve(&present, &value, "y35a_g=2");
    CHECK(!gateOpen(present, value));
    present = 0;
    value = 0;
    gateResolve(&present, &value, "y35a_g=1 y35a_wifi_ro=1 y35a_wifi_ro=0");
    CHECK(!gateOpen(present, value));
  }

  Summary s;
  std::memset(&s, 0xa5, sizeof(s));
  // An invalid input address must never be read behind a closed gate.
  const Inputs *invalid = reinterpret_cast<const Inputs *>(uintptr_t(1));
  CHECK(evaluate(0, 1, invalid, &s) == kGateClosed);
  CHECK(s.fw_files_seen == 0 && s.nv_bytes == 0 && !s.inputs_verified);
  CHECK(s.hardware_ready == 0 && s.smd_state == 0);
  CHECK(evaluate(1, 2, invalid, &s) == kGateClosed);
  CHECK(evaluate(1, 1, nullptr, &s) == kInputsMissing);
  CHECK(s.fw_files_ok == 0 && s.fw_error == Y35A_WCNSS_FW_ERR_LOAD);
  CHECK(s.nv_error == Y35A_NV_ERR_NULL && !s.inputs_verified);
  CHECK(evaluate(1, 1, nullptr, nullptr) == kBadArgument);

  Inputs in = {};
  CHECK(evaluate(1, 1, &in, &s) == kInputsRejected);
  CHECK(s.fw_files_seen == 0 && !s.inputs_verified);
  uint8_t bad = 0;
  // Wrong sizes must be rejected before hashing or touching supplied bytes.
  in.firmware[0].bytes = &bad;
  in.firmware[0].size = std::numeric_limits<size_t>::max();
  in.nv.bytes = &bad;
  in.nv.size = std::numeric_limits<size_t>::max();
  CHECK(evaluate(1, 1, &in, &s) == kInputsRejected);
  CHECK(s.fw_files_seen == 1 && s.fw_error == Y35A_WCNSS_FW_ERR_SIZE);
  CHECK(s.nv_error == Y35A_NV_ERR_SAMPLE_LEN && s.nv_bytes == 0);
  CHECK(s.hardware_ready == 0 && s.mmio_reads == 0 && s.mmio_writes == 0);

  // Actual parser bytes. This small malformed fixture never passes identity.
  uint8_t nv[32] = {};
  nv[0] = nv[1] = nv[2] = nv[3] = 0xff;
  nv[4] = 0xbe; nv[5] = 0xba; nv[6] = 0xfe; nv[7] = 0xca;
  nv[8] = 23; nv[10] = 128; nv[12] = 1; nv[13] = 2;
  y35a_wcnss_nv_info_t nvInfo = {};
  CHECK(y35a_wcnss_nv_validate(nv, sizeof(nv), Y35A_NV_SAMPLE_LEN, &nvInfo)
        == Y35A_NV_ERR_SAMPLE_LEN);
  in = Inputs{};
  in.nv.bytes = nv; in.nv.size = sizeof(nv);
  CHECK(evaluate(1, 1, &in, &s) == kInputsRejected && !s.inputs_verified);

  uint8_t packet[28] = {};
  packet[0] = 8; // SMD payload length
  packet[20] = 1; // WDI type
  packet[24] = 8; // WDI total length
  uint8_t before[sizeof(packet)];
  std::memcpy(before, packet, sizeof(packet));
  TransportSummary t = {};
  CHECK(inspectTransport(packet, sizeof(packet), &t) == 0);
  CHECK(t.smd_payload_bytes == 8 && t.wdi_type == 1 && t.wdi_bytes == 8);
  CHECK(std::memcmp(before, packet, sizeof(packet)) == 0);
  for (size_t n = 0; n < sizeof(packet); ++n) {
    std::memset(&t, 0xa5, sizeof(t));
    CHECK(inspectTransport(packet, n, &t) != 0);
    CHECK(t.wdi_type == 0 && t.wdi_bytes == 0);
  }
  CHECK(inspectTransport(nullptr, 0, &t) == kBadArgument);
  CHECK(inspectTransport(packet, sizeof(packet), nullptr) == kBadArgument);
  CHECK(inspectTransport(&bad, std::numeric_limits<size_t>::max(), &t)
        == kInputTooLarge);
  for (unsigned offset = 14; offset < 20; ++offset) {
    packet[offset] = 1;
    CHECK(inspectTransport(packet, sizeof(packet), &t) != 0);
    packet[offset] = 0;
  }
  packet[12] = 0x80;
  CHECK(inspectTransport(packet, sizeof(packet), &t) != 0);
  packet[12] = 0;
  packet[24] = 9;
  CHECK(inspectTransport(packet, sizeof(packet), &t) != 0);
  packet[24] = 7;
  CHECK(inspectTransport(packet, sizeof(packet), &t) != 0);
  packet[24] = 8; packet[20] = 0;
  CHECK(inspectTransport(packet, sizeof(packet), &t) != 0);
  packet[20] = 1; packet[22] = 2;
  CHECK(inspectTransport(packet, sizeof(packet), &t) != 0);
  packet[22] = 0; packet[0] = 7;
  CHECK(inspectTransport(packet, sizeof(packet), &t) != 0);
  packet[0] = 9;
  CHECK(inspectTransport(packet, sizeof(packet), &t) != 0);

  uint8_t frame[36] = {};
  frame[0] = 0x80; // Beacon MAC header; no on-air claim.
  FrameSummary f = {};
  CHECK(inspectFrame(frame, sizeof(frame), &f) == 0);
  CHECK(f.type == 0 && f.subtype == 8 && f.header_bytes == 24);
  CHECK(f.body_bytes == 12);
  for (size_t n = 0; n < 24; ++n) {
    CHECK(inspectFrame(frame, n, &f) != 0);
    CHECK(f.header_bytes == 0 && f.body_bytes == 0);
  }
  frame[0] = 4; // Control frame is refused.
  CHECK(inspectFrame(frame, sizeof(frame), &f) != 0);
  CHECK(inspectFrame(&bad, std::numeric_limits<size_t>::max(), &f) == kInputTooLarge);
  CHECK(inspectFrame(nullptr, 0, &f) == kBadArgument);
  CHECK(inspectFrame(frame, sizeof(frame), nullptr) == kBadArgument);

  // Truncated byte sequences exercise the real parsers under both sanitizers.
  uint32_t rng = 1;
  for (unsigned i = 0; i < 8192; ++i) {
    for (size_t j = 0; j < sizeof(frame); ++j) {
      rng = rng * 1664525u + 1013904223u;
      frame[j] = uint8_t(rng >> 24);
    }
    const size_t n = i % (sizeof(frame) + 1);
    (void)inspectFrame(frame, n, &f);
    (void)inspectTransport(frame, n, &t);
    CHECK(f.header_bytes <= n && t.wdi_bytes <= n);
  }
  std::printf("wcnss_ro_host: %u checks, %u failures\n", checks, failures);
  return failures ? 1 : 0;
}
