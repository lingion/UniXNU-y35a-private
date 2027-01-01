// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host contracts for the SDCC2 read-only core. No IOKit replacement and no
// hardware: the only backend is an in-memory register model.
#include "QcomSdcc2RoCore.h"
#include <cstdio>
#include <cstring>
#include <limits>

static unsigned checks;
static unsigned failures;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
  ++failures; std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); \
} } while (0)

using namespace qcom_sdcc2_ro;

/* DTB10 absolute addresses, typed as literals on purpose: the model must not
   derive its window from the macro under test. */
static const uint64_t kDtHcBase = UINT64_C(0x07864900);
static const uint64_t kDtHcEnd = UINT64_C(0x07864a1c);
static const uint64_t kDtCoreBase = UINT64_C(0x07864000);
static const uint64_t kDtCoreEnd = UINT64_C(0x07864800);

struct Model {
  uint8_t hc[0x11c];
  uint8_t core[0x800];
  unsigned calls;
  unsigned faults;
  uint64_t last_addr;
  uint32_t last_width;
  uint32_t fault_index; /* 0xffffffff = no fault */
};

static void model_init(Model *m) {
  std::memset(m, 0, sizeof(*m));
  m->fault_index = 0xffffffffu;
  /* Distinct, non-zero values at the six whitelisted absolute addresses. */
  m->hc[0xfe] = 0x34; m->hc[0xff] = 0x12;
  m->hc[0x40] = 0x78; m->hc[0x41] = 0x56; m->hc[0x42] = 0x34; m->hc[0x43] = 0x12;
  m->hc[0x44] = 0xf0; m->hc[0x45] = 0xde; m->hc[0x46] = 0xbc; m->hc[0x47] = 0x9a;
  m->hc[0x24] = 0x00; m->hc[0x25] = 0x00; m->hc[0x26] = 0xff; m->hc[0x27] = 0x00;
  m->hc[0x29] = 0x0f;
  m->hc[0x2c] = 0x10; m->hc[0x2d] = 0x00;
}

static int model_read(void *ctx, uint64_t addr, uint32_t width, uint32_t *value) {
  Model *m = static_cast<Model *>(ctx);
  const uint8_t *base = nullptr;
  uint64_t off;
  uint32_t v = 0;
  if (m == nullptr || value == nullptr) return -1;
  if (m->fault_index != 0xffffffffu && m->calls == m->fault_index) {
    ++m->calls; ++m->faults; return -1;
  }
  ++m->calls;
  m->last_addr = addr;
  m->last_width = width;
  if (width == 0u || width > 4u) return -1;
  if (addr >= kDtHcBase && addr < kDtHcEnd) {
    base = m->hc; off = addr - kDtHcBase;
    if ((uint64_t)width > kDtHcEnd - addr) return -1;
  } else if (addr >= kDtCoreBase && addr < kDtCoreEnd) {
    base = m->core; off = addr - kDtCoreBase;
    if ((uint64_t)width > kDtCoreEnd - addr) return -1;
  } else {
    return -1; /* outside both DTB windows: no read */
  }
  for (uint32_t i = 0u; i < width; ++i)
    v |= (uint32_t)base[off + i] << (8u * i);
  *value = v;
  return 0;
}

static int never_read(void *ctx, uint64_t addr, uint32_t width, uint32_t *value) {
  (void)ctx; (void)addr; (void)width; (void)value;
  ++checks; ++failures;
  std::fprintf(stderr, "FAIL: read callback invoked behind a closed gate\n");
  return -1;
}

static int gate_case(const char *args, size_t capacity) {
  return requested(args, capacity) ? 1 : 0;
}

