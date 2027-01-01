// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// Host C++17 unit tests for QcomGpuA306Driver (M1/M2a strictly read-only IOKit
// shell + in-memory ring/IB1/fence state machine + UserClient skeleton).
// Compile with -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined.

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "QcomGpuA306Driver.h"
#include "mock_iokit_host.h"
#include <pexpert/pexpert.h>

using namespace qcom_gpu_a306_driver;

namespace {

int g_checks = 0;
uint32_t g_baseNewLive = 0u;

/* Synthetic sixth-clock slot for the host FakeMmio only. NOT a real register:
 * gtcu_iface_clk has no verified PD1502 CBCR binding. */
const uint32_t kTestGtcuIfaceCbcrPa = 0x0ff00040u;

void check(bool cond, const char *msg, int line) {
  g_checks++;
  if (!cond) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, msg);
    std::exit(1);
  }
}

#define CHECK(c) check((c), #c, __LINE__)

uint32_t loadLe32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

struct FakeMmio {
  std::map<uint32_t, uint32_t> regs;
  std::vector<uint32_t> readAddrs;
  bool failNext = false;
  uint32_t flipPa = 0u;
  uint32_t flipCount = 0u;
};

int fakeRead32(void *cookie, uint32_t pa, uint32_t *out) {
  FakeMmio *m = static_cast<FakeMmio *>(cookie);
  m->readAddrs.push_back(pa);
  if (m->failNext) {
    return -1;
  }
  auto it = m->regs.find(pa);
  if (it == m->regs.end()) {
    *out = 0xffffffffu;
    return 0;
  }
  uint32_t v = it->second;
  if (m->flipPa != 0u && pa == m->flipPa) {
    m->flipCount++;
    if ((m->flipCount & 1u) == 0u) {
      v ^= 0x10u;
    }
  }
  *out = v;
  return 0;
}

FakeMmio makePassingMmio(bool transMode) {
  FakeMmio m;
  /* GDSC powered on: bit31=1, bit0=0, bit1=0. */
  m.regs[Y35A_A306_GPU_RO_GDSC_OXILI_PA] = 0x80000000u;
  /* Five CBCRs running: CLK_OFF[31]=0, CLK_EN[0]=1. */
  m.regs[Y35A_A306_GPU_RO_CBCR_OXILI_CORE_PA] = 0x00000001u;
  m.regs[Y35A_A306_GPU_RO_CBCR_OXILI_IFACE_PA] = 0x00000001u;
  m.regs[Y35A_A306_GPU_RO_CBCR_OXILI_MEM_PA] = 0x00000001u;
  m.regs[Y35A_A306_GPU_RO_CBCR_BIMC_MEM_IFACE_PA] = 0x00000001u;
  m.regs[Y35A_A306_GPU_RO_CBCR_BIMC_ALT_MEM_IFACE_PA] = 0x00000001u;
  /* Sixth clock slot (gtcu_iface): synthetic attested CBCR for the host
   * test only. UNVERIFIED_ON_PD1502; not a real register address. */
  m.regs[kTestGtcuIfaceCbcrPa] = 0x00000001u;
  /* RBBM idle. */
  m.regs[Y35A_A306_GPU_RO_RBBM_STATUS_PA] = 0x00000000u;
  /* CB1/CB2 block words: distinct, nz>=3, distinct>=3, low3 not all same,
   * M=0 on both SCTLR words, FSR=0 on both? Wait: if both FSR==0 then nz<=2,
   * so for TRANS test with CBAR.TYPE=1 and non-zero FSR (or BYPASS with non-zero FSR). */
  m.regs[Y35A_A306_CB_RO_CB1_SCTLR_PA] = 0x00000022u;
  m.regs[Y35A_A306_CB_RO_CB1_FSR_PA] = 0x00000004u;
  m.regs[Y35A_A306_CB_RO_CB2_SCTLR_PA] = 0x00000026u;
  m.regs[Y35A_A306_CB_RO_CB2_FSR_PA] = 0x00000008u;
  /* Distinct control words so distinct_all >= distinct + 1. */
  m.regs[Y35A_A306_CB_RO_CTRL_PREV_SCTLR_PA] = 0x00000100u;
  m.regs[Y35A_A306_CB_RO_CTRL_PREV_FSR_PA] = 0x00000200u;
  m.regs[Y35A_A306_CB_RO_CTRL_NEXT_SCTLR_PA] = 0x00000300u;
  if (transMode) {
    /* S2CR TYPE=0 (TRANS), CBNDX=1 and 2 => CBAR1=0x01f01004, CBAR2=0x01f01008. */
    m.regs[Y35A_A306_CB_RO_S2CR0_PA] = 0x00000001u;
    m.regs[Y35A_A306_CB_RO_S2CR1_PA] = 0x00000002u;
    m.regs[Y35A_A306_CB_RO_CBAR1_PA] = 0x00010000u; /* CBAR TYPE=1 */
    m.regs[Y35A_A306_CB_RO_CBAR2_PA] = 0x00010000u;
    /* Poison CBAR0 to confirm it is NEVER read. */
    m.regs[Y35A_A306_CB_RO_GR1_PA] = 0xffffffffu;
  } else {
    /* S2CR TYPE=1 (BYPASS) => grade VERIFIED_CANDIDATE. */
    m.regs[Y35A_A306_CB_RO_S2CR0_PA] = 0x00010000u;
    m.regs[Y35A_A306_CB_RO_S2CR1_PA] = 0x00010000u;
  }
  return m;
}

Read32Ops bindMmio(FakeMmio *m) {
  Read32Ops ops = {};
  ops.cookie = m;
  ops.read32 = &fakeRead32;
  ops.dt_chip_id = Y35A_A306_GPU_RO_CHIP_ID_EXPECTED;
  ops.probe_s2cr = 1u;
  ops.gtcu_iface_pa = kTestGtcuIfaceCbcrPa;
  return ops;
}

void resetAll() {
  std::memset(&native_qcom_gpu_a306_stats, 0, sizeof(native_qcom_gpu_a306_stats));
  resetLogBudgetsForTest();
  mock_log_clear();
  mock_reset_lifecycle_counters();
  mock_reset_alloc_counters();
  mock_reset_lock_counters();
  mock_reset_buf_counters();
  mock_reset_boot_arg();
}

