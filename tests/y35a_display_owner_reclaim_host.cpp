// SPDX-License-Identifier: BSD-2-Clause-Patent
// Regression for swap-owner reclaim in NativeDisplay. clientClose(),
// clientGone() and the gated dispatch statements of dispatchCall() are
// extracted verbatim from the source tree under test and compiled here
// against the real DisplayCore.h.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "DisplayCore.h"

typedef int IOReturn;
static const IOReturn kIOReturnSuccess = 0;
typedef unsigned mach_port_t;
static const mach_port_t MACH_PORT_NULL = 0;

static int g_checks, g_fails;
static const char *g_case = "";
static void check(bool ok, const char *what) {
  ++g_checks;
  if (!ok) {
    ++g_fails;
    printf("FAIL [%s] %s\n", g_case, what);
  }
}

struct IOLock { int held; };
static void IOLockLock(IOLock *l) { check(l->held == 0, "lock not recursive"); l->held = 1; }
static void IOLockUnlock(IOLock *l) { check(l->held == 1, "unlock while held"); l->held = 0; }
#define IOLog(...) ((void)0)
static int proc_selfpid() { return 1; }
static uint64_t mach_absolute_time() { return 1; }
static uint32_t gCloseLog;
static uint32_t native_display_last_selector;
static const uint32_t kMaxDisplayClients = 8;

class IOMobileFramebufferUserClient;

class NativeDisplay {
 public:
  void clientGone(IOMobileFramebufferUserClient *uc);
  uint32_t gateDispatch(const displaycore::Call &call);

  IOLock lockStorage = {0};
  IOLock *gate = &lockStorage;
  displaycore::Session session;
  displaycore::Fb fb = {};
  IOMobileFramebufferUserClient *clients[kMaxDisplayClients] = {};
  uint32_t activeClients = 0;
  uint64_t vsyncCount = 0;
  volatile uint32_t defaultSurfaceId = 0;
};

class IOMobileFramebufferUserClient {
 public:
  IOReturn clientClose();
  void terminate() {}

  NativeDisplay *owner = nullptr;
  mach_port_t notifPort = MACH_PORT_NULL;
  bool vsyncEnabled = false;
};

#include "display_extracted.inc"

// Same bookkeeping newUserClient() does under the gate.
static void openClient(NativeDisplay &d, IOMobileFramebufferUserClient &uc) {
  uc.owner = &d;
  for (uint32_t i = 0; i < kMaxDisplayClients; ++i)
    if (!d.clients[i]) { d.clients[i] = &uc; break; }
  ++d.activeClients;
}

// `d` is the pointer externalMethod() read from `owner` before dispatching.
static uint32_t begin(NativeDisplay &d, IOMobileFramebufferUserClient &uc, uint64_t *id) {
  uint64_t out[2] = {0, 0};
  uint32_t nOut = 2;
  displaycore::Call c = {};
  c.sel = displaycore::kSelSwapBegin;
  c.out = out;
  c.nOut = &nOut;
  c.caller = &uc;
  const uint32_t rc = d.gateDispatch(c);
  if (id) *id = out[0];
  return rc;
}

static uint32_t end(NativeDisplay &d, IOMobileFramebufferUserClient &uc, uint64_t id) {
  static uint8_t st[displaycore::kSwapEndStructBytes];
  memset(st, 0, sizeof st);
  displaycore::wr32le(st, displaycore::kOffSwapId, uint32_t(id));
  uint32_t nOut = 0;
  displaycore::Call c = {};
  c.sel = displaycore::kSelSwapEnd;
  c.nOut = &nOut;
  c.st = st;
  c.stBytes = sizeof st;
  c.caller = &uc;
  return d.gateDispatch(c);
}

static void case_owner_dies_other_stays_open() {
  g_case = "owner_dies_other_stays_open";
  NativeDisplay d;
  IOMobileFramebufferUserClient a, b;
  openClient(d, a);
  openClient(d, b);
  check(begin(d, a, nullptr) == displaycore::Ok, "A begins");
  check(a.clientClose() == kIOReturnSuccess, "A closes mid-swap");
  check(d.activeClients == 1, "B still open");
  check(d.session.active == 0 && d.session.activeOwner == nullptr, "swap reclaimed");
  uint64_t id = 0;
  check(begin(d, b, &id) == displaycore::Ok, "B can begin");
  check(end(d, b, id) == displaycore::Ok, "B can end");
}

