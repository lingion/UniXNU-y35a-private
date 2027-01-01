// Host C++17 red/green regression for the Y35A quad CPU1 start race.
// The gate model mirrors iokit/Kernel/ArmCpu.cpp:974-1010 (baseline) and the
// patched version (wait-for-publication + gate bitmask panic).

#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace {

// Bit n is set when quad gate n fails; bit 7 means CPU0 never published.
enum : unsigned {
  kGateRange      = 1U << 0,
  kGateGicTarget0 = 1U << 1,
  kGateQuad       = 1U << 2,
  kGateController = 1U << 3,
  kGateDist       = 1U << 4,
  kGateGicV2      = 1U << 5,
  kGateOwner      = 1U << 6,
  kGatePublished  = 1U << 7
};

struct QuadState {
  QuadState() { for (auto &owner : cpuOwner) { owner.store(nullptr); } }
  std::atomic<unsigned char> gicTarget0{0};
  std::atomic<bool> quad{false};
  std::atomic<void *> sharedController{nullptr};
  std::atomic<unsigned long long> dist{0};
  std::atomic<bool> gicv2{false};
  std::atomic<void *> cpuOwner[4];
  std::atomic<bool> published{false};
  std::atomic<unsigned> panicCount{0};
  std::atomic<unsigned> lastMask{0};
  std::atomic<unsigned> panicCpu{0};
  std::atomic<bool> inCritical{false};
};

// Baseline ArmCpu::start gate block (no publication wait). The optional hook
// runs immediately after gicTarget0 is read, so the host test can prove the
// interleaving (CPU1 read before CPU0's store) without relying on timing.
bool baselineStartSecondary(QuadState &s, unsigned physical, void *self,
                            void (*afterTarget0Read)(void *) = nullptr,
                            void *hookCtx = nullptr)
{
  const bool target0 = s.gicTarget0.load(std::memory_order_acquire) != 0;
  if (afterTarget0Read != nullptr) { afterTarget0Read(hookCtx); }
  void *empty = nullptr;
  if (physical > 3 ||
      !target0 ||
      !s.quad.load(std::memory_order_acquire) ||
      s.sharedController.load(std::memory_order_acquire) == nullptr ||
      s.dist.load(std::memory_order_acquire) == 0 ||
      !s.gicv2.load(std::memory_order_acquire) ||
      !s.cpuOwner[physical].compare_exchange_strong(
          empty, self, std::memory_order_acq_rel, std::memory_order_acquire)) {
    s.lastMask.store(0xFFFFU, std::memory_order_release);
    s.panicCpu.store(physical, std::memory_order_release);
    s.panicCount.fetch_add(1, std::memory_order_acq_rel);
    return false;
  }
  return true;
}

// Patched gate mask: bit n set when gate n fails.
unsigned patchedGateMask(QuadState &s, unsigned physical)
{
  unsigned mask = 0;
  if (physical > 3) { mask |= kGateRange; }
  if (s.gicTarget0.load(std::memory_order_acquire) == 0) { mask |= kGateGicTarget0; }
  if (!s.quad.load(std::memory_order_acquire)) { mask |= kGateQuad; }
  if (s.sharedController.load(std::memory_order_acquire) == nullptr) { mask |= kGateController; }
  if (s.dist.load(std::memory_order_acquire) == 0) { mask |= kGateDist; }
  if (!s.gicv2.load(std::memory_order_acquire)) { mask |= kGateGicV2; }
  return mask;
}

bool waitPublished(QuadState &s, unsigned spins = 1000000U)
{
#ifdef RED_NO_WAIT
  // Red-verify switch: remove the publication wait to prove the test catches
  // the original race (patched path without the fix must fail).
  (void)s;
  (void)spins;
  return true;
#else
  for (unsigned i = 0; i < spins; ++i) {
    if (s.published.load(std::memory_order_acquire)) { return true; }
    std::this_thread::yield();
  }
  return false;
#endif
}

// Patched ArmCpu::start gate block: wait for CPU0 publication, then evaluate.
bool patchedStartSecondary(QuadState &s, unsigned physical, void *self)
{
  const bool published = waitPublished(s);
  unsigned failed = published ? patchedGateMask(s, physical) : kGatePublished;
  if (!failed) {
    void *empty = nullptr;
    if (!s.cpuOwner[physical].compare_exchange_strong(
            empty, self, std::memory_order_acq_rel, std::memory_order_acquire)) {
      failed = kGateOwner;
    }
  }
  if (failed) {
    s.lastMask.store(failed, std::memory_order_release);
    s.panicCpu.store(physical, std::memory_order_release);
    s.panicCount.fetch_add(1, std::memory_order_acq_rel);
    return false;
  }
  return true;
}