void testGateClosed() {
  resetAll();
  IOService *provider = new IOService;
  CHECK(provider->init());

  /* Case 1: boot-arg absent. */
  QcomGpuA306Device *dev = new QcomGpuA306Device;
  CHECK(dev->init());
  FakeMmio mmio = makePassingMmio(false);
  Read32Ops ro = bindMmio(&mmio);
  CHECK(dev->setRead32Ops(&ro) == kIOReturnSuccess);
  CHECK(!dev->start(provider));
  CHECK(mock_register_calls() == 0u);
  CHECK(mock_super_start_calls() == 0u);
  CHECK(mock_iomalloc_total() == 0u);
  CHECK(mock_iolock_total() == 0u);
  CHECK(mock_buf_total() == 0u);
  CHECK(mock_log_count() == 0u);
  CHECK(mmio.readAddrs.empty());
  CHECK(native_qcom_gpu_a306_stats.gate_closed == 1u);
  /* UserClient open must also be refused when closed. */
  IOUserClient *uc = nullptr;
  CHECK(dev->newUserClient(0u, nullptr, kUserClientType, &uc) == kIOReturnUnsupported);
  CHECK(uc == nullptr);
  dev->release();
  mock_log_clear();

  /* Case 2: boot-arg present with value 0. */
  mock_set_boot_arg(kBootArgGateKey, 0u, 1);
  dev = new QcomGpuA306Device;
  CHECK(dev->init());
  CHECK(dev->setRead32Ops(&ro) == kIOReturnSuccess);
  CHECK(!dev->start(provider));
  CHECK(mock_register_calls() == 0u);
  CHECK(mock_buf_total() == 0u);
  CHECK(mock_log_count() == 0u);
  CHECK(mmio.readAddrs.empty());
  dev->release();

  /* Case 3: boot-arg present with value 2 (only == 1 opens RO gate). */
  mock_set_boot_arg(kBootArgGateKey, 2u, 1);
  dev = new QcomGpuA306Device;
  CHECK(dev->init());
  CHECK(dev->setRead32Ops(&ro) == kIOReturnSuccess);
  CHECK(!dev->start(provider));
  CHECK(mock_register_calls() == 0u);
  CHECK(mock_log_count() == 0u);
  CHECK(mmio.readAddrs.empty());
  dev->release();

  provider->release();
  CHECK(mock_iomalloc_live() == 0u);
  CHECK(mock_iolock_live() == 0u);
  CHECK(mock_buf_live() == 0u);
  CHECK(mock_new_live() == g_baseNewLive);
}

void testOpenUnboundFailsClosed() {
  resetAll();
  mock_set_boot_arg(kBootArgGateKey, 1u, 1);
  IOService *provider = new IOService;
  CHECK(provider->init());
  QcomGpuA306Device *dev = new QcomGpuA306Device;
  CHECK(dev->init());
  CHECK(dev->start(provider));
  CHECK(mock_register_calls() == 1u);
  CHECK(std::strcmp(mock_last_registered_class(), "QcomGpuA306Device") == 0);
  CHECK(!mock_object_conforms(dev, "IOAccelerator"));
  CHECK(!mock_object_conforms(dev, "IOAcceleratorES"));
  CHECK(native_qcom_gpu_a306_stats.ro_unbound == 1u);
  CHECK(native_qcom_gpu_a306_stats.ro_pass == 0u);

  OSDictionary *ro = OSDynamicCast(OSDictionary, dev->getProperty("A306RoSnapshot"));
  CHECK(ro != nullptr);
  OSBoolean *bound = OSDynamicCast(OSBoolean, ro->getObject("RoCallbackBound"));
  CHECK(bound != nullptr && bound->isFalse());
  OSNumber *reads = OSDynamicCast(OSNumber, ro->getObject("RoReads"));
  CHECK(reads != nullptr && reads->unsignedValue() == 0u);
  /* Unbound callback is "unbound", never a hardware zero: status name must
   * not be a read error, and the compact line says st=unbound clk=0/6 rd=0. */
  OSString *stName = OSDynamicCast(OSString, ro->getObject("RoStatusName"));
  CHECK(stName != nullptr && stName->isEqualTo("unbound"));
  OSString *line = OSDynamicCast(OSString, ro->getObject("RoCompactLine"));
  CHECK(line != nullptr);
  CHECK(std::strstr(line->getCStringNoCopy(), "st=unbound") != nullptr);
  CHECK(std::strstr(line->getCStringNoCopy(), "clk=0/6") != nullptr);
  CHECK(std::strstr(line->getCStringNoCopy(), "rd=0") != nullptr);
  OSNumber *boundN = OSDynamicCast(OSNumber, ro->getObject("ClocksBound"));
  CHECK(boundN != nullptr && boundN->unsignedValue() == 0u);
  CHECK(native_qcom_gpu_a306_stats.ro_clk_unbound == 0u);

  dev->stop(provider);
  dev->release();
  provider->release();
  CHECK(mock_iomalloc_live() == 0u);
  CHECK(mock_iolock_live() == 0u);
  CHECK(mock_buf_live() == 0u);
  CHECK(mock_new_live() == g_baseNewLive);
}

