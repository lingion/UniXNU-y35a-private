// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// QcomAudioNullSinkDriver.cpp -- thinnest IOAudio2Device / user client kernel
// shell around qcom_audio_nullsink (QcomAudioNullSinkV3). No MMIO access, no
// volatile register, no dynamic allocation on the externalMethod path, no
// libc call.
//
// Class names (KIMITK-16g102-coreaudio-consumer-contract.md section 5.1,
// 5.6, and drivers/HidShim4903/IOHIDDevice4903.cpp:17 for the local
// stand-in precedent):
//   IOAudio2Device            local stand-in, : IOService. Declared here
//                             because the 4903 tree has no IOAudio2Family
//                             source. Never registered under this name.
//   IOAudio2DeviceUserClient  local stand-in, : IOUserClient.
//   KimitkAudioNullSinkDevice : IOAudio2Device. Registered subclass.
//   KimitkAudioNullSinkUserClient : IOAudio2DeviceUserClient.
// The HAL matches with IOServiceMatching("IOAudio2Device") and then calls
// IOObjectConformsTo(service, "IOAudio2Device") (contract lines 110-111,
// 154), which walks the superclass chain, so the registered class may be a
// subclass. The IORegistry class string of the registered object is
// "KimitkAudioNullSinkDevice"; an IOKit personality must therefore name
// IOClass = KimitkAudioNullSinkDevice (see the shell report).
//
// Gate: y35a_audio_nullsink must be present and non-zero. Closed gate:
// start() returns false before any allocation, log line or registration.
//
// Four kernel-side facts are unverified (v3 report section 4.4): the
// IOAudio2Device registration match, the Engine Running offset, the 4CC
// non-cval notifications and the semantics of selectors 0/1/9/10/11/12.
// Each is logged with an "UNVERIFIED" line under a
// per-event budget and answered with a safe return code; none is faked.

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOService.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOWorkLoop.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <mach/mach_time.h>
#include <mach/message.h>
#include <mach/vm_param.h>
#include <pexpert/pexpert.h>

extern "C" {
mach_msg_return_t mach_msg_send_from_kernel_with_options(
    mach_msg_header_t *msg, mach_msg_size_t send_size,
    mach_msg_option_t option, mach_msg_timeout_t timeout_val);
}

#include "QcomAudioNullSinkDriver.h"
#include "y35a_cmdline_bitmap_v1.h"
#include "y35a_pm8916_mic_codec_ro_v2.h"

#if Y35A_TFA9897_PRI_ENABLED
// A strong M0 provider overrides this default. A weak definition also links
// safely when the optional provider bundle is absent (no unresolved import).
extern "C" __attribute__((weak)) int native_qup6_tfa9897_pri_prepare(
    const y35a_tfa_pri_config *config, y35a_tfa_pri_state *state) {
  return y35a_tfa_pri_prepare(config, nullptr, state);
}
#endif

#if Y35A_TFA9897_PRI_ENABLED
// A strong M0 provider overrides this default. A weak definition also links
// safely when the optional provider bundle is absent (no unresolved import).
extern "C" __attribute__((weak)) int native_qup6_tfa9897_pri_prepare(
    const y35a_tfa_pri_config *config, y35a_tfa_pri_state *state) {
  return y35a_tfa_pri_prepare(config, nullptr, state);
}
#endif

extern "C" {
qcom_audio_nullsink_driver::DriverStats native_qcom_audio_stats = {};
}

