// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeHidDigitizer — see NativeHidDigitizer.h. Kernel shell over the
// certified IOHIDFamily 1090.270.6 shim; the bring-up code path is
// literally DigitizerBoot.h (locked by touch_host case 17) and the decode
// path is literally RmiCore.h (locked by touch_host cases 1-16).
//
// Attach note (locked design decision): the T4.2 personality publishes this
// class under IOProviderClass=NativeQupI2c, so the matching engine hands the
// bus to start()/handleStart as `provider` — the same nub-attach pattern
// NativeSdcc uses on sdhc1. The user-space IOServiceGetMatchingService does
// not exist in the 4903 kernel headers (it is IOKitLib, user side); its
// kernel-side analogue IOService::copyMatchingService is not needed because
// the provider already IS the bus service.
#ifndef QCOMTOUCH_DESCRIPTOR_TEST
#include <IOKit/IOLib.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSNumber.h>

#include "../QcomQupI2c/NativeQupI2c.h"
#include "NativeHidDigitizer.h"
#include "RmiCore.h"

// Phase B: the InputBundle puts drivers/HidShim4903 on the include path; the
// standalone 4903 QcomTouch builder (certified 1090.270.6 shim) does not, and
// keeps the Phase-A snapshot-only path.
#if defined(__has_include)
#if __has_include(<HidShimEventService.h>)
#include <kern/clock.h>
#include <HidShimEventService.h>
#define NATIVE_HID_PHASEB 1
#endif
#endif
#ifndef NATIVE_HID_PHASEB
#define NATIVE_HID_PHASEB 0
#endif

extern "C" {
#if NATIVE_HID_PHASEB
extern volatile uint32_t native_qup_poll_waits, native_qup_poll_fallbacks;
extern volatile uint32_t native_hid_event_frames;
#if HIDSHIM_PHASEC_WIRE12
extern volatile uint32_t native_hid_wire12_events, native_hid_wire12_drops;
#endif
#endif
volatile uint32_t native_hid_digitizer_started = 0;  // polling is live
volatile uint32_t native_hid_boot_stage = 0;   // highest bringUp stage (1..5)
volatile uint32_t native_hid_identity_ok = 0;  // bringUp returned true
volatile uint32_t native_hid_error = 0;        // bringUp refusal code, or
                                               // 0x1000|qup::Err on transport
volatile uint32_t native_hid_frames = 0;       // pollFrame successes
volatile uint32_t native_hid_frame_failures = 0;  // pollFrame failures
}

namespace {
// Kernel-side stage logger: records progress into the boot-stage checkpoint;
// refusals land in native_hid_error at the caller (bringUp's return).
struct KernelSeqLog {
  void stage(unsigned s) {
    if (s > native_hid_boot_stage) native_hid_boot_stage = s;
  }
  void refusal(unsigned r) { native_hid_error = r; }
};
}  // namespace
#endif