void testRoProbeBypassAndTrans() {
  resetAll();
  mock_set_boot_arg(kBootArgGateKey, 1u, 1);
  IOService *provider = new IOService;
  CHECK(provider->init());

  /* BYPASS mode: 32 reads, VERIFIED_CANDIDATE. */
  {
    FakeMmio mmio = makePassingMmio(false);
    Read32Ops ro = bindMmio(&mmio);
    QcomGpuA306Device *dev = new QcomGpuA306Device;
    CHECK(dev->init());
    CHECK(dev->setRead32Ops(&ro) == kIOReturnSuccess);
    CHECK(dev->start(provider));
    CHECK(mmio.readAddrs.size() == 34u);
    CHECK(native_qcom_gpu_a306_stats.ro_pass == 1u);
    CHECK(mock_log_contains("A306GPU st=ok") == 1u);
    CHECK(mock_log_contains("clk=6/6") == 1u);

    OSDictionary *roDict = OSDynamicCast(OSDictionary, dev->getProperty("A306RoSnapshot"));
    CHECK(roDict != nullptr);
    OSNumber *clkBound = OSDynamicCast(OSNumber, roDict->getObject("ClocksBound"));
    CHECK(clkBound != nullptr && clkBound->unsignedValue() == 6u);
    dev->lockState();
    uint8_t passBytes[kStatusSnapshotBytes];
    dev->encodeStatusSnapshotLocked(passBytes);
    dev->unlockState();
    CHECK((loadLe32(passBytes + 120u) & kFlagClocksBound) != 0u);
    CHECK((loadLe32(passBytes + 120u) & kFlagRoProbePassed) != 0u);
    OSNumber *bits = OSDynamicCast(OSNumber, roDict->getObject("CbBits"));
    CHECK(bits != nullptr && bits->unsignedValue() == 0xC0u);
    OSString *grade = OSDynamicCast(OSString, roDict->getObject("CbGrade"));
    CHECK(grade != nullptr && grade->isEqualTo("VERIFIED_CANDIDATE"));
    OSString *line = OSDynamicCast(OSString, roDict->getObject("RoCompactLine"));
    CHECK(line != nullptr && line->getLength() > 0u && line->getLength() < Y35A_A306_GPU_RO_LINE_CAP);

    OSDictionary *stDict = OSDynamicCast(OSDictionary, dev->getProperty("A306StaticInfo"));
    CHECK(stDict != nullptr);
    OSBoolean *writes = OSDynamicCast(OSBoolean, stDict->getObject("MmioWritesAllowed"));
    CHECK(writes != nullptr && writes->isFalse());
    OSNumber *cbar1 = OSDynamicCast(OSNumber, stDict->getObject("Cbar1PA"));
    OSNumber *cbar2 = OSDynamicCast(OSNumber, stDict->getObject("Cbar2PA"));
    CHECK(cbar1 != nullptr && cbar1->unsignedValue() == 0x01f01004u);
    CHECK(cbar2 != nullptr && cbar2->unsignedValue() == 0x01f01008u);

    dev->stop(provider);
    dev->release();
  }

  /* TRANS mode with CBNDX=1/2: 38 reads, reads CBAR1/CBAR2, NEVER reads CBAR0. */
  {
    FakeMmio mmio = makePassingMmio(true);
    Read32Ops ro = bindMmio(&mmio);
    QcomGpuA306Device *dev = new QcomGpuA306Device;
    CHECK(dev->init());
    CHECK(dev->setRead32Ops(&ro) == kIOReturnSuccess);
    CHECK(dev->start(provider));
    CHECK(mmio.readAddrs.size() == 38u);
    bool sawCbar0 = false, sawCbar1 = false, sawCbar2 = false;
    for (uint32_t pa : mmio.readAddrs) {
      if (pa == 0x01f01000u) sawCbar0 = true;
      if (pa == 0x01f01004u) sawCbar1 = true;
      if (pa == 0x01f01008u) sawCbar2 = true;
    }
    CHECK(!sawCbar0 && sawCbar1 && sawCbar2);

    OSDictionary *roDict = OSDynamicCast(OSDictionary, dev->getProperty("A306RoSnapshot"));
    CHECK(roDict != nullptr);
    OSNumber *c1 = OSDynamicCast(OSNumber, roDict->getObject("Cbar1PaObserved"));
    OSNumber *c2 = OSDynamicCast(OSNumber, roDict->getObject("Cbar2PaObserved"));
    CHECK(c1 != nullptr && c1->unsignedValue() == 0x01f01004u);
    CHECK(c2 != nullptr && c2->unsignedValue() == 0x01f01008u);

    dev->stop(provider);
    dev->release();
  }

  provider->release();
  CHECK(mock_buf_live() == 0u);
  CHECK(mock_iolock_live() == 0u);
  CHECK(mock_new_live() == g_baseNewLive);
}

void testChipIdProvenance() {
  /* Every read below uses FakeMmio; fakeChipPa is a synthetic map key. */
  const uint32_t expected = Y35A_A306_GPU_RO_CHIP_ID_EXPECTED;
  const uint32_t fakeChipPa = 0x100u;
  struct Case {
    const char *name;
    uint32_t dtChip, chipPa, expectedOverride, observed, reads;
    y35a_a306_gpu_ro_status status;
    y35a_a306_gpu_ro_chip_source source;
    const char *sourceName;
  };
  const Case cases[] = {
      {"absent", 0u, 0u, 0u, 0u, 16u, Y35A_A306_GPU_RO_CHIP_UNVERIFIED,
       Y35A_A306_GPU_RO_CHIP_SOURCE_NONE, "none"},
      {"expected-only", 0u, 0u, 0x03000655u, 0u, 16u,
       Y35A_A306_GPU_RO_CHIP_UNVERIFIED, Y35A_A306_GPU_RO_CHIP_SOURCE_NONE, "none"},
      {"dt", expected, 0u, 0u, expected, 34u, Y35A_A306_GPU_RO_OK,
       Y35A_A306_GPU_RO_CHIP_SOURCE_DT, "dt"},
      {"dt-mismatch", 0x04000000u, 0u, 0u, 0x04000000u, 16u,
       Y35A_A306_GPU_RO_CHIP_MISMATCH, Y35A_A306_GPU_RO_CHIP_SOURCE_DT, "dt"},
      {"register-mock", 0x04000000u, fakeChipPa, 0u, expected, 36u,
       Y35A_A306_GPU_RO_OK, Y35A_A306_GPU_RO_CHIP_SOURCE_REGISTER, "register"}};
  for (const Case &c : cases) {
    resetAll();
    mock_set_boot_arg(kBootArgGateKey, 1u, 1);
    mock_set_boot_arg(kBootArgUcDryRunKey, 1u, 1);
    IOService *provider = new IOService;
    CHECK(provider->init());
    FakeMmio mmio = makePassingMmio(false);
    mmio.regs[fakeChipPa] = expected;
    Read32Ops ops = bindMmio(&mmio);
    ops.dt_chip_id = c.dtChip;
    ops.chip_id_pa = c.chipPa;
    ops.expected_chip_id = c.expectedOverride;
    QcomGpuA306Device *dev = new QcomGpuA306Device;
    CHECK(dev->init());
    CHECK(dev->setRead32Ops(&ops) == kIOReturnSuccess);
    CHECK(dev->start(provider));
    dev->lockState();
    const y35a_a306_gpu_ro_result result = *dev->roResultLocked();
    uint8_t bytes[kStatusSnapshotBytes];
    dev->encodeStatusSnapshotLocked(bytes);
    const y35a_a306_uc_state_t state = *dev->ucStateLocked();
    dev->unlockState();
    std::printf("CHIPID case=%s status=%u source=%u observed=%08x reads=%u cb=%u\n",
                c.name, static_cast<unsigned>(result.status),
                static_cast<unsigned>(result.chip_id_source), result.chip_id,
                result.reads, result.cb_called);
    CHECK(result.chip_id_source == c.source);
    CHECK(result.status == c.status);
    CHECK(result.chip_id == c.observed);
    CHECK(result.reads == c.reads && mmio.readAddrs.size() == c.reads);
    CHECK(result.chip_id_checked == (c.source != Y35A_A306_GPU_RO_CHIP_SOURCE_NONE));
    CHECK(result.chip_id_match == (c.status == Y35A_A306_GPU_RO_OK));
    CHECK(result.cb_called == (c.status == Y35A_A306_GPU_RO_OK));
    CHECK(loadLe32(bytes + 4u) == static_cast<uint32_t>(c.status));
    CHECK(loadLe32(bytes + 28u) == c.observed);
    CHECK(loadLe32(bytes + 32u) == static_cast<uint32_t>(c.source));
    CHECK(loadLe32(bytes + 96u) == 0u && loadLe32(bytes + 100u) == 0u);
    CHECK(((loadLe32(bytes + 120u) & kFlagRoProbePassed) != 0u) ==
          (c.status == Y35A_A306_GPU_RO_OK));
    CHECK(y35a_a306_uc_core_gate(&state, Y35A_A306_UC_GATE_RO_PASS) ==
          (c.status == Y35A_A306_GPU_RO_OK));
    CHECK(y35a_a306_uc_core_gate(&state, Y35A_A306_UC_GATE_CHIP_SRC_DT) ==
          (c.source == Y35A_A306_GPU_RO_CHIP_SOURCE_DT));
    CHECK(y35a_a306_uc_core_gate(&state, Y35A_A306_UC_GATE_CHIP_SRC_REG) ==
          (c.source == Y35A_A306_GPU_RO_CHIP_SOURCE_REGISTER));
    OSDictionary *ro = OSDynamicCast(OSDictionary, dev->getProperty("A306RoSnapshot"));
    CHECK(ro != nullptr);
    OSString *source = OSDynamicCast(OSString, ro->getObject("ChipIdSource"));
    OSNumber *observed = OSDynamicCast(OSNumber, ro->getObject("ChipIdObserved"));
    OSBoolean *passed = OSDynamicCast(OSBoolean, ro->getObject("RoProbePassed"));
    CHECK(source != nullptr && source->isEqualTo(c.sourceName));
    CHECK(observed != nullptr && observed->unsignedValue() == c.observed);
    CHECK(passed != nullptr && passed->isTrue() == (c.status == Y35A_A306_GPU_RO_OK));
    OSDictionary *info = OSDynamicCast(OSDictionary, dev->getProperty("A306StaticInfo"));
    CHECK(info != nullptr);
    OSNumber *expectedProp = OSDynamicCast(OSNumber, info->getObject("ChipIdExpected"));
    CHECK(expectedProp != nullptr && expectedProp->unsignedValue() == expected);
    CHECK(native_qcom_gpu_a306_stats.ro_pass == (c.status == Y35A_A306_GPU_RO_OK));
    dev->stop(provider);
    dev->release();
    provider->release();
    CHECK(mock_buf_live() == 0u && mock_iolock_live() == 0u);
    CHECK(mock_iomalloc_live() == 0u && mock_new_live() == g_baseNewLive);
  }
  CHECK(std::strcmp(y35a_a306_gpu_ro_prov_tag(Y35A_A306_GPU_RO_PROV_CHIP_EXPECTED),
                    "EXPECTED_ONLY") == 0);
}