namespace qcom_audio_nullsink_driver {

namespace {

using namespace qcom_audio_nullsink;

/* ------------------------------------------------------------------ */
/* Log strings                                                        */
/* ------------------------------------------------------------------ */

const char kLogPrefix[] = "Y35A-AUDIO: ";

const char kLogGateClosed[] =
    "start gate closed: boot-arg y35a_audio_nullsink absent or 0, no "
    "registration, allocation or log";
const char kLogStartFailed[] =
    "start failed: resource or dictionary setup error, no registration";
const char kLogStartOk[] =
    "start ok: class KimitkAudioNullSinkDevice conforms to IOAudio2Device, "
    "registered";
const char kLogUnverifiedRegistration[] =
    "UNVERIFIED registration: IOClass KimitkAudioNullSinkDevice and "
    "IOMatchCategory IOAudio2Device need the 0011 personality; no "
    "IOAudio2Family binary on 16G102 to prove the match";
const char kLogUnverifiedEngineRunning[] =
    "UNVERIFIED Engine Running: status page +0x28 and beyond are untouched; "
    "running state is is running (P3, set by selectors 0 and 1) and the pump "
    "advances the status page";
const char kLogUnverifiedNotifications[] =
    "UNVERIFIED 4CC notifications: goin prop cval conf go to the "
    "registerNotificationPort port through "
    "mach_msg_send_from_kernel_with_options (msgh_id=4CC); "
    "halt has no trigger on 16G102";
const char kLogUnverifiedSelectors[] =
    "UNVERIFIED selectors: 0 and 1 pass to deviceStart and deviceEnd; 8 "
    "answered like 2 (semantics UNVERIFIED); 9 11 12 refused with a reason";
const char kLogUnverifiedTransport[] =
    "UNVERIFIED transport type: 'null' (0x6e756c6c) enters 16G102 "
    "VirtualAudio NullDevice; post-open route unverified";
const char kLogUnverifiedAsbd[] =
    "UNVERIFIED ASBD wire layout: 40 bytes copied field by field in "
    "QcomAudioNullSinkV3 Asbd order; the HAL field offsets are not pinned";
const char kLogUnverifiedNoPump[] =
    "UNVERIFIED pump: timer period (10 ms) and start/stop sequence are not "
    "proven on 16G102; deviceTick is driven by the kernel timer from "
    "deviceStart or SetStreamActive, never start()";
const char kLogClientOpen[] =
    "newUserClient ok type 0, 1 client open";
const char kLogClientRefused[] =
    "newUserClient refused: device not started or wrong type";
const char kLogNotePort[] =
    "registerNotificationPort accepted, port saved, 4CC goin prop cval conf "
    "armed through mach_msg_send_from_kernel_with_options";
const char kLogMapRefused[] =
    "clientMemoryForType refused: not started, wrong stream or unsupported "
    "type";
const char kLogMapStream[] =
    "clientMemoryForType stream ring mapped, options from the stream "
    "dictionary buffer mapping options";
/* P1-P4 runtime lines (all budgeted; budgetAllow() counts logs_written). */
const char kLogBudgetRaised[] =
    "selector and memory log budget raised to 32 lines, selector "
    "statistics log budget raised to 64 lines";
const char kLogPumpStartFailed[] =
    "pump start failed: work loop or timer could not be installed";
const char kLogPumpStopped[] =
    "pump stopped: timer cancelled and removed from its work loop";
const char kLogPumpStat[] = "pump ticks=";
const char kLogPumpRearmRetry[] =
    "pump timer re-arm returned an error, retried once";
const char kLogRunningTrue[] = "is running=true";
const char kLogRunningFalse[] = "is running=false";
/* P3 4CC note lines. The format specifiers stay in the IOLog format
 * string (never inside a string passed through %s): kern_IOLog takes
 * 32-bit varargs, so every value is cast to unsigned and the line is
 * emitted as a few IOLog calls. */
const char kLogNoteSentPre[] = "4CC ";
const char kLogNoteSentPost[] =
    " sent via mach_msg_send_from_kernel_with_options\n";
const char kLogSelExt[] =
    "selector 8 ok: N=1 struct control/value -> actual value";
const char kLogSel9[] =
    "selector 9 refused with kErrSelector: UNVERIFIED, no handler on 16G102";
const char kLogSel11[] =
    "selector 11 refused with kErrSelector: UNVERIFIED, no handler on 16G102";
const char kLogSel12[] =
    "selector 12 refused with kErrSelector: UNVERIFIED, no handler on 16G102";

/* ------------------------------------------------------------------ */
/* Log budget: kLogLinesPerPhase lines per event kind per boot, for    */
/* the event kinds that can repeat (start attempts, selectors, memory  */
/* mappings, client opens). The start-time UNVERIFIED block is logged  */
/* once per boot. P1: after the start succeeded the selector notes and */
/* the memory mappings may use kLogLinesSelectorBudget lines.          */
/* ------------------------------------------------------------------ */

struct LogBudget {
  uint32_t lines;
  uint32_t cap;
};

enum LogKind {
  kLogStart = 0,
  kLogSelectorNote = 1,
  kLogSelectorFail = 2,
  kLogClient = 3,
  kLogMemory = 4,
  kLogHandshake = 5,
  kLogSelectorStat = 6,
  kLogRuntime = 7,
  kLogNote = 8,
  kLogKindCount = 9
};

LogBudget g_budgets[kLogKindCount];
bool g_unverifiedLogged = false;
/* V3: the pump statistics line is printed once per boot. */
bool g_pumpStatLogged = false;
/* Set by the first start(): the log budgets are BSS (all zero) until a
 * start() initialises them, and the kernel build never calls
 * resetLogBudgetsForTest(). */
bool g_budgetsReady = false;

void resetBudgets() {
  for (uint32_t i = 0u; i < static_cast<uint32_t>(kLogKindCount); ++i) {
    g_budgets[i].lines = 0u;
    g_budgets[i].cap = kLogLinesPerPhase;
  }
  g_pumpStatLogged = false;
  g_budgetsReady = true;
}

/* Cold-boot bootstrap: g_budgets is BSS (all zero) until the first
 * budget call. The kernel build never calls resetLogBudgetsForTest(), so
 * without this kLogStart has cap 0 and "start ok" never prints (v139
 * live-40 regression). Both budgetAllow() and budgetRaise() call this so
 * a raise that runs before the first allow() is not wiped out. */
void ensureBudgetsReady() {
  if (!g_budgetsReady) {
    resetBudgets();
  }
}

#ifndef Y35A_AUDIO_SEL28_DIAG
#define Y35A_AUDIO_SEL28_DIAG 0
#endif

#if Y35A_AUDIO_SEL28_DIAG
/* sel28diag: three fixed probe sites, each capped at kSel28DiagLinesPerSite
 * IOLog lines per boot. The counters are separate from g_budgets, so
 * enabling the probe never changes the existing budget accounting. The
 * atomic fetch-add keeps the cap exact under concurrent calls. */
enum Sel28DiagSite {
  kSel28DiagEmitNote = 0,
  kSel28DiagDispatch = 1,
  kSel28DiagControl = 2,
  kSel28DiagSiteCount = 3
};
const uint32_t kSel28DiagLinesPerSite = 16u;
uint32_t g_sel28DiagLines[kSel28DiagSiteCount];

bool sel28DiagAllow(Sel28DiagSite site) {
  return __sync_fetch_and_add(&g_sel28DiagLines[site], 1u) <
         kSel28DiagLinesPerSite;
}
#endif

bool budgetAllow(LogKind kind) {
  ensureBudgetsReady();
  if (g_budgets[kind].lines >= g_budgets[kind].cap) {
    native_qcom_audio_stats.logs_suppressed++;
    return false;
  }
  g_budgets[kind].lines++;
  native_qcom_audio_stats.logs_written++;
  return true;
}

#ifndef Y35A_AUDIO_SEL01_6_DIAG
#define Y35A_AUDIO_SEL01_6_DIAG 0
#endif
#if Y35A_AUDIO_SEL01_6_DIAG
/* R1: the sel=0 (deviceStart) and sel=1 (deviceEnd) log lines and the
 * sel=6 active line use this own per-boot counter, not g_budgets, so a
 * budget exhaustion cannot hide them. The cap is finite, so the lines
 * cannot flood the log. */
const uint32_t kLifecycleLinesPerBoot = 128u;
uint32_t g_lifecycleLines = 0u;
bool lifecycleLineAllow() {
  return __sync_fetch_and_add(&g_lifecycleLines, 1u) <
         kLifecycleLinesPerBoot;
}
#endif

bool selectorLogAllow(uint32_t selector, LogKind kind) {
#if Y35A_AUDIO_SEL01_6_DIAG
  if (selector == qcom_audio_nullsink::kSelectorStart ||
      selector == qcom_audio_nullsink::kSelectorEnd) {
    return lifecycleLineAllow();
  }
#else
  (void)selector;
#endif
  return budgetAllow(kind);
}

/* P1: raise a budget; it never shrinks. Returns true when it grew. */
bool budgetRaise(LogKind kind, uint32_t cap) {
  ensureBudgetsReady();
  if (g_budgets[kind].cap >= cap) {
    return false;
  }
  g_budgets[kind].cap = cap;
  return true;
}

/* Emit one start-time line once per boot. */
void logOnce(const char *text) {
  if (g_unverifiedLogged) {
    native_qcom_audio_stats.logs_suppressed++;
    return;
  }
  native_qcom_audio_stats.logs_written++;
  IOLog("%s%s\n", kLogPrefix, text);
}

/* v3 configLog() writes each line as several fragments (label, "=",
 * value, "\n"). Collect them on the stack and emit one IOLog per line. */
struct ConfigLogLine {
  char buf[160];
  uint32_t len;
};

void configLogWrite(void *ctx, const char *text) {
  ConfigLogLine *line = static_cast<ConfigLogLine *>(ctx);
  if (line == nullptr || text == nullptr) {
    return;
  }
  for (uint32_t i = 0u; text[i] != '\0'; ++i) {
    const char c = text[i];
    if (c == '\n') {
      line->buf[line->len] = '\0';
      IOLog("%s%s\n", kLogPrefix, line->buf);
      native_qcom_audio_stats.logs_written++;
      line->len = 0u;
    } else if (line->len + 1u < sizeof(line->buf)) {
      line->buf[line->len++] = c;
    }
  }
}

/* ------------------------------------------------------------------ */
/* Status -> IOReturn                                                 */
/* ------------------------------------------------------------------ */

IOReturn statusToReturn(Status st) {
  switch (st) {
    case kOk:
      return kIOReturnSuccess;
    case kErrNull:
    case kErrState:
      return kIOReturnNotReady;
    case kErrControlId:
    case kErrStream:
      return kIOReturnNotFound;
    case kErrValue:
    case kErrArgLength:
    case kErrArg:
      return kIOReturnBadArgument;
    case kErrSampleRate:
    case kErrFormat:
    case kErrSelector:
    case kErrMapType:
      return kIOReturnUnsupported;
    case kErrGate:
      return kIOReturnNotPermitted;
    default:
      return kIOReturnError;
  }
}

/* ------------------------------------------------------------------ */
/* v3 Dict -> OSObject. Node-backed views only: dictArrayItems and    */
/* dictMembers keep the node; dictArray / dictDict lose it.           */
/* ------------------------------------------------------------------ */

const Kv *memberAt(const Dict *view, uint32_t i) {
  if (view->node != nullptr) {
    const Kv *pool = (view->base != nullptr) ? view->base : view->items;
    return &pool[view->node->items[i]];
  }
  return &view->items[i];
}

OSObject *valueToObject(const Dict *view, const Kv *kv, unsigned int depth);

OSArray *arrayToObject(const Dict *view, unsigned int depth) {
  OSArray *arr = OSArray::withCapacity(view->count == 0u ? 1u : view->count);
  if (arr == nullptr) {
    return nullptr;
  }
  for (uint32_t i = 0u; i < view->count; ++i) {
    OSObject *child = valueToObject(view, memberAt(view, i), depth + 1u);
    if (child == nullptr) {
      arr->release();
      return nullptr;
    }
    arr->setObject(child);
    child->release();
  }
  return arr;
}

OSDictionary *dictToObject(const Dict *view, unsigned int depth) {
  OSDictionary *dict =
      OSDictionary::withCapacity(view->count == 0u ? 1u : view->count);
  if (dict == nullptr) {
    return nullptr;
  }
  for (uint32_t i = 0u; i < view->count; ++i) {
    const Kv *m = memberAt(view, i);
    if (m->key == nullptr) {
      dict->release();
      return nullptr;
    }
    OSObject *child = valueToObject(view, m, depth + 1u);
    if (child == nullptr) {
      dict->release();
      return nullptr;
    }
    const bool set = dict->setObject(m->key, child);
    child->release();
    if (!set) {
      dict->release();
      return nullptr;
    }
  }
  return dict;
}

/* XNU 4903 OSString only provides withCString(const char *), not
 * withCStringLen. Use the pointer directly when already NUL-terminated at
 * len; otherwise copy into a bounded stack buffer. */
OSString *makeOSString(const char *text, uint32_t len) {
  if (text == nullptr) {
    return nullptr;
  }
  if (text[len] == '\0') {
    return OSString::withCString(text);
  }
  char buf[256];
  if (len >= sizeof(buf)) {
    return nullptr;
  }
  for (uint32_t i = 0u; i < len; ++i) {
    buf[i] = text[i];
  }
  buf[len] = '\0';
  return OSString::withCString(buf);
}

OSObject *valueToObject(const Dict *view, const Kv *kv, unsigned int depth) {
  /* The v3 dictionary is three levels deep (device, stream, format). */
  if (depth > 6u) {
    return nullptr;
  }
  switch (kv->kind) {
    case kValueString:
      if (kv->text == nullptr) {
        return nullptr;
      }
      return makeOSString(kv->text, kv->text_len);
    case kValueSint32:
      return OSNumber::withNumber(kv->num_lo, 32u);
    case kValueUint64:
      return OSNumber::withNumber(
          (static_cast<unsigned long long>(kv->num_hi) << 32) | kv->num_lo,
          64u);
    case kValueBool:
      return (kv->num_lo != 0u) ? kOSBooleanTrue : kOSBooleanFalse;
    case kValueArray:
    case kValueDict: {
      Dict child;
      child.base = (view->base != nullptr) ? view->base : view->items;
      child.items = nullptr;
      child.node = kv;
      child.count = kv->count;
      if (kv->kind == kValueArray) {
        return arrayToObject(&child, depth);
      }
      return dictToObject(&child, depth);
    }
    default:
      return nullptr;
  }
}

/* Copy the member named `key` (an Array or a Dict) into an OSObject. */
OSObject *copyMember(const Dict *root, const char *key) {
  const Kv *k = dictFind(root, key);
  if (k == nullptr) {
    return nullptr;
  }
  return valueToObject(root, k, 0u);
}

/* externalMethod never reads beyond four scalars: the largest fixed
 * shape in the v3 selector table is three inputs (selector 7). */
enum : uint32_t { kScalarMax = 4u };

}  // namespace

int gateOpenFromBootArg(const BootArgOps *ops) {
  if (ops == nullptr) {
    return 0;
  }
  if (ops->override_value != nullptr) {
    return qcomAudioNullSinkBootArgParse(ops);
  }
  if (ops->parse == nullptr) {
    return 0;
  }
  uint32_t value = 0u;
  const int present =
      ops->parse(kBootArg, &value, static_cast<int>(sizeof(value)));
  struct y35a_gate_state state;
  if (ops->boot_args != nullptr &&
      y35a_gate_parse(ops->boot_args(), Y35A_CMDLINE_FIELD_SIZE, &state) != 0) {
    return 0;
  }
  if (present != 0) {
    return value != 0u ? 1 : 0;
  }
  if (ops->boot_args == nullptr) {
    return 0;
  }
  return y35a_gate_enabled(&state, Y35A_GATE_AUDIO_NULLSINK) ? 1 : 0;
}

void resetLogBudgetsForTest() {
  resetBudgets();
  g_unverifiedLogged = false;
}

void resetPumpStateForTest() {
  g_pumpStatLogged = false;
  native_qcom_audio_stats = DriverStats();
}

/* Opt-in PM8916 built-in codec / microphone read-only probe.
 *
 * Runs ONLY when the separate boot-arg y35a_audio_pm8916_mic_codec is
 * present and non-zero. With the key absent (every existing boot) the
 * function returns before the probe gate is consulted, so the existing
 * start() path is unchanged: same boot-arg calls, same log lines, same
 * counters. There is no SPMI or MMIO bus in this null-sink shell, so the
 * probe is called with a gate-only ops struct (no read callbacks) and
 * reports not-ready; it never fabricates a register value and never
 * writes anything. The codec probe belongs to the real microphone driver
 * path; this hook only records that the opt-in switch exists and is
 * closed by default. */
void runPm8916MicCodecProbeOnce(const BootArgOps *boot_ops) {
  static bool g_probeLogged = false;
  y35a_pm8916_mic_codec_ops probe_ops;
  y35a_pm8916_mic_codec_report_t report;
  y35a_pm8916_mic_verdict_t verdict;

  if (g_probeLogged || boot_ops == nullptr || boot_ops->parse == nullptr) {
    return;
  }
  if (y35a_pm8916_mic_codec_gate_open(boot_ops->parse,
                                      Y35A_PM8916_MIC_BOOT_ARG) == 0) {
    return;
  }
  g_probeLogged = true;
  probe_ops.spmi_read = nullptr;
  probe_ops.mmio_read = nullptr;
  probe_ops.ctx = nullptr;
  probe_ops.gate_open = 1;
  verdict = y35a_pm8916_mic_codec_run(&probe_ops, &report);
  IOLog("%sPM8916 mic codec probe: opt-in=1 verdict=%s spmi_read=0 mmio_read=0 "
        "write_permitted=%d\n",
        kLogPrefix, y35a_pm8916_mic_verdict_reason(verdict),
        y35a_pm8916_mic_codec_write_permitted());
}

}  // namespace qcom_audio_nullsink_driver