namespace {
template <typename ParseArg>
uint32_t logicalCanvasMode(ParseArg parse) {
  uint32_t value = 0;
  if (parse("y35a_logical_canvas", &value, sizeof(value)))
    return value <= 2 ? value : 0u;  // v115: 0/1 unchanged, 2 = new 750x1334
  // Standalone R208 bundles target T7001 without defining XNU_Y35A_A53.
#if !defined(__ARM_16K_PG__) && \
    (defined(XNU_Y35A_A53) ? XNU_Y35A_A53 : defined(ARM64_BOARD_CONFIG_T7001))
  return (parse("y35a_p", &value, sizeof(value)) && value == 1) ? 1u : 0u;
#else
  return 0u;
#endif
}

// MT1-style digitizer input report (byte 0 Contact Count, then five 7-byte
// Finger collections {TransducerIndex 8, X 16 (0..719), Y 16 (0..1279),
// TipPressure 8, TipSwitch+Confidence 2 bits, 6-bit pad} = 56 bits/slot).
// The blob layout DigitizerBoot.h encodeBlob produces matches it bit for
// bit; logical maxima come from the DT lcd dimensions (ADT 720x1280).
constexpr uint8_t kReportDescriptor[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x15, 0x00, 0x25, 0x05, 0x75, 0x08,
    0x95, 0x01, 0x09, 0x54, 0x81, 0x02, 0x09, 0x55, 0xB1, 0x02, 0x95, 0x01,
    0x09, 0x22, 0xA1, 0x02, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x09, 0x38,
    0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x26, 0xCF, 0x02, 0x75, 0x10, 0x95,
    0x01, 0x81, 0x02, 0x09, 0x31, 0x26, 0xFF, 0x04, 0x81, 0x02, 0x05, 0x0D,
    0x09, 0x30, 0x25, 0xFF, 0x75, 0x08, 0x81, 0x02, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x02, 0x09, 0x42, 0x09, 0x47, 0x81, 0x02, 0x75, 0x06,
    0x95, 0x01, 0x81, 0x03, 0xC0, 0x09, 0x22, 0xA1, 0x02, 0x25, 0xFF, 0x75,
    0x08, 0x95, 0x01, 0x09, 0x38, 0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x26,
    0xCF, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02, 0x09, 0x31, 0x26, 0xFF,
    0x04, 0x81, 0x02, 0x05, 0x0D, 0x09, 0x30, 0x25, 0xFF, 0x75, 0x08, 0x81,
    0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x09, 0x42, 0x09,
    0x47, 0x81, 0x02, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03, 0xC0, 0x09, 0x22,
    0xA1, 0x02, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x09, 0x38, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x30, 0x26, 0xCF, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81,
    0x02, 0x09, 0x31, 0x26, 0xFF, 0x04, 0x81, 0x02, 0x05, 0x0D, 0x09, 0x30,
    0x25, 0xFF, 0x75, 0x08, 0x81, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01,
    0x95, 0x02, 0x09, 0x42, 0x09, 0x47, 0x81, 0x02, 0x75, 0x06, 0x95, 0x01,
    0x81, 0x03, 0xC0, 0x09, 0x22, 0xA1, 0x02, 0x25, 0xFF, 0x75, 0x08, 0x95,
    0x01, 0x09, 0x38, 0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x26, 0xCF, 0x02,
    0x75, 0x10, 0x95, 0x01, 0x81, 0x02, 0x09, 0x31, 0x26, 0xFF, 0x04, 0x81,
    0x02, 0x05, 0x0D, 0x09, 0x30, 0x25, 0xFF, 0x75, 0x08, 0x81, 0x02, 0x15,
    0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x09, 0x42, 0x09, 0x47, 0x81,
    0x02, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03, 0xC0, 0x09, 0x22, 0xA1, 0x02,
    0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x09, 0x38, 0x81, 0x02, 0x05, 0x01,
    0x09, 0x30, 0x26, 0xCF, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02, 0x09,
    0x31, 0x26, 0xFF, 0x04, 0x81, 0x02, 0x05, 0x0D, 0x09, 0x30, 0x25, 0xFF,
    0x75, 0x08, 0x81, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02,
    0x09, 0x42, 0x09, 0x47, 0x81, 0x02, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03,
    0xC0, 0xC0,
};

// v98: identical MT1 descriptor with Logical Maximum X=0x03EF (1007), Y=0x06FF (1791)
// for y35a_logical_canvas=1 (default off).
constexpr uint8_t kReportDescriptorLogical[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x15, 0x00, 0x25, 0x05, 0x75, 0x08,
    0x95, 0x01, 0x09, 0x54, 0x81, 0x02, 0x09, 0x55, 0xB1, 0x02, 0x95, 0x01,
    0x09, 0x22, 0xA1, 0x02, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x09, 0x38,
    0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x26, 0xEF, 0x03, 0x75, 0x10, 0x95,
    0x01, 0x81, 0x02, 0x09, 0x31, 0x26, 0xFF, 0x06, 0x81, 0x02, 0x05, 0x0D,
    0x09, 0x30, 0x25, 0xFF, 0x75, 0x08, 0x81, 0x02, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x02, 0x09, 0x42, 0x09, 0x47, 0x81, 0x02, 0x75, 0x06,
    0x95, 0x01, 0x81, 0x03, 0xC0, 0x09, 0x22, 0xA1, 0x02, 0x25, 0xFF, 0x75,
    0x08, 0x95, 0x01, 0x09, 0x38, 0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x26,
    0xEF, 0x03, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02, 0x09, 0x31, 0x26, 0xFF,
    0x06, 0x81, 0x02, 0x05, 0x0D, 0x09, 0x30, 0x25, 0xFF, 0x75, 0x08, 0x81,
    0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x09, 0x42, 0x09,
    0x47, 0x81, 0x02, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03, 0xC0, 0x09, 0x22,
    0xA1, 0x02, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x09, 0x38, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x30, 0x26, 0xEF, 0x03, 0x75, 0x10, 0x95, 0x01, 0x81,
    0x02, 0x09, 0x31, 0x26, 0xFF, 0x06, 0x81, 0x02, 0x05, 0x0D, 0x09, 0x30,
    0x25, 0xFF, 0x75, 0x08, 0x81, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01,
    0x95, 0x02, 0x09, 0x42, 0x09, 0x47, 0x81, 0x02, 0x75, 0x06, 0x95, 0x01,
    0x81, 0x03, 0xC0, 0x09, 0x22, 0xA1, 0x02, 0x25, 0xFF, 0x75, 0x08, 0x95,
    0x01, 0x09, 0x38, 0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x26, 0xEF, 0x03,
    0x75, 0x10, 0x95, 0x01, 0x81, 0x02, 0x09, 0x31, 0x26, 0xFF, 0x06, 0x81,
    0x02, 0x05, 0x0D, 0x09, 0x30, 0x25, 0xFF, 0x75, 0x08, 0x81, 0x02, 0x15,
    0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x09, 0x42, 0x09, 0x47, 0x81,
    0x02, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03, 0xC0, 0x09, 0x22, 0xA1, 0x02,
    0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x09, 0x38, 0x81, 0x02, 0x05, 0x01,
    0x09, 0x30, 0x26, 0xEF, 0x03, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02, 0x09,
    0x31, 0x26, 0xFF, 0x06, 0x81, 0x02, 0x05, 0x0D, 0x09, 0x30, 0x25, 0xFF,
    0x75, 0x08, 0x81, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02,
    0x09, 0x42, 0x09, 0x47, 0x81, 0x02, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03,
    0xC0, 0xC0,
};
static_assert(sizeof(kReportDescriptorLogical) == sizeof(kReportDescriptor), "descriptor size parity");
// v115: identical MT1 descriptor with Logical Maximum X=0x02ED (749),
// Y=0x0535 (1333) for y35a_logical_canvas=2 (iPhone7,2/8,1 native
// 750x1334 Retina resolution; default off). Derived mechanically from
// kReportDescriptorLogical by substituting only the Logical Maximum
// X/Y byte pairs (5 finger slots each), nothing else changes.
constexpr uint8_t kReportDescriptorLogical2[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x15, 0x00, 0x25, 0x05, 0x75, 0x08,
    0x95, 0x01, 0x09, 0x54, 0x81, 0x02, 0x09, 0x55, 0xB1, 0x02, 0x95, 0x01,
    0x09, 0x22, 0xA1, 0x02, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x09, 0x38,
    0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x26, 0xED, 0x02, 0x75, 0x10, 0x95,
    0x01, 0x81, 0x02, 0x09, 0x31, 0x26, 0x35, 0x05, 0x81, 0x02, 0x05, 0x0D,
    0x09, 0x30, 0x25, 0xFF, 0x75, 0x08, 0x81, 0x02, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x02, 0x09, 0x42, 0x09, 0x47, 0x81, 0x02, 0x75, 0x06,
    0x95, 0x01, 0x81, 0x03, 0xC0, 0x09, 0x22, 0xA1, 0x02, 0x25, 0xFF, 0x75,
    0x08, 0x95, 0x01, 0x09, 0x38, 0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x26,
    0xED, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02, 0x09, 0x31, 0x26, 0x35,
    0x05, 0x81, 0x02, 0x05, 0x0D, 0x09, 0x30, 0x25, 0xFF, 0x75, 0x08, 0x81,
    0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x09, 0x42, 0x09,
    0x47, 0x81, 0x02, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03, 0xC0, 0x09, 0x22,
    0xA1, 0x02, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x09, 0x38, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x30, 0x26, 0xED, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81,
    0x02, 0x09, 0x31, 0x26, 0x35, 0x05, 0x81, 0x02, 0x05, 0x0D, 0x09, 0x30,
    0x25, 0xFF, 0x75, 0x08, 0x81, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01,
    0x95, 0x02, 0x09, 0x42, 0x09, 0x47, 0x81, 0x02, 0x75, 0x06, 0x95, 0x01,
    0x81, 0x03, 0xC0, 0x09, 0x22, 0xA1, 0x02, 0x25, 0xFF, 0x75, 0x08, 0x95,
    0x01, 0x09, 0x38, 0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x26, 0xED, 0x02,
    0x75, 0x10, 0x95, 0x01, 0x81, 0x02, 0x09, 0x31, 0x26, 0x35, 0x05, 0x81,
    0x02, 0x05, 0x0D, 0x09, 0x30, 0x25, 0xFF, 0x75, 0x08, 0x81, 0x02, 0x15,
    0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x09, 0x42, 0x09, 0x47, 0x81,
    0x02, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03, 0xC0, 0x09, 0x22, 0xA1, 0x02,
    0x25, 0xFF, 0x75, 0x08, 0x95, 0x01, 0x09, 0x38, 0x81, 0x02, 0x05, 0x01,
    0x09, 0x30, 0x26, 0xED, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81, 0x02, 0x09,
    0x31, 0x26, 0x35, 0x05, 0x81, 0x02, 0x05, 0x0D, 0x09, 0x30, 0x25, 0xFF,
    0x75, 0x08, 0x81, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02,
    0x09, 0x42, 0x09, 0x47, 0x81, 0x02, 0x75, 0x06, 0x95, 0x01, 0x81, 0x03,
    0xC0, 0xC0,
};
static_assert(sizeof(kReportDescriptorLogical2) == sizeof(kReportDescriptor), "descriptor size parity");
}  // namespace