void testRoProbeFailures() {
  resetAll();
  mock_set_boot_arg(kBootArgGateKey, 1u, 1);
  IOService *provider = new IOService;
  CHECK(provider->init());

  auto runCase = [&](const FakeMmio &src, y35a_a306_gpu_ro_status expectStatus,
                     uint32_t expectBits) {
    FakeMmio mmio = src;
    Read32Ops ro = bindMmio(&mmio);
    QcomGpuA306Device *dev = new QcomGpuA306Device;
    CHECK(dev->init());
    CHECK(dev->setRead32Ops(&ro) == kIOReturnSuccess);
    CHECK(dev->start(provider));
    OSDictionary *roDict = OSDynamicCast(OSDictionary, dev->getProperty("A306RoSnapshot"));
    CHECK(roDict != nullptr);
    OSNumber *st = OSDynamicCast(OSNumber, roDict->getObject("RoStatus"));
    OSNumber *bits = OSDynamicCast(OSNumber, roDict->getObject("CbBits"));
    CHECK(st != nullptr && st->unsignedValue() == static_cast<uint32_t>(expectStatus));
    CHECK(bits != nullptr && bits->unsignedValue() == expectBits);
    dev->stop(provider);
    dev->release();
  };

  /* GDSC off. */
  {
    FakeMmio m = makePassingMmio(false);
    m.regs[Y35A_A306_GPU_RO_GDSC_OXILI_PA] = 0x00000001u;
    runCase(m, Y35A_A306_GPU_RO_POWER_OFF, 0u);
  }
  /* Clock halted. */
  {
    FakeMmio m = makePassingMmio(false);
    m.regs[Y35A_A306_GPU_RO_CBCR_OXILI_MEM_PA] = 0x80000001u;
    runCase(m, Y35A_A306_GPU_RO_CLOCK_OFF, 0u);
  }
  /* RBBM busy. */
  {
    FakeMmio m = makePassingMmio(false);
    m.regs[Y35A_A306_GPU_RO_RBBM_STATUS_PA] = 0x80000000u;
    runCase(m, Y35A_A306_GPU_RO_RBBM_BUSY, 0u);
  }
  /* 0xffffffff bus abort. */
  {
    FakeMmio m = makePassingMmio(false);
    m.regs[Y35A_A306_CB_RO_CB1_SCTLR_PA] = 0xffffffffu;
    runCase(m, Y35A_A306_GPU_RO_STOP_BUS_ABORT, 0u);
  }
  /* Dual-read mismatch. */
  {
    FakeMmio m = makePassingMmio(false);
    m.flipPa = Y35A_A306_GPU_RO_RBBM_STATUS_PA;
    runCase(m, Y35A_A306_GPU_RO_STOP_READ_MISMATCH, 0u);
  }
  /* Mirror rejection (control words match block words => distinct_all == distinct). */
  {
    FakeMmio m = makePassingMmio(false);
    m.regs[Y35A_A306_CB_RO_CTRL_PREV_SCTLR_PA] = m.regs[Y35A_A306_CB_RO_CB1_SCTLR_PA];
    m.regs[Y35A_A306_CB_RO_CTRL_NEXT_SCTLR_PA] = m.regs[Y35A_A306_CB_RO_CB2_SCTLR_PA];
    runCase(m, Y35A_A306_GPU_RO_CB_STOP, 0u);
  }

  provider->release();
  CHECK(mock_buf_live() == 0u);
  CHECK(mock_iolock_live() == 0u);
  CHECK(mock_new_live() == g_baseNewLive);
}