OSDefineMetaClassAndStructors(IOAudio2Device, IOService)
OSDefineMetaClassAndStructors(IOAudio2DeviceUserClient, IOUserClient)

#pragma push_macro("super")
#undef super
#define super IOAudio2Device
OSDefineMetaClassAndStructors(KimitkAudioNullSinkDevice, IOAudio2Device)

bool KimitkAudioNullSinkDevice::init(OSDictionary *dictionary) {
  _speaker = y35a_tfa_pri_reset();
  _lock = nullptr;
  _pumpLock = nullptr;
  _device = nullptr;
  _ring = nullptr;
  _ringFrames = 0u;
  _ringMem = nullptr;
  _inputRing = nullptr;
  _inputRingFrames = 0u;
  _inputRingMem = nullptr;
  _statusMem = nullptr;
  _started = false;
  _clients = 0u;
  _pumpLoop = nullptr;
  _pumpTimer = nullptr;
  _pumpStartAbs = 0u;
  _pumpWanted = false;
  _pumpArmed = false;
  _pumpTicks = 0u;
  _pumpStatLogged = false;
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  _pcmBridge = nullptr;
#endif
  return super::init(dictionary);
}

#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
/* v144 PCM bridge hooks. Static so the sink only ever holds plain
 * function pointers; ctx is the bridge owned by this shell. */
void pcmWireAdvance(void *ctx, const uint8_t *out_ring, uint32_t out_ring_frames,
                    uint32_t out_pos, uint32_t frames, uint8_t *in_ring,
                    uint32_t in_ring_frames, uint32_t in_pos,
                    uint32_t capture_active) {
  y35a_pcm_wire_advance(static_cast<y35a_pcm_bridge_t *>(ctx), out_ring,
                        out_ring_frames, out_pos, frames, in_ring,
                        in_ring_frames, in_pos, capture_active);
}

void pcmWireVolume(void *ctx, uint32_t level, uint32_t muted,
                   uint32_t data_muted) {
  y35a_pcm_wire_volume_sync(static_cast<y35a_pcm_bridge_t *>(ctx), level,
                            muted, data_muted);
}

/* v144 PCM bridge: one IOMalloc block holding the bridge and its two SPSC
 * rings (playback 65536 B, capture 32768 B). The rings are borrowed by
 * the bridge and zeroed once here; nothing is reallocated afterwards.
 * The hooks are installed on the sink only when both rings initialised. */
bool KimitkAudioNullSinkDevice::wirePcmBridge() {
  using namespace qcom_audio_nullsink;
  const size_t total = sizeof(y35a_pcm_bridge_t) + kRingBytes +
                       kInputRingBytes;
  uint8_t *block = static_cast<uint8_t *>(IOMalloc(total));
  uint8_t *out_ring;
  uint8_t *in_ring;
  if (block == nullptr) {
    return false;
  }
  for (size_t i = 0u; i < total; ++i) {
    block[i] = 0u;
  }
  _pcmBridge = reinterpret_cast<y35a_pcm_bridge_t *>(block);
  out_ring = block + sizeof(y35a_pcm_bridge_t);
  in_ring = out_ring + kRingBytes;
  if (y35a_pcm_bridge_init(_pcmBridge, out_ring, kIoBufferFrameSize,
                           kBytesPerFrame, 1) != Y35A_PCM_BRIDGE_OK ||
      y35a_pcm_bridge_init(_pcmBridge, in_ring, kIoBufferFrameSize,
                           kInputBytesPerFrame, 0) != Y35A_PCM_BRIDGE_OK) {
    IOFree(_pcmBridge, total);
    _pcmBridge = nullptr;
    return false;
  }
  y35a_pcm_volume_init(&_pcmBridge->volume);
  if (_device != nullptr) {
    Sink *s = &_device->sink;
    s->pcm_wire_advance = &pcmWireAdvance;
    s->pcm_wire_volume = &pcmWireVolume;
    s->pcm_wire_ctx = _pcmBridge;
    s->pcm_in_ring = _inputRing;
    s->pcm_in_ring_frames = _inputRingFrames;
    s->pcm_in_active = _device->input_stream_active;
  }
  return true;
}

void KimitkAudioNullSinkDevice::freePcmBridge() {
  using namespace qcom_audio_nullsink;
  if (_device != nullptr) {
    Sink *s = &_device->sink;
    s->pcm_wire_advance = nullptr;
    s->pcm_wire_volume = nullptr;
    s->pcm_wire_ctx = nullptr;
    s->pcm_in_ring = nullptr;
    s->pcm_in_ring_frames = 0u;
    s->pcm_in_active = 0u;
  }
  if (_pcmBridge != nullptr) {
    IOFree(_pcmBridge, sizeof(y35a_pcm_bridge_t) + kRingBytes +
                           kInputRingBytes);
    _pcmBridge = nullptr;
  }
}
#endif

void KimitkAudioNullSinkDevice::prepareSpeaker() {
  _speaker = y35a_tfa_pri_reset();
#if Y35A_TFA9897_PRI_ENABLED
  uint32_t requested = 0u;
  if (!PE_parse_boot_argn("y35a_tfa_pri", &requested, sizeof(requested)) || requested != 1u ||
      !y35a_tfa_pri_requested(PE_boot_args(), Y35A_CMDLINE_FIELD_SIZE)) return;
  y35a_tfa_pri_config config = y35a_tfa_pri_defaults();
  config.enabled = 1u;
  _speaker.code = Y35A_PRI_NO_CAPTURE;
  _speaker.code = native_qup6_tfa9897_pri_prepare(&config, &_speaker);
  // No HAL selector or bitmap bit can unmute this independent speaker gate.
  _speaker.muted = 1u; _speaker.amp_enabled = 0u;
  _speaker.test_tone_permitted = 0u; _speaker.clocks.program_permitted = 0u;
  IOLog("Y35A-AUDIO-PRI: route=primary rc=%d rev=%04x muted=1 amp=0 clock_writes=0\n",
        _speaker.code, static_cast<unsigned>(_speaker.probe.revision));
#endif
}

/* P2: the pump timer callback. Static, with C linkage semantics: it is
 * handed to IOTimerEventSource as a plain function pointer (the
 * NativeDisplay onVsyncTimer pattern), so it must not be a member. */
void KimitkAudioNullSinkDevice::onPumpTimer(OSObject *owner,
                                            IOTimerEventSource *sender) {
  (void)sender;
  KimitkAudioNullSinkDevice *self =
      OSDynamicCast(KimitkAudioNullSinkDevice, owner);
  if (self != nullptr) {
    self->pumpTick();
  }
}

/* P2: one pump tick. deviceTick(device, 0, now) advances the sink by one
 * pump period and publishes the status page through the seqlock; the
 * HAL-owned position counters are untouched. The timer is re-armed for
 * the next period. No allocation. */
void KimitkAudioNullSinkDevice::pumpTick() {
  using namespace qcom_audio_nullsink;
  using namespace qcom_audio_nullsink_driver;
  bool run = false;
  uint64_t sampleTime = 0u;
  lockState();
  run = startedLocked() && _pumpWanted;
  if (run) {
    if (deviceTick(_device, 0u, mach_absolute_time()) == kOk) {
      _pumpTicks++;
      native_qcom_audio_stats.pump_ticks++;
    }
    StatusRead sr;
    if (deviceStatusRead(_device, &sr) == kOk) {
      sampleTime = sr.sample_time;
    }
  }
  const uint32_t periodUs =
      (_device != nullptr && _device->config.pump_period_us != 0u)
          ? _device->config.pump_period_us
          : kPumpPeriodUs;
  unlockState();
  if (_pumpTimer != nullptr && run) {
    if (_pumpTimer->setTimeoutUS(periodUs) != kIOReturnSuccess) {
      if (budgetAllow(kLogRuntime)) {
        IOLog("%s%s\n", kLogPrefix, kLogPumpRearmRetry);
      }
      (void)_pumpTimer->setTimeoutUS(periodUs);
    }
  }
  /* V3 judge: one statistics line, 5 s after the pump started. */
  if (run && !_pumpStatLogged && !g_pumpStatLogged) {
    const uint64_t now = mach_absolute_time();
    const uint64_t elapsed = (now > _pumpStartAbs) ? (now - _pumpStartAbs) : 0u;
    uint64_t ns = 0u;
    absolutetime_to_nanoseconds(elapsed, &ns);
    if (ns >= kPumpStatDelayNs) {
      _pumpStatLogged = true;
      g_pumpStatLogged = true;
      if (budgetAllow(kLogRuntime)) {
        IOLog("%s%s%u", kLogPrefix, kLogPumpStat,
              static_cast<unsigned>(_pumpTicks));
        IOLog(" sample_time=%llu\n",
              static_cast<unsigned long long>(sampleTime));
      }
    }
  }
}