#ifndef QCOMTOUCH_DESCRIPTOR_TEST
namespace {
// The timer is one-shot. A single failed arm must not strand the last contact.
IOReturn armPollTimer(IOTimerEventSource *timer, unsigned ms) {
  IOReturn result = timer->setTimeoutMS(ms);
  if (result != kIOReturnSuccess) result = timer->setTimeoutMS(ms);
  return result;
}

bool leU32(const uint8_t *b, unsigned &out) {
  out = unsigned(b[0]) | (unsigned(b[1]) << 8) | (unsigned(b[2]) << 16) |
        (unsigned(b[3]) << 24);
  return true;
}

// Bounded silicon telemetry: ONE line for the whole PDT and ONE for the F01
// identity, so a single boot answers "which functions does this panel expose
// and what is its product id" even when bringUp refused. Printable-filters the
// product bytes (never trusts the device for termination or charset).
void logPdtAndIdentity(const digitizerboot::Result &r) {
  unsigned n = r.nfns < digitizerboot::MAX_FNS ? r.nfns : digitizerboot::MAX_FNS;
  char line[digitizerboot::MAX_FNS * 44 + 1];
  unsigned pos = 0;
  line[0] = '\0';
  for (unsigned i = 0; i < n; ++i) {
    const rmi::FnDesc &f = r.fns[i];
    // q/c/d are the full 16-bit page-qualified bases (page in the high byte).
    int w = snprintf(line + pos, sizeof line - pos,
                     "%s0x%02x(q=%02x,c=%02x,d=%02x,irq=%u)", i ? " " : "",
                     unsigned(f.function_number), unsigned(f.query),
                     unsigned(f.control), unsigned(f.data),
                     unsigned(f.irq_count));
    if (w < 0 || pos + unsigned(w) >= sizeof line) break;
    pos += unsigned(w);
  }
  IOLog("Y35A-TOUCH: pdt nfns=%u fns=%s\n", r.nfns, line);
  if (r.i01 < r.nfns) {
    char prod[rmi::PRODUCT_ID_LEN + 1];
    for (unsigned i = 0; i < rmi::PRODUCT_ID_LEN; ++i) {
      char c = r.product[i];
      prod[i] = (c >= 0x20 && c < 0x7f) ? c : '.';
    }
    prod[rmi::PRODUCT_ID_LEN] = '\0';
    IOLog("Y35A-TOUCH: id mfg=0x%02x prod=\"%s\" win=%u\n", unsigned(r.manufacturer),
          prod, unsigned(r.window));
  }
}
}  // namespace

OSDefineMetaClassAndStructors(NativeHidDigitizer, IOHIDDevice)

IOService *NativeHidDigitizer::probe(IOService *provider, SInt32 *score) {
  // The personality engine already filtered IOProviderClass=NativeQupI2c;
  // refuse anything that is not the bus shell, and require the IC identity
  // fact the bus published (rmi-compatible, ADT T4.1 "synaptics_3202\0").
  if (!OSDynamicCast(NativeQupI2c, provider)) {
    IOLog("Y35A-TOUCH: probe fail provider (not NativeQupI2c)\n");
    return nullptr;
  }
  OSData *comp = OSDynamicCast(
      OSData, provider->getProperty(NativeQupI2c::kRmiCompatibleKey));
  if (!comp) {
    IOLog("Y35A-TOUCH: probe fail rmi-compatible missing\n");
    return nullptr;
  }
  IOService *res = IOService::probe(provider, score);
  if (!res) {
    IOLog("Y35A-TOUCH: probe fail super-probe\n");
    return nullptr;
  }
  IOLog("Y35A-TOUCH: probe match ok\n");
  return res;
}