void testUserClientRingFenceAndRefusals() {
  resetAll();
  mock_set_boot_arg(kBootArgGateKey, 1u, 1);
  IOService *provider = new IOService;
  CHECK(provider->init());
  FakeMmio mmio = makePassingMmio(false);
  Read32Ops ro = bindMmio(&mmio);
  QcomGpuA306Device *dev = new QcomGpuA306Device;
  CHECK(dev->init());
  CHECK(dev->setRead32Ops(&ro) == kIOReturnSuccess);
  CHECK(dev->start(provider));

  /* Wrong client type refused. */
  IOUserClient *badUc = nullptr;
  CHECK(dev->newUserClient(0u, nullptr, 1u, &badUc) == kIOReturnUnsupported);
  CHECK(badUc == nullptr);

  IOUserClient *uc = nullptr;
  CHECK(dev->newUserClient(0u, nullptr, kUserClientType, &uc) == kIOReturnSuccess);
  CHECK(uc != nullptr);
  CHECK(dev->clients() == 1u);

  /* Notification port accepted, notes_sent remains 0. */
  CHECK(uc->registerNotificationPort(0x1234u, 0u, static_cast<io_user_reference_t>(0u)) ==
        kIOReturnSuccess);
  CHECK(native_qcom_gpu_a306_stats.notes_sent == 0u);

  /* Memory map: type 0 => kIOMapReadOnly, 128-byte status snapshot. */
  IOMemoryDescriptor *mem = nullptr;
  IOOptionBits opts = 0;
  CHECK(uc->clientMemoryForType(1u, &opts, &mem) == kIOReturnUnsupported);
  CHECK(uc->clientMemoryForType(0u, &opts, &mem) == kIOReturnSuccess);
  CHECK(mem != nullptr && opts == kIOMapReadOnly);
  const uint8_t *mapped = static_cast<const uint8_t *>(mem->getBytesNoCopy());
  CHECK(mapped != nullptr);
  CHECK(loadLe32(mapped + 0u) == kSnapshotVersion);
  CHECK(loadLe32(mapped + 4u) == static_cast<uint32_t>(Y35A_A306_GPU_RO_OK));
  CHECK(loadLe32(mapped + 40u) == 0xC0u);
  CHECK(loadLe32(mapped + 96u) == 0u);  /* mmio_writes_allowed = 0 */
  CHECK(loadLe32(mapped + 100u) == 0u); /* hw_submit_enabled = 0 */

  auto call = [&](uint32_t sel, const uint64_t *sin, uint32_t sinN,
                  uint64_t *sout, uint32_t soutN,
                  void *sOutBuf = nullptr, vm_size_t sOutSize = 0) {
    IOExternalMethodArguments a = {};
    a.version = IOExternalMethodArguments::kIOExternalMethodArgumentsCurrentVersion;
    a.selector = sel;
    a.scalarInput = sin;
    a.scalarInputCount = sinN;
    a.scalarOutput = sout;
    a.scalarOutputCount = soutN;
    a.structureOutput = sOutBuf;
    a.structureOutputSize = sOutSize;
    return uc->externalMethod(sel, &a);
  };

  /* kSelGetStatus. */
  uint8_t statusBuf[kStatusSnapshotBytes] = {};
  uint64_t sOut[4] = {};
  CHECK(call(kSelGetStatus, nullptr, 0u, sOut, 4u, statusBuf, sizeof(statusBuf)) == kIOReturnSuccess);
  CHECK(sOut[0] == static_cast<uint64_t>(Y35A_A306_GPU_RO_OK));
  CHECK(sOut[1] == 0xC0u);
  CHECK(sOut[3] == 34u);
  CHECK(loadLe32(statusBuf + 40u) == 0xC0u);

  /* kSelGetProbeLine. */
  char lineBuf[Y35A_A306_GPU_RO_LINE_CAP] = {};
  CHECK(call(kSelGetProbeLine, nullptr, 0u, sOut, 1u, lineBuf, sizeof(lineBuf)) == kIOReturnSuccess);
  CHECK(sOut[0] > 0u && std::strncmp(lineBuf, "A306GPU st=ok", 13) == 0);

  /* Hardware submit and unknown selector strictly refused. */
  CHECK(call(kSelSubmitHardware, nullptr, 0u, nullptr, 0u) == kIOReturnNotPermitted);
  CHECK(native_qcom_gpu_a306_stats.hw_submit_refused == 1u);
  CHECK(call(99u, nullptr, 0u, nullptr, 0u) == kIOReturnUnsupported);

  /* Descriptor-backed argument refused. */
  {
    IOExternalMethodArguments a = {};
    a.selector = kSelGetStatus;
    a.structureInputDescriptor = mem;
    CHECK(uc->externalMethod(kSelGetStatus, &a) == kIOReturnUnsupported);
  }

  /* Shadow NOP + valid IB1 (PFD and PFE). */
  uint64_t nopIn[1] = {0x12345678u};
  CHECK(call(kSelShadowEmitNop, nopIn, 1u, sOut, 2u) == kIOReturnSuccess);
  CHECK(sOut[0] == Y35A_A306_RF_OK && sOut[1] == 2u);

  uint64_t ibPfd[3] = {Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD, kShadowIovaBase, 16u};
  CHECK(call(kSelShadowEmitIb1, ibPfd, 3u, sOut, 2u) == kIOReturnSuccess);
  CHECK(sOut[0] == Y35A_A306_RF_OK && sOut[1] == 5u);

  uint64_t ibPfe[3] = {Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFE, kShadowIovaBase + 0x100u, 8u};
  CHECK(call(kSelShadowEmitIb1, ibPfe, 3u, sOut, 2u) == kIOReturnSuccess);
  CHECK(sOut[0] == Y35A_A306_RF_OK && sOut[1] == 8u);

  /* Invalid IB1 rejections: zero words, unaligned, GR0, ring overlap, outside IOVA,
   * bad opcode, >UINT32_MAX words truncation guard. */
  uint64_t ibZero[3] = {Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD, kShadowIovaBase, 0u};
  CHECK(call(kSelShadowEmitIb1, ibZero, 3u, sOut, 2u) == kIOReturnBadArgument);
  CHECK(sOut[0] == Y35A_A306_RF_IB1_ZERO);

  uint64_t ibUnaligned[3] = {Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD, kShadowIovaBase + 2u, 4u};
  CHECK(call(kSelShadowEmitIb1, ibUnaligned, 3u, sOut, 2u) == kIOReturnBadArgument);
  CHECK(sOut[0] == Y35A_A306_RF_UNALIGNED);

  uint64_t ibGr0[3] = {Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD, 0x01f09000u, 4u};
  CHECK(call(kSelShadowEmitIb1, ibGr0, 3u, sOut, 2u) == kIOReturnBadArgument);
  CHECK(sOut[0] == Y35A_A306_RF_BAD_TARGET);

  uint64_t ibOverlap[3] = {Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD, kShadowRingBasePa, 4u};
  CHECK(call(kSelShadowEmitIb1, ibOverlap, 3u, sOut, 2u) == kIOReturnBadArgument);
  CHECK(sOut[0] == Y35A_A306_RF_RING_OVERLAP);

  uint64_t ibOutside[3] = {Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD, 0x91000000u, 4u};
  CHECK(call(kSelShadowEmitIb1, ibOutside, 3u, sOut, 2u) == kIOReturnBadArgument);
  CHECK(sOut[0] == Y35A_A306_RF_RANGE);

  uint64_t ibBadOp[3] = {0x99u, kShadowIovaBase, 4u};
  CHECK(call(kSelShadowEmitIb1, ibBadOp, 3u, sOut, 2u) == kIOReturnUnsupported);
  CHECK(sOut[0] == Y35A_A306_RF_BAD_OPCODE);

  uint64_t ibHugeWords[3] = {Y35A_A306_RF_OP_CP_INDIRECT_BUFFER_PFD, kShadowIovaBase,
                             0x100000004ull};
  CHECK(call(kSelShadowEmitIb1, ibHugeWords, 3u, sOut, 2u) == kIOReturnBadArgument);

  /* Fence arm -> pending rejects second emit/arm -> NOT_READY -> retire -> sync_rptr. */
  const uint64_t fencePa = kShadowIovaBase + 0x2000u;
  uint64_t armIn[2] = {Y35A_A306_PM4_EVENT_HLSQ_FLUSH, fencePa};
  CHECK(call(kSelShadowFenceArm, armIn, 2u, sOut, 2u) == kIOReturnSuccess);
  CHECK(sOut[0] == Y35A_A306_RF_OK && sOut[1] == 1u);
  CHECK(call(kSelShadowEmitNop, nopIn, 1u, sOut, 2u) == kIOReturnNotReady);
  CHECK(sOut[0] == Y35A_A306_RF_PENDING);
  uint64_t obsOld[1] = {0u};
  CHECK(call(kSelShadowFenceObserve, obsOld, 1u, sOut, 2u) == kIOReturnNotReady);
  CHECK(sOut[0] == Y35A_A306_RF_NOT_READY);
  uint64_t obsOk[1] = {1u};
  CHECK(call(kSelShadowFenceObserve, obsOk, 1u, sOut, 2u) == kIOReturnSuccess);
  CHECK(sOut[0] == Y35A_A306_RF_OK && sOut[1] == 1u);

  uint64_t syncIn[1] = {15u};
  CHECK(call(kSelShadowSyncRptr, syncIn, 1u, sOut, 2u) == kIOReturnSuccess);
  CHECK(sOut[0] == Y35A_A306_RF_OK && sOut[1] == 0u);

  /* Ring snapshot reflects drained ring and hw_submit_enabled == 0. */
  uint8_t ringBuf[kRingSnapshotBytes] = {};
  CHECK(call(kSelGetRingSnapshot, nullptr, 0u, sOut, 4u, ringBuf, sizeof(ringBuf)) == kIOReturnSuccess);
  CHECK(loadLe32(ringBuf + 0u) == 1u);  /* valid */
  CHECK(loadLe32(ringBuf + 4u) == kRingWords);
  CHECK(loadLe32(ringBuf + 8u) == 0u);  /* rptr */
  CHECK(loadLe32(ringBuf + 12u) == 0u); /* wptr */
  CHECK(loadLe32(ringBuf + 36u) == 1u); /* retired_token */
  CHECK(loadLe32(ringBuf + 60u) == 0u); /* hw_submit_enabled */

  /* Timeout latches hung; mutating ops blocked until reset. */
  CHECK(call(kSelShadowFenceArm, armIn, 2u, sOut, 2u) == kIOReturnSuccess);
  CHECK(sOut[1] == 2u);
  uint64_t pollIn[1] = {2u};
  CHECK(call(kSelShadowFencePoll, pollIn, 1u, sOut, 2u) == kIOReturnError);
  CHECK(sOut[0] == Y35A_A306_RF_TIMEOUT);
  CHECK(call(kSelShadowEmitNop, nopIn, 1u, sOut, 2u) == kIOReturnError);
  CHECK(sOut[0] == Y35A_A306_RF_HUNG);
  CHECK(call(kSelShadowReset, nullptr, 0u, sOut, 1u) == kIOReturnSuccess);
  CHECK(sOut[0] == Y35A_A306_RF_OK);

  /* FENCE_AHEAD latches hung; reset clears it. */
  CHECK(call(kSelShadowFenceArm, armIn, 2u, sOut, 2u) == kIOReturnSuccess);
  uint64_t obsAhead[1] = {99u};
  CHECK(call(kSelShadowFenceObserve, obsAhead, 1u, sOut, 2u) == kIOReturnError);
  CHECK(sOut[0] == Y35A_A306_RF_FENCE_AHEAD);
  CHECK(call(kSelShadowReset, nullptr, 0u, sOut, 1u) == kIOReturnSuccess);

  /* Re-run RO probe via kSelRunRoProbe. */
  CHECK(call(kSelRunRoProbe, nullptr, 0u, sOut, 4u) == kIOReturnSuccess);
  CHECK(sOut[0] == static_cast<uint64_t>(Y35A_A306_GPU_RO_OK) && sOut[1] == 0xC0u);
  CHECK(native_qcom_gpu_a306_stats.ro_probes == 2u);

  mem->release();
  CHECK(uc->clientClose() == kIOReturnSuccess);
  uc->release();
  CHECK(dev->clients() == 0u);
  dev->stop(provider);
  dev->release();
  provider->release();

  CHECK(mock_iomalloc_live() == 0u);
  CHECK(mock_iolock_live() == 0u);
  CHECK(mock_buf_live() == 0u);
  CHECK(mock_new_live() == g_baseNewLive);
}