bool KimitkAudioNullSinkDevice::startPump() {
  using namespace qcom_audio_nullsink_driver;
  if (_pumpLock != nullptr) {
    IOLockLock(_pumpLock);
  }
  lockState();
  const bool canStart = startedLocked();
  const uint32_t periodUs =
      (_device != nullptr && _device->config.pump_period_us != 0u)
          ? _device->config.pump_period_us
          : kPumpPeriodUs;
  if (!canStart) {
    unlockState();
    if (_pumpLock != nullptr) {
      IOLockUnlock(_pumpLock);
    }
    return false;
  }
  if (_pumpArmed) {
    _pumpWanted = true;
    unlockState();
    if (_pumpLock != nullptr) {
      IOLockUnlock(_pumpLock);
    }
    return true;
  }
  _pumpWanted = true;
  unlockState();

  _pumpLoop = IOWorkLoop::workLoop();
  if (_pumpLoop == nullptr) {
    lockState();
    _pumpWanted = false;
    unlockState();
    native_qcom_audio_stats.pump_start_failures++;
    if (budgetAllow(kLogRuntime)) {
      IOLog("%s%s\n", kLogPrefix, kLogPumpStartFailed);
    }
    if (_pumpLock != nullptr) {
      IOLockUnlock(_pumpLock);
    }
    return false;
  }
  _pumpTimer = IOTimerEventSource::timerEventSource(
      this, &KimitkAudioNullSinkDevice::onPumpTimer);
  if (_pumpTimer == nullptr || _pumpLoop->addEventSource(_pumpTimer) !=
                                   kIOReturnSuccess) {
    if (_pumpTimer != nullptr) {
      _pumpTimer->release();
      _pumpTimer = nullptr;
    }
    _pumpLoop->release();
    _pumpLoop = nullptr;
    lockState();
    _pumpWanted = false;
    unlockState();
    native_qcom_audio_stats.pump_start_failures++;
    if (budgetAllow(kLogRuntime)) {
      IOLog("%s%s\n", kLogPrefix, kLogPumpStartFailed);
    }
    if (_pumpLock != nullptr) {
      IOLockUnlock(_pumpLock);
    }
    return false;
  }
  _pumpStartAbs = mach_absolute_time();
  _pumpArmed = true;
  _pumpTicks = 0u;
  _pumpStatLogged = false;
  native_qcom_audio_stats.pump_started++;
  if (_pumpTimer->setTimeoutUS(periodUs) != kIOReturnSuccess) {
    if (budgetAllow(kLogRuntime)) {
      IOLog("%s%s\n", kLogPrefix, kLogPumpRearmRetry);
    }
    (void)_pumpTimer->setTimeoutUS(periodUs);
  }
  if (_pumpLock != nullptr) {
    IOLockUnlock(_pumpLock);
  }
  return true;
}

void KimitkAudioNullSinkDevice::stopPump() {
  using namespace qcom_audio_nullsink_driver;
  if (_pumpLock != nullptr) {
    IOLockLock(_pumpLock);
  }
  lockState();
  _pumpWanted = false;
  unlockState();
  if (_pumpTimer != nullptr) {
    _pumpTimer->cancelTimeout();
    _pumpTimer->disable();
    if (_pumpLoop != nullptr) {
      _pumpLoop->removeEventSource(_pumpTimer);
    }
    _pumpTimer->release();
    _pumpTimer = nullptr;
  }
  if (_pumpLoop != nullptr) {
    _pumpLoop->release();
    _pumpLoop = nullptr;
  }
  if (_pumpArmed) {
    native_qcom_audio_stats.pump_stopped++;
    _pumpArmed = false;
    _pumpStartAbs = 0u;
    if (budgetAllow(kLogRuntime)) {
      IOLog("%s%s\n", kLogPrefix, kLogPumpStopped);
    }
  }
  if (_pumpLock != nullptr) {
    IOLockUnlock(_pumpLock);
  }
}

/* P3: IORegistry "is running". Called with the state lock held. */
void KimitkAudioNullSinkDevice::setRunningLocked(bool running) {
  using namespace qcom_audio_nullsink_driver;
  (void)setProperty("is running", running);
  if (running) {
    native_qcom_audio_stats.running_true++;
    native_qcom_audio_stats.is_running = 1u;
    if (budgetAllow(kLogRuntime)) {
      IOLog("%s%s\n", kLogPrefix, kLogRunningTrue);
    }
  } else {
    native_qcom_audio_stats.running_false++;
    native_qcom_audio_stats.is_running = 0u;
    if (budgetAllow(kLogRuntime)) {
      IOLog("%s%s\n", kLogPrefix, kLogRunningFalse);
    }
  }
}

void KimitkAudioNullSinkDevice::releaseResources() {
  /* The timer must be gone before the device state it reads is freed. */
  stopPump();
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  freePcmBridge();
#endif
  /* Free _device before _statusMem so _device->status_mapped never dangles. */
  if (_device != nullptr) {
    _device->status_mapped = &_device->status;
    IOFree(_device, sizeof(qcom_audio_nullsink::Device));
    _device = nullptr;
  }
  if (_statusMem != nullptr) {
    _statusMem->release();
    _statusMem = nullptr;
  }
  if (_inputRingMem != nullptr) {
    _inputRingMem->release();
    _inputRingMem = nullptr;
  }
  if (_ringMem != nullptr) {
    _ringMem->release();
    _ringMem = nullptr;
  }
  if (_lock != nullptr) {
    IOLockFree(_lock);
    _lock = nullptr;
  }
  if (_pumpLock != nullptr) {
    IOLockFree(_pumpLock);
    _pumpLock = nullptr;
  }
  _ring = nullptr;
  _ringFrames = 0u;
  _inputRing = nullptr;
  _inputRingFrames = 0u;
  _started = false;
}

void KimitkAudioNullSinkDevice::free() {
  releaseResources();
  super::free();
}

bool KimitkAudioNullSinkDevice::failStart(IOService *provider) {
  using namespace qcom_audio_nullsink_driver;
  native_qcom_audio_stats.start_failures++;
  releaseResources();
  super::stop(provider);
  if (budgetAllow(kLogStart)) {
    IOLog("%s%s\n", kLogPrefix, kLogStartFailed);
  }
  return false;
}

bool KimitkAudioNullSinkDevice::start(IOService *provider) {
  using namespace qcom_audio_nullsink;
  using namespace qcom_audio_nullsink_driver;

  native_qcom_audio_stats.start_calls++;

  /* Gate first: a closed gate leaves no allocation, no registration, no
   * super::start() and one budgeted log line. */
  BootArgOps ops;
  ops.parse = &PE_parse_boot_argn;
  ops.override_value = nullptr;
  ops.boot_args = &PE_boot_args;
  if (gateOpenFromBootArg(&ops) == 0) {
    native_qcom_audio_stats.gate_closed++;
    if (budgetAllow(kLogStart)) {
      IOLog("%s%s\n", kLogPrefix, kLogGateClosed);
    }
    return false;
  }
  runPm8916MicCodecProbeOnce(&ops);

  if (!super::start(provider)) {
    native_qcom_audio_stats.start_failures++;
    return false;
  }

  prepareSpeaker();

  _lock = IOLockAlloc();
  _pumpLock = IOLockAlloc();
  if (_lock == nullptr || _pumpLock == nullptr) {
    return failStart(provider);
  }

  /* PCM ring: one kernel/user shared buffer, kRingBytes rounded up to the
   * page size by IOKit. Never reallocated. */
  _ringMem = IOBufferMemoryDescriptor::withOptions(
      kIODirectionInOut | kIOMemoryKernelUserShared, kRingBytes, page_size);
  if (_ringMem == nullptr) {
    return failStart(provider);
  }
  _ring = static_cast<uint8_t *>(_ringMem->getBytesNoCopy());
  if (_ring == nullptr || _ringMem->getLength() < kRingBytes) {
    return failStart(provider);
  }
  _ringFrames = kIoBufferFrameSize;

  /* Input PCM ring: zero-filled 1ch 48 kHz 16-bit silence buffer. Never
   * populated with fabricated hardware ADC samples. */
  _inputRingMem = IOBufferMemoryDescriptor::withOptions(
      kIODirectionInOut | kIOMemoryKernelUserShared, kInputRingBytes,
      page_size);
  if (_inputRingMem == nullptr) {
    return failStart(provider);
  }
  _inputRing = static_cast<uint8_t *>(_inputRingMem->getBytesNoCopy());
  if (_inputRing == nullptr || _inputRingMem->getLength() < kInputRingBytes) {
    return failStart(provider);
  }
  for (uint32_t i = 0u; i < kInputRingBytes; ++i) {
    _inputRing[i] = 0u;
  }
  _inputRingFrames = kIoBufferFrameSize;

  _device =
      static_cast<qcom_audio_nullsink::Device *>(IOMalloc(sizeof(Device)));
  if (_device == nullptr) {
    return failStart(provider);
  }
  Config cfg;
  if (configDefaults(&cfg) != kOk) {
    return failStart(provider);
  }
  cfg.pump_period_us = kPumpPeriodUs;
  if (configValidate(&cfg) != kOk) {
    return failStart(provider);
  }
  if (qcomAudioNullSinkInit(_device, _ring, _ringFrames, kStatusV2Bytes, 1,
                            &cfg) != kOk) {
    return failStart(provider);
  }
  if (deviceSetInputRing(_device, _inputRing, _inputRingFrames) != kOk) {
    return failStart(provider);
  }
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  /* v144 PCM bridge: default OFF gate is compile time; when it is on the
   * bridge is allocated once here and its hooks are installed on the sink. */
  if (!wirePcmBridge()) {
    return failStart(provider);
  }
#endif
  if (qcomAudioNullSinkDescribe(_device) != kOk) {
    return failStart(provider);
  }

  /* Self check of the dictionary this shell is about to publish. */
  Dict root;
  Format expect;
  if (qcomAudioNullSinkDeviceDict(_device, &root) != kOk ||
      formatDefault(&expect) != kOk ||
      deviceDictValidate(&root, &_device->config, &expect) != kOk) {
    return failStart(provider);
  }

  /* Status page descriptor: allocate a dedicated kernel/user shared page via
   * IOBufferMemoryDescriptor (never IOMemoryDescriptor::withAddress over
   * IOMalloc's kernel_object, which XNU refuses to export as a named entry)
   * and point _device->status_mapped at it before describe/startPump. */
  _statusMem = IOBufferMemoryDescriptor::withOptions(
      kIODirectionInOut | kIOMemoryKernelUserShared, page_size, page_size);
  if (_statusMem == nullptr) {
    return failStart(provider);
  }
  uint8_t *statusBuf = static_cast<uint8_t *>(_statusMem->getBytesNoCopy());
  if (statusBuf == nullptr || _statusMem->getLength() < sizeof(StatusPage)) {
    return failStart(provider);
  }
  for (uint32_t i = 0u; i < sizeof(StatusPage); ++i) {
    statusBuf[i] = 0u;
  }
  for (uint32_t i = 0u; i < kStatusV2Bytes; ++i) {
    statusBuf[i] = _device->status.wire[i];
  }
  _device->status_mapped = reinterpret_cast<StatusPage *>(statusBuf);
  const uint8_t *page = nullptr;
  uint32_t pageBytes = 0u;
  if (qcomAudioNullSinkStatusPage(_device, &page, &pageBytes) != kOk ||
      page != statusBuf || pageBytes != kStatusV2Bytes) {
    return failStart(provider);
  }

  if (!publishProperties()) {
    return failStart(provider);
  }

  _started = true;
  registerService();
  native_qcom_audio_stats.registered++;

  /* P1: the start succeeded, so the HAL may open a client and call the
   * selectors: the selector statistics / failure lines, the client open /
   * refused / notification port lines, the 4CC note lines, the memory
   * mappings and the pump / running lines get the larger budget. The
   * budget only grows. */
  bool raised = budgetRaise(kLogSelectorStat, kLogLinesSelectorStatBudget);
  raised = budgetRaise(kLogSelectorNote, kLogLinesSelectorBudget) || raised;
  raised = budgetRaise(kLogSelectorFail, kLogLinesSelectorBudget) || raised;
  raised = budgetRaise(kLogNote, kLogLinesSelectorBudget) || raised;
  raised = budgetRaise(kLogClient, kLogLinesSelectorBudget) || raised;
  raised = budgetRaise(kLogMemory, kLogLinesSelectorBudget) || raised;
  raised = budgetRaise(kLogRuntime, kLogLinesSelectorBudget) || raised;
  raised = budgetRaise(kLogHandshake, kLogHandshakeLines) || raised;
  if (raised) {
    if (budgetAllow(kLogRuntime)) {
      IOLog("%s%s\n", kLogPrefix, kLogBudgetRaised);
    }
  }

  /* P2: do NOT start the pump timer in start(). Arming an IOWorkLoop timer
   * before ml_processor_register / IOCPUInterruptController hung v139 live-40.
   * The pump starts lazily only when userspace calls deviceStart (selector 0)
   * or SetStreamActive (selector 6, active != 0). */

  if (budgetAllow(kLogStart)) {
    IOLog("%s%s\n", kLogPrefix, kLogStartOk);
  }
  logOnce(kLogUnverifiedRegistration);
  logOnce(kLogUnverifiedEngineRunning);
  logOnce(kLogUnverifiedNotifications);
  logOnce(kLogUnverifiedSelectors);
  logOnce(kLogUnverifiedTransport);
  logOnce(kLogUnverifiedAsbd);
  logOnce(kLogUnverifiedNoPump);
  g_unverifiedLogged = true;
  ConfigLogLine line;
  line.len = 0u;
  LogSink sink;
  sink.write = &configLogWrite;
  sink.ctx = &line;
  qcomAudioNullSinkConfigLog(_device, &sink);
  return true;
}