bool NativeHidDigitizer::handleStart(IOService *provider) {
  if (!IOHIDDevice::handleStart(provider)) {
    IOLog("Y35A-TOUCH: handleStart fail IOHIDDevice::handleStart\n");
    return false;
  }
  bus = OSDynamicCast(NativeQupI2c, provider);
  if (!bus) {
    IOLog("Y35A-TOUCH: handleStart fail OSDynamicCast(NativeQupI2c)\n");
    return false;
  }

  // ---- config from the bus-published facts. Defaults stay compiled-in (the
  // RmiCore TS_DIM/LCD_DIM contract values); DT cells override them. ----
  if (OSNumber *addr = OSDynamicCast(
          OSNumber, provider->getProperty(NativeQupI2c::kRmiAddressKey)))
    cfg.slave_addr = static_cast<uint32_t>(addr->unsigned32BitValue());
  // C++11 floor: no C++17 if-init statement.
  OSData *tsDims = OSDynamicCast(
      OSData, provider->getProperty(NativeQupI2c::kTsDimensionKey));
  if (tsDims && tsDims->getLength() == 8) {
    const uint8_t *b = static_cast<const uint8_t *>(tsDims->getBytesNoCopy());
    leU32(b, cfg.ts.w);
    leU32(b + 4, cfg.ts.h);
  }
  // C++11 floor: no C++17 if-init statement.
  OSData *lcdDims = OSDynamicCast(
      OSData, provider->getProperty(NativeQupI2c::kLcdDimensionKey));
  if (lcdDims && lcdDims->getLength() == 8) {
    const uint8_t *b = static_cast<const uint8_t *>(lcdDims->getBytesNoCopy());
    leU32(b, cfg.lcd.w);
    leU32(b + 4, cfg.lcd.h);
  }
  cfg.canvasMode = logicalCanvasMode(PE_parse_boot_argn);

  gate = IOLockAlloc();
  pkt = static_cast<uint8_t *>(IOMalloc(256));  // bringUp caps the window at 256
  if (!gate || !pkt) {
    IOLog("Y35A-TOUCH: handleStart fail alloc gate=%d pkt=%d\n", gate ? 1 : 0,
          pkt ? 1 : 0);
    return false;
  }

  // ---- the real sequence over the real transport: identical template code
  // the host suite locks in case 17. A refusal fails handleStart, which
  // fails start() — the bus stays reset for a later session (plan T2.2
  // refuse-boot discipline). ----
  rmi::RmiXport<NativeQupI2c> xport(*bus);
  KernelSeqLog log;
  // Opt-in silicon escape hatch: y35a_touch_any_prod=1 clears the family
  // prefix so only manufacturer + F01 + F11 + has_abs gate boot (the product
  // string may be "S3202...", "s3202...", "TM..." etc. on real panels).
  uint32_t anyProd = 0;
  (void)PE_parse_boot_argn("y35a_touch_any_prod", &anyProd, sizeof(anyProd));
  if (anyProd != 0) {
    cfg.family_prefix[0] = '\0';
    IOLog("Y35A-TOUCH: y35a_touch_any_prod=1 product prefix gate disabled\n");
  }
  uint32_t hidSelftest = 0;
  (void)PE_parse_boot_argn("y35a_hid_selftest", &hidSelftest, sizeof(hidSelftest));
  if (hidSelftest == 1) {
    selfTestOn = true;
    IOLog("Y35A-TOUCH: selftest armed\n");
  }
#if NATIVE_HID_PHASEB && HIDSHIM_PHASEC_WIRE12
  homeHitCfg.enabled = HidShimEventService::vkeyHomeEnabled();
#else
  // Standalone touch builds have no wire peer or desktop-mask dependency.
  uint32_t vkeyHomeV2 = 0;
  (void)PE_parse_boot_argn("y35a_vkey_home_v2", &vkeyHomeV2, sizeof(vkeyHomeV2));
  homeHitCfg.enabled = (vkeyHomeV2 == 1);
#endif
  {
    // Default ON: menuSwitcher starts at 1 and only a parsed 0 disables it.
    uint32_t menuSwitcher = 1;
    const bool menuArgPresent =
        PE_parse_boot_argn(y35a_leftkey_recents::kBootArg, &menuSwitcher,
                           sizeof(menuSwitcher)) != 0;
    leftKeyRecents.setBootArg(menuSwitcher);
    if (menuSwitcher != 0) homeHitCfg.captureMenu = true;
    configureLeftKeyTiming();
    IOLog("Y35A-TOUCH: leftkey cfg arg=%s value=%u enabled=%d captureMenu=%d tps=%u "
          "down=%u gap=%u longpress=%u refractory=%u units=ms\n",
          menuArgPresent ? "present" : "absent(default-on)", unsigned(menuSwitcher),
          int(leftKeyRecents.enabled()), int(homeHitCfg.captureMenu),
          unsigned(leftTicksPerSec), unsigned(leftKeyRecents.config().downMs),
          unsigned(leftKeyRecents.config().gapMs),
          unsigned(leftKeyRecents.config().longPressMs),
          unsigned(leftKeyRecents.config().refractoryMs));
  }
  leftKeyRecents.setEmit(&NativeHidDigitizer::LeftKeyEmitTrampoline, this);
  {
    // Draft gate for the two vendor code-251 zones (dtb10.dts:6879). Default
    // OFF: nothing is captured and every touch in those zones flows to iOS
    // exactly as before. When set, the zones are consumed as
    // VKey::kCapkey251 (no ghost touch) and dropped by the bridge, because
    // their physical function is verified=0.
    uint32_t capkeys251 = 0;
    const bool capkeysArgPresent =
        PE_parse_boot_argn("y35a_capkeys251", &capkeys251,
                           sizeof(capkeys251)) != 0;
    homeHitCfg.captureCapkeys251 = (capkeys251 != 0);
    IOLog("Y35A-TOUCH: capkeys251 gate arg=%s value=%u capture=%d verified=0\n",
          capkeysArgPresent ? "present" : "absent(default-off)",
          unsigned(capkeys251), int(homeHitCfg.captureCapkeys251));
  }
  homeHit.setConfig(homeHitCfg);
  homeBridge.SetEdgeCallback(&NativeHidDigitizer::HomeBridgeTrampoline, this);
  if (homeHitCfg.enabled) {
    homeBridge.Enable();
    IOLog("Y35A-TOUCH: raw pre-clamp Home hook armed (bridge-routed)\n");
  } else {
    homeBridge.Disable(0);
  }
  const bool bootOk = digitizerboot::bringUp(xport, cfg, boot, log);
  // bringUp keeps its locked stage order, so on a pre-identity refusal (e.g.
  // RefuseNoF11) F01 identity was never read. Read it here, read-only, purely
  // for telemetry, so the failing boot still reports mfg/product.
  if (boot.i01 < boot.nfns && boot.refusal == digitizerboot::RefuseNoF11) {
    uint8_t mfg = 0;
    char prod[rmi::PRODUCT_ID_LEN + 1] = {};
    if (rmi::readIdentity(xport, boot.fns[boot.i01], mfg, prod)) {
      boot.manufacturer = mfg;
      memcpy(boot.product, prod, sizeof boot.product);
    } else {
      IOLog("Y35A-TOUCH: id read fail (telemetry) buserr=%u\n",
            unsigned(bus->lastError()));
    }
  }
  logPdtAndIdentity(boot);  // success AND failure: one boot = whole PDT + F01 id
  if (!bootOk) {
    if (native_hid_error != digitizerboot::RefuseTransport) {
      native_hid_error = 0x1000u | native_hid_error;  // keep refusal distinguishable
    } else {
      native_hid_error = 0x1000u | bus->lastError();
    }
    IOLog("Y35A-TOUCH: bringUp fail native_hid_error=0x%x stage=%u buserr=%u\n",
          unsigned(native_hid_error), unsigned(native_hid_boot_stage),
          unsigned(bus->lastError()));
    bus->resetBus();  // T1.4 teardown so the next session starts clean
    return false;
  }
  native_hid_identity_ok = 1;

  // The slave address the bus will actually drive must equal what the
  // digitizer's transport assumed — they came from the same DT cell.
  setProperty("native-hid-window-size",
              static_cast<unsigned long long>(boot.window), 8);
  setProperty("native-hid-fingers",
              static_cast<unsigned long long>(boot.f11.fingers()), 8);
  online = true;
  IOLog("Y35A-TOUCH: bringUp ok window=%u fingers=%u\n", unsigned(boot.window),
        unsigned(boot.f11.fingers()));
  return true;
}