std::string stripComments(const std::string &src) {
  std::string out;
  out.reserve(src.size());
  size_t i = 0;
  while (i < src.size()) {
    if (i + 1 < src.size() && src[i] == '/' && src[i + 1] == '/') {
      while (i < src.size() && src[i] != '\n') i++;
    } else if (i + 1 < src.size() && src[i] == '/' && src[i + 1] == '*') {
      i += 2;
      while (i + 1 < src.size() && !(src[i] == '*' && src[i + 1] == '/')) i++;
      i += 2;
    } else {
      out.push_back(src[i++]);
    }
  }
  return out;
}

void testZeroHardwareWriteSourceScan() {
  const char *files[2] = {"QcomGpuA306Driver.h", "QcomGpuA306Driver.cpp"};
  const char *forbidden[18] = {
      "write32", "writel", "mmio_write", "outl(", "volatile", "__asm", "asm(",
      "dsb", "isb", "dmb", "malloc(", "calloc(", "realloc(", "mmap(", "kalloc(",
      "CP_RB_WPTR", "public IOAccelerator", "class IOAccelerator"};
  for (const char *path : files) {
    std::ifstream ifs(path);
    CHECK(ifs.good());
    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string code = stripComments(oss.str());
    for (const char *tok : forbidden) {
      if (code.find(tok) != std::string::npos) {
        std::fprintf(stderr, "FORBIDDEN token '%s' in %s\n", tok, path);
        CHECK(false);
      }
    }
  }
}