void KimitkAudioNullSinkDevice::stop(IOService *provider) {
  using namespace qcom_audio_nullsink_driver;
  native_qcom_audio_stats.stop_calls++;
  /* P2: no tick after stop begins. */
  stopPump();
  if (_lock != nullptr) {
    IOLockLock(_lock);
    _started = false;
    IOLockUnlock(_lock);
  } else {
    _started = false;
  }
  /* P3: the engine is no longer running (the property is already false
   * after publishProperties() when the engine never started). */
  if (native_qcom_audio_stats.is_running != 0u) {
    lockState();
    setRunningLocked(false);
    unlockState();
  }
  super::stop(provider);
}

void KimitkAudioNullSinkDevice::lockState() {
  if (_lock != nullptr) {
    IOLockLock(_lock);
  }
}

void KimitkAudioNullSinkDevice::unlockState() {
  if (_lock != nullptr) {
    IOLockUnlock(_lock);
  }
}

bool KimitkAudioNullSinkDevice::startedLocked() const {
  return _started && _device != nullptr;
}

uint32_t KimitkAudioNullSinkDevice::outputStreamId() const {
  if (_device == nullptr) {
    return qcom_audio_nullsink::kDefaultStreamId;
  }
  return _device->config.output_stream_id;
}

uint32_t KimitkAudioNullSinkDevice::inputStreamId() const {
  if (_device == nullptr) {
    return qcom_audio_nullsink::kDefaultInputStreamId;
  }
  return _device->config.input_stream_id;
}

/* IORegistry properties: the v3 device dictionary members plus the
 * optional properties the contract lists. "class" is not published as a
 * property: the IORegistry class string comes from the meta class name.
 * No device-level "sample rate" property: the HAL reads it as a CFNumber
 * double (contract 5.2) and OSNumber cannot carry a double. */
bool KimitkAudioNullSinkDevice::publishProperties() {
  using namespace qcom_audio_nullsink;
  using namespace qcom_audio_nullsink_driver;
  if (_device == nullptr) {
    return false;
  }
  Dict root;
  if (qcomAudioNullSinkDeviceDict(_device, &root) != kOk) {
    return false;
  }
  const char *uid = nullptr;
  uint32_t uidLen = 0u;
  if (dictString(&root, "device UID", &uid, &uidLen) != kOk ||
      uid == nullptr) {
    return false;
  }
  uint32_t priv = 1u;
  if (dictBool(&root, "is private", &priv) != kOk) {
    return false;
  }
  OSString *uidObj = makeOSString(uid, uidLen);
  if (uidObj == nullptr) {
    return false;
  }
  bool ok = setProperty("device UID", uidObj);
  uidObj->release();
  if (!ok) {
    return false;
  }
  if (!setProperty("is private", priv != 0u)) {
    return false;
  }
  OSObject *streams = copyMember(&root, "output streams");
  if (streams == nullptr) {
    return false;
  }
  ok = setProperty("output streams", streams);
  streams->release();
  if (!ok) {
    return false;
  }
  OSObject *inStreams = copyMember(&root, "input streams");
  if (inStreams == nullptr) {
    return false;
  }
  ok = setProperty("input streams", inStreams);
  inStreams->release();
  if (!ok) {
    return false;
  }
  OSObject *controls = copyMember(&root, "controls");
  if (controls == nullptr) {
    return false;
  }
  ok = setProperty("controls", controls);
  controls->release();
  if (!ok) {
    return false;
  }
  if (!setProperty("transport type",
                   static_cast<unsigned long long>(kTransportTypeNull),
                   32u)) {
    return false;
  }
  if (!setProperty("io buffer frame size",
                   static_cast<unsigned long long>(kIoBufferFrameSize), 32u)) {
    return false;
  }
  /* Engine Running is unverified: the property is always false. */
  return setProperty("is running", false);
}

void KimitkAudioNullSinkDevice::noteClientOpen() {
  using namespace qcom_audio_nullsink_driver;
  _clients++;
  if (budgetAllow(kLogClient)) {
    IOLog("%s%s open=%u refused=%u\n", kLogPrefix, kLogClientOpen,
          static_cast<unsigned>(native_qcom_audio_stats.client_open),
          static_cast<unsigned>(native_qcom_audio_stats.client_open_refused));
  }
}

void KimitkAudioNullSinkDevice::noteClientClosed() {
  _clients--;
}

bool KimitkAudioNullSinkDevice::clientAllowed() {
  if (_lock == nullptr) {
    return false;
  }
  IOLockLock(_lock);
  const bool ok = startedLocked();
  IOLockUnlock(_lock);
  return ok;
}

IOReturn KimitkAudioNullSinkDevice::newUserClient(task_t owningTask,
                                                  void *securityID,
                                                  UInt32 type,
                                                  OSDictionary *properties,
                                                  IOUserClient **handler) {
  (void)properties;
  return newUserClient(owningTask, securityID, type, handler);
}

IOReturn KimitkAudioNullSinkDevice::newUserClient(task_t owningTask,
                                                  void *securityID,
                                                  UInt32 type,
                                                  IOUserClient **handler) {
  using namespace qcom_audio_nullsink_driver;
  if (handler == nullptr) {
    return kIOReturnBadArgument;
  }
  *handler = nullptr;
  if (!clientAllowed()) {
    native_qcom_audio_stats.client_open_refused++;
    if (budgetAllow(kLogClient)) {
      IOLog("%s%s type=%u\n", kLogPrefix, kLogClientRefused,
            static_cast<unsigned>(type));
    }
    return kIOReturnNotReady;
  }
  if (type != kUserClientType) {
    native_qcom_audio_stats.client_open_refused++;
    if (budgetAllow(kLogClient)) {
      IOLog("%s%s type=%u\n", kLogPrefix, kLogClientRefused,
            static_cast<unsigned>(type));
    }
    return kIOReturnUnsupported;
  }
  KimitkAudioNullSinkUserClient *client = new KimitkAudioNullSinkUserClient;
  if (client == nullptr) {
    native_qcom_audio_stats.client_open_refused++;
    return kIOReturnNoMemory;
  }
  if (!client->initWithTask(owningTask, securityID, type) ||
      !client->attach(this)) {
    client->release();
    native_qcom_audio_stats.client_open_refused++;
    return kIOReturnError;
  }
  if (!client->start(this)) {
    client->detach(this);
    client->release();
    native_qcom_audio_stats.client_open_refused++;
    return kIOReturnError;
  }
  *handler = client;
  native_qcom_audio_stats.client_open++;
  noteClientOpen();
  return kIOReturnSuccess;
}

/* User-client memory router. Status and stream go through the v3 core
 * (qcomAudioNullSinkMapMemory) and then through the descriptor made once in
 * start(); exchange and control blocks have no backing buffer in v3 and
 * are refused. No allocation here. */