bool NativeHidDigitizer::start(IOService *provider) {
  if (!IOHIDDevice::start(provider)) {
    IOLog("Y35A-TOUCH: start fail IOHIDDevice::start\n");
    return false;
  }
  // IOHIDDevice::start ran handleStart (bring-up), fetched the report
  // descriptor, published HID properties and registered the service
  // (shim IOHIDDevice.h start contract). From here the polled path is live.
#if NATIVE_HID_PHASEB
  // Phase B: child IOHIDEventService stand-in owning the shared ring. A
  // failure leaves the Phase-A snapshot path live (no refuse-boot).
  HidShimEventService *svc = new HidShimEventService;
  if (svc && svc->init() && svc->attach(this)) {
    const rmi::Dim extent = cfg.extent();
    svc->setExtent(extent.w, extent.h);
    if (svc->start(this)) {
      events = svc;
      evSvcOk = true;
      IOLog("Y35A-TOUCH: HidShimEventService start ok\n");
    } else {
      IOLog("Y35A-TOUCH: HidShimEventService start fail\n");
      svc->detach(this);
      svc->release();
    }
  } else {
    IOLog("Y35A-TOUCH: HidShimEventService start fail (alloc/init/attach)\n");
    if (svc) svc->release();
  }
  startTicks = mach_absolute_time();
#if HIDSHIM_PHASEC_WIRE12 && Y35A_K7_TELEMETRY
  if (events && events->buttonsPeer() && cfg.canvasMode == 2)
    events->buttonsPeer()->k7Arm(homeHitCfg.enabled, selfTestOn);
#endif
#else
  IOLog("Y35A-TOUCH: HidShimEventService disabled (NATIVE_HID_PHASEB=0)\n");
#endif
  // Run synchronous QUP transfers on our own work-loop thread.
  bus->setFramePolling(true);
  pollLoop = IOWorkLoop::workLoop();
  if (pollLoop) {
    pollTimer = IOTimerEventSource::timerEventSource(
        kIOTimerEventSourceOptionsPriorityWorkLoop, this, &NativeHidDigitizer::pollTick);
  }
  if (!pollTimer || pollLoop->addEventSource(pollTimer) != kIOReturnSuccess ||
      pollLoop->runAction([](OSObject *target, void *, void *, void *, void *) -> IOReturn {
        IOReturn result = armPollTimer(static_cast<IOTimerEventSource *>(target), kPollMs);
        if (result == kIOReturnSuccess) native_hid_digitizer_started = 1;
        return result;
      }, pollTimer) != kIOReturnSuccess) {
    stop(provider);
    IOLog("Y35A-TOUCH: polling unavailable\n");
    return false;
  }
  return true;
}

IOReturn NativeHidDigitizer::newReportDescriptor(
    IOMemoryDescriptor **descriptor) const {
  if (!descriptor) return kIOReturnBadArgument;
  const uint8_t *descBytes = cfg.canvasMode == 2 ? kReportDescriptorLogical2
                            : cfg.canvasMode == 1 ? kReportDescriptorLogical
                                                  : kReportDescriptor;
  const size_t descSize = sizeof kReportDescriptor;
  IOBufferMemoryDescriptor *buf = IOBufferMemoryDescriptor::withBytes(
      descBytes, descSize, kIODirectionNone);
  if (!buf) {
    *descriptor = nullptr;
    return kIOReturnNoMemory;
  }
  *descriptor = buf;  // withBytes returns a retained object (OSPtr == raw ptr
                      // in the non-shared-ptr dialect the shim compiles under)
  return kIOReturnSuccess;
}

void NativeHidDigitizer::pollTick(OSObject *owner, IOTimerEventSource *timer) {
  NativeHidDigitizer *self = static_cast<NativeHidDigitizer *>(owner);
  if (!self->online || timer != self->pollTimer) return;
#if NATIVE_HID_PHASEB && HIDSHIM_PHASEC_WIRE12
  // Sample once per work-loop tick, independent of F11 failures and retries.
  HidShimButtons *buttons = self->events ? self->events->buttonsPeer() : nullptr;
  if (buttons && buttons->physicalKeysEnabled())
    buttons->pollPhysicalKeys(mach_absolute_time());
#endif
  // A brief lift may be gone by the next tick. Retry once without inferring
  // a lift from a failed read or decode.
  if (!self->pollFrame()) self->pollFrame();
#if NATIVE_HID_PHASEB && HIDSHIM_PHASEC_WIRE12
  // Drive the left-key double-tap from every 8 ms poll, not only on touch
  // edges: the 60/200/60 ms steps (260 ms press-to-press) must advance while
  // no new finger edge arrives (otherwise the first synthetic Home down never
  // gets its up).
  self->pumpLeftKey(mach_absolute_time());
#endif
#if NATIVE_HID_PHASEB
  if (self->startTicks && self->lateStatMask != 0x7u) {
    uint64_t elapsedNs = 0;
    absolutetime_to_nanoseconds(mach_absolute_time() - self->startTicks, &elapsedNs);
    const uint64_t elapsedSec = elapsedNs / 1000000000ull;
    static const uint32_t kMarks[3] = {30u, 60u, 120u};
    for (unsigned i = 0; i < 3; ++i) {
      const uint32_t bit = 1u << i;
      if (!(self->lateStatMask & bit) && elapsedSec >= kMarks[i]) {
        self->lateStatMask |= bit;
        uint32_t wire = 0, drops = 0;
#if HIDSHIM_PHASEC_WIRE12
        wire = __atomic_load_n(&native_hid_wire12_events, __ATOMIC_RELAXED);
        drops = __atomic_load_n(&native_hid_wire12_drops, __ATOMIC_RELAXED);
#endif
        IOLog("Y35A-TOUCH: stat t=%us stage=%u id=%u err=0x%x mfg=0x%x win=%u f=%u ev=%u "
              "frames=%u fails=%u waits=%u fallback=%u ring=%u wire=%u drops=%u\n",
              kMarks[i], unsigned(native_hid_boot_stage), unsigned(native_hid_identity_ok),
              unsigned(native_hid_error), unsigned(self->boot.manufacturer),
              unsigned(self->boot.window), unsigned(self->boot.f11.fingers()),
              self->evSvcOk ? 1u : 0u, unsigned(native_hid_frames),
              unsigned(native_hid_frame_failures),
              __atomic_load_n(&native_qup_poll_waits, __ATOMIC_RELAXED),
              __atomic_load_n(&native_qup_poll_fallbacks, __ATOMIC_RELAXED),
              __atomic_load_n(&native_hid_event_frames, __ATOMIC_RELAXED), wire, drops);
      }
    }
  }
#endif
  unsigned armMs = kPollMs;
  if (self->leftReArmMs != 0 && self->leftReArmMs < armMs) armMs = self->leftReArmMs;
  self->leftReArmMs = 0;
  if (armPollTimer(timer, armMs) != kIOReturnSuccess) {
    // Polling has ended. Retire the snapshot and all Phase B slots, including
    // contacts outside the five-slot report. stopPolling() drains this callback.
    self->online = false;
#if NATIVE_HID_PHASEB && HIDSHIM_PHASEC_WIRE12
#if Y35A_K7_TELEMETRY
    if (buttons) buttons->k7Stop();
#endif
    self->homeBridge.Disable(mach_absolute_time());
    if (buttons) buttons->stopPhysicalKeys();
#endif
    if (self->bus) self->bus->setFramePolling(false);
    native_hid_digitizer_started = 0;
    IOLockLock(self->gate);
    memset(self->report, 0, kReportBytes);
    IOLockUnlock(self->gate);
#if NATIVE_HID_PHASEB
    if (self->events) {
      hidphaseb::RawContact empty[rmi::MAX_FINGERS] = {};
      self->events->dispatchDigitizerEvent(empty, 0, mach_absolute_time());
    }
#endif
    IOLog("Y35A-TOUCH: polling rearm failed\n");
  }
}