void testBitmapGate() {
  BootArgOps ops;
  ops.parse = &PE_parse_boot_argn;
  ops.boot_args = &PE_boot_args;
  mock_reset_boot_arg();
  CHECK(gateOpenFromBootArg(&ops) == 0);
  CHECK(ucDryRunOpenFromBootArg(&ops) == 0);
  mock_set_boot_line("y35a_g=40");
  CHECK(gateOpenFromBootArg(&ops) == 1);
  CHECK(ucDryRunOpenFromBootArg(&ops) == 0);
  mock_set_boot_line("y35a_g=4");
  CHECK(gateOpenFromBootArg(&ops) == 0);
  CHECK(ucDryRunOpenFromBootArg(&ops) == 1);
  mock_set_boot_line("y35a_g=40 y35a_gpu_a306_ro=0");
  CHECK(gateOpenFromBootArg(&ops) == 0);
  mock_set_boot_line("y35a_g=0 y35a_gpu_a306_uc_dryrun=1");
  CHECK(ucDryRunOpenFromBootArg(&ops) == 1);
  mock_set_boot_line("y35a_g=40 y35a_g=4");
  CHECK(gateOpenFromBootArg(&ops) == 0);
  CHECK(ucDryRunOpenFromBootArg(&ops) == 0);
  mock_set_boot_line("y35a_g=40 y35a_gpu_a306_ro=1 y35a_gpu_a306_ro=0");
  CHECK(gateOpenFromBootArg(&ops) == 0);
  mock_set_boot_line("y35a_g=zz");
  CHECK(gateOpenFromBootArg(&ops) == 0);
  mock_set_boot_line("");
  mock_reset_boot_arg();
}

/* Pure-header probe against a synthetic mmio map. */
struct PureCounter {
  uint32_t calls;
  FakeMmio *mmio;
};

int pureRead(void *cookie, uint32_t pa, uint32_t *out) {
  PureCounter *c = static_cast<PureCounter *>(cookie);
  c->calls++;
  return fakeRead32(c->mmio, pa, out);
}