IOReturn KimitkAudioNullSinkDevice::mapClientMemory(UInt32 type,
                                                    IOOptionBits *options,
                                                    IOMemoryDescriptor **memory) {
  using namespace qcom_audio_nullsink;
  using namespace qcom_audio_nullsink_driver;
  if (memory == nullptr) {
    native_qcom_audio_stats.memory_refused++;
    return kIOReturnBadArgument;
  }
  *memory = nullptr;
  if (_lock == nullptr) {
    native_qcom_audio_stats.memory_refused++;
    return kIOReturnNotReady;
  }
  IOLockLock(_lock);
  if (!startedLocked()) {
    IOLockUnlock(_lock);
    native_qcom_audio_stats.memory_refused++;
    if (budgetAllow(kLogMemory)) {
      IOLog("%s%s type=0x%x\n", kLogPrefix, kLogMapRefused,
            static_cast<unsigned>(type));
    }
    return kIOReturnNotReady;
  }
  MapTypeDecoded dec;
  const Status decSt = mapTypeDecode(type, &dec);
  if (decSt != kOk) {
    IOLockUnlock(_lock);
    native_qcom_audio_stats.memory_refused++;
    if (budgetAllow(kLogMemory)) {
      IOLog("%s%s type=0x%x\n", kLogPrefix, kLogMapRefused,
            static_cast<unsigned>(type));
    }
    return statusToReturn(decSt);
  }
  const uint8_t *base = nullptr;
  uint32_t bytes = 0u;
  const Status st = qcomAudioNullSinkMapMemory(_device, type, &base, &bytes);
  if (st != kOk) {
    IOLockUnlock(_lock);
    native_qcom_audio_stats.memory_refused++;
    if (budgetAllow(kLogMemory)) {
      IOLog("%s%s type=0x%x kind=%u id=%u\n", kLogPrefix, kLogMapRefused,
            static_cast<unsigned>(type), static_cast<unsigned>(dec.kind),
            static_cast<unsigned>(dec.id));
    }
    return statusToReturn(st);
  }
  if (dec.kind == kMapKindStatus) {
    if (bytes != kStatusV2Bytes || _statusMem == nullptr) {
      IOLockUnlock(_lock);
      native_qcom_audio_stats.memory_refused++;
      return kIOReturnNoMemory;
    }
    IOMemoryDescriptor *desc = copyStatusMemoryLocked();
    IOLockUnlock(_lock);
    if (desc == nullptr) {
      native_qcom_audio_stats.memory_refused++;
      return kIOReturnNoMemory;
    }
    if (options != nullptr) {
      *options = 0;
    }
    *memory = desc;
    native_qcom_audio_stats.memory_maps[0]++;
    if (budgetAllow(kLogHandshake)) {
      IOLog("%sclientMemoryForType status ok type=0x%x bytes=%u map0=%u\n",
            kLogPrefix, static_cast<unsigned>(type),
            static_cast<unsigned>(bytes),
            static_cast<unsigned>(native_qcom_audio_stats.memory_maps[0]));
    }
    return kIOReturnSuccess;
  }
  if (dec.kind == kMapKindStream) {
    IOMemoryDescriptor *desc = nullptr;
    if (dec.id == _device->config.output_stream_id) {
      if (bytes != kRingBytes || base != _ring || _ringMem == nullptr) {
        IOLockUnlock(_lock);
        native_qcom_audio_stats.memory_refused++;
        return kIOReturnNoMemory;
      }
      _ringMem->retain();
      desc = _ringMem;
    } else if (dec.id == _device->config.input_stream_id) {
      if (bytes != kInputRingBytes || base != _inputRing ||
          _inputRingMem == nullptr) {
        IOLockUnlock(_lock);
        native_qcom_audio_stats.memory_refused++;
        return kIOReturnNoMemory;
      }
      _inputRingMem->retain();
      desc = _inputRingMem;
    } else {
      IOLockUnlock(_lock);
      native_qcom_audio_stats.memory_refused++;
      return kIOReturnNotFound;
    }
    /* Mapping options come from the stream dictionary key
     * "buffer mapping options" (contract 3: default 1). */
    const uint32_t mapOptions = _device->config.buffer_mapping_options;
    IOLockUnlock(_lock);
    if (options != nullptr) {
      *options = static_cast<IOOptionBits>(mapOptions);
    }
    *memory = desc;
    native_qcom_audio_stats.memory_maps[1]++;
    if (budgetAllow(kLogMemory)) {
      IOLog("%s%s type=0x%x options=%u\n", kLogPrefix, kLogMapStream,
            static_cast<unsigned>(type), static_cast<unsigned>(mapOptions));
    }
    return kIOReturnSuccess;
  }
  /* v3 deviceMapMemory refuses exchange and control blocks with kErrMapType
   * (base == nullptr), so this point is not reachable; fail closed. */
  IOLockUnlock(_lock);
  native_qcom_audio_stats.memory_refused++;
  return kIOReturnUnsupported;
}

IOMemoryDescriptor *KimitkAudioNullSinkDevice::copyStatusMemoryLocked() {
  if (_statusMem == nullptr) {
    return nullptr;
  }
  _statusMem->retain();
  return _statusMem;
}

#undef super
#pragma pop_macro("super")

#pragma push_macro("super")
#undef super
#define super IOAudio2DeviceUserClient
OSDefineMetaClassAndStructors(KimitkAudioNullSinkUserClient,
                              IOAudio2DeviceUserClient)

bool KimitkAudioNullSinkUserClient::initWithTask(task_t owningTask,
                                                 void *securityID,
                                                 UInt32 type) {
  _owner = nullptr;
  _closed = false;
  _notifyPort = MACH_PORT_NULL;
  _notifyType = 0u;
  return super::initWithTask(owningTask, securityID, type);
}

bool KimitkAudioNullSinkUserClient::start(IOService *provider) {
  _owner = OSDynamicCast(KimitkAudioNullSinkDevice, provider);
  if (_owner == nullptr) {
    return false;
  }
  _owner->retain();
  if (!super::start(provider)) {
    _owner->release();
    _owner = nullptr;
    return false;
  }
  return true;
}

void KimitkAudioNullSinkUserClient::releaseOwner() {
  if (_owner != nullptr) {
    _owner->release();
    _owner = nullptr;
  }
}

void KimitkAudioNullSinkUserClient::stop(IOService *provider) {
  super::stop(provider);
}

void KimitkAudioNullSinkUserClient::free() {
  clearNotificationPort();
  releaseOwner();
  super::free();
}

IOReturn KimitkAudioNullSinkUserClient::clientClose() {
  clearNotificationPort();
  if (_owner != nullptr && !_closed) {
    _closed = true;
    _owner->noteClientClosed();
    native_qcom_audio_stats.client_close++;
    if (_owner->clients() == 0u) {
      _owner->stopPump();
    }
  }
  releaseOwner();
  terminate();
  return kIOReturnSuccess;
}

/* P3: the port is saved here and armed for the 4CC notifications
 * (goin, conf, cval, prop). Nothing is sent at registration time. */
IOReturn KimitkAudioNullSinkUserClient::registerNotificationPort(
    mach_port_t port, UInt32 type, io_user_reference_t refCon) {
  using namespace qcom_audio_nullsink_driver;
  (void)refCon;
  native_qcom_audio_stats.notify_ports++;
  if (port == MACH_PORT_NULL) {
    if (budgetAllow(kLogClient)) {
      IOLog("%sregisterNotificationPort refused: null port type=%u\n",
            kLogPrefix, static_cast<unsigned>(type));
    }
    return kIOReturnBadArgument;
  }
  const mach_port_t oldPort = _notifyPort;
  _notifyPort = port;
  _notifyType = type;
  if (oldPort != MACH_PORT_NULL) {
    (void)IOUserClient::releaseNotificationPort(oldPort);
  }
  if (budgetAllow(kLogClient)) {
    IOLog("%s%s type=%u port_set=1\n", kLogPrefix, kLogNotePort,
          static_cast<unsigned>(type));
  }
  return kIOReturnSuccess;
}

void KimitkAudioNullSinkUserClient::clearNotificationPort() {
  const mach_port_t oldPort = _notifyPort;
  _notifyPort = MACH_PORT_NULL;
  _notifyType = 0u;
  if (oldPort != MACH_PORT_NULL) {
    (void)IOUserClient::releaseNotificationPort(oldPort);
  }
}

/* 16G102 user cval: 24B header + 4B zero + 4B count + 32B record.
 * XNU 4903 LP64 kernel header is 32B (ipc_port_t pointers); send 72B.
 * ipc_kmsg_put shrinks only that header by 8B, yielding the 64B user ABI.
 * Other notification bodies remain unverified. All sends keep COPY_SEND
 * and zero-wait timeout; absent ports and failures retain their counters. */