void NativeHidDigitizer::stopPolling() {
  if (pollTimer) {
    if (pollTimer->getWorkLoop()) {
      // Drain pollTick and prevent another delivery before detaching the timer.
      pollLoop->runAction([](OSObject *target, void *, void *, void *, void *) -> IOReturn {
        IOTimerEventSource *timer = static_cast<IOTimerEventSource *>(target);
        timer->cancelTimeout();
        timer->disable();
        return kIOReturnSuccess;
      }, pollTimer);
      pollLoop->removeEventSource(pollTimer);
    }
    pollTimer->release();
    pollTimer = nullptr;
  }
  if (pollLoop) { pollLoop->release(); pollLoop = nullptr; }
  // Left key: a synthetic Home still held must not outlive the poll loop.
  leftKeyRecents.abort(mach_absolute_time());
#if NATIVE_HID_PHASEB && HIDSHIM_PHASEC_WIRE12
  // Drain before releasing the peer or any of its mapped registers.
#if Y35A_K7_TELEMETRY
  if (events && events->buttonsPeer()) events->buttonsPeer()->k7Stop();
#endif
  homeBridge.Disable(mach_absolute_time());
  for (unsigned i = 0; i < y35a_vkey_v2::kMaxFingerSlots; ++i) homeHit.reset(i);
  HidShimButtons *buttons = events ? events->buttonsPeer() : nullptr;
  if (buttons) buttons->stopPhysicalKeys();
#endif
}

namespace {
// y35a_hid_selftest=1 (default OFF) synthetic HID regression script: a pure,
// kernel-independent stage/tick resolver so the exact same logic can be
// unit-tested on the host (see hid-selftest-v2 host test). No RMI or IOKit
// types appear here; NativeHidDigitizer::selfTestFrame() below is the only
// place this touches kernel state.
//
// v2: realistic iOS UIKit gesture timings (v1 was an instant 21-tick walk).
// Positions stay fractions of the published (w-1, h-1) extent so one table
// drives any screen size without touching rmi::mapPoint; only the per-stage
// tick budgets and motion shape changed from v1.
namespace selftest {
struct Point { unsigned xNum, xDen, yNum, yDen; };

inline unsigned atX(const Point &p, unsigned xMax) {
  return (p.xNum * xMax) / (p.xDen ? p.xDen : 1);
}
inline unsigned atY(const Point &p, unsigned yMax) {
  return (p.yNum * yMax) / (p.yDen ? p.yDen : 1);
}

// Idle/lift target: matches v1's convention of resting at the origin on
// every down=false tick (ready_wait, done, and every lift/pause phase).
constexpr Point kIdle = {0, 1, 0, 1};

// ---- swipes: swipe_cc, swipe_home ----
// 32-tick (256 ms) smooth linear interpolation from `from` to `to`, then a
// shared 2-tick clean lift (tip=0) at the landing point, then a 250-tick
// (2 s) pause so the Control Center / Home spring animation settles and
// shows up in SwapEnd / framebuffer hashes.
constexpr unsigned kSwipeInterpTicks = 32;   // 256 ms
constexpr unsigned kLiftTicks        = 2;    // shared clean-lift width
constexpr unsigned kSwipePauseTicks  = 250;  // 2 s settle
constexpr unsigned kSwipeTicks =
    kSwipeInterpTicks + kLiftTicks + kSwipePauseTicks;

struct Swipe { Point from, to; };
constexpr Swipe kSwipeCc   = {{3, 4, 3, 4}, {3, 4, 0, 1}};  // unchanged endpoints
constexpr Swipe kSwipeHome = {{1, 2, 1, 1}, {1, 2, 1, 2}};  // unchanged endpoints

// ---- taps: tap_settings, tap_corners (corner/edge taps) ----
// 6-tick (48 ms) hold at the point, the same 2-tick clean lift, then a
// longer 375-tick (3 s) pause so Preferences has time to either paint or
// trip the 132 s quiet-log capture ring.
constexpr unsigned kTapHoldTicks  = 6;    // 48 ms
constexpr unsigned kTapPauseTicks = 375;  // 3 s settle
constexpr unsigned kTapTicks = kTapHoldTicks + kLiftTicks + kTapPauseTicks;

constexpr Point kTapSettings = {1, 4, 1, 4};  // unchanged point
// Four discrete taps (was one continuous 4-corner drag in v1), each now its
// own hold+lift+pause so every corner gets its own settle window.
constexpr Point kTapCorners[] = {
    {0, 1, 0, 1}, {1, 1, 0, 1}, {0, 1, 1, 1}, {1, 1, 1, 1},
};
constexpr unsigned kNumCorners = sizeof(kTapCorners) / sizeof(kTapCorners[0]);

// ready_wait: 90 s at kPollMs=8 ms so the desktop is settled after boot.
// Overridable at build time (e.g. for a shorter CI soak run).
#ifndef Y35A_HID_SELFTEST_READY_TICKS
#define Y35A_HID_SELFTEST_READY_TICKS 11250u  // 90 s / 8 ms
#endif
constexpr unsigned kReadyWaitTicks = Y35A_HID_SELFTEST_READY_TICKS;

enum StageId {
  kStageReadyWait = 0,
  kStageSwipeCc,
  kStageSwipeHome,
  kStageTapSettings,
  kStageTapCorners,
  kStageDone,
  kNumStages,
};

constexpr unsigned kStageTicks[kNumStages] = {
    kReadyWaitTicks,          // ready_wait
    kSwipeTicks,              // swipe_cc
    kSwipeTicks,              // swipe_home
    kTapTicks,                // tap_settings
    kTapTicks * kNumCorners,  // tap_corners (4 discrete taps)
    1u,                       // done
};

struct Contact { unsigned x; unsigned y; bool down; };

// One tap sub-gesture, tick relative to ITS OWN start (0..kTapTicks-1).
inline Contact resolveTap(const Point &at, unsigned xMax, unsigned yMax,
                           unsigned tick) {
  if (tick < kTapHoldTicks) return {atX(at, xMax), atY(at, yMax), true};
  return {atX(kIdle, xMax), atY(kIdle, yMax), false};  // lift, then pause
}

// One swipe, tick relative to ITS OWN start (0..kSwipeTicks-1).
inline Contact resolveSwipe(const Swipe &s, unsigned xMax, unsigned yMax,
                             unsigned tick) {
  if (tick < kSwipeInterpTicks) {
    const int denom = static_cast<int>(kSwipeInterpTicks) - 1;  // >= 1
    const int fx0 = static_cast<int>(atX(s.from, xMax));
    const int fx1 = static_cast<int>(atX(s.to, xMax));
    const int fy0 = static_cast<int>(atY(s.from, yMax));
    const int fy1 = static_cast<int>(atY(s.to, yMax));
    const int t = static_cast<int>(tick);
    const unsigned x = static_cast<unsigned>(fx0 + (fx1 - fx0) * t / denom);
    const unsigned y = static_cast<unsigned>(fy0 + (fy1 - fy0) * t / denom);
    return {x, y, true};
  }
  return {atX(kIdle, xMax), atY(kIdle, yMax), false};  // lift, then pause
}

// Resolves one absolute 8 ms tick since arming to its (stage, contact).
// stageEntry is true on the first tick of a stage (log point); done is true
// once the single kStageDone tick is reached (self-disarm point). All six
// stages stay in v1's order: ready_wait, swipe_cc, swipe_home, tap_settings,
// tap_corners, done.
inline Contact resolve(unsigned w, unsigned h, unsigned absTick, unsigned &stage,
                        bool &stageEntry, bool &done) {
  unsigned acc = 0;
  stage = 0;
  for (; stage + 1 < kNumStages && absTick >= acc + kStageTicks[stage]; ++stage)
    acc += kStageTicks[stage];
  const unsigned tickInStage = absTick - acc;
  stageEntry = (tickInStage == 0);
  done = (stage == kStageDone);
  const unsigned xMax = w ? w - 1 : 0, yMax = h ? h - 1 : 0;
  switch (stage) {
    case kStageSwipeCc:
      return resolveSwipe(kSwipeCc, xMax, yMax, tickInStage);
    case kStageSwipeHome:
      return resolveSwipe(kSwipeHome, xMax, yMax, tickInStage);
    case kStageTapSettings:
      return resolveTap(kTapSettings, xMax, yMax, tickInStage);
    case kStageTapCorners: {
      const unsigned idx = tickInStage / kTapTicks;
      const unsigned corner = idx < kNumCorners ? idx : kNumCorners - 1;
      return resolveTap(kTapCorners[corner], xMax, yMax, tickInStage % kTapTicks);
    }
    case kStageReadyWait:
    case kStageDone:
    default:
      return {atX(kIdle, xMax), atY(kIdle, yMax), false};
  }
}
}  // namespace selftest
}  // namespace