static void test_gate() {
  static const char ok[] = "y35a_sdcc2_ro=1";
  static const char zeros[] = "\0y35a_sdcc2_ro=1";
  char bounded[Y35A_SDCC2_BOOTARGS_MAX];
  char longbuf[Y35A_SDCC2_BOOTARGS_MAX + 8];
  size_t i;
  CHECK(gate_case(ok, sizeof(ok)) == 1);
  CHECK(gate_case(ok, sizeof(ok) - 1u) == 0); /* no NUL inside capacity */
  CHECK(gate_case("y35a_sdcc2_ro=0", 16) == 0);
  CHECK(gate_case("y35a_sdcc2_ro=2", 16) == 0);
  CHECK(gate_case("y35a_sdcc2_ro=01", 17) == 0);
  CHECK(gate_case("y35a_sdcc2_ro=1x", 17) == 0);
  CHECK(gate_case("y35a_sdcc2_ro", 14) == 0);
  CHECK(gate_case("y35a_sdcc2_ro=", 15) == 0);
  CHECK(gate_case("", 1) == 0);
  CHECK(gate_case("y35a_sdcc2_ro=1 y35a_sdcc2_ro=1", 31) == 0);
  CHECK(gate_case(" y35a_sdcc2_ro=1 ", 18) == 1);
  CHECK(gate_case("y35a_tf_ro=1", 13) == 0);
  CHECK(gate_case("y35a_sdcc2_ro=1x", 17) == 0);
  CHECK(gate_case("xy35a_sdcc2_ro=1", 17) == 0);
  CHECK(gate_case("y35a_sdcc2_ro=1;y35a_sdcc2_ro=1", 32) == 0);
  CHECK(gate_case("y35a_sdcc2_ro =1", 16) == 0);
  CHECK(gate_case("y35a_sdcc2_ro=1\ty35a_sdcc2_ro=1", 32) == 0);
  CHECK(gate_case(zeros, 17) == 0); /* leading NUL means empty string */
  CHECK(gate_case("y35a_sdcc2_ro=1", 0) == 0);
  CHECK(gate_case("y35a_sdcc2_ro=1", Y35A_SDCC2_BOOTARGS_MAX + 1u) == 0);
  CHECK(gate_case(nullptr, 16) == 0);
  std::memset(longbuf, ' ', sizeof(longbuf));
  std::memcpy(longbuf, ok, sizeof(ok) - 1u);
  longbuf[Y35A_SDCC2_BOOTARGS_MAX] = '\0';
  CHECK(gate_case(longbuf, Y35A_SDCC2_BOOTARGS_MAX) == 0); /* 256 bytes incl NUL, too long */
  std::memset(bounded, 'a', sizeof(bounded));
  std::memcpy(bounded, ok, sizeof(ok) - 1u);
  bounded[sizeof(ok) - 1u] = '\0';
  CHECK(gate_case(bounded, Y35A_SDCC2_BOOTARGS_MAX) == 1);
  /* A non-printable byte anywhere before the NUL closes the gate. */
  std::memcpy(bounded, ok, sizeof(ok));
  bounded[5] = (char)0x01; /* control byte inside the token */
  CHECK(gate_case(bounded, 32) == 0);
  for (i = 0; i < 16; ++i) {
    std::memcpy(bounded, ok, sizeof(ok));
    bounded[i] = (char)(bounded[i] == 'y' ? 'z' : bounded[i]);
    if (bounded[i] != ok[i]) CHECK(gate_case(bounded, sizeof(ok)) == 0);
  }
  CHECK(gateOpen(ok, sizeof(ok)) == true);
  CHECK(gateOpen("y35a_sdcc2_ro=0", 16) == false);
}