static void case_repeated_owner_death() {
  g_case = "repeated_owner_death";
  NativeDisplay d;
  IOMobileFramebufferUserClient keeper;
  openClient(d, keeper);
  for (int i = 0; i < 20; ++i) {
    IOMobileFramebufferUserClient a;
    openClient(d, a);
    check(begin(d, a, nullptr) == displaycore::Ok, "new client begins");
    a.clientClose();
  }
  check(begin(d, keeper, nullptr) == displaycore::Ok, "keeper begins after 20 deaths");
}

static void case_non_owner_close_keeps_swap() {
  g_case = "non_owner_close_keeps_swap";
  NativeDisplay d;
  IOMobileFramebufferUserClient a, b, c;
  openClient(d, a);
  openClient(d, b);
  openClient(d, c);
  uint64_t id = 0;
  check(begin(d, a, &id) == displaycore::Ok, "A begins");
  b.clientClose();
  check(d.session.active == id && d.session.activeOwner == &a, "A still owns the swap");
  check(begin(d, c, nullptr) == displaycore::ErrState, "C is still kept out");
  check(end(d, a, id) == displaycore::Ok, "A completes");
}

static void case_last_close_cancels() {
  g_case = "last_close_cancels";
  NativeDisplay d;
  IOMobileFramebufferUserClient a;
  openClient(d, a);
  check(begin(d, a, nullptr) == displaycore::Ok, "A begins");
  a.clientClose();
  check(d.activeClients == 0 && d.session.active == 0, "swap cancelled");
}

// An untracked swap (no caller token) is still dropped when the last one goes.
static void case_last_close_cancels_untracked() {
  g_case = "last_close_cancels_untracked";
  NativeDisplay d;
  IOMobileFramebufferUserClient a;
  openClient(d, a);
  uint64_t id = 0;
  check(d.session.swapBegin(id) == displaycore::Ok, "untracked begin");
  a.clientClose();
  check(d.session.active == 0, "swap cancelled");
}

// externalMethod read `owner` before clientClose ran; its SwapBegin reaches
// the gate after clientGone already reclaimed.
static void case_late_begin_after_close() {
  g_case = "late_begin_after_close";
  NativeDisplay d;
  IOMobileFramebufferUserClient a, b;
  openClient(d, a);
  openClient(d, b);
  NativeDisplay *captured = a.owner;
  a.clientClose();
  const uint32_t rejected = d.session.rejected;
  check(begin(*captured, a, nullptr) == displaycore::ErrState, "closed client refused");
  check(d.session.rejected == rejected + 1, "refusal counted");
  check(d.session.active == 0 && d.session.activeOwner == nullptr, "no dead owner installed");
  check(begin(d, b, nullptr) == displaycore::Ok, "B can begin");
}

static void case_dead_client_cannot_touch_new_swap() {
  g_case = "dead_client_cannot_touch_new_swap";
  NativeDisplay d;
  IOMobileFramebufferUserClient a, b;
  openClient(d, a);
  openClient(d, b);
  uint64_t idA = 0, idB = 0;
  check(begin(d, a, &idA) == displaycore::Ok, "A begins");
  a.clientClose();
  check(begin(d, b, &idB) == displaycore::Ok, "B begins");
  check(end(d, a, idA) == displaycore::ErrState, "dead A's late end refused");
  check(begin(d, a, nullptr) == displaycore::ErrState, "dead A's late begin refused");
  check(d.session.active == idB && d.session.activeOwner == &b, "B's swap intact");
  check(end(d, b, idB) == displaycore::Ok, "B completes");
}

static void case_live_client_self_heal() {
  g_case = "live_client_self_heal";
  NativeDisplay d;
  IOMobileFramebufferUserClient a;
  openClient(d, a);
  uint64_t first = 0, second = 0;
  check(begin(d, a, &first) == displaycore::Ok, "first begin");
  check(begin(d, a, &second) == displaycore::Ok && second != first, "stale own swap replaced");
  check(end(d, a, second) == displaycore::Ok, "end");
}

int main() {
  case_owner_dies_other_stays_open();
  case_repeated_owner_death();
  case_non_owner_close_keeps_swap();
  case_last_close_cancels();
  case_last_close_cancels_untracked();
  case_late_begin_after_close();
  case_dead_client_cannot_touch_new_swap();
  case_live_client_self_heal();
  printf("display_owner_reclaim: %d checks, %d failed\n", g_checks, g_fails);
  return g_fails ? 1 : 0;
}