void KimitkAudioNullSinkUserClient::emitNote(uint32_t fourcc, uint32_t ref,
                                             uint32_t controlId) {
  using namespace qcom_audio_nullsink_driver;
#if Y35A_AUDIO_SEL28_DIAG
  if (sel28DiagAllow(kSel28DiagEmitNote)) {
    IOLog("%ssel28diag emitNote fourcc=0x%x cval=%u notify=%u control=%u\n",
          kLogPrefix, static_cast<unsigned>(fourcc),
          static_cast<unsigned>(fourcc == qcom_audio_nullsink::kNoteCval),
          static_cast<unsigned>(_notifyPort != MACH_PORT_NULL),
          static_cast<unsigned>(controlId));
  }
#endif
  if (_notifyPort == MACH_PORT_NULL) {
    native_qcom_audio_stats.note_skipped++;
    if (budgetAllow(kLogNote)) {
      IOLog("%snote %u skipped: no notification port 0x%x\n", kLogPrefix,
            static_cast<unsigned>(fourcc), static_cast<unsigned>(fourcc));
    }
    return;
  }
  struct ValueRecord {
    uint8_t control_id[4], type[4], actual_value[4], zero[20];
  };
  struct ValueMessage {
    mach_msg_header_t header;
    uint8_t reserved0[4], count[4];
    ValueRecord record;
  };
  static_assert(sizeof(mach_msg_header_t) == 32u, "XNU 4903 LP64 kernel header");
  static_assert(sizeof(ValueRecord) == 32u, "16G102 record stride");
  static_assert(offsetof(ValueRecord, type) == 4u, "record type");
  static_assert(offsetof(ValueRecord, actual_value) == 8u, "record value");
  static_assert(offsetof(ValueMessage, count) == 0x24u, "kernel record count");
  static_assert(offsetof(ValueMessage, record) == 0x28u, "kernel record base");
  static_assert(sizeof(ValueMessage) == 72u, "kernel single-record cval");
  static_assert(offsetof(ValueMessage, count) - 8u == 0x1cu, "user record count");
  static_assert(offsetof(ValueMessage, record) - 8u == 0x20u, "user record base");
  static_assert(sizeof(ValueMessage) - 8u == 64u, "user single-record cval");
  ValueMessage note = {};
  mach_msg_header_t &msg = note.header;
  const mach_msg_size_t sendSize = static_cast<mach_msg_size_t>(
      fourcc == kNoteCval ? sizeof(note) : sizeof(msg));
  msg.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
  msg.msgh_size = sendSize;
  msg.msgh_remote_port = _notifyPort;
  msg.msgh_local_port = MACH_PORT_NULL;
  msg.msgh_voucher_port = MACH_PORT_NULL;
  msg.msgh_id = static_cast<mach_msg_id_t>(fourcc);
  if (fourcc == kNoteCval) {
    qcom_audio_nullsink::storeLe32(note.count, 1u);
    qcom_audio_nullsink::storeLe32(note.record.control_id, controlId);
    qcom_audio_nullsink::storeLe32(note.record.type, kNoteCval);
    qcom_audio_nullsink::storeLe32(note.record.actual_value, ref);
  }
  const mach_msg_return_t kr = mach_msg_send_from_kernel_with_options(
      &msg, sendSize, MACH_SEND_TIMEOUT,
      MACH_MSG_TIMEOUT_NONE);
  if (kr != MACH_MSG_SUCCESS) {
    native_qcom_audio_stats.note_refused++;
    if (budgetAllow(kLogNote)) {
      IOLog("%snote %u mach_msg failed kr=0x%x\n", kLogPrefix,
            static_cast<unsigned>(fourcc), static_cast<unsigned>(kr));
    }
    return;
  }
  native_qcom_audio_stats.notes_sent++;
  if (fourcc == kNoteGoin) {
    native_qcom_audio_stats.note_goin++;
  } else if (fourcc == kNoteConf) {
    native_qcom_audio_stats.note_conf++;
  } else if (fourcc == kNoteProp) {
    native_qcom_audio_stats.note_prop++;
  } else if (fourcc == kNoteCval) {
    native_qcom_audio_stats.note_cval++;
  }
  if (budgetAllow(kLogNote)) {
    if (fourcc == kNoteCval) {
      IOLog("%s%s%x sent via mach_msg_send_from_kernel_with_options "
            "control=%u actual=%u kernel_bytes=%u wire_bytes=64\n", kLogPrefix, kLogNoteSentPre,
            static_cast<unsigned>(fourcc), static_cast<unsigned>(controlId),
            static_cast<unsigned>(ref), static_cast<unsigned>(sendSize));
    } else {
      IOLog("%s%s%x%s", kLogPrefix, kLogNoteSentPre,
            static_cast<unsigned>(fourcc), kLogNoteSentPost);
    }
  }
}

#if __LP64__
IOReturn KimitkAudioNullSinkUserClient::registerNotificationPort(
    mach_port_t port, UInt32 type, UInt32 refCon) {
  return registerNotificationPort(port, type, io_user_reference_t(refCon));
}
#endif

/* P1 handshake log: one budgeted entry line per mapping request. */
IOReturn KimitkAudioNullSinkUserClient::clientMemoryForType(
    UInt32 type, IOOptionBits *options, IOMemoryDescriptor **memory) {
  using namespace qcom_audio_nullsink_driver;
  if (_owner == nullptr) {
    return kIOReturnNotAttached;
  }
  const IOReturn rc = _owner->mapClientMemory(type, options, memory);
  if (budgetAllow(kLogMemory)) {
    IOLog("%sclientMemoryForType type=0x%x rc=0x%x\n", kLogPrefix,
          static_cast<unsigned>(type), static_cast<unsigned>(rc));
  }
  return rc;
}

/* externalMethod: zero allocation. Scalars are copied into stack arrays,
 * the 40-byte ASBD is decoded field by field (no reinterpret_cast of user
 * bytes), the v3 core does the shape check and the dispatch.
 *
 * P1: every call is logged with one budgeted statistics line
 *   Y35A-AUDIO: sel=<n> in=<n> out=<n> rc=<n>
 * (in / out are the scalar counts the HAL passed, rc is the IOReturn).
 * Selector 8 supports the observed N=1 struct contract. Selectors
 * 9/10/11/12 fail closed until their semantics are established. */
IOReturn KimitkAudioNullSinkUserClient::externalMethod(
    uint32_t selector, IOExternalMethodArguments *args,
    IOExternalMethodDispatch *dispatch, OSObject *target, void *reference) {
  using namespace qcom_audio_nullsink_driver;
  (void)dispatch;
  (void)target;
  (void)reference;

  if (_owner == nullptr) {
    return kIOReturnNotAttached;
  }
  if (args == nullptr) {
    return kIOReturnBadArgument;
  }
  const uint32_t inCount = static_cast<uint32_t>(args->scalarInputCount);
  const uint32_t outCount = static_cast<uint32_t>(args->scalarOutputCount);
  const IOReturn rc = dispatchSelector(selector, args);
#if Y35A_AUDIO_SEL28_DIAG
  if ((selector == qcom_audio_nullsink::kSelectorSetControlValue ||
       selector == qcom_audio_nullsink::kSelectorSetControlValueExtended) &&
      sel28DiagAllow(kSel28DiagDispatch)) {
    IOLog("%ssel28diag dispatch selector=%u rc=0x%x in0=%u notify=%u\n",
          kLogPrefix, static_cast<unsigned>(selector),
          static_cast<unsigned>(rc),
          static_cast<unsigned>(inCount > 0u ? args->scalarInput[0] : 0u),
          static_cast<unsigned>(_notifyPort != MACH_PORT_NULL));
  }
#endif
  if (selectorLogAllow(selector, kLogSelectorStat)) {
    IOLog("%ssel=%u in=%u out=%u", kLogPrefix,
          static_cast<unsigned>(selector), static_cast<unsigned>(inCount),
          static_cast<unsigned>(outCount));
    IOLog(" rc=%u\n", static_cast<unsigned>(rc));
  }
  return rc;
}