static void test_default_closed_zero_reads() {
  Model m;
  y35a_sdcc2_ro_config cfg;
  Summary s;
  int rc;
  /* Absolute-address anchors: the six reads must hit DTB10 hc_mem exactly. */
  CHECK(Y35A_SDCC2_HC_BASE == UINT64_C(0x07864900));
  CHECK(Y35A_SDCC2_HC_SIZE == UINT64_C(0x11c));
  CHECK(Y35A_SDCC2_CORE_BASE == UINT64_C(0x07864000));
  CHECK(Y35A_SDCC2_CORE_SIZE == UINT64_C(0x800));
  CHECK(0xfeULL == 0x078649feULL - 0x07864900ULL); /* HOST_VERSION */
  CHECK(0x40ULL == 0x07864940ULL - 0x07864900ULL); /* CAPABILITIES */
  CHECK(0x44ULL == 0x07864944ULL - 0x07864900ULL); /* CAPABILITIES_1 */
  CHECK(0x24ULL == 0x07864924ULL - 0x07864900ULL); /* PRESENT_STATE */
  CHECK(0x29ULL == 0x07864929ULL - 0x07864900ULL); /* POWER_CONTROL */
  CHECK(0x2cULL == 0x0786492cULL - 0x07864900ULL); /* CLOCK_CONTROL */
  CHECK(0x07864900ULL - 0x07864000ULL == 0x900ULL); /* HC = core + 0x900 */
  CHECK(0x07864000ULL + 0x800ULL == 0x07864800ULL); /* core end */
  model_init(&m);
  /* No boot args at all: closed, zero reads, no callback, no crash. */
  CHECK(makeConfig(nullptr, 0, 1u, 1u, model_read, &m, &cfg) == kSuccess);
  rc = readSnapshot(&cfg, &s);
  CHECK(rc == Y35A_SDCC2_CLOSED);
  CHECK(m.calls == 0u);
  CHECK(s.status == Y35A_SDCC2_CLOSED);
  CHECK(s.valid_mask == 0u && s.reads_attempted == 0u && s.reads_ok == 0u);
  CHECK(s.verified == 0u && s.mmio_writes == 0u && s.card_writes == 0u);
  CHECK(s.power_switches == 0u);
  CHECK(makeConfig("y35a_sdcc2_ro=0", 16, 1u, 1u, model_read, &m, &cfg) == kSuccess);
  CHECK(readSnapshot(&cfg, &s) == Y35A_SDCC2_CLOSED && m.calls == 0u);
  CHECK(makeConfig("y35a_sdcc2_ro=2", 16, 1u, 1u, model_read, &m, &cfg) == kSuccess);
  CHECK(readSnapshot(&cfg, &s) == Y35A_SDCC2_CLOSED && m.calls == 0u);
  CHECK(makeConfig("y35a_sdcc2_ro=1 y35a_sdcc2_ro=1", 31, 1u, 1u, model_read, &m, &cfg) == kSuccess);
  CHECK(readSnapshot(&cfg, &s) == Y35A_SDCC2_CLOSED && m.calls == 0u);
  /* Closed gate must not call the callback even when it would crash. */
  CHECK(makeConfig("y35a_sdcc2_ro=0", 16, 1u, 1u, never_read, nullptr, &cfg) == kSuccess);
  CHECK(readSnapshot(&cfg, &s) == Y35A_SDCC2_CLOSED);
  /* Open gate but unattested identity or access: still zero reads. */
  CHECK(makeConfig("y35a_sdcc2_ro=1", 16, 0u, 1u, model_read, &m, &cfg) == kSuccess);
  CHECK(readSnapshot(&cfg, &s) == Y35A_SDCC2_NOT_READY && m.calls == 0u);
  CHECK(makeConfig("y35a_sdcc2_ro=1", 16, 1u, 0u, model_read, &m, &cfg) == kSuccess);
  CHECK(readSnapshot(&cfg, &s) == Y35A_SDCC2_NOT_READY && m.calls == 0u);
  CHECK(makeConfig("y35a_sdcc2_ro=1", 16, 2u, 2u, model_read, &m, &cfg) == kSuccess);
  CHECK(readSnapshot(&cfg, &s) == Y35A_SDCC2_NOT_READY && m.calls == 0u);
  /* Open gate with a null read callback: no crash, explicit error. */
  CHECK(makeConfig("y35a_sdcc2_ro=1", 16, 1u, 1u, nullptr, nullptr, &cfg) == kSuccess);
  CHECK(readSnapshot(&cfg, &s) == Y35A_SDCC2_BAD_ARGUMENT && m.calls == 0u);
  CHECK(readSnapshot(nullptr, &s) == Y35A_SDCC2_BAD_ARGUMENT);
  CHECK(readSnapshot(&cfg, nullptr) == kBadArgument);
  CHECK(makeConfig("y35a_sdcc2_ro=1", 16, 1u, 1u, model_read, &m, nullptr) == kBadArgument);
}

static void test_open_whitelist_sequence() {
  static const uint64_t addrs[6] = {
    0x078649feULL, 0x07864940ULL, 0x07864944ULL,
    0x07864924ULL, 0x07864929ULL, 0x0786492cULL };
  static const uint32_t widths[6] = { 2u, 4u, 4u, 4u, 1u, 2u };
  static const uint32_t values[6] = {
    0x1234u, 0x12345678u, 0x9abcdef0u, 0x00ff0000u, 0x0fu, 0x0010u };
  Model m;
  y35a_sdcc2_ro_config cfg;
  Summary s;
  int rc;
  model_init(&m);
  CHECK(makeConfig("y35a_sdcc2_ro=1", 16, 1u, 1u, model_read, &m, &cfg) == kSuccess);
  CHECK(cfg.bootargs_capacity == 16u);
  rc = readSnapshot(&cfg, &s);
  CHECK(rc == Y35A_SDCC2_OK && rc == kSuccess);
  CHECK(m.calls == 6u && m.faults == 0u);
  CHECK(s.status == Y35A_SDCC2_OK);
  CHECK(s.valid_mask == 0x3fu && s.reads_attempted == 6u && s.reads_ok == 6u);
  CHECK(s.failed_index == UINT32_MAX);
  CHECK(s.verified == 0u && s.mmio_writes == 0u && s.card_writes == 0u);
  CHECK(s.power_switches == 0u);
  for (size_t i = 0u; i < 6u; ++i) CHECK(s.raw[i] == values[i]);
  /* Re-run one read at a time to pin every address and width. */
  for (size_t i = 0u; i < 6u; ++i) {
    const y35a_sdcc2_register *reg = y35a_sdcc2_register_at(i);
    uint32_t v = 0xffffffffu;
    Model one;
    model_init(&one);
    CHECK(makeConfig("y35a_sdcc2_ro=1", 16, 1u, 1u, model_read, &one, &cfg) == kSuccess);
    CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, reg->offset, reg->width, &v) == Y35A_SDCC2_OK);
    CHECK(one.calls == 1u && one.last_addr == addrs[i] && one.last_width == widths[i]);
    CHECK(v == values[i] && reg->verified == 0u && reg->layout_verified == 1u);
  }
}

