#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../DisplayCore.h"

using namespace displaycore;

namespace {

struct MockBus {
  std::vector<uint32_t> wrStatuses;
  size_t wrStIdx = 0;
  std::vector<uint32_t> obsStatuses;
  size_t obsStIdx = 0;
  std::vector<uint8_t> obsDatas;
  size_t obsDataIdx = 0;
  std::vector<uint8_t> writes;
  std::vector<uint8_t> obsCmds;
  std::vector<uint32_t> delays;
  uint32_t wrPolls = 0;
  uint32_t obsPolls = 0;

  uint32_t nextWrStatus() {
    ++wrPolls;
    if (wrStIdx < wrStatuses.size()) return wrStatuses[wrStIdx++];
    return wrStatuses.empty() ? 0u : wrStatuses.back();
  }
  uint32_t nextObsStatus() {
    ++obsPolls;
    if (obsStIdx < obsStatuses.size()) return obsStatuses[obsStIdx++];
    return obsStatuses.empty() ? 0u : obsStatuses.back();
  }
  uint8_t nextObsData() {
    if (obsDataIdx < obsDatas.size()) return obsDatas[obsDataIdx++];
    return obsDatas.empty() ? 0u : obsDatas.back();
  }
  void clear() { *this = MockBus{}; }
};

void test_poll_done_strict() {
  // Transient 0x8 (DROPPED without DONE) must keep polling until bit0=1.
  {
    const std::vector<uint32_t> seq = {0x8u, 0x8u, 0x8u, 0x8u, 0x8u, 0x1u};
    size_t idx = 0;
    uint32_t dsum = 0;
    const SpmiPollResult r = spmiPollDone(
        [&]() { return seq[idx < seq.size() ? idx++ : seq.size() - 1]; },
        [&](uint32_t us) { dsum += us; });
    assert(r.done);
    assert(r.outcome == SpmiOutcome::Ok);
    assert(r.polls == 6u);
    assert(r.rawSt32 == 0x1u);
    assert(dsum == 5u);
  }
  // Transient 0x8 resolving to 0x9 (DONE | DROPPED).
  {
    const std::vector<uint32_t> seq = {0x8u, 0x8u, 0x8u, 0x9u};
    size_t idx = 0;
    uint32_t dsum = 0;
    const SpmiPollResult r = spmiPollDone(
        [&]() { return seq[idx < seq.size() ? idx++ : seq.size() - 1]; },
        [&](uint32_t us) { dsum += us; });
    assert(r.done);
    assert(r.outcome == SpmiOutcome::Dropped);
    assert(r.polls == 4u);
    assert(r.rawSt32 == 0x9u);
    assert(dsum == 3u);
    assert(spmiIsRetryableBusy(r));
  }
  // Transient 0x4 / 0x2 with bit0=0 must NOT abort before DONE.
  {
    const std::vector<uint32_t> seq = {0x4u, 0x2u, 0xeu, 0x1u};
    size_t idx = 0;
    uint32_t dsum = 0;
    const SpmiPollResult r = spmiPollDone(
        [&]() { return seq[idx < seq.size() ? idx++ : seq.size() - 1]; },
        [&](uint32_t us) { dsum += us; });
    assert(r.done);
    assert(r.outcome == SpmiOutcome::Ok);
    assert(r.polls == 4u);
    assert(dsum == 3u);
  }
  // Stuck 0x8 times out at 1000 x 1us.
  {
    uint32_t dsum = 0;
    const SpmiPollResult r = spmiPollDone(
        []() { return 0x8u; }, [&](uint32_t us) { dsum += us; });
    assert(!r.done);
    assert(r.outcome == SpmiOutcome::Timeout);
    assert(r.polls == 1000u);
    assert(r.rawSt32 == 0x8u);
    assert(dsum == 1000u);
    assert(!spmiIsRetryableBusy(r));
  }
  // Stuck 0x0 times out at 1000 x 1us.
  {
    uint32_t dsum = 0;
    const SpmiPollResult r = spmiPollDone(
        []() { return 0x0u; }, [&](uint32_t us) { dsum += us; });
    assert(!r.done);
    assert(r.outcome == SpmiOutcome::Timeout);
    assert(r.polls == 1000u);
    assert(r.rawSt32 == 0x0u);
    assert(dsum == 1000u);
  }
  // Full 32-bit status preservation + stock priority after bit0=1:
  // bit2 DENIED -> bit1 FAILURE -> bit3 DROPPED -> OK.
  {
    assert(spmiClassifyStatus(true, 0xdead0001u) == SpmiOutcome::Ok);
    assert(spmiClassifyStatus(true, 0x00000009u) == SpmiOutcome::Dropped);
    assert(spmiClassifyStatus(true, 0x00000003u) == SpmiOutcome::Failure);
    assert(spmiClassifyStatus(true, 0x0000000bu) == SpmiOutcome::Failure);
    assert(spmiClassifyStatus(true, 0x00000005u) == SpmiOutcome::Denied);
    assert(spmiClassifyStatus(true, 0x0000000du) == SpmiOutcome::Denied);
    assert(spmiClassifyStatus(true, 0x0000000fu) == SpmiOutcome::Denied);
    assert(spmiClassifyStatus(false, 0x00000009u) == SpmiOutcome::Timeout);
  }
  {
    const SpmiPollResult r = spmiPollDone([]() { return 0xcafe0001u; }, [](uint32_t) {});
    assert(r.done && r.outcome == SpmiOutcome::Ok && r.rawSt32 == 0xcafe0001u);
  }
  // Retryable-busy strictly matches done && 0x9.
  {
    SpmiPollResult r;
    r.done = true; r.outcome = SpmiOutcome::Dropped; r.rawSt32 = 0x9u;
    assert(spmiIsRetryableBusy(r));
    r.rawSt32 = 0x5u; r.outcome = SpmiOutcome::Denied;
    assert(!spmiIsRetryableBusy(r));
    r.rawSt32 = 0xdu; r.outcome = SpmiOutcome::Denied;
    assert(!spmiIsRetryableBusy(r));
    r.rawSt32 = 0x3u; r.outcome = SpmiOutcome::Failure;
    assert(!spmiIsRetryableBusy(r));
    r.rawSt32 = 0xbu; r.outcome = SpmiOutcome::Failure;
    assert(!spmiIsRetryableBusy(r));
    r.done = false; r.rawSt32 = 0x8u; r.outcome = SpmiOutcome::Timeout;
    assert(!spmiIsRetryableBusy(r));
    r.done = false; r.rawSt32 = 0x9u; r.outcome = SpmiOutcome::Dropped;
    assert(!spmiIsRetryableBusy(r));
  }
  puts("1. strict DONE-first polling & stock error priority: ok");
}

void test_obs_read_retry() {
  // 0x41 read: 3 x 0x9 then 0x1 succeeds with 50/100/200 us backoff.
  {
    const std::vector<uint32_t> sts = {0x9u, 0x9u, 0x9u, 0x1u};
    size_t idx = 0;
    uint32_t issues = 0;
    std::vector<uint32_t> delays;
    uint8_t val = 0;
    SpmiDiag diag;
    const SpmiPollResult r = spmiObsReadWithRetry(
        SpmiPhase::Rb, 2u, 0x3eu, 0x40u,
        [&]() { ++issues; },
        [&]() { return sts[idx++]; },
        []() { return uint8_t(0x40u); },
        [&](uint32_t us) { delays.push_back(us); },
        val, &diag);
    assert(r.outcome == SpmiOutcome::Ok);
    assert(issues == 4u);
    assert(val == 0x40u);
    assert((delays == std::vector<uint32_t>{50u, 100u, 200u}));
    assert(diag.phase == SpmiPhase::Rb && diag.step == 2u && diag.tryNo == 3u);
    assert(diag.probeOk && diag.hwVs == 0x40u && !diag.hwVsetUnknown);
  }
  // 0x41 read: 4 x 0x9 exhausts retries (3 retries = 4 total reads).
  {
    uint32_t issues = 0;
    std::vector<uint32_t> delays;
    uint8_t val = 0;
    SpmiDiag diag;
    const SpmiPollResult r = spmiObsReadWithRetry(
        SpmiPhase::Rb, 1u, 0x3eu, 0x40u,
        [&]() { ++issues; },
        []() { return 0x9u; },
        []() { return uint8_t(0x40u); },
        [&](uint32_t us) { delays.push_back(us); },
        val, &diag);
    assert(r.outcome == SpmiOutcome::Dropped);
    assert(issues == 4u);
    assert((delays == std::vector<uint32_t>{50u, 100u, 200u}));
    assert(!diag.probeOk && diag.hwVsetUnknown && diag.tryNo == 3u);
  }
  // 0x08 VREG_OK read retries on 0x49 (0x9).
  {
    const std::vector<uint32_t> sts = {0x9u, 0x9u, 0x1u};
    size_t idx = 0;
    uint32_t issues = 0;
    std::vector<uint32_t> delays;
    uint8_t val = 0;
    SpmiDiag diag;
    const SpmiPollResult r = spmiObsReadWithRetry(
        SpmiPhase::VregOk, 0u, 0x46u, 0x48u,
        [&]() { ++issues; },
        [&]() { return sts[idx++]; },
        []() { return uint8_t(0x80u); },
        [&](uint32_t us) { delays.push_back(us); },
        val, &diag);
    assert(r.outcome == SpmiOutcome::Ok && val == 0x80u && issues == 3u);
    assert((delays == std::vector<uint32_t>{50u, 100u}));
    assert(diag.phase == SpmiPhase::VregOk && diag.tryNo == 2u);
  }
  // DENIED (0x5), FAILURE (0x3), TIMEOUT (0x8) MUST NOT retry.
  for (uint32_t bad : {0x5u, 0xdu, 0x3u, 0xbu, 0x8u}) {
    uint32_t issues = 0;
    std::vector<uint32_t> delays;
    uint8_t val = 0;
    SpmiDiag diag;
    const SpmiPollResult r = spmiObsReadWithRetry(
        SpmiPhase::Rb, 0u, 0x3eu, 0x40u,
        [&]() { ++issues; },
        [&]() { return bad; },
        []() { return uint8_t(0x40u); },
        [&](uint32_t us) { if (us > 1u) delays.push_back(us); },
        val, &diag);
    assert(r.outcome != SpmiOutcome::Ok);
    assert(issues == 1u);
    assert(delays.empty());
    assert(!diag.probeOk && diag.hwVsetUnknown);
  }
  puts("2. obsrvr read bounded -EBUSY retry & hard aborts: ok");
}

SpmiStepResult runStep(MockBus &bus, uint32_t step, uint8_t prevVs,
                       uint8_t nextVs, uint8_t targetVs, uint32_t l3Uv,
                       bool allowWriteRetry = true) {
  return spmiWriteVerifyStep(
      step, prevVs, nextVs, targetVs, l3Uv, allowWriteRetry,
      [&](uint8_t val) { bus.writes.push_back(val); },
      [&]() { return bus.nextWrStatus(); },
      [&](uint8_t reg) { bus.obsCmds.push_back(reg); },
      [&]() { return bus.nextObsStatus(); },
      [&]() { return bus.nextObsData(); },
      [&](uint32_t us) { bus.delays.push_back(us); });
}

void test_write_verify_contract() {
  const uint32_t kL3 = 1287500u;  // 0x49 = 1.2875 V

  // Happy path.
  {
    MockBus b;
    b.wrStatuses = {0x1u};
    b.obsStatuses = {0x1u, 0x1u};
    b.obsDatas = {0x48u, 0x80u};
    const SpmiStepResult sr = runStep(b, 0u, 0x46u, 0x48u, 0x49u, kL3);
    assert(sr.rc == 0u && sr.rb == 0x48u && sr.st1 == 0x80u && sr.probeOk);
    assert(!sr.noRollback);
    assert((b.writes == std::vector<uint8_t>{0x48u}));
    assert((b.obsCmds == std::vector<uint8_t>{0x41u, 0x08u}));
    assert(sr.diag.valid && sr.diag.done && sr.diag.probeOk && sr.diag.hwVs == 0x48u);
  }
  // Transient 0x8 on write recovers to 0x1 without rewrite.
  {
    MockBus b;
    b.wrStatuses = {0x8u, 0x8u, 0x8u, 0x1u};
    b.obsStatuses = {0x1u, 0x1u};
    b.obsDatas = {0x40u, 0x80u};
    const SpmiStepResult sr = runStep(b, 1u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0u && sr.rb == 0x40u && sr.st1 == 0x80u);
    assert((b.writes == std::vector<uint8_t>{0x40u}));
    assert(b.wrPolls == 4u);
  }
  // W1: write 0x29 -> delay 100 us -> rb returns nextVs -> NO rewrite, verify 0x08.
  {
    MockBus b;
    b.wrStatuses = {0x8u, 0x9u};
    b.obsStatuses = {0x9u, 0x1u, 0x9u, 0x1u};  // both 0x41 and 0x08 hit 0x9 once
    b.obsDatas = {0x40u, 0x80u};
    const SpmiStepResult sr = runStep(b, 0u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0u && sr.rb == 0x40u && sr.st1 == 0x80u && sr.probeOk);
    assert((b.writes == std::vector<uint8_t>{0x40u}));
    assert((b.obsCmds == std::vector<uint8_t>{0x41u, 0x41u, 0x08u, 0x08u}));
    assert(b.delays[0] == 1u);    // wait after 0x8
    assert(b.delays[1] == 100u);  // settle before probing 0x41
    assert(b.delays[2] == 50u);   // retry backoff for 0x41
    assert(b.delays[3] == 50u);   // retry backoff for 0x08
    assert(sr.diag.hwVs == 0x40u && sr.diag.probeOk);
  }
  // W2: write 0x29 -> hwVs == prevVs -> rewrite same absolute nextVs once -> OK.
  {
    MockBus b;
    b.wrStatuses = {0x9u, 0x1u};
    b.obsStatuses = {0x1u, 0x1u, 0x1u};
    b.obsDatas = {0x3eu, 0x40u, 0x80u};
    const SpmiStepResult sr = runStep(b, 0u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0u && sr.rb == 0x40u && sr.st1 == 0x80u);
    assert((b.writes == std::vector<uint8_t>{0x40u, 0x40u}));
    assert((b.delays == std::vector<uint32_t>{100u, 100u, 50u}));
  }
  // W2 exhausted: 3 total writes all 0x29 with hwVs == prevVs.
  {
    MockBus b;
    b.wrStatuses = {0x9u, 0x9u, 0x9u};
    b.obsStatuses = {0x1u, 0x1u, 0x1u};
    b.obsDatas = {0x3eu, 0x3eu, 0x3eu};
    const SpmiStepResult sr = runStep(b, 2u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0x29u && sr.probeOk && sr.rb == 0x3eu && !sr.noRollback);
    assert((b.writes == std::vector<uint8_t>{0x40u, 0x40u, 0x40u}));
    // 100 (probe0) + 100 (backoff0) + 100 (probe1) + 250 (backoff1) + 100 (probe2)
    assert((b.delays == std::vector<uint32_t>{100u, 100u, 100u, 250u, 100u}));
    assert(sr.diag.phase == SpmiPhase::Wr && sr.diag.tryNo == 2u);
    assert(sr.diag.done && sr.diag.rawSt32 == 0x9u && sr.diag.hwVs == 0x3eu);
  }
  // W3: write 0x29 -> hwVs is third value (neither prevVs nor nextVs) -> hard abort, NO rewrite, NO rollback!
  {
    MockBus b;
    b.wrStatuses = {0x9u};
    b.obsStatuses = {0x1u};
    b.obsDatas = {0x3fu};  // third value between 0x3e and 0x40
    const SpmiStepResult sr = runStep(b, 0u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0x29u && sr.probeOk && sr.rb == 0x3fu && sr.noRollback);
    assert((b.writes == std::vector<uint8_t>{0x40u}));
    assert(sr.diag.phase == SpmiPhase::Rb && sr.diag.hwVs == 0x3fu && sr.diag.probeOk);
  }
  // W4: write 0x29 -> hwVs probe fails -> hard abort, hwVsetUnknown, NO rewrite, NO rollback!
  {
    MockBus b;
    b.wrStatuses = {0x9u};
    b.obsStatuses = {0x9u, 0x9u, 0x9u, 0x9u};
    const SpmiStepResult sr = runStep(b, 0u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0x29u && !sr.probeOk && sr.noRollback);
    assert((b.writes == std::vector<uint8_t>{0x40u}));
    assert(sr.diag.hwVsetUnknown && !sr.diag.probeOk);
  }
  // Hard aborts on write DENIED (0x5/0xd), FAILURE (0x3/0xb), TIMEOUT (0x8): never retry, never rollback!
  for (uint32_t bad : {0x5u, 0xdu, 0x3u, 0xbu, 0x8u}) {
    MockBus b;
    b.wrStatuses = {bad};
    const SpmiStepResult sr = runStep(b, 0u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == (0x20u | (bad & 0xfu)));
    assert((b.writes == std::vector<uint8_t>{0x40u}));
    assert(b.obsCmds.empty());
    assert(sr.noRollback && !sr.probeOk);
  }
  // Write OK (0x1) but readback fails (0x39) -> noRollback.
  {
    MockBus b;
    b.wrStatuses = {0x1u};
    b.obsStatuses = {0x9u, 0x9u, 0x9u, 0x9u};
    const SpmiStepResult sr = runStep(b, 0u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0x39u && !sr.probeOk && sr.noRollback && sr.diag.hwVsetUnknown);
  }
  // Write OK (0x1) but readback returns unexpected value -> 0x50, noRollback.
  {
    MockBus b;
    b.wrStatuses = {0x1u};
    b.obsStatuses = {0x1u};
    b.obsDatas = {0x3fu};
    const SpmiStepResult sr = runStep(b, 0u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0x50u && sr.probeOk && sr.rb == 0x3fu && sr.noRollback);
  }
  // Safety guards: >0x49, step > 2, nextVs > targetVs, l3Uv < targetUv MUST refuse even write #1!
  {
    MockBus b;
    assert(runStep(b, 0u, 0x48u, 0x4au, 0x4au, 1300000u).rc == 0x52u);
    assert(b.writes.empty());
    assert(runStep(b, 0u, 0x48u, 0x49u, 0x4au, 1300000u).rc == 0x52u);
    assert(b.writes.empty());
    assert(runStep(b, 0u, 0x45u, 0x48u, 0x49u, 1300000u).rc == 0x52u);
    assert(b.writes.empty());
    assert(runStep(b, 0u, 0x46u, 0x48u, 0x47u, 1300000u).rc == 0x52u);
    assert(b.writes.empty());
    assert(runStep(b, 0u, 0x46u, 0x48u, 0x49u, 1275000u).rc == 0x52u);  // l3Uv < targetUv (1287500)
    assert(b.writes.empty());
    assert(!spmiRewriteGuardOk(0x48u, 0x4au, 0x4au, 1350000u));
    assert(!spmiRewriteGuardOk(0x45u, 0x48u, 0x49u, 1350000u));
    assert(!spmiRewriteGuardOk(0x46u, 0x48u, 0x49u, 1275000u));
    assert(spmiRewriteGuardOk(0x47u, 0x49u, 0x49u, 1287500u));
  }
  // Rollback mode (allowWriteRetry=false): never retries write on 0x29, refuses >0x49.
  {
    MockBus b;
    b.wrStatuses = {0x9u};
    const SpmiStepResult sr = runStep(b, 0u, 0x48u, 0x46u, 0x49u, kL3, false);
    assert(sr.rc == 0x29u && sr.noRollback && b.writes.size() == 1u);
    MockBus b2;
    assert(runStep(b2, 0u, 0x4au, 0x48u, 0x4au, 1300000u, false).rc == 0x52u);
    assert(b2.writes.empty());
  }
  puts("3. write-verify-rewrite contract & safety guards: ok");
}

// live55-hw-probes-15 rc=0x50: write, readback and STATUS1 all completed with
// DONE and no error bits, yet the single check failed. VREG_OK gets a bounded,
// read-only settle wait; a mismatch and a never-ready rail stay distinct.
void test_vreg_ok_settle() {
  const uint32_t kL3 = 1287500u;
  // VREG_OK appears on the third sample: success, one write, no rewrite.
  {
    MockBus b;
    b.wrStatuses = {0x1u};
    b.obsStatuses = {0x1u};
    b.obsDatas = {0x40u, 0x00u, 0x00u, 0x80u};
    const SpmiStepResult sr = runStep(b, 0u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0u && sr.rb == 0x40u && sr.st1 == 0x80u);
    assert((b.writes == std::vector<uint8_t>{0x40u}));
    assert((b.obsCmds == std::vector<uint8_t>{0x41u, 0x08u, 0x08u, 0x08u}));
    assert((b.delays == std::vector<uint32_t>{50u, 50u, 50u}));
    assert(sr.diag.vregPolls == 3u && sr.diag.st1 == 0x80u);
    assert(sr.diag.phase == SpmiPhase::VregOk && sr.diag.hwVs == 0x40u);
  }
  // Never ready: bounded, rc stays 0, caller sees VREG_OK clear.
  {
    MockBus b;
    b.wrStatuses = {0x1u};
    b.obsStatuses = {0x1u};
    b.obsDatas = {0x40u, 0x01u};
    const SpmiStepResult sr = runStep(b, 0u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0u && sr.st1 == 0x01u && sr.probeOk && !sr.noRollback);
    assert((b.writes == std::vector<uint8_t>{0x40u}));
    assert(b.obsCmds.size() == 1u + kSpmiVregOkMaxPolls);
    assert(sr.diag.vregPolls == kSpmiVregOkMaxPolls && sr.diag.st1 == 0x01u);
  }
  // A transport error during the settle wait ends it at once with 0x4x.
  {
    MockBus b;
    b.wrStatuses = {0x1u};
    b.obsStatuses = {0x1u, 0x1u, 0x5u};
    b.obsDatas = {0x40u, 0x00u};
    const SpmiStepResult sr = runStep(b, 0u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0x45u);
    assert(b.obsCmds.size() == 3u);
  }
  // The W1 path (write reported DROPPED but landed) waits the same way.
  {
    MockBus b;
    b.wrStatuses = {0x9u};
    b.obsStatuses = {0x1u};
    b.obsDatas = {0x40u, 0x00u, 0x80u};
    const SpmiStepResult sr = runStep(b, 0u, 0x3eu, 0x40u, 0x49u, kL3);
    assert(sr.rc == 0u && sr.st1 == 0x80u && sr.diag.vregPolls == 2u);
    assert((b.writes == std::vector<uint8_t>{0x40u}));
  }
  puts("4. VREG_OK bounded read-only settle wait: ok");
}

}  // namespace

int main() {
  test_poll_done_strict();
  test_obs_read_retry();
  test_write_verify_contract();
  test_vreg_ok_settle();
  puts("ALL SPMI DONE-FIRST CONTRACT TESTS PASSED");
  return 0;
}