// Dual-core (non-quad) CPU1 path: baseline reads gSharedController/gDist
// without waiting; patched waits for CPU0 publication, then the same refusal
// check (IOLog + return false, no panic).
bool baselineDualStartSecondary(QuadState &s, void *self)
{
  if (s.sharedController.load(std::memory_order_acquire) == nullptr ||
      s.dist.load(std::memory_order_acquire) == 0 ||
      s.cpuOwner[1].load(std::memory_order_acquire) != nullptr) {
    s.panicCpu.store(0xDEADU, std::memory_order_release);
    return false;
  }
  s.cpuOwner[1].store(self, std::memory_order_release);
  return true;
}

bool patchedDualStartSecondary(QuadState &s, void *self)
{
  (void)waitPublished(s);
  if (s.sharedController.load(std::memory_order_acquire) == nullptr ||
      s.dist.load(std::memory_order_acquire) == 0 ||
      s.cpuOwner[1].load(std::memory_order_acquire) != nullptr) {
    s.panicCpu.store(0xDEADU, std::memory_order_release);
    return false;
  }
  s.cpuOwner[1].store(self, std::memory_order_release);
  return true;
}

// CPU0 boot path: publishes sharedController/gY35aQuad early, then initCPU(true)
// stores gGicTarget[0], then publishes gQuadPublished (patched only).
void cpu0Boot(QuadState &s, bool patched, bool withGicTarget0 = true)
{
  s.sharedController.store(reinterpret_cast<void *>(0x1000), std::memory_order_release);
  s.dist.store(0x1F000000ULL, std::memory_order_release);
  s.gicv2.store(true, std::memory_order_release);
  s.quad.store(true, std::memory_order_release);
  if (withGicTarget0) {
    s.gicTarget0.store(0x2, std::memory_order_release);
  }
  if (patched) {
    s.published.store(true, std::memory_order_release);
  }
}

// Deterministic interleaving: CPU1 reaches the gate before CPU0's initCPU.
// Baseline must fail; patched must pass because it waits for publication.
void testDeterministicOrder(bool patched)
{
  QuadState s;
  bool ok;
  if (!patched) {
    // CPU0 has published the early fields but has not stored gGicTarget[0].
    s.sharedController.store(reinterpret_cast<void *>(0x1000), std::memory_order_release);
    s.dist.store(0x1F000000ULL, std::memory_order_release);
    s.gicv2.store(true, std::memory_order_release);
    s.quad.store(true, std::memory_order_release);
    ok = baselineStartSecondary(s, 1, reinterpret_cast<void *>(0x2000));
    assert(!ok);
    assert(s.panicCount.load() == 1);
    assert(s.panicCpu.load() == 1);
    // CPU0 later finishes initCPU; a second CPU1 attempt would pass.
    s.gicTarget0.store(0x2, std::memory_order_release);
    ok = baselineStartSecondary(s, 1, reinterpret_cast<void *>(0x2000));
    assert(ok);
  } else {
    // CPU1 waits; CPU0 completes and publishes; CPU1 proceeds.
    std::thread cpu0([&] { cpu0Boot(s, true); });
    ok = patchedStartSecondary(s, 1, reinterpret_cast<void *>(0x2000));
    cpu0.join();
    assert(ok);
    assert(s.panicCount.load() == 0);
  }
}

struct BaselineHookCtx {
  std::atomic<bool> readBeforeStore{false};
};

// Baseline concurrent race: CPU1 reaches the gate first and reads gicTarget0
// as 0 (hook fires), then CPU0 finishes initCPU. Baseline must panic every
// round; the hook proves the interleaving happened before the store.
void testBaselineConcurrentRace(unsigned rounds)
{
  for (unsigned r = 0; r < rounds; ++r) {
    QuadState s;
    BaselineHookCtx ctx;
    bool secondaryOk = true;
    std::thread cpu1([&] {
      secondaryOk = baselineStartSecondary(
          s, 1, reinterpret_cast<void *>(0x2000),
          [](void *raw) {
            static_cast<BaselineHookCtx *>(raw)->readBeforeStore.store(true);
          },
          &ctx);
    });
    // CPU0 waits until CPU1 has read gicTarget0 (still 0), then completes.
    for (unsigned spin = 0; !ctx.readBeforeStore.load(); ++spin) {
      std::this_thread::yield();
      assert(spin < 100000000U);
    }
    cpu0Boot(s, false);
    cpu1.join();
    assert(!secondaryOk);
    assert(s.panicCount.load() == 1);
    assert(s.panicCpu.load() == 1);
  }
}