static void test_read_fault_stops() {
  Model m;
  y35a_sdcc2_ro_config cfg;
  Summary s;
  model_init(&m);
  m.fault_index = 3u; /* PRESENT_STATE */
  CHECK(makeConfig("y35a_sdcc2_ro=1", 16, 1u, 1u, model_read, &m, &cfg) == kSuccess);
  CHECK(readSnapshot(&cfg, &s) == Y35A_SDCC2_READ_ERROR);
  CHECK(m.calls == 4u && m.faults == 1u);
  CHECK(s.status == Y35A_SDCC2_READ_ERROR);
  CHECK(s.failed_index == 3u && s.valid_mask == 0x07u);
  CHECK(s.reads_attempted == 4u && s.reads_ok == 3u);
  CHECK(s.verified == 0u && s.mmio_writes == 0u && s.card_writes == 0u);
  CHECK(s.power_switches == 0u);
  /* Fault on the very first read: nothing else is touched. */
  model_init(&m);
  m.fault_index = 0u;
  CHECK(makeConfig("y35a_sdcc2_ro=1", 16, 1u, 1u, model_read, &m, &cfg) == kSuccess);
  CHECK(readSnapshot(&cfg, &s) == Y35A_SDCC2_READ_ERROR && m.calls == 1u);
  CHECK(s.failed_index == 0u && s.valid_mask == 0u && s.reads_attempted == 1u);
}

static void test_window_bounds() {
  Model m;
  y35a_sdcc2_ro_config cfg;
  uint32_t v = 0xdeadbeefu;
  model_init(&m);
  CHECK(makeConfig("y35a_sdcc2_ro=1", 16, 1u, 1u, model_read, &m, &cfg) == kSuccess);
  /* HC window is [0x07864900, 0x07864a1c); core is [0x07864000, 0x07864800). */
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, Y35A_SDCC2_HC_SIZE, 1u, &v) == Y35A_SDCC2_OUT_OF_RANGE);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, Y35A_SDCC2_HC_SIZE - 1u, 2u, &v) == Y35A_SDCC2_OUT_OF_RANGE);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, UINT64_MAX, 1u, &v) == Y35A_SDCC2_OUT_OF_RANGE);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, UINT64_MAX - 3u, 4u, &v) == Y35A_SDCC2_OUT_OF_RANGE);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, 0x40u, 3u, &v) == Y35A_SDCC2_BAD_ARGUMENT);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, 0x40u, 8u, &v) == Y35A_SDCC2_BAD_ARGUMENT);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, 0x41u, 4u, &v) == Y35A_SDCC2_NOT_WHITELISTED);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, 0x2du, 2u, &v) == Y35A_SDCC2_NOT_WHITELISTED);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, 0x110u, 4u, &v) == Y35A_SDCC2_NOT_WHITELISTED);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, 0x11cu, 1u, &v) == Y35A_SDCC2_OUT_OF_RANGE);
  /* Core window is inside the DTB but holds no whitelisted register. */
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_CORE, 0x0u, 4u, &v) == Y35A_SDCC2_NOT_WHITELISTED);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_CORE, 0x50u, 4u, &v) == Y35A_SDCC2_NOT_WHITELISTED);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_CORE, Y35A_SDCC2_CORE_SIZE, 1u, &v) == Y35A_SDCC2_OUT_OF_RANGE);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_CORE, Y35A_SDCC2_CORE_SIZE - 1u, 2u, &v) == Y35A_SDCC2_OUT_OF_RANGE);
  CHECK(y35a_sdcc2_read_register(&cfg, 2, 0x40u, 4u, &v) == Y35A_SDCC2_BAD_ARGUMENT);
  CHECK(y35a_sdcc2_read_register(&cfg, -1, 0x40u, 4u, &v) == Y35A_SDCC2_BAD_ARGUMENT);
  CHECK(y35a_sdcc2_read_register(&cfg, Y35A_SDCC2_HC, 0x40u, 4u, nullptr) == Y35A_SDCC2_BAD_ARGUMENT);
  CHECK(m.calls == 0u); /* every rejected request must not reach the backend */
  CHECK(v == 0u); /* out is cleared on entry, before any rejection */
}

int main() {
  test_gate();
  test_default_closed_zero_reads();
  test_open_whitelist_sequence();
  test_read_fault_stops();
  test_window_bounds();
  std::printf("PASS: %u checks, %u failures; default reads=0, writes=0, power switches=0, verified=0\n",
              checks, failures);
  return failures ? 1 : 0;
}
