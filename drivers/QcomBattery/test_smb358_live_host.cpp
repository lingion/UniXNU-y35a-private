// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// Host test of y35a_batt_smb358_live_v144.h against a register-level QUP4 +
// SMB358 stand-in (ASan + UBSan). The model is not silicon.
//
//   clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
//     -fno-sanitize-recover=all -I drivers/QcomBattery \
//     drivers/QcomBattery/test_smb358_live_host.cpp -o smb358_live_host

#include <stdio.h>
#include <string.h>

#include "y35a_batt_smb358_live_v144.h"

static int g_checks, g_failures;
#define CHECK(c)                                                  \
  do {                                                            \
    ++g_checks;                                                   \
    if (!(c)) {                                                   \
      ++g_failures;                                               \
      fprintf(stderr, "FAIL %s:%d %s\n", __func__, __LINE__, #c); \
    }                                                             \
  } while (0)

namespace {

const uint32_t kQup = 0x078b8000u;

struct Sim {
  uint32_t vote = 0x0001e400u, ahb = 0x2000cff0u, cbcr = 1u, rcg = 0u;
  uint32_t pin14 = 0x8u, pin15 = 0x8u, hwver = 0x20040000u;
  uint32_t state = 0, mx_read = 0, status = 0, clk_ctl = 0;
  uint32_t out[2] = {0, 0};
  int nout = 0;
  int in_ready = 0;
  uint8_t in_byte = 0;
  uint8_t reg[256] = {0};
  int bus_busy = 0;
  int nack_at = 0;   // 1-based transfer number that is not acknowledged
  int drop_clock_after = 0;  // transfer count after which the branch stops
  int transfers = 0, writes = 0, violations = 0, reads = 0;
  int sw_resets = 0, last_write_was_reset = 0;
  uint8_t order[32] = {0};
  uint32_t delays = 0;
};

bool clocked(const Sim &s) {
  return (s.vote & 0x400u) && !(s.ahb & 0x80000000u) && (s.cbcr & 1u) &&
         !(s.cbcr & 0x80000000u);
}

void run_transfer(Sim &s) {
  const uint32_t a0 = s.out[0] & 0xffffu, d0 = s.out[0] >> 16;
  const uint32_t a1 = s.out[1] & 0xffffu, d1 = s.out[1] >> 16;
  // START(write 0x57) DATA(pointer) | START(read 0x57) REC(1)
  if (s.nout != 2 || a0 != 0x1aeu || (d0 & 0xff00u) != 0x200u || a1 != 0x1afu ||
      d1 != 0x401u || s.mx_read != 1u) {
    ++s.violations;
    return;
  }
  s.nout = 0;
  if (s.transfers < 32) s.order[s.transfers] = uint8_t(d0);
  ++s.transfers;
  if (s.nack_at == s.transfers) {
    s.status |= 1u << 3;
    return;
  }
  s.in_byte = s.reg[uint8_t(d0)];
  s.in_ready = 1;
}

int sim_read(void *ctx, uint32_t pa, uint32_t *v) {
  Sim &s = *static_cast<Sim *>(ctx);
  ++s.reads;
  switch (pa) {
    case 0x01845004u:
      // The branch stops between two transfers: seen at the next clock check.
      if (s.drop_clock_after && s.transfers == s.drop_clock_after)
        s.cbcr = 0x80000000u;
      *v = s.vote;
      return 0;
    case 0x01801008u: *v = s.ahb; return 0;
    case 0x01805004u: *v = s.rcg; return 0;
    case 0x01805020u: *v = s.cbcr; return 0;
    case 0x0100e000u: *v = s.pin14; return 0;
    case 0x0100f000u: *v = s.pin15; return 0;
    default: break;
  }
  if ((pa & ~0xfffu) != kQup || !clocked(s)) {
    ++s.violations;
    *v = 0;
    return 0;
  }
  switch (pa & 0xfffu) {
    case 0x004: *v = s.state | 0x4u | 0x10u; return 0;
    case 0x018: *v = s.in_ready ? 1u << 5 : 0u; return 0;
    case 0x01c: *v = 0; return 0;
    case 0x030: *v = s.hwver; return 0;
    case 0x218:
      if (!s.in_ready) ++s.violations;
      *v = uint32_t(s.in_byte) | 0x0500u;
      s.in_ready = 0;
      return 0;
    case 0x404: *v = s.status | (s.bus_busy ? 1u << 8 : 0u); return 0;
    default: ++s.violations; *v = 0; return 0;
  }
}

int sim_write(void *ctx, uint32_t pa, uint32_t val) {
  Sim &s = *static_cast<Sim *>(ctx);
  ++s.writes;
  s.last_write_was_reset = 0;
  if ((pa & ~0xfffu) != kQup || !clocked(s)) {
    ++s.violations;
    return 0;
  }
  switch (pa & 0xfffu) {
    case 0x000: return 0;
    case 0x004: s.state = val & 3u; if (s.state == 1u && s.nout == 2) run_transfer(s); return 0;
    case 0x008: return 0;
    case 0x00c:
      ++s.sw_resets;
      s.last_write_was_reset = 1;
      s.state = 0;
      s.nout = 0;
      s.status = 0;
      s.in_ready = 0;
      return 0;
    case 0x018: case 0x01c: case 0x020: return 0;
    case 0x110:
      if (s.nout < 2) s.out[s.nout++] = val;
      else ++s.violations;
      return 0;
    case 0x208: s.mx_read = val; return 0;
    case 0x400: s.clk_ctl = val; return 0;
    case 0x404: s.status &= ~val; return 0;
    default: ++s.violations; return 0;
  }
}

void sim_delay(void *ctx, uint32_t us) { static_cast<Sim *>(ctx)->delays += us; }

y35a_q46_ops_t ops_for(Sim &s) {
  y35a_q46_ops_t o = {&s, sim_read, sim_write, sim_delay, nullptr};
  return o;
}

// Bytes as the chip answered on live54 (0x30 and 0x3e were not read there).
void load_live54(Sim &s) {
  s.reg[0x00] = 0x86; s.reg[0x01] = 0x14;
  s.reg[0x35] = 0x00; s.reg[0x36] = 0x00; s.reg[0x37] = 0x01;
  s.reg[0x38] = 0x50; s.reg[0x39] = 0x00; s.reg[0x3d] = 0x21;
}

void sample(Sim &s, y35a_smb358_ro_state_t *st, y35a_smb358_live_diag_t *d) {
  const y35a_q46_ops_t o = ops_for(s);
  y35a_smb358_live_sample(&o, st, d);
}

void test_happy_live54_bytes() {
  Sim s;
  load_live54(s);
  y35a_smb358_ro_state_t st;
  y35a_smb358_live_diag_t d;
  sample(s, &st, &d);
  CHECK(d.rc == 0 && d.refused == 0);
  CHECK(st.status == Y35A_SMB358_RO_OK && st.reads_done == Y35A_SMB358_RO_READS);
  CHECK(st.external_known == 1 && st.external_connected == 1);
  CHECK(st.charging_known == 1 && st.is_charging == 0);
  CHECK(st.full_known == 1 && st.fully_charged == 1);
  static const uint8_t want[11] = {0x39, 0x30, 0x35, 0x36, 0x37, 0x38,
                                   0x3d, 0x3e, 0x00, 0x01, 0x39};
  CHECK(s.transfers == 11 && memcmp(s.order, want, sizeof(want)) == 0);
  CHECK(s.violations == 0);
  CHECK(s.sw_resets == 12 && s.last_write_was_reset == 1);
  CHECK(s.clk_ctl == ((3u << 8) | ((19200000u / 100000u) / 2u - 3u)));
}

void test_preconditions_write_nothing() {
  for (int which = 0; which < 6; ++which) {
    Sim s;
    load_live54(s);
    if (which == 0) s.vote = 0;
    if (which == 1) s.ahb = 0x80000000u;
    if (which == 2) s.cbcr = 0x80000000u;
    if (which == 3) s.pin15 = 0x1u;
    if (which == 4) s.hwver = 0x10000000u;
    if (which == 5) s.bus_busy = 1;
    y35a_smb358_ro_state_t st;
    y35a_smb358_live_diag_t d;
    sample(s, &st, &d);
    CHECK(d.rc != 0);
    CHECK(st.external_known == 0 && st.reads_done == 0);
    CHECK(s.writes == 0 && s.transfers == 0 && s.violations == 0);
    CHECK((which < 3) == (st.status == Y35A_SMB358_RO_CLOCK_OFF));
  }
}

void test_nack_ends_sample() {
  Sim s;
  load_live54(s);
  s.nack_at = 4;
  y35a_smb358_ro_state_t st;
  y35a_smb358_live_diag_t d;
  sample(s, &st, &d);
  CHECK(d.rc == Y35A_Q46_ERR_NACK && st.status == Y35A_SMB358_RO_IO_ERROR);
  CHECK(st.reads_done == 3 && st.external_known == 0);
  CHECK(s.transfers == 4 && s.last_write_was_reset == 1 && s.violations == 0);
}

void test_clock_lost_mid_sample() {
  Sim s;
  load_live54(s);
  s.drop_clock_after = 3;
  y35a_smb358_ro_state_t st;
  y35a_smb358_live_diag_t d;
  sample(s, &st, &d);
  CHECK(d.rc != 0 && st.external_known == 0);
  CHECK(s.transfers == 3);
  // No register of the unclocked controller is touched afterwards.
  CHECK(s.violations == 0);
}

void test_allow_lists() {
  static const uint8_t ok[] = {0x00, 0x01, 0x30, 0x35, 0x36, 0x37,
                               0x38, 0x39, 0x3d, 0x3e};
  int allowed = 0;
  for (int r = 0; r < 256; ++r) {
    if (!y35a_q46_pointer_allowed(Y35A_Q46_PROBE_SMB358, uint8_t(r))) continue;
    CHECK(memchr(ok, r, sizeof(ok)) != nullptr);
    ++allowed;
  }
  CHECK(allowed == int(sizeof(ok)));
  y35a_q46_run_t run = {};
  run.probe = Y35A_Q46_PROBE_SMB358;
  run.base = kQup;
  run.addr7 = 0x57;
  // No store outside the QUP4 page, and no OUT FIFO word outside a transfer.
  CHECK(!y35a_q46_write_allowed(&run, 0x01805020u, 1u));
  CHECK(!y35a_q46_write_allowed(&run, 0x0100e000u, 0x8u));
  CHECK(!y35a_q46_write_allowed(&run, 0x01845004u, 0x400u));
  CHECK(!y35a_q46_write_allowed(&run, kQup + 0x110u, 0x010001aeu));
}

void test_missing_ops_fail_closed() {
  y35a_smb358_ro_state_t st;
  y35a_smb358_live_diag_t d;
  y35a_smb358_live_sample(nullptr, &st, &d);
  CHECK(d.rc == Y35A_Q46_ERR_DISABLED && st.external_known == 0);
}

}  // namespace

int main() {
  test_happy_live54_bytes();
  test_preconditions_write_nothing();
  test_nack_ends_sample();
  test_clock_lost_mid_sample();
  test_allow_lists();
  test_missing_ops_fail_closed();
  printf("smb358_live_host: checks=%d failures=%d\n", g_checks, g_failures);
  return g_failures ? 1 : 0;
}
