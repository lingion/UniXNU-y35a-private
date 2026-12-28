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
bool logicalCanvasEnabled(ParseArg parse) {
  uint32_t value = 0;
  if (parse("y35a_logical_canvas", &value, sizeof(value))) return value == 1;
  // Standalone R208 bundles target T7001 without defining XNU_Y35A_A53.
#if !defined(__ARM_16K_PG__) && \
    (defined(XNU_Y35A_A53) ? XNU_Y35A_A53 : defined(ARM64_BOARD_CONFIG_T7001))
  return parse("y35a_p", &value, sizeof(value)) && value == 1;
#else
  return false;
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
  cfg.logicalCanvasOn = logicalCanvasEnabled(PE_parse_boot_argn);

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
    if (cfg.logicalCanvasOn)
      svc->setExtent(rmi::LCD_LOGICAL_DIM.w, rmi::LCD_LOGICAL_DIM.h);
    else
      svc->setExtent(cfg.lcd.w, cfg.lcd.h);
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
  const uint8_t *descBytes = cfg.logicalCanvasOn ? kReportDescriptorLogical : kReportDescriptor;
  const size_t descSize = cfg.logicalCanvasOn ? sizeof kReportDescriptorLogical : sizeof kReportDescriptor;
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
  // A brief lift may be gone by the next tick. Retry once without inferring
  // a lift from a failed read or decode.
  if (!self->pollFrame()) self->pollFrame();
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
  if (armPollTimer(timer, kPollMs) != kIOReturnSuccess) {
    // Polling has ended. Retire the snapshot and all Phase B slots, including
    // contacts outside the five-slot report. stopPolling() drains this callback.
    self->online = false;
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
}

bool NativeHidDigitizer::pollFrame() {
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
    // Every decoded slot (not the 5-contact MT1 blob cut) in controller order.
    hidphaseb::RawContact contacts[rmi::MAX_FINGERS];
    uint32_t n = 0;
    for (unsigned i = 0; i < fr.nfingers && i < rmi::MAX_FINGERS; ++i) {
      const rmi::Finger &fg = fr.f[i];
      if (!fg.on) continue;
      unsigned lx, ly;
      rmi::mapPoint(fg.x, fg.y, cfg.ts, cfg.lcd, lx, ly);
      if (cfg.logicalCanvasOn) {
        lx = rmi::physToLogical(lx);
        ly = rmi::physToLogical(ly);
      }
      contacts[n].slot = fg.id;
      contacts[n].x = lx;
      contacts[n].y = ly;
      contacts[n].z = fg.z;
      ++n;
    }
    events->dispatchDigitizerEvent(contacts, n, readDone);
  }
#endif
  __atomic_fetch_add(&native_hid_frames, 1, __ATOMIC_RELAXED);
  return true;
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
