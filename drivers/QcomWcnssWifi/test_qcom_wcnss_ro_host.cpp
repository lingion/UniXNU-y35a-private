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
  // ---- DTB10 metadata-only contract (independent literals) --------------
  // Expectations below are written from the XINGCHI-O DTB10 report, never
  // from the header macros under test.
  const Dtb10Summary d = dtb10Summary();
  CHECK(d.windows == 23 && d.irqs == 9 && d.clocks == 11 && d.supplies == 9);
  CHECK(d.pin_states == 6 && d.dt_confirmed == 1 && d.verified == 0);
  const y35a_wcnss_dtb10_evidence_t ev = y35a_wcnss_dtb10_evidence_status();
  CHECK(ev.dt_confirmed == 1 && ev.verified == 0);
  CHECK(ev.runtime_board_verified == 0 && ev.register_layout_verified == 0);
  CHECK(ev.read_side_effects_verified == 0 && ev.power_clocks_verified == 0);
  CHECK(ev.i2c_transport_verified == 0 && ev.firmware_running_verified == 0);
  for (size_t i = 0; i < Y35A_WCNSS_WINDOW_COUNT; ++i) {
    CHECK(Y35A_WCNSS_WINDOWS[i].dt_confirmed == 1 && Y35A_WCNSS_WINDOWS[i].verified == 0);
    CHECK(Y35A_WCNSS_WINDOWS[i].size != 0);
    CHECK(Y35A_WCNSS_WINDOWS[i].base <= UINT64_MAX - Y35A_WCNSS_WINDOWS[i].size);
  }
  for (size_t i = 0; i < Y35A_WCNSS_IRQ_COUNT; ++i)
    CHECK(Y35A_WCNSS_IRQS[i].dt_confirmed == 1 && Y35A_WCNSS_IRQS[i].verified == 0);
  for (size_t i = 0; i < Y35A_WCNSS_CLOCK_COUNT; ++i)
    CHECK(Y35A_WCNSS_CLOCKS[i].dt_confirmed == 1 && Y35A_WCNSS_CLOCKS[i].verified == 0);
  for (size_t i = 0; i < Y35A_WCNSS_SUPPLY_COUNT; ++i)
    CHECK(Y35A_WCNSS_SUPPLIES[i].dt_confirmed == 1 && Y35A_WCNSS_SUPPLIES[i].verified == 0);
  for (size_t i = 0; i < Y35A_WCNSS_PIN_STATE_COUNT; ++i)
    CHECK(Y35A_WCNSS_PIN_STATES[i].dt_confirmed == 1 &&
          Y35A_WCNSS_PIN_STATES[i].verified == 0);

  // Literal window table: base/size pairs from DTB10 (not from the header).
  const uint64_t lit_base[23] = {0x078b8000ULL, 0x07884000ULL, 0x0a000000ULL,
    0x0b011008ULL, 0x0a21b000ULL, 0x03204000ULL, 0x03200800ULL, 0x0a100400ULL,
    0x0a205050ULL, 0x0a219000ULL, 0x0a080488ULL, 0x0a080fb0ULL, 0x0a08040cULL,
    0x0a0120a8ULL, 0x0a012448ULL, 0x0a080c00ULL, 0x0a21b000ULL, 0x86300000ULL,
    0x0b011008ULL, 0x00060000ULL, 0x0193d000ULL, 0x0b011008ULL, 0x8bd00000ULL};
  const uint64_t lit_size[23] = {0x1000ULL, 0x23f00ULL, 0x280000ULL, 0x4ULL,
    0x3000ULL, 0x100ULL, 0x200ULL, 0x200ULL, 0x200ULL, 0x20ULL, 0x8ULL, 0x8ULL,
    0x8ULL, 0x8ULL, 0x8ULL, 0x1ULL, 0x3000ULL, 0x100000ULL, 0x4ULL, 0x8000ULL,
    0x8ULL, 0x4ULL, 0x600000ULL};
  for (size_t i = 0; i < 23; ++i) {
    CHECK(Y35A_WCNSS_WINDOWS[i].base == lit_base[i]);
    CHECK(Y35A_WCNSS_WINDOWS[i].size == lit_size[i]);
  }
  // Spot names must not drift.
  CHECK(std::strcmp(Y35A_WCNSS_WINDOWS[2].name, "wcnss_mmio") == 0);
  CHECK(std::strcmp(Y35A_WCNSS_WINDOWS[15].name, "pronto_mcu_base") == 0);
  CHECK(std::strcmp(Y35A_WCNSS_WINDOWS[22].name, "pheripheral_region@0") == 0);

  // Boundary: first/last byte, last full access, cross, misaligned, widths.
  for (size_t i = 0; i < 23; ++i) {
    const uint64_t b = Y35A_WCNSS_WINDOWS[i].base;
    const uint64_t n = Y35A_WCNSS_WINDOWS[i].size;
    CHECK(y35a_wcnss_window_contains(i, b, 1));
    CHECK(y35a_wcnss_window_contains(i, b + n - 1, 1));
    CHECK(!y35a_wcnss_window_contains(i, b + n, 1));
    if (b > 0) CHECK(!y35a_wcnss_window_contains(i, b - 1, 1));
    CHECK(!y35a_wcnss_window_contains(i, UINT64_MAX, 1));
    CHECK(!y35a_wcnss_window_contains(i, UINT64_MAX, 2));
    CHECK(!y35a_wcnss_window_contains(i, UINT64_MAX, 4));
    if (n >= 4) {
      CHECK(y35a_wcnss_window_contains(i, b + ((n - 4) & ~UINT64_C(3)), 4));
      CHECK(!y35a_wcnss_window_contains(i, b + ((n - 4) & ~UINT64_C(3)) + 1, 4));
    }
    if (n >= 2) {
      CHECK(y35a_wcnss_window_contains(i, b + ((n - 2) & ~UINT64_C(1)), 2));
      CHECK(!y35a_wcnss_window_contains(i, b + ((n - 2) & ~UINT64_C(1)) + 1, 2));
    }
    // Widths other than 1/2/4 are refused even on a legal byte.
    for (unsigned w = 0; w <= 8; ++w) {
      if (w == 1u || w == 2u || w == 4u) continue;
      CHECK(!y35a_wcnss_window_contains(i, b, w));
      CHECK(!y35a_wcnss_window_contains(i, b + (w ? 8 : 0), w));
    }
  }
  // Cross-window access must not be accepted.
  CHECK(y35a_wcnss_window_contains(0, 0x078b8ffcULL, 4));
  CHECK(!y35a_wcnss_window_contains(0, 0x078b9000ULL, 1));
  CHECK(!y35a_wcnss_window_contains(0, 0x078b8ffeULL, 4));
  CHECK(y35a_wcnss_window_contains(2, 0x0a21b000ULL, 4));
  CHECK(y35a_wcnss_window_contains(3, 0x0b011008ULL, 4));
  CHECK(!y35a_wcnss_window_contains(3, 0x0b01100cULL, 4));
  CHECK(y35a_wcnss_window_contains(22, 0x8c2ffffcULL, 4));
  CHECK(!y35a_wcnss_window_contains(22, 0x8c300000ULL, 1));
  // The 1-byte pronto_mcu_base cannot carry a 2- or 4-byte access.
  CHECK(y35a_wcnss_window_contains(15, 0x0a080c00ULL, 1));
  CHECK(!y35a_wcnss_window_contains(15, 0x0a080c00ULL, 2));
  CHECK(!y35a_wcnss_window_contains(15, 0x0a080c00ULL, 4));
  CHECK(y35a_wcnss_window_at(23) == NULL);
  CHECK(!y35a_wcnss_window_contains(99, 0x0a000000ULL, 4));

  // IRQ: GIC rows are INTID = number + 32; SMB358 is TLMM and not a GIC id.
  for (size_t i = 0; i < 9; ++i) {
    if (Y35A_WCNSS_IRQS[i].controller == 1u)
      CHECK(Y35A_WCNSS_IRQS[i].intid == Y35A_WCNSS_IRQS[i].number + 32u);
  }
  CHECK(Y35A_WCNSS_IRQS[0].controller == 0x48u && Y35A_WCNSS_IRQS[0].number == 62u);
  CHECK(Y35A_WCNSS_IRQS[0].flags == 8u && Y35A_WCNSS_IRQS[0].intid == 0u);
  CHECK(Y35A_WCNSS_IRQS[3].number == 145u && Y35A_WCNSS_IRQS[3].flags == 0u &&
        Y35A_WCNSS_IRQS[3].intid == 177u);
  CHECK(Y35A_WCNSS_IRQS[4].number == 146u && Y35A_WCNSS_IRQS[4].flags == 0u &&
        Y35A_WCNSS_IRQS[4].intid == 178u);
  CHECK(Y35A_WCNSS_IRQS[5].number == 149u && Y35A_WCNSS_IRQS[5].flags == 1u &&
        Y35A_WCNSS_IRQS[5].intid == 181u);
  CHECK(Y35A_WCNSS_IRQS[6].number == 142u && Y35A_WCNSS_IRQS[6].intid == 174u);
  CHECK(Y35A_WCNSS_IRQS[7].number == 144u && Y35A_WCNSS_IRQS[7].intid == 176u);
  CHECK(Y35A_WCNSS_IRQS[8].number == 143u && Y35A_WCNSS_IRQS[8].intid == 175u);
  CHECK(std::strcmp(Y35A_WCNSS_IRQS[1].name, "qup_irq") == 0 &&
        Y35A_WCNSS_IRQS[1].intid == 130u && Y35A_WCNSS_IRQS[1].flags == 0u);
  CHECK(std::strcmp(Y35A_WCNSS_IRQS[2].name, "bam_irq") == 0 &&
        Y35A_WCNSS_IRQS[2].intid == 270u);

  // Clocks: WLAN xo and PIL xo are distinct ids and must never be merged.
  CHECK(Y35A_WCNSS_CLOCKS[2].provider == 0x0au && Y35A_WCNSS_CLOCKS[2].id == 0x0116b76fu);
  CHECK(Y35A_WCNSS_CLOCKS[6].provider == 0x0au && Y35A_WCNSS_CLOCKS[6].id == 0x89dae6d0u);
  CHECK(Y35A_WCNSS_CLOCKS[2].id != Y35A_WCNSS_CLOCKS[6].id);
  CHECK(Y35A_WCNSS_CLOCKS[0].provider == 0x42u && Y35A_WCNSS_CLOCKS[0].id == 0x8caa5b4fu);
  CHECK(Y35A_WCNSS_CLOCKS[1].provider == 0x42u && Y35A_WCNSS_CLOCKS[1].id == 0xd7f40f6fu);
  CHECK(Y35A_WCNSS_CLOCKS[4].provider == 0xd6u && Y35A_WCNSS_CLOCKS[4].id == 0x8121ac15u);
  CHECK(Y35A_WCNSS_CLOCKS[10].provider == 0x42u && Y35A_WCNSS_CLOCKS[10].id == 0x37a21414u);

  // Supplies: the corner vote is an ordinal, not microvolts.
  CHECK(Y35A_WCNSS_SUPPLIES[2].voltage_corner == 1u);
  CHECK(Y35A_WCNSS_SUPPLIES[2].min_raw == 1u && Y35A_WCNSS_SUPPLIES[2].max_raw == 7u);
  CHECK(std::strcmp(Y35A_WCNSS_SUPPLIES[2].provider_name, "8916_s1_corner") == 0);
  for (size_t i = 0; i < 9; ++i)
    if (i != 2) CHECK(Y35A_WCNSS_SUPPLIES[i].voltage_corner == 0u);
  CHECK(Y35A_WCNSS_SUPPLIES[1].min_raw == 500000u && Y35A_WCNSS_SUPPLIES[1].max_raw == 1287500u);
  CHECK(Y35A_WCNSS_SUPPLIES[6].min_raw == 3300000u && Y35A_WCNSS_SUPPLIES[6].max_raw == 3300000u);

  // Pinctrl: sleep keeps function=1; gpio_default is the only function=0.
  CHECK(Y35A_WCNSS_PIN_STATES[3].function == 1u && Y35A_WCNSS_PIN_STATES[3].pin_count == 5u);
  CHECK(Y35A_WCNSS_PIN_STATES[4].function == 1u && Y35A_WCNSS_PIN_STATES[4].drive_strength == 2u);
  CHECK(Y35A_WCNSS_PIN_STATES[5].function == 0u);
  for (size_t i = 0; i < 6; ++i) CHECK(Y35A_WCNSS_PIN_STATES[i].first_pin >= 14u);

  // Disposition: no input can ever produce a success code.
  for (int present = 0; present <= 1; ++present) {
    for (uint32_t value = 0; value < 4; ++value) {
      for (size_t i = 0; i < 23; ++i) {
        for (unsigned w = 0; w <= 8; ++w) {
          const int r = dtb10Disposition(present, value, i, lit_base[i], w);
          CHECK(r == Y35A_WCNSS_GATE_CLOSED || r == Y35A_WCNSS_BAD_REQUEST ||
                r == Y35A_WCNSS_HARDWARE_HOLD);
          if (present == 0 || value != 1u) CHECK(r == Y35A_WCNSS_GATE_CLOSED);
          else CHECK(r == Y35A_WCNSS_HARDWARE_HOLD ||
                     r == Y35A_WCNSS_BAD_REQUEST);
        }
      }
    }
  }
  CHECK(dtb10Disposition(1, 1, 2, 0x0a000000ULL, 4) == Y35A_WCNSS_HARDWARE_HOLD);
  CHECK(dtb10Disposition(1, 1, 2, 0x0a000004ULL, 4) == Y35A_WCNSS_HARDWARE_HOLD);
  CHECK(dtb10Disposition(1, 1, 2, 0x0a000002ULL, 4) == Y35A_WCNSS_BAD_REQUEST);
  CHECK(dtb10Disposition(1, 1, 2, 0x0a280000ULL, 1) == Y35A_WCNSS_BAD_REQUEST);
  CHECK(dtb10Disposition(1, 1, 15, 0x0a080c00ULL, 4) == Y35A_WCNSS_BAD_REQUEST);
  CHECK(dtb10Disposition(1, 1, 15, 0x0a080c00ULL, 1) == Y35A_WCNSS_HARDWARE_HOLD);
  CHECK(dtb10Disposition(1, 1, 23, 0x0a000000ULL, 4) == Y35A_WCNSS_BAD_REQUEST);
  CHECK(dtb10Disposition(1, 1, 2, UINT64_MAX, 4) == Y35A_WCNSS_BAD_REQUEST);
  CHECK(dtb10Disposition(1, 2, 2, 0x0a000000ULL, 4) == Y35A_WCNSS_GATE_CLOSED);
  CHECK(dtb10Disposition(0, 1, 2, 0x0a000000ULL, 4) == Y35A_WCNSS_GATE_CLOSED);

  std::printf("wcnss_ro_host: %u checks, %u failures\n", checks, failures);
  return failures ? 1 : 0;
}