void testSixthClockAndCallbackUnbound() {
  /* 1. Callback never bound: zero bus reads, distinct "unbound" status. */
  {
    y35a_a306_gpu_ro_ctx ctx = y35a_a306_gpu_ro_preset_v1();
    y35a_a306_gpu_ro_result r;
    CHECK(ctx.mmio_read32 == nullptr);
    CHECK(ctx.gtcu_iface_pa == Y35A_A306_GPU_RO_CBCR_GTCU_IFACE_PA);
    CHECK(y35a_a306_gpu_ro_verify(&ctx, &r) == Y35A_A306_GPU_RO_STOP_CALLBACK_UNBOUND);
    CHECK(r.reads == 0u);
    CHECK(r.gdsc == 0u && r.gdsc_checked == 0u);
    CHECK(r.clocks_checked == 0u && r.clocks_running == 0u && r.clocks_bound == 0u);
    CHECK(r.chip_id_source == Y35A_A306_GPU_RO_CHIP_SOURCE_NONE);
    CHECK(std::strcmp(y35a_a306_gpu_ro_status_name(r.status), "unbound") == 0);
    CHECK(std::strcmp(y35a_a306_gpu_ro_status_name(Y35A_A306_GPU_RO_STOP_READ_ERROR),
                      "read_io") == 0);
    CHECK(y35a_a306_gpu_ro_status_name(r.status) !=
          y35a_a306_gpu_ro_status_name(Y35A_A306_GPU_RO_STOP_READ_ERROR));
  }

  /* 2. Callback bound, sixth clock slot unbound (0): refuse before any read. */
  {
    FakeMmio m = makePassingMmio(false);
    PureCounter pc = {0u, &m};
    y35a_a306_gpu_ro_ctx ctx = y35a_a306_gpu_ro_preset_v1();
    ctx.cookie = &pc;
    ctx.mmio_read32 = &pureRead;
    ctx.dt_chip_id = Y35A_A306_GPU_RO_CHIP_ID_EXPECTED;
    ctx.gtcu_iface_pa = 0u;
    y35a_a306_gpu_ro_result r;
    CHECK(y35a_a306_gpu_ro_verify(&ctx, &r) == Y35A_A306_GPU_RO_CLOCK_UNBOUND);
    CHECK(pc.calls == 0u && r.reads == 0u && m.readAddrs.empty());
    CHECK(r.clocks_bound == 5u && r.clocks_checked == 0u && r.clocks_running == 0u);
    CHECK(r.gdsc == 0u && r.gdsc_checked == 0u);
    CHECK(std::strcmp(y35a_a306_gpu_ro_status_name(r.status), "clk_unbound") == 0);
    char line[Y35A_A306_GPU_RO_LINE_CAP];
    CHECK(y35a_a306_gpu_ro_line(&r, line, sizeof(line)) > 0u);
    CHECK(std::strstr(line, "st=clk_unbound") != nullptr);
    CHECK(std::strstr(line, "clk=0/6") != nullptr);
    CHECK(std::strstr(line, "rd=0") != nullptr);
  }

  /* 3. Unaligned sixth clock address is unbound too: zero reads. */
  {
    FakeMmio m = makePassingMmio(false);
    PureCounter pc = {0u, &m};
    y35a_a306_gpu_ro_ctx ctx = y35a_a306_gpu_ro_preset_v1();
    ctx.cookie = &pc;
    ctx.mmio_read32 = &pureRead;
    ctx.dt_chip_id = Y35A_A306_GPU_RO_CHIP_ID_EXPECTED;
    ctx.gtcu_iface_pa = 0x01831041u;
    y35a_a306_gpu_ro_result r;
    CHECK(y35a_a306_gpu_ro_verify(&ctx, &r) == Y35A_A306_GPU_RO_CLOCK_UNBOUND);
    CHECK(pc.calls == 0u && r.reads == 0u);
  }

  /* 4. All six bound and running: OK, six clocks reported. */
  {
    FakeMmio m = makePassingMmio(false);
    PureCounter pc = {0u, &m};
    y35a_a306_gpu_ro_ctx ctx = y35a_a306_gpu_ro_preset_v1();
    ctx.cookie = &pc;
    ctx.mmio_read32 = &pureRead;
    ctx.dt_chip_id = Y35A_A306_GPU_RO_CHIP_ID_EXPECTED;
    ctx.gtcu_iface_pa = kTestGtcuIfaceCbcrPa;
    y35a_a306_gpu_ro_result r;
    CHECK(y35a_a306_gpu_ro_verify(&ctx, &r) == Y35A_A306_GPU_RO_OK);
    CHECK(r.clocks_bound == 6u && r.clocks_checked == 6u && r.clocks_running == 6u);
    CHECK(r.reads == pc.calls);
    char line[Y35A_A306_GPU_RO_LINE_CAP];
    CHECK(y35a_a306_gpu_ro_line(&r, line, sizeof(line)) > 0u);
    CHECK(std::strstr(line, "st=ok") != nullptr);
    CHECK(std::strstr(line, "clk=6/6") != nullptr);
    CHECK(std::strstr(line, "rd=") != nullptr);
  }

  /* 5. Sixth clock halted: genuine CLOCK_OFF after the 6th read. */
  {
    FakeMmio m = makePassingMmio(false);
    m.regs[kTestGtcuIfaceCbcrPa] = 0x80000001u;
    PureCounter pc = {0u, &m};
    y35a_a306_gpu_ro_ctx ctx = y35a_a306_gpu_ro_preset_v1();
    ctx.cookie = &pc;
    ctx.mmio_read32 = &pureRead;
    ctx.dt_chip_id = Y35A_A306_GPU_RO_CHIP_ID_EXPECTED;
    ctx.gtcu_iface_pa = kTestGtcuIfaceCbcrPa;
    y35a_a306_gpu_ro_result r;
    CHECK(y35a_a306_gpu_ro_verify(&ctx, &r) == Y35A_A306_GPU_RO_CLOCK_OFF);
    CHECK(r.clocks_bound == 6u && r.clocks_checked == 6u && r.clocks_running == 5u);
    CHECK(r.reads == 14u && pc.calls == 14u);
  }

  /* 6. Driver: bound callback but sixth slot unbound -> CLOCK_UNBOUND,
   * zero bus reads, distinct counter, flags reflect 0 bound clocks. */
  {
    resetAll();
    mock_set_boot_arg(kBootArgGateKey, 1u, 1);
    IOService *provider = new IOService;
    CHECK(provider->init());
    FakeMmio mmio = makePassingMmio(false);
    Read32Ops ops = bindMmio(&mmio);
    ops.gtcu_iface_pa = 0u;
    QcomGpuA306Device *dev = new QcomGpuA306Device;
    CHECK(dev->init());
    CHECK(dev->setRead32Ops(&ops) == kIOReturnSuccess);
    CHECK(dev->start(provider));
    CHECK(mmio.readAddrs.empty());
    CHECK(native_qcom_gpu_a306_stats.ro_clk_unbound == 1u);
    CHECK(native_qcom_gpu_a306_stats.ro_unbound == 0u);
    CHECK(native_qcom_gpu_a306_stats.ro_pass == 0u);
    dev->lockState();
    const y35a_a306_gpu_ro_result result = *dev->roResultLocked();
    uint8_t bytes[kStatusSnapshotBytes];
    dev->encodeStatusSnapshotLocked(bytes);
    dev->unlockState();
    CHECK(result.status == Y35A_A306_GPU_RO_CLOCK_UNBOUND);
    CHECK(result.reads == 0u && result.clocks_bound == 5u);
    CHECK(loadLe32(bytes + 4u) == static_cast<uint32_t>(Y35A_A306_GPU_RO_CLOCK_UNBOUND));
    CHECK(loadLe32(bytes + 12u) == 0u);
    CHECK((loadLe32(bytes + 120u) & kFlagClocksBound) == 0u);
    CHECK((loadLe32(bytes + 120u) & kFlagRoProbePassed) == 0u);
    OSDictionary *ro = OSDynamicCast(OSDictionary, dev->getProperty("A306RoSnapshot"));
    CHECK(ro != nullptr);
    OSString *stName = OSDynamicCast(OSString, ro->getObject("RoStatusName"));
    CHECK(stName != nullptr && stName->isEqualTo("clk_unbound"));
    OSNumber *clkBound = OSDynamicCast(OSNumber, ro->getObject("ClocksBound"));
    CHECK(clkBound != nullptr && clkBound->unsignedValue() == 5u);
    dev->stop(provider);
    dev->release();
    provider->release();
    CHECK(mock_buf_live() == 0u && mock_iolock_live() == 0u);
    CHECK(mock_iomalloc_live() == 0u && mock_new_live() == g_baseNewLive);
  }

  /* 7. Driver: unbound callback reports "unbound" and never read_io. */
  {
    resetAll();
    mock_set_boot_arg(kBootArgGateKey, 1u, 1);
    IOService *provider = new IOService;
    CHECK(provider->init());
    QcomGpuA306Device *dev = new QcomGpuA306Device;
    CHECK(dev->init());
    CHECK(dev->start(provider));
    OSDictionary *ro = OSDynamicCast(OSDictionary, dev->getProperty("A306RoSnapshot"));
    CHECK(ro != nullptr);
    OSString *stName = OSDynamicCast(OSString, ro->getObject("RoStatusName"));
    CHECK(stName != nullptr && stName->isEqualTo("unbound"));
    OSNumber *clkBound = OSDynamicCast(OSNumber, ro->getObject("ClocksBound"));
    CHECK(clkBound != nullptr && clkBound->unsignedValue() == 0u);
    dev->stop(provider);
    dev->release();
    provider->release();
    CHECK(mock_new_live() == g_baseNewLive);
  }
}

}  // namespace

int main() {
  g_baseNewLive = mock_new_live();
  CHECK(g_baseNewLive == 2u); /* kOSBooleanTrue + kOSBooleanFalse singletons */
  testGateClosed();
  testOpenUnboundFailsClosed();
  testRoProbeBypassAndTrans();
  testChipIdProvenance();
  testRoProbeFailures();
  testSixthClockAndCallbackUnbound();
  testUserClientRingFenceAndRefusals();
  testZeroHardwareWriteSourceScan();
  testBitmapGate();
  std::printf("PASS: %d checks\n", g_checks);
  return 0;
}