// Patched concurrent race: CPU1 starts immediately, CPU0 publishes after a
// short delay. CPU1 waits for publication and passes every round.
void testPatchedConcurrentRace(unsigned rounds)
{
  for (unsigned r = 0; r < rounds; ++r) {
    QuadState s;
    std::atomic<bool> go{false};
    bool secondaryOk = true;
    std::thread cpu1([&] {
      while (!go.load(std::memory_order_acquire)) { std::this_thread::yield(); }
      secondaryOk = patchedStartSecondary(s, 1, reinterpret_cast<void *>(0x2000));
    });
    go.store(true, std::memory_order_release);
    for (volatile int spin = 0; spin < 20000; ++spin) {}
    cpu0Boot(s, true);
    cpu1.join();
    assert(secondaryOk);
    assert(s.panicCount.load() == 0);
  }
}

// Patched: publication happened but a field is still missing -> gate bitmask.
void testGateMaskBits()
{
  struct Case { unsigned mask; const char *name; };
  const Case cases[] = {
      {kGateGicTarget0, "gicTarget0"}, {kGateQuad, "quad"},
      {kGateController, "controller"}, {kGateDist, "dist"},
      {kGateGicV2, "gicv2"},
  };
  for (const Case &c : cases) {
    QuadState s;
    cpu0Boot(s, true, /*withGicTarget0=*/c.mask != kGateGicTarget0);
    if (c.mask == kGateQuad) { s.quad.store(false, std::memory_order_release); }
    if (c.mask == kGateController) { s.sharedController.store(nullptr, std::memory_order_release); }
    if (c.mask == kGateDist) { s.dist.store(0, std::memory_order_release); }
    if (c.mask == kGateGicV2) { s.gicv2.store(false, std::memory_order_release); }
    const bool ok = patchedStartSecondary(s, 1, reinterpret_cast<void *>(0x2000));
    assert(!ok);
    assert(s.panicCount.load() == 1);
    assert(s.lastMask.load() == c.mask);
    assert(s.panicCpu.load() == 1);
  }
  // Owner double-start: CPU1 claims gCpuOwner[1] twice -> bit 6 only.
  {
    QuadState s;
    cpu0Boot(s, true);
    assert(patchedStartSecondary(s, 1, reinterpret_cast<void *>(0x2000)));
    assert(!patchedStartSecondary(s, 1, reinterpret_cast<void *>(0x3000)));
    assert(s.lastMask.load() == kGateOwner);
  }
  // Never published -> bit 7.
  {
    QuadState s;
    s.sharedController.store(reinterpret_cast<void *>(0x1000), std::memory_order_release);
    s.dist.store(0x1F000000ULL, std::memory_order_release);
    s.gicv2.store(true, std::memory_order_release);
    s.quad.store(true, std::memory_order_release);
    s.gicTarget0.store(0x2, std::memory_order_release);
    assert(!patchedStartSecondary(s, 1, reinterpret_cast<void *>(0x2000)));
    assert(s.lastMask.load() == kGatePublished);
  }
}

// Dual-core CPU1: baseline can refuse before CPU0 stores gSharedController;
// patched waits for publication and passes.
void testDualCoreOrder(bool patched)
{
  QuadState s;
  bool ok;
  if (!patched) {
    ok = baselineDualStartSecondary(s, reinterpret_cast<void *>(0x2000));
    assert(!ok);
    assert(s.panicCpu.load() == 0xDEADU);
  } else {
    std::thread cpu0([&] {
      s.sharedController.store(reinterpret_cast<void *>(0x1000), std::memory_order_release);
      s.dist.store(0x1F000000ULL, std::memory_order_release);
      s.gicv2.store(true, std::memory_order_release);
      s.quad.store(false, std::memory_order_release);
      s.gicTarget0.store(0x1, std::memory_order_release);
      s.published.store(true, std::memory_order_release);
    });
    ok = patchedDualStartSecondary(s, reinterpret_cast<void *>(0x2000));
    cpu0.join();
    assert(ok);
  }
}

// Patched: normal healthy boot passes.
void testPatchedHealthyBoot()
{
  QuadState s;
  cpu0Boot(s, true);
  assert(patchedStartSecondary(s, 1, reinterpret_cast<void *>(0x2000)));
  assert(patchedStartSecondary(s, 2, reinterpret_cast<void *>(0x2100)));
  assert(patchedStartSecondary(s, 3, reinterpret_cast<void *>(0x2200)));
  assert(s.panicCount.load() == 0);
}

} // namespace

int main()
{
  testDeterministicOrder(false);
  testDeterministicOrder(true);
  testBaselineConcurrentRace(500);
  testPatchedConcurrentRace(500);
  testGateMaskBits();
  testDualCoreOrder(false);
  testDualCoreOrder(true);
  testPatchedHealthyBoot();
  std::printf("PASS: deterministic baseline fails, patched waits and passes, "
              "gate mask bits, healthy boot\n");
  return 0;
}