bool NativeHidDigitizer::selfTestFrame() {
  const rmi::Dim extent = cfg.extent();
  unsigned stage = 0;
  bool stageEntry = false, finished = false;
  const selftest::Contact c =
      selftest::resolve(extent.w, extent.h, selfTestTick, stage, stageEntry, finished);

  // Synthetic points already use the advertised canvas coordinates.
  uint8_t blob[kReportBytes] = {};
  if (c.down) {
    blob[0] = 1;
    digitizerboot::encodeSlot(blob + 1, 0, c.x, c.y, 1, false);
  }
  IOLockLock(gate);
  memcpy(report, blob, kReportBytes);  // parity with pollFrame's publication
  IOLockUnlock(gate);
#if NATIVE_HID_PHASEB
  if (events) {
    hidphaseb::RawContact contacts[rmi::MAX_FINGERS] = {};
    uint32_t n = 0;
    if (c.down) {
      contacts[0].slot = 0;
      contacts[0].x = c.x;
      contacts[0].y = c.y;
      contacts[0].z = 1;
      n = 1;
    }
    events->dispatchDigitizerEvent(contacts, n, mach_absolute_time());
  }
#endif
  __atomic_fetch_add(&native_hid_frames, 1, __ATOMIC_RELAXED);

  if (stageEntry) {
    IOLog("Y35A-TOUCH: selftest stage=%u tick=%u\n", stage, selfTestTick);
  }
  ++selfTestTick;
  if (finished) {
    IOLog("Y35A-TOUCH: selftest done\n");
    selfTestOn = false;
    selfTestTick = 0;
  }
  return true;
}

bool NativeHidDigitizer::pollFrame() {
  if (selfTestOn) return selfTestFrame();
  if (!online || !bus) return false;
  const rmi::FnDesc &f11 = boot.fns[boot.i11];
  // Fresh paging transport per call: the page cache is an optimization, and
  // every readBlock re-anchors via its address byte (RmiCore.h transport
  // notes), so a cold cache only ever costs one redundant {0xff,page}.
  rmi::RmiXport<NativeQupI2c> xport(*bus);
  // v4.9 attention read: the full pkt_size window at F11 data base
  // (rmi_f11_attention:1244-1248; rmi_i2c never sets attn_data).
  if (!xport.readBlock(f11.data, pkt, boot.window)) {
    __atomic_fetch_add(&native_hid_frame_failures, 1, __ATOMIC_RELAXED);
    return false;
  }
#if NATIVE_HID_PHASEB
  const uint64_t readDone = mach_absolute_time();  // design 3: I2C completion
#endif
  rmi::TouchFrame fr;
  if (rmi::decodeF11(pkt, boot.f11, fr) != rmi::F_OK) {
    __atomic_fetch_add(&native_hid_frame_failures, 1, __ATOMIC_RELAXED);
    return false;
  }
  uint8_t blob[kReportBytes];
  digitizerboot::encodeBlob(fr, cfg, blob);
  IOLockLock(gate);
  memcpy(report, blob, kReportBytes);  // snapshot publication under one lock
  IOLockUnlock(gate);
#if NATIVE_HID_PHASEB
  if (events) {
#if HIDSHIM_PHASEC_WIRE12 && Y35A_K7_TELEMETRY
    HidShimButtons *peer = events->buttonsPeer();
    bool empty = true;
#endif
    // Every decoded slot (not the 5-contact MT1 blob cut) in controller order.
    hidphaseb::RawContact contacts[rmi::MAX_FINGERS];
    uint32_t n = 0;
    for (unsigned i = 0; i < fr.nfingers && i < rmi::MAX_FINGERS; ++i) {
      const rmi::Finger &fg = fr.f[i];
#if HIDSHIM_PHASEC_WIRE12 && Y35A_K7_TELEMETRY
      // Associate synchronous bridge callbacks with this pre-clamp slot.
      if (peer) peer->k7Begin(readDone);
      const unsigned rawX = fg.x, rawY = fg.y;
      if (fg.on) empty = false;
#endif
      // classify() takes RAW pre-mapPoint ts-space fg.x/fg.y -- the same
      // wire value mapContact() below clamps to LCD row 1279, which is the
      // untouched-HOME ghost-touch symptom this hook suppresses
      // (AWS-buttons-digitizer-hook-v1-report.md / y35a_vkey_home_hit_v2.h).
      y35a_vkey_v2::VKey hitKey = y35a_vkey_v2::VKey::kNone;
      bool pressEdge = false, releaseEdge = false;
      const bool consumed = homeHit.classify(fg.id, fg.on, fg.x, fg.y, &hitKey,
                                              &pressEdge, &releaseEdge);
#if HIDSHIM_PHASEC_WIRE12
      // F11 owns Home. Merge simultaneous fingers before dispatching to
      // the same Consumer peer that receives the three physical keys.
      bool menuConsumed = false;
      if (pressEdge) {
        menuConsumed = leftKeyRecents.onEdge(hitKey, true, leftNowMs(readDone));
        if (!menuConsumed) homeBridge.OnVkeyEdge(hitKey, true, readDone);
      }
      if (releaseEdge) {
        menuConsumed =
            leftKeyRecents.onEdge(hitKey, false, leftNowMs(readDone)) || menuConsumed;
        if (!menuConsumed) homeBridge.OnVkeyEdge(hitKey, false, readDone);
      }
      if (pressEdge || releaseEdge) {
        if (hitKey != y35a_vkey_v2::VKey::kNone && leftDiagCount < 24) {
          ++leftDiagCount;
          unsigned ux = 0, uy = 0;
          y35a_vkey_v2::scaleUnclamped(fg.x, fg.y, ux, uy);
          IOLog("Y35A-TOUCH: leftkey edge slot=%u key=%u down=%d raw=(%u,%u) "
                "unscaled=(%u,%u) consumed=%d captureMenu=%d enabled=%d\n",
                unsigned(fg.id), unsigned(hitKey), int(pressEdge), unsigned(fg.x),
                unsigned(fg.y), unsigned(ux), unsigned(uy), int(menuConsumed),
                int(homeHitCfg.captureMenu), int(leftKeyRecents.enabled()));
        }
        pumpLeftKey(readDone);
      }
#if Y35A_K7_TELEMETRY
      if (peer) peer->k7Home(fg.id, fg.on, rawX, rawY);
#endif
#endif
      if (!fg.on || consumed) continue;  // off, or captured by the Home hook
      unsigned lx, ly;
      cfg.mapContact(fg, lx, ly);
      contacts[n].slot = fg.id;
      contacts[n].x = lx;
      contacts[n].y = ly;
      contacts[n].z = fg.z;
      ++n;
    }
#if HIDSHIM_PHASEC_WIRE12 && Y35A_K7_TELEMETRY
    if (peer) peer->k7Frame(readDone, empty);
#endif
    events->dispatchDigitizerEvent(contacts, n, readDone);
  }
#endif
  __atomic_fetch_add(&native_hid_frames, 1, __ATOMIC_RELAXED);
  return true;
}