IOReturn KimitkAudioNullSinkUserClient::dispatchSelector(
    uint32_t selector, IOExternalMethodArguments *args) {
  using namespace qcom_audio_nullsink;
  using namespace qcom_audio_nullsink_driver;
  native_qcom_audio_stats.external_calls++;

  /* The v3 shapes are scalars plus one small inline struct. Descriptor
   * backed or oversized arguments are refused, never copied. */
  if (args->structureInputDescriptor != nullptr ||
      args->structureOutputDescriptor != nullptr) {
    native_qcom_audio_stats.selector_failed++;
    if (budgetAllow(kLogSelectorFail)) {
      IOLog("%sselector %u refused: descriptor backed argument\n", kLogPrefix,
            static_cast<unsigned>(selector));
    }
    return kIOReturnUnsupported;
  }
  if (args->scalarInputCount > kScalarMax ||
      args->scalarOutputCount > kScalarMax) {
    native_qcom_audio_stats.selector_failed++;
    if (budgetAllow(kLogSelectorFail)) {
      IOLog("%sselector %u refused: scalar count in=%u out=%u\n", kLogPrefix,
            static_cast<unsigned>(selector),
            static_cast<unsigned>(args->scalarInputCount),
            static_cast<unsigned>(args->scalarOutputCount));
    }
    return kIOReturnBadArgument;
  }
  if ((args->scalarInputCount > 0u && args->scalarInput == nullptr) ||
      (args->scalarOutputCount > 0u && args->scalarOutput == nullptr)) {
    native_qcom_audio_stats.selector_failed++;
    return kIOReturnBadArgument;
  }
  if (static_cast<uint64_t>(args->structureInputSize) > 0xffffffffull ||
      static_cast<uint64_t>(args->structureOutputSize) > 0xffffffffull) {
    native_qcom_audio_stats.selector_failed++;
    return kIOReturnBadArgument;
  }

  uint32_t scalars[kScalarMax] = {0u, 0u, 0u, 0u};
  for (uint32_t i = 0u; i < args->scalarInputCount; ++i) {
    /* Selector 12's second argument is Q32.32. All implemented scalar
     * payloads are u32 and must not silently alias a different ID/value. */
    if (args->scalarInput[i] > 0xffffffffull &&
        !(selector == kSelectorSelector12 && i == 1u)) {
      native_qcom_audio_stats.selector_failed++;
      return kIOReturnBadArgument;
    }
    scalars[i] = static_cast<uint32_t>(args->scalarInput[i]);
  }
  uint32_t scalarIn = args->scalarInputCount;
  const uint32_t structIn = static_cast<uint32_t>(args->structureInputSize);
  uint32_t scalarOut = args->scalarOutputCount;
  uint32_t structOut = static_cast<uint32_t>(args->structureOutputSize);
  const bool extended = (selector == kSelectorSetControlValueExtended);
  const uint8_t *structureInput = static_cast<const uint8_t *>(args->structureInput);
  uint8_t controlInput[8] = {};
  if ((structIn != 0u && args->structureInput == nullptr) ||
      (structOut != 0u && args->structureOutput == nullptr)) {
    native_qcom_audio_stats.selector_failed++;
    return kIOReturnBadArgument;
  }
  /* Validate every output before the setter. N>1 is explicitly rejected,
   * so no partial batch or silently ignored control value is possible. */
  if (extended) {
    if (scalarIn != 0u || scalarOut != 0u || structIn != 8u ||
        structOut < 4u) {
      native_qcom_audio_stats.selector_unknown++;
      if (budgetAllow(kLogSelectorNote)) {
        IOLog("%sselector 8 shape mismatch: N=1 needs 8B struct in, "
              "4B struct out, zero scalars\n", kLogPrefix);
      }
      return kIOReturnBadArgument;
    }
    structOut = 4u;
    for (uint32_t i = 0u; i < sizeof(controlInput); ++i) {
      controlInput[i] = structureInput[i];
    }
    structureInput = controlInput;
  }

  /* 16G102 selector 5 wire layout is Q32.32 rate first, followed by
   * eight u32 fields. It is not the internal Asbd/double layout. */
  Asbd asbd;
  const Asbd *asbdPtr = nullptr;
  if (selector == kSelectorSetStreamCurrentFormat && structIn == 40u) {
    if (args->structureInput == nullptr) {
      native_qcom_audio_stats.selector_failed++;
      return kIOReturnBadArgument;
    }
    const uint8_t *p = static_cast<const uint8_t *>(args->structureInput);
    if (checkSampleRate(loadLe64(p)) != kOk) {
      native_qcom_audio_stats.selector_failed++;
      return kIOReturnUnsupported;
    }
    asbd.format_id = loadLe32(p + 8u);
    asbd.format_flags = loadLe32(p + 12u);
    asbd.bytes_per_packet = loadLe32(p + 16u);
    asbd.frames_per_packet = loadLe32(p + 20u);
    asbd.bytes_per_frame = loadLe32(p + 24u);
    asbd.channels_per_frame = loadLe32(p + 28u);
    asbd.bits_per_channel = loadLe32(p + 32u);
    asbd.sample_rate.bits = kSampleRateBits;
    asbdPtr = &asbd;
  }

  uint32_t scalarOutValues[kScalarMax] = {0u, 0u, 0u, 0u};
  uint32_t result = 0u;
  _owner->lockState();
  Device *dev = _owner->device();
  const Status st =
      (dev == nullptr)
          ? kErrNull
          : qcomAudioNullSinkDispatch(dev, selector, scalarIn, structIn,
                                      scalars, scalarOut, structOut,
                                      scalarOutValues, asbdPtr, &result,
                                      structureInput);
  if (st == kOk) {
    for (uint32_t i = 0u; i < scalarOut; ++i) {
      args->scalarOutput[i] = scalarOutValues[i];
    }
    if (extended) {
      storeLe32(static_cast<uint8_t *>(args->structureOutput), scalarOutValues[0]);
      args->structureOutputSize = 4u;
    }
    /* P3: running state and the 4CC notifications follow the core
     * result, under the same lock as the selector itself. */
    if (selector == kSelectorStart) {
      _owner->setRunningLocked(true);
      _owner->unlockState();
      (void)_owner->startPump();
      native_qcom_audio_stats.selector_ok++;
      if (selectorLogAllow(selector, kLogSelectorNote)) {
        IOLog("%sselector 0 ok, semantics UNVERIFIED (deviceStart)\n",
              kLogPrefix);
      }
      emitNote(kNoteGoin, 0u, 0u);
      return kIOReturnSuccess;
    }
    if (selector == kSelectorEnd) {
      _owner->setRunningLocked(false);
      _owner->unlockState();
      _owner->stopPump();
      native_qcom_audio_stats.selector_ok++;
      if (selectorLogAllow(selector, kLogSelectorNote)) {
        IOLog("%sselector 1 ok, semantics UNVERIFIED (deviceEnd)\n",
              kLogPrefix);
      }
      emitNote(kNoteConf, 0u, 0u);
      return kIOReturnSuccess;
    }
    const bool isStreamActive = (selector == kSelectorSetStreamActive);
    const bool wantStreamPump = isStreamActive && (scalars[1] != 0u);
    const bool anyStreamActive =
        (dev != nullptr) &&
        ((dev->sink.active != 0u) || (dev->input_stream_active != 0u));
    const bool isRunning = (native_qcom_audio_stats.is_running != 0u);
#if Y35A_AUDIO_SEL01_6_DIAG
    const uint32_t sel6Active =
        (isStreamActive && scalarIn >= 2u) ? scalars[1] : 0u;
#endif
    const bool isControl = (selector == kSelectorSetControlValue) || extended;
    const uint32_t controlId = isControl
        ? (extended ? loadLe32(structureInput)
                    : scalars[0]) : 0u;
    _owner->unlockState();
    if (isStreamActive) {
      if (wantStreamPump) {
        (void)_owner->startPump();
      } else if (!anyStreamActive && !isRunning) {
        _owner->stopPump();
      }
    }
#if Y35A_AUDIO_SEL01_6_DIAG
    if (isStreamActive && lifecycleLineAllow()) {
      IOLog("%ssel6_diag active=%u\n", kLogPrefix,
            static_cast<unsigned>(sel6Active));
    }
#endif
    native_qcom_audio_stats.selector_ok++;
    if (extended) {
      native_qcom_audio_stats.selector_ext_ok++;
      if (budgetAllow(kLogSelectorNote)) {
        IOLog("%s%s\n", kLogPrefix, kLogSelExt);
      }
    }
    if (isControl) {
#if Y35A_AUDIO_SEL28_DIAG
      if (sel28DiagAllow(kSel28DiagControl)) {
        IOLog("%ssel28diag control selector=%u extended=%u running=%u "
              "controlId=%u\n",
              kLogPrefix, static_cast<unsigned>(selector),
              static_cast<unsigned>(extended),
              static_cast<unsigned>(isRunning),
              static_cast<unsigned>(controlId));
      }
#endif
      emitNote(kNoteCval, scalarOutValues[0], controlId);
    }
    if (budgetAllow(kLogHandshake)) {
      IOLog("%shandshake sel=%u in=%u/%u out=%u/%u rc=0 ext=%u ok=%u fail=%u "
            "unk=%u\n",
            kLogPrefix, static_cast<unsigned>(selector),
            static_cast<unsigned>(scalarIn), static_cast<unsigned>(structIn),
            static_cast<unsigned>(scalarOut), static_cast<unsigned>(structOut),
            static_cast<unsigned>(native_qcom_audio_stats.external_calls),
            static_cast<unsigned>(native_qcom_audio_stats.selector_ok),
            static_cast<unsigned>(native_qcom_audio_stats.selector_failed),
            static_cast<unsigned>(native_qcom_audio_stats.selector_unknown));
    }
    return kIOReturnSuccess;
  }

  _owner->unlockState();
  if (st == kErrSelector && selector == kSelectorStartIOWithFlags) {
    native_qcom_audio_stats.selector_unknown++;
    if (budgetAllow(kLogSelectorNote)) {
      IOLog("%sselector 10 refused with kErrSelector: semantics UNVERIFIED\n",
            kLogPrefix);
    }
    return kIOReturnUnsupported;
  }
  if (st == kErrSelector && selector == kSelectorSelector9) {
    native_qcom_audio_stats.selector_unknown++;
    native_qcom_audio_stats.selector_refused_9++;
    if (budgetAllow(kLogSelectorNote)) {
      IOLog("%s%s\n", kLogPrefix, kLogSel9);
    }
    return kIOReturnUnsupported;
  }
  if (st == kErrSelector && selector == kSelectorSelector11) {
    native_qcom_audio_stats.selector_unknown++;
    native_qcom_audio_stats.selector_refused_11++;
    if (budgetAllow(kLogSelectorNote)) {
      IOLog("%s%s\n", kLogPrefix, kLogSel11);
    }
    return kIOReturnUnsupported;
  }
  if (st == kErrSelector && selector == kSelectorSelector12) {
    native_qcom_audio_stats.selector_unknown++;
    native_qcom_audio_stats.selector_refused_12++;
    if (budgetAllow(kLogSelectorNote)) {
      IOLog("%s%s\n", kLogPrefix, kLogSel12);
    }
    return kIOReturnUnsupported;
  }
  if (selector == kSelectorSelector9 || selector == kSelectorSelector11 ||
      selector == kSelectorSelector12) {
    native_qcom_audio_stats.selector_unknown++;
    if (budgetAllow(kLogSelectorNote)) {
      IOLog("%sselector %u shape mismatch, UNVERIFIED selector\n", kLogPrefix,
            static_cast<unsigned>(selector));
    }
    return kIOReturnBadArgument;
  }
  if (extended && st == kErrArgLength) {
    native_qcom_audio_stats.selector_unknown++;
    if (budgetAllow(kLogSelectorNote)) {
      IOLog("%sselector 8 shape mismatch, UNVERIFIED selector\n", kLogPrefix);
    }
    return kIOReturnBadArgument;
  }
  if (selector == kSelectorSetNominalSampleRate && st == kErrArgLength) {
    native_qcom_audio_stats.selector_failed++;
    return kIOReturnBadArgument;
  }
  if (st == kErrSelector) {
    native_qcom_audio_stats.selector_failed++;
    if (budgetAllow(kLogSelectorFail)) {
      IOLog("%sselector %u unknown: out of 0..12\n", kLogPrefix,
            static_cast<unsigned>(selector));
    }
    return kIOReturnUnsupported;
  }
  native_qcom_audio_stats.selector_failed++;
  const IOReturn rc = statusToReturn(st);
  if (budgetAllow(kLogSelectorFail)) {
    IOLog("%sselector %u core status %u result %u\n", kLogPrefix,
          static_cast<unsigned>(selector), static_cast<unsigned>(st),
          static_cast<unsigned>(result));
  }
  if (budgetAllow(kLogHandshake)) {
    IOLog("%shandshake sel=%u in=%u/%u out=%u/%u st=%u rc=0x%x ext=%u ok=%u "
          "fail=%u unk=%u\n",
          kLogPrefix, static_cast<unsigned>(selector),
          static_cast<unsigned>(scalarIn), static_cast<unsigned>(structIn),
          static_cast<unsigned>(scalarOut), static_cast<unsigned>(structOut),
          static_cast<unsigned>(st), static_cast<unsigned>(rc),
          static_cast<unsigned>(native_qcom_audio_stats.external_calls),
          static_cast<unsigned>(native_qcom_audio_stats.selector_ok),
          static_cast<unsigned>(native_qcom_audio_stats.selector_failed),
          static_cast<unsigned>(native_qcom_audio_stats.selector_unknown));
  }
  return rc;
}

#undef super
#pragma pop_macro("super")