void NativeHidDigitizer::LeftKeyEmitTrampoline(bool down, uint64_t ts, void *ctx) {
#if HIDSHIM_PHASEC_WIRE12
  NativeHidDigitizer *self = static_cast<NativeHidDigitizer *>(ctx);
  if (!self || !self->events) return;
  HidShimButtons *btn = self->events->buttonsPeer();
  if (!btn) {
    if (self->leftEmitLogCount < 32) {
      ++self->leftEmitLogCount;
      IOLog("Y35A-TOUCH: leftkey emit dropped: no buttons peer down=%d ts_ms=%llu\n",
            int(down), (unsigned long long)ts);
    }
    return;
  }
  // ts is milliseconds from LeftKeyRecents; the wire wants mach ticks.
  const uint64_t ticks = self->leftTicks(ts);
  const IOReturn rc = btn->dispatchKey(0x40 /* Consumer Home */, down, ticks);
  if (self->leftEmitLogCount < 32) {
    ++self->leftEmitLogCount;
    IOLog("Y35A-TOUCH: leftkey emit home down=%d ts_ms=%llu ticks=%llu wire=%d rc=%d\n",
          int(down), (unsigned long long)ts, (unsigned long long)ticks,
          int(btn->wireOpen()), int(rc));
  }
#else
  (void)down; (void)ts; (void)ctx;
#endif
}

uint64_t NativeHidDigitizer::leftNowMs(uint64_t ticks) const {
  return leftTicksPerSec ? y35a_leftkey_recents::ticksToMs(ticks, leftTicksPerSec) : 0;
}

uint64_t NativeHidDigitizer::leftTicks(uint64_t ms) const {
  return y35a_leftkey_recents::msToTicks(ms, leftTicksPerSec);
}

void NativeHidDigitizer::configureLeftKeyTiming() {
  leftTicksPerSec = 0;
#if NATIVE_HID_PHASEB
  uint64_t ticksPerSec = 0;
  clock_interval_to_absolutetime_interval(1, 1000000000u, &ticksPerSec);
  leftTicksPerSec = ticksPerSec > 0xffffffffull ? 0xffffffffu : uint32_t(ticksPerSec);
#endif
  y35a_leftkey_recents::Timing timing = y35a_leftkey_recents::kDefaultTiming;
  uint32_t v = 0;
  if (PE_parse_boot_argn(y35a_leftkey_recents::kDownMsArg, &v, sizeof(v)) &&
      v >= 5 && v <= 500)
    timing.downMs = v;
  v = 0;
  if (PE_parse_boot_argn(y35a_leftkey_recents::kGapMsArg, &v, sizeof(v)) &&
      v >= 5 && v <= 1000)
    timing.gapMs = v;
  v = 0;
  if (PE_parse_boot_argn(y35a_leftkey_recents::kLongPressMsArg, &v, sizeof(v)) &&
      v >= 100 && v <= 5000)
    timing.longPressMs = v;
  v = 0;
  if (PE_parse_boot_argn(y35a_leftkey_recents::kRefractoryMsArg, &v, sizeof(v)) &&
      v <= 5000)
    timing.refractoryMs = v;
  leftKeyRecents.setConfig(timing);
}

// pollFrame and pollTick run on the poll work loop. tick() now receives
// milliseconds; the 8 ms poll drives every step and pumpLeftKey() may shorten
// the next arm when a step is already due, and never re-arms anything at idle.
void NativeHidDigitizer::pumpLeftKey(uint64_t now) {
  const uint32_t ms = leftKeyRecents.tick(leftNowMs(now));
  if (ms != 0) leftReArmMs = ms;
}

void NativeHidDigitizer::HomeBridgeTrampoline(uint32_t usage, bool down,
                                              uint64_t ts, void *ctx) {
#if HIDSHIM_PHASEC_WIRE12
  NativeHidDigitizer *self = static_cast<NativeHidDigitizer *>(ctx);
  if (self && self->events) {
    HidShimButtons *btn = self->events->buttonsPeer();
#if Y35A_K7_TELEMETRY
    if (btn) btn->dispatchPolledKey(usage, down, ts);
#else
    if (btn) btn->dispatchKey(usage, down, ts);
#endif
  }
#else
  (void)usage; (void)down; (void)ts; (void)ctx;
#endif
}

unsigned NativeHidDigitizer::snapshot(uint8_t *out, unsigned outLen) const {
  if (!out || !gate) return 0;
  unsigned n = outLen < kReportBytes ? outLen : kReportBytes;
  IOLockLock(gate);
  memcpy(out, report, n);
  IOLockUnlock(gate);
  return n;
}

void NativeHidDigitizer::stop(IOService *provider) {
  stopPolling();
  if (bus) bus->setFramePolling(false);
  online = false;
  native_hid_digitizer_started = 0;
#if NATIVE_HID_PHASEB
  if (events) {
    events->stop(this);
    events->detach(this);
    events->release();
    events = nullptr;
  }
#endif
  IOHIDDevice::stop(provider);
}

void NativeHidDigitizer::free() {
  stopPolling();
  if (gate) { IOLockFree(gate); gate = nullptr; }
  if (pkt) { IOFree(pkt, 256); pkt = nullptr; }
  bus = nullptr;  // the provider reference belongs to the attach, not us
  IOHIDDevice::free();
}
#endif  // !QCOMTOUCH_DESCRIPTOR_TEST
