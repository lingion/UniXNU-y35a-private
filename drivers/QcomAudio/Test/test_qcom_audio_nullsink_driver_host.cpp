// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// Host test for the IOAudio2Device / IOAudio2DeviceUserClient kernel shell
// (QcomAudioNullSinkDriver.cpp) against the mock IOKit in mock_iokit/ and
// the real QcomAudioNullSinkV3 core. Built and run by build_host_check.sh
// with clang++ -std=c++17 -Wall -Wextra -Werror and ASan/UBSan.
//
// Coverage
//   1. gateOpenFromBootArg: absent, 0, wrong key, parse failure -> closed
//   2. default off: start() returns false, zero registration, zero
//      allocation, one budgeted log line, suppressed after the budget
//   3. gate open: registered class, conformance to IOAudio2Device,
//      properties (device UID, is private, output streams, stream ID,
//      8-key format, controls levl / mute / dmut / slct), UNVERIFIED log
//      lines and the v3 config log
//   4. newUserClient: type 0 opens, other types refused, null handler
//   5. externalMethod selector 0..12, unknown selectors, wrong shapes
//      (selector 4: Q32.32 struct in; selector 8: N=1 struct in/out),
//      descriptor backed arguments, zero
//      allocation on the whole path
//   6. clientMemoryForType: status page (40 B, live wire bytes), stream
//      ring (65536 B, options 1), stream id mismatch, exchange / control
//      blocks refused, 0x80000004 refused, not ready after stop
//   7. registerNotificationPort: both overloads accepted, notes_sent
//      stays 0
//   8. lifecycle: clientClose (idempotent), stop, free, every allocation
//      released, no object left alive except the two OSBoolean singletons

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <pexpert/pexpert.h>
#include <mach/message.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "mock_iokit_host.h"
#include "QcomAudioNullSinkDriver.h"

using namespace qcom_audio_nullsink;
using namespace qcom_audio_nullsink_driver;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(int cond, const char *what, int line) {
  g_checks++;
  if (!cond) {
    g_failures++;
    std::printf("FAIL line %d: %s\n", line, what);
  }
}

#define CHECK(cond) check((cond) ? 1 : 0, #cond, __LINE__)

std::string propString(KimitkAudioNullSinkDevice *dev, const char *key) {
  OSObject *o = dev->getProperty(key);
  OSString *s = OSDynamicCast(OSString, o);
  if (s == nullptr) {
    return std::string("<missing>");
  }
  return std::string(s->getCStringNoCopy(), s->getLength());
}

bool propNumber(KimitkAudioNullSinkDevice *dev, const char *key,
                unsigned long long *value, unsigned int *bits) {
  OSNumber *n = OSDynamicCast(OSNumber, dev->getProperty(key));
  if (n == nullptr) {
    return false;
  }
  *value = n->unsignedLongLongValue();
  *bits = n->numberOfBits();
  return true;
}

bool propBool(KimitkAudioNullSinkDevice *dev, const char *key, bool *value) {
  OSBoolean *b = OSDynamicCast(OSBoolean, dev->getProperty(key));
  if (b == nullptr) {
    return false;
  }
  *value = b->getValue();
  return true;
}

OSArray *propArray(KimitkAudioNullSinkDevice *dev, const char *key) {
  return OSDynamicCast(OSArray, dev->getProperty(key));
}

OSDictionary *arrayDict(OSArray *arr, unsigned int index) {
  if (arr == nullptr) {
    return nullptr;
  }
  return OSDynamicCast(OSDictionary, arr->getObject(index));
}

unsigned long long dictU64(OSDictionary *d, const char *key) {
  if (d == nullptr) {
    return 0xdeadbeefull;
  }
  OSNumber *n = OSDynamicCast(OSNumber, d->getObject(key));
  return n == nullptr ? 0xdeadbeefull : n->unsignedLongLongValue();
}

unsigned int dictU32(OSDictionary *d, const char *key) {
  if (d == nullptr) {
    return 0xdeadbeefu;
  }
  OSNumber *n = OSDynamicCast(OSNumber, d->getObject(key));
  return n == nullptr ? 0xdeadbeefu : n->unsignedValue();
}

unsigned int dictBits(OSDictionary *d, const char *key) {
  if (d == nullptr) {
    return 0u;
  }
  OSNumber *n = OSDynamicCast(OSNumber, d->getObject(key));
  return n == nullptr ? 0u : n->numberOfBits();
}

std::string dictStr(OSDictionary *d, const char *key) {
  if (d == nullptr) {
    return std::string("<no dict>");
  }
  OSString *s = OSDynamicCast(OSString, d->getObject(key));
  if (s == nullptr) {
    return std::string("<missing>");
  }
  return std::string(s->getCStringNoCopy(), s->getLength());
}

/* ------------------------------------------------------------------ */
/* 1. gate decision                                                    */
/* ------------------------------------------------------------------ */

void testGateDecision() {
  BootArgOps ops;
  ops.parse = &PE_parse_boot_argn;
  ops.override_value = nullptr;
  ops.boot_args = nullptr;

  CHECK(gateOpenFromBootArg(nullptr) == 0);
  ops.parse = nullptr;
  CHECK(gateOpenFromBootArg(&ops) == 0);

  ops.override_value = "1";
  CHECK(gateOpenFromBootArg(&ops) == 1);
  ops.override_value = "0";
  CHECK(gateOpenFromBootArg(&ops) == 0);
  ops.override_value = "10";
  CHECK(gateOpenFromBootArg(&ops) == 0);
  ops.override_value = "";
  CHECK(gateOpenFromBootArg(&ops) == 0);
  ops.override_value = " 1";
  CHECK(gateOpenFromBootArg(&ops) == 0);
  /* override wins over a failing parser */
  ops.parse = nullptr;
  ops.override_value = "1";
  CHECK(gateOpenFromBootArg(&ops) == 1);

  ops.override_value = nullptr;
  ops.parse = &PE_parse_boot_argn;
  mock_reset_boot_arg();
  CHECK(gateOpenFromBootArg(&ops) == 0); /* absent */
  mock_set_boot_arg(kBootArg, 0, 1);
  CHECK(gateOpenFromBootArg(&ops) == 0); /* present, zero */
  mock_set_boot_arg(kBootArg, 1, 1);
  CHECK(gateOpenFromBootArg(&ops) == 1);
  mock_set_boot_arg(kBootArg, 7, 1);
  CHECK(gateOpenFromBootArg(&ops) == 1);
  mock_set_boot_arg("y35a_audio_nullsink_off", 1, 1);
  CHECK(gateOpenFromBootArg(&ops) == 0); /* wrong key */
  mock_reset_boot_arg();

  /* compact y35a_g bitmap: bit 5 opens only when the legacy key is absent */
  mock_reset_boot_arg();
  ops.boot_args = &PE_boot_args;
  mock_set_boot_line("y35a_g=20");
  CHECK(gateOpenFromBootArg(&ops) == 1);
  mock_set_boot_line("y35a_g=10");
  CHECK(gateOpenFromBootArg(&ops) == 0);
  mock_set_boot_line("y35a_g=20 y35a_audio_nullsink=0");
  CHECK(gateOpenFromBootArg(&ops) == 0);
  mock_set_boot_line("y35a_g=0 y35a_audio_nullsink=1");
  CHECK(gateOpenFromBootArg(&ops) == 1);
  mock_set_boot_line("y35a_g=20 y35a_g=10");
  CHECK(gateOpenFromBootArg(&ops) == 0);
  mock_set_boot_line("y35a_g=20 y35a_audio_nullsink=1 y35a_audio_nullsink=0");
  CHECK(gateOpenFromBootArg(&ops) == 0);
  mock_set_boot_line("y35a_g=zz");
  CHECK(gateOpenFromBootArg(&ops) == 0);
  mock_set_boot_line("");
  ops.boot_args = nullptr;
  mock_reset_boot_arg();
}

/* ------------------------------------------------------------------ */
/* 2. default off                                                      */
/* ------------------------------------------------------------------ */

void testDefaultOff() {
  resetLogBudgetsForTest(); /* fresh boot state */
  std::memset(&native_qcom_audio_stats, 0, sizeof(native_qcom_audio_stats));
  mock_reset_boot_arg();
  mock_log_clear();
  mock_reset_lifecycle_counters();
  mock_reset_alloc_counters();
  mock_reset_lock_counters();
  mock_reset_buf_counters();
  mock_reset_counters();

  const uint32_t newBefore = mock_new_total();
  uint32_t expectedLines = 0u;        /* closed-start lines written */
  uint32_t expectedSuppressed = 0u;   /* closed-start lines past the budget */
  uint32_t expectedClientLines = 0u;  /* client refusal lines written */

  for (int attempt = 0; attempt < 12; ++attempt) {
    if (attempt == 1) {
      mock_set_boot_arg(kBootArg, 0, 1); /* present but zero */
    } else if (attempt >= 2) {
      mock_set_boot_arg(kBootArg, 1, 0); /* wrong key / absent */
    }
    KimitkAudioNullSinkDevice *dev = new KimitkAudioNullSinkDevice;
    CHECK(dev != nullptr);
    CHECK(dev->init(nullptr));
    const uint32_t newAfterInit = mock_new_total();
    CHECK(newAfterInit == newBefore + static_cast<uint32_t>(attempt) + 1u);

    CHECK(!dev->start(nullptr));
    CHECK(dev->device() == nullptr);
    CHECK(dev->ringBytes() == nullptr);
    CHECK(dev->getProperty("device UID") == nullptr);
    CHECK(dev->getPropertyTable() == nullptr);
    CHECK(dev->startedLocked() == false);

    CHECK(mock_super_start_calls() == 0u);
    CHECK(mock_register_calls() == 0u);
    CHECK(mock_attach_calls() == 0u);
    CHECK(mock_iomalloc_total() == 0u);
    CHECK(mock_iolock_total() == 0u);
    CHECK(mock_buf_total() == 0u);
    /* only the device object itself was allocated: the earlier devices
     * were released, so the live count is the two OSBoolean singletons
     * plus the current device. */
    CHECK(mock_new_total() == newBefore + static_cast<uint32_t>(attempt) + 1u);
    CHECK(mock_new_live() == 3u);

    /* exactly one log line per closed attempt, capped at kLogLinesPerPhase;
     * the log also holds the client refusal lines of the earlier attempts */
    if (expectedLines < kLogLinesPerPhase) {
      expectedLines++;
    } else {
      expectedSuppressed++;
    }
    CHECK(mock_log_count() == expectedLines + expectedClientLines);
    CHECK(native_qcom_audio_stats.logs_written ==
          expectedLines + expectedClientLines);
    /* The start budget is 8 lines per boot: attempt 8 is the first
     * suppressed start line (expectedSuppressed already counts it). The
     * client refusal budget of 8 is spent at the same point, so from
     * attempt 9 on the previous round's client line is suppressed too:
     * +2 per round after attempt 8. */
    /* measured mid-attempt suppressed: 1 at attempt 8, 3 at 9, 5 at 10,
     * 7 at 11; expectedSuppressed is 1, 2, 3, 4 at the same points, so the
     * mid value is expectedSuppressed + (attempt - 8) */
    CHECK(native_qcom_audio_stats.logs_suppressed ==
          expectedSuppressed +
              (attempt >= 8 ? static_cast<uint32_t>(attempt - 8) : 0u));
    if (expectedLines > 0u) {
      CHECK(mock_log_contains("start gate closed") >= 1u);
      CHECK(std::strncmp(mock_log_line(0u), "Y35A-AUDIO: ", 12) == 0);
    }
    CHECK(native_qcom_audio_stats.start_calls ==
          static_cast<uint32_t>(attempt) + 1u);
    CHECK(native_qcom_audio_stats.gate_closed ==
          static_cast<uint32_t>(attempt) + 1u);
    CHECK(native_qcom_audio_stats.registered == 0u);
    CHECK(native_qcom_audio_stats.start_failures == 0u);
    if (attempt < 2) {
      CHECK(std::strcmp(mock_last_boot_arg_key(), kBootArg) == 0);
    }

    /* a closed device refuses user clients: one more budgeted line (own
     * client budget), nothing allocated */
    IOUserClient *uc = nullptr;
    CHECK(dev->newUserClient(0, nullptr, 0, &uc) == kIOReturnNotReady);
    CHECK(uc == nullptr);
    if (expectedClientLines < kLogLinesPerPhase) {
      expectedClientLines++;
    }
    CHECK(mock_log_count() == expectedLines + expectedClientLines);
    CHECK(native_qcom_audio_stats.logs_written ==
          expectedLines + expectedClientLines);
    CHECK(native_qcom_audio_stats.logs_suppressed ==
          expectedSuppressed + (static_cast<uint32_t>(attempt) + 1u -
                                expectedClientLines));
    CHECK(mock_log_contains("newUserClient refused") == expectedClientLines);
    CHECK(mock_new_live() == 3u);
    dev->release();
  }

  CHECK(native_qcom_audio_stats.client_open_refused == 12u);
  CHECK(native_qcom_audio_stats.client_open == 0u);
  CHECK(native_qcom_audio_stats.client_close == 0u);
  /* 8 closed-start lines + 8 client refusal lines; 4 + 4 suppressed */
  CHECK(native_qcom_audio_stats.logs_written == 2u * kLogLinesPerPhase);
  CHECK(native_qcom_audio_stats.logs_suppressed == 8u);
  /* the refusal lines are capped by the client budget, never spam */
  CHECK(mock_log_contains("newUserClient refused") == kLogLinesPerPhase);
  CHECK(mock_log_count() == 2u * kLogLinesPerPhase);

  /* every device object is gone */
  CHECK(mock_new_live() == 2u);
  CHECK(mock_iomalloc_live() == 0u);
  CHECK(mock_iolock_live() == 0u);
  CHECK(mock_buf_live() == 0u);
  mock_reset_boot_arg();
  mock_log_clear();
}

/* Number of log lines that start with `prefix` (in order). */
uint32_t logLinePrefixCount(const char *prefix) {
  uint32_t n = 0u;
  const size_t len = std::strlen(prefix);
  const uint32_t total = mock_log_count();
  for (uint32_t i = 0u; i < total; ++i) {
    if (std::strncmp(mock_log_line(i), prefix, len) == 0) {
      n++;
    }
  }
  return n;
}

/* ------------------------------------------------------------------ */
/* externalMethod argument builder                                     */
/* ------------------------------------------------------------------ */

struct SelArgs {
  IOExternalMethodArguments args;
  uint64_t scalarsIn[4];
  uint64_t scalarsOut[4];
  uint8_t structIn[64];
  uint8_t structOut[64];
  /* A non-zero count with a null pointer is a malformed call; the flag
   * keeps that pointer null across selCall() so the driver sees it. */
  bool nullScalarIn;
  bool nullScalarOut;
  bool nullStructIn;
  bool nullStructOut;
};

void selInit(SelArgs *s) {
  std::memset(s, 0, sizeof(*s));
  s->args.version = IOExternalMethodArguments::kIOExternalMethodArgumentsCurrentVersion;
}

IOReturn selCall(IOUserClient *uc, uint32_t selector, SelArgs *s) {
  s->args.selector = selector;
  s->args.scalarInput =
      (s->args.scalarInputCount && !s->nullScalarIn) ? s->scalarsIn : nullptr;
  s->args.scalarOutput =
      (s->args.scalarOutputCount && !s->nullScalarOut) ? s->scalarsOut : nullptr;
  s->args.structureInput =
      (s->args.structureInputSize && !s->nullStructIn) ? s->structIn : nullptr;
  s->args.structureOutput =
      (s->args.structureOutputSize && !s->nullStructOut) ? s->structOut : nullptr;
  return uc->externalMethod(selector, &s->args, nullptr, nullptr, nullptr);
}

void buildAsbd(uint8_t out[40], uint32_t flags, uint64_t rate) {
  std::memset(out, 0, 40);
  storeLe64(out + 0, rate);
  storeLe32(out + 8, kFourccLpcm);
  storeLe32(out + 12, flags);
  storeLe32(out + 16, kBytesPerPacket);
  storeLe32(out + 20, kFramesPerPacket);
  storeLe32(out + 24, kBytesPerFrame);
  storeLe32(out + 28, kChannelsPerFrame);
  storeLe32(out + 32, kBitsPerChannel);
}

void checkCvalWire(uint32_t controlId, uint32_t actualValue) {
  uint8_t wire[64] = {};
  uint8_t expected[64] = {
      0,0x11,0,0, 0x40,0,0,0, 0,0,0,0, 0x04,0x01,0,0,
      0,0,0,0, 0x6c,0x61,0x76,0x63, 0,0,0,0, 1,0,0,0,
      0,0,0,0, 0x6c,0x61,0x76,0x63, 0,0,0,0, 0,0,0,0,
      0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0};
  for (uint32_t i = 0u; i < 4u; ++i) {
    expected[32u+i] = static_cast<uint8_t>(controlId >> (8u*i));
    expected[40u+i] = static_cast<uint8_t>(actualValue >> (8u*i));
  }
  int32_t option = 0;
  uint32_t timeout = 1u;
  CHECK(mock_note_copy(0u, wire, sizeof(wire), &option, &timeout) == 64u);
  for (uint32_t i = 0u; i < sizeof(wire); ++i) { CHECK(wire[i] == expected[i]); }
  CHECK(option == MACH_SEND_TIMEOUT);
  CHECK(timeout == MACH_MSG_TIMEOUT_NONE);
  uint8_t kernel[72] = {};
  CHECK(mock_note_kernel_copy(0u, kernel, sizeof(kernel)) == 72u);
  CHECK(loadLe32(kernel) == 19u && loadLe32(kernel + 4u) == 72u);
  CHECK(loadLe64(kernel + 8u) == 0x104u && loadLe64(kernel + 16u) == 0u);
  CHECK(loadLe32(kernel + 24u) == 0u && loadLe32(kernel + 28u) == kNoteCval);
  for (uint32_t i = 24u; i < sizeof(wire); ++i) { CHECK(kernel[i+8u] == expected[i]); }
}

void testColdStartAbi() {
  /* Deliberately first: never reset driver log budgets on this path. */
  mock_set_boot_arg(kBootArg, 1, 1);
  KimitkAudioNullSinkDevice *dev = new KimitkAudioNullSinkDevice;
  CHECK(dev->init(nullptr));
  CHECK(dev->start(nullptr));
  CHECK(mock_log_contains("start ok") == 1u);
  IOUserClient *uc = nullptr;
  CHECK(dev->newUserClient(0, nullptr, 0, &uc) == kIOReturnSuccess);
  CHECK(uc != nullptr);
  if (uc != nullptr) {
    CHECK(uc->registerNotificationPort(0x104u, 0u, io_user_reference_t(0)) == kIOReturnSuccess);
    SelArgs s;
    selInit(&s);
    s.args.structureInputSize = 8u;
    s.args.structureOutputSize = 4u;
    storeLe32(s.structIn, kControlLevelId);
    storeLe32(s.structIn + 4u, 37u);
    mock_note_clear();
    CHECK(selCall(uc, kSelectorSetControlValueExtended, &s) == kIOReturnSuccess);
    CHECK(loadLe32(s.structOut) == 37u);
    checkCvalWire(kControlLevelId, 37u);
    CHECK(mock_log_contains("start ok") == 1u);
    CHECK(uc->clientClose() == kIOReturnSuccess);
    uc->release();
  }
  dev->stop(nullptr);
  dev->release();
  mock_note_clear();
  mock_log_clear();
  mock_reset_boot_arg();
  CHECK(mock_iomalloc_live() == 0u && mock_iolock_live() == 0u && mock_buf_live() == 0u);
}

/* ------------------------------------------------------------------ */
/* 3..8. gate open                                                     */
/* ------------------------------------------------------------------ */

void testEnabled() {
  /* Same boot as testDefaultOff(): the start budget of 8 lines per boot is
   * already spent by the closed-gate attempts, so the start ok line of
   * this start is suppressed (1 line). The once-per-boot UNVERIFIED block
   * and the v3 config block stay. */
  mock_log_clear();
  const uint32_t suppressedBefore = native_qcom_audio_stats.logs_suppressed;
  std::memset(&native_qcom_audio_stats, 0, sizeof(native_qcom_audio_stats));
  native_qcom_audio_stats.logs_suppressed = suppressedBefore;
  mock_reset_boot_arg();
  mock_set_boot_arg(kBootArg, 1, 1);
  mock_log_clear();
  mock_reset_lifecycle_counters();
  mock_reset_alloc_counters();
  mock_reset_lock_counters();
  mock_reset_buf_counters();
  mock_reset_counters();

  /* ---- 3. start: registration and properties ---- */
  KimitkAudioNullSinkDevice *dev = new KimitkAudioNullSinkDevice;
  CHECK(dev != nullptr);
  CHECK(dev->init(nullptr));
  CHECK(!dev->startedLocked());
  CHECK(dev->start(nullptr));
  CHECK(dev->startedLocked());
  CHECK(native_qcom_audio_stats.start_calls == 1u);
  CHECK(native_qcom_audio_stats.gate_closed == 0u);
  CHECK(native_qcom_audio_stats.registered == 1u);
  CHECK(native_qcom_audio_stats.start_failures == 0u);
  CHECK(mock_super_start_calls() == 1u);
  CHECK(mock_register_calls() == 1u);
  CHECK(std::strcmp(mock_last_registered_class(), "KimitkAudioNullSinkDevice") == 0);
  CHECK(mock_object_conforms(dev, "KimitkAudioNullSinkDevice"));
  CHECK(mock_object_conforms(dev, "IOAudio2Device"));
  CHECK(mock_object_conforms(dev, "IOService"));
  CHECK(std::strcmp(dev->getMetaClass()->name, "KimitkAudioNullSinkDevice") == 0);
  CHECK(mock_meta_class("IOAudio2Device") != nullptr);

  /* allocations: one lock, two ring buffers (output + input), one status
   * shared page, one Device (3 IOBufferMemoryDescriptors total) */
  CHECK(mock_iolock_total() == 2u); /* _lock + _pumpLock */
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  /* bridge=1: wirePcmBridge() adds one IOMalloc of 98480 B (bridge 176 B +
   * playback ring 65536 B + capture ring 32768 B), so Device + bridge = 2. */
  CHECK(mock_iomalloc_total() == 2u);
#else
  CHECK(mock_iomalloc_total() == 1u);
#endif
  CHECK(mock_buf_total() == 3u);

  Device *core = dev->device();
  CHECK(core != nullptr);
  if (core != nullptr) {
    CHECK(core->magic == kDeviceMagic);
    CHECK(core->gated == 1u);
    CHECK(core->layout == kStatusV2Bytes);
    CHECK(core->sink.stream_id == kDefaultStreamId);
    CHECK(core->sink.ring == dev->ringBytes());
    CHECK(core->sink.ring_frames == kIoBufferFrameSize);
    CHECK(core->io_buffer_frame_size == kIoBufferFrameSize);
    CHECK(core->exchange_block_id == 5u);
    CHECK(core->control_block_id == 7u);
    CHECK(core->config.output_stream_id == kDefaultStreamId);
    CHECK(core->config.level_id == kControlLevelId);
    CHECK(core->config.mute_id == kControlMuteId);
    CHECK(core->config.data_mute_id == kControlDataMuteId);
  }
  CHECK(dev->ringBytes() != nullptr);
  CHECK(dev->inputRingBytes() != nullptr);
  CHECK(dev->outputStreamId() == kDefaultStreamId);
  CHECK(dev->inputStreamId() == kDefaultInputStreamId);
  /* input ring is zero-filled safe silence (no fabricated ADC data) */
  if (dev->inputRingBytes() != nullptr) {
    uint32_t nonzero = 0u;
    for (uint32_t i = 0u; i < kInputRingBytes; ++i) {
      if (dev->inputRingBytes()[i] != 0u) {
        nonzero++;
      }
    }
    CHECK(nonzero == 0u);
  }

  /* device properties */
  CHECK(propString(dev, "device UID") == "com.kimitk.QcomAudioNullSinkV3");
  bool isPrivate = true;
  CHECK(propBool(dev, "is private", &isPrivate));
  CHECK(!isPrivate);
  unsigned long long num = 0;
  unsigned int bits = 0;
  CHECK(propNumber(dev, "transport type", &num, &bits));
  CHECK(num == kTransportTypeNull && bits == 32u);
  CHECK(num == 0x6e756c6cu);
  CHECK(propNumber(dev, "io buffer frame size", &num, &bits));
  CHECK(num == kIoBufferFrameSize && bits == 32u);
  bool running = true;
  CHECK(propBool(dev, "is running", &running));
  CHECK(!running);
  CHECK(dev->getProperty("class") == nullptr);
  CHECK(dev->getProperty("sample rate") == nullptr);
  CHECK(dev->getProperty("engine running") == nullptr);
  CHECK(dev->getPropertyTable() != nullptr);
  CHECK(dev->getPropertyTable()->getCount() == 8u);

  /* output streams */
  OSArray *streams = propArray(dev, "output streams");
  CHECK(streams != nullptr);
  CHECK(streams != nullptr && streams->getCount() == 1u);
  OSDictionary *stream = arrayDict(streams, 0u);
  CHECK(stream != nullptr);
  CHECK(stream != nullptr && stream->getCount() == 6u);
  CHECK(dictU32(stream, "stream ID") == kDefaultStreamId);
  CHECK(dictBits(stream, "stream ID") == 32u);
  CHECK(dictU32(stream, "buffer mapping options") == kDefaultBufferMappingOptions);
  CHECK(dictU32(stream, "starting channel") == 1u);
  CHECK(dictU32(stream, "terminal type") == kFourccIspk);
  CHECK(dictBits(stream, "terminal type") == 32u);
  CHECK(OSDynamicCast(OSString, stream == nullptr ? nullptr
                                                  : stream->getObject("terminal type")) == nullptr);

  OSArray *formats = OSDynamicCast(OSArray, stream == nullptr ? nullptr
                                                              : stream->getObject("available formats"));
  CHECK(formats != nullptr && formats->getCount() == 1u);
  OSDictionary *fmt = arrayDict(formats, 0u);
  CHECK(fmt != nullptr);
  CHECK(fmt != nullptr && fmt->getCount() == 9u);
  /* available formats uses 9-key ReadStreamFormatRangeDict (Q32.32 min/max). */
  CHECK(dictU64(fmt, "min sample rate") == sampleRateQ32(kSampleRateHz));
  CHECK(dictU64(fmt, "max sample rate") == sampleRateQ32(kSampleRateHz));
  CHECK(dictBits(fmt, "min sample rate") == 64u);
  CHECK(dictBits(fmt, "max sample rate") == 64u);
  CHECK(fmt != nullptr && fmt->getObject("sample rate") == nullptr);
  CHECK(dictU32(fmt, "format ID") == kFourccLpcm);
  CHECK(dictBits(fmt, "format ID") == 32u);
  CHECK(OSDynamicCast(OSString, fmt == nullptr ? nullptr
                                               : fmt->getObject("format ID")) == nullptr);
  CHECK(dictU32(fmt, "format flags") == kFormatFlags);
  CHECK(dictBits(fmt, "format flags") == 32u);
  CHECK(dictU32(fmt, "bytes per packet") == kBytesPerPacket);
  CHECK(dictU32(fmt, "frames per packet") == kFramesPerPacket);
  CHECK(dictU32(fmt, "bytes per frame") == kBytesPerFrame);
  CHECK(dictU32(fmt, "channels per frame") == kChannelsPerFrame);
  CHECK(dictU32(fmt, "bits per channel") == kBitsPerChannel);

  OSDictionary *cur = OSDynamicCast(OSDictionary,
      stream == nullptr ? nullptr : stream->getObject("current format"));
  CHECK(cur != nullptr && cur->getCount() == 8u);
  CHECK(dictU64(cur, "sample rate") == sampleRateQ32(kSampleRateHz));
  CHECK(dictBits(cur, "sample rate") == 64u);
  CHECK(dictU32(cur, "format ID") == kFourccLpcm);
  CHECK(dictBits(cur, "format ID") == 32u);
  CHECK(OSDynamicCast(OSString, cur == nullptr ? nullptr
                                               : cur->getObject("format ID")) == nullptr);
  CHECK(dictU32(cur, "format flags") == kFormatFlags);
  CHECK(dictU32(cur, "bytes per packet") == kBytesPerPacket);
  CHECK(dictU32(cur, "frames per packet") == kFramesPerPacket);
  CHECK(dictU32(cur, "bytes per frame") == kBytesPerFrame);
  CHECK(dictU32(cur, "channels per frame") == kChannelsPerFrame);
  CHECK(dictU32(cur, "bits per channel") == kBitsPerChannel);

  /* input streams: 1ch 48 kHz 16-bit PCM, terminal type imic */
  OSArray *inStreams = propArray(dev, "input streams");
  CHECK(inStreams != nullptr && inStreams->getCount() == 1u);
  OSDictionary *inStream = arrayDict(inStreams, 0u);
  CHECK(inStream != nullptr && inStream->getCount() == 6u);
  CHECK(dictU32(inStream, "stream ID") == kDefaultInputStreamId);
  CHECK(dictBits(inStream, "stream ID") == 32u);
  CHECK(dictU32(inStream, "buffer mapping options") == kDefaultBufferMappingOptions);
  CHECK(dictU32(inStream, "starting channel") == 1u);
  CHECK(dictU32(inStream, "terminal type") == kFourccImic);
  CHECK(dictBits(inStream, "terminal type") == 32u);
  OSArray *inFormats = OSDynamicCast(OSArray, inStream == nullptr ? nullptr
                                                                  : inStream->getObject("available formats"));
  CHECK(inFormats != nullptr && inFormats->getCount() == 1u);
  OSDictionary *inFmt = arrayDict(inFormats, 0u);
  CHECK(inFmt != nullptr && inFmt->getCount() == 9u);
  CHECK(dictU64(inFmt, "min sample rate") == sampleRateQ32(kSampleRateHz));
  CHECK(dictU64(inFmt, "max sample rate") == sampleRateQ32(kSampleRateHz));
  CHECK(dictU32(inFmt, "format ID") == kFourccLpcm);
  CHECK(dictBits(inFmt, "format ID") == 32u);
  CHECK(dictU32(inFmt, "bytes per packet") == kInputBytesPerFrame);
  CHECK(dictU32(inFmt, "bytes per frame") == kInputBytesPerFrame);
  CHECK(dictU32(inFmt, "channels per frame") == kInputChannelsPerFrame);
  CHECK(dictU32(inFmt, "bits per channel") == kBitsPerChannel);
  OSDictionary *inCur = OSDynamicCast(OSDictionary,
      inStream == nullptr ? nullptr : inStream->getObject("current format"));
  CHECK(inCur != nullptr && inCur->getCount() == 8u);
  CHECK(dictU64(inCur, "sample rate") == sampleRateQ32(kSampleRateHz));
  CHECK(dictU32(inCur, "format ID") == kFourccLpcm);
  CHECK(dictU32(inCur, "bytes per frame") == kInputBytesPerFrame);
  CHECK(dictU32(inCur, "channels per frame") == kInputChannelsPerFrame);

  /* controls: levl 305, mute 303, dmut 304, slct 316 (all FourCCs SInt32) */
  OSArray *controls = propArray(dev, "controls");
  CHECK(controls != nullptr && controls->getCount() == 4u);
  OSDictionary *c0 = arrayDict(controls, 0u);
  CHECK(c0 != nullptr && c0->getCount() == 9u);
  CHECK(dictU32(c0, "control ID") == kControlLevelId);
  CHECK(dictU32(c0, "class") == kFourccLevl && dictBits(c0, "class") == 32u);
  CHECK(OSDynamicCast(OSString, c0 == nullptr ? nullptr : c0->getObject("class")) == nullptr);
  CHECK(dictU32(c0, "base class") == kFourccVlme && dictBits(c0, "base class") == 32u);
  CHECK(dictU32(c0, "scope") == kFourccOutp && dictBits(c0, "scope") == 32u);
  CHECK(dictU32(c0, "element") == 0u);
  CHECK(OSDynamicCast(OSDictionary,
      c0 == nullptr ? nullptr : c0->getObject("range map")) == nullptr);
  OSArray *rmArr = OSDynamicCast(OSArray,
      c0 == nullptr ? nullptr : c0->getObject("range map"));
  CHECK(rmArr != nullptr && rmArr->getCount() == 1u);
  OSDictionary *rm = arrayDict(rmArr, 0u);
  CHECK(rm != nullptr && rm->getCount() == 4u);
  CHECK(dictU32(rm, "start int value") == 0u);
  CHECK(dictU64(rm, "start db value") == static_cast<uint64_t>(kDbFloorQ32));
  CHECK(dictBits(rm, "start db value") == 64u);
  CHECK(dictU32(rm, "integer steps") == kVolumeMax);
  CHECK(dictU64(rm, "db per step") == static_cast<uint64_t>(kDbPerStepQ32));
  /* 16G102 CoreAudio getters read these three SInt32 keys and throw when
   * any is absent: 0x1842e7ecc (value), 0x1842e80c4 (minimum value),
   * 0x1842e823c (maximum value). */
  CHECK(dictU32(c0, "value") == kVolumeMax && dictBits(c0, "value") == 32u);
  CHECK(dictU32(c0, "minimum value") == 0u &&
        dictBits(c0, "minimum value") == 32u);
  CHECK(dictU32(c0, "maximum value") == kVolumeMax &&
        dictBits(c0, "maximum value") == 32u);
  CHECK(OSDynamicCast(OSString, c0 == nullptr ? nullptr
                                              : c0->getObject("value")) == nullptr);

  OSDictionary *c1 = arrayDict(controls, 1u);
  CHECK(c1 != nullptr && c1->getCount() == 5u);
  CHECK(dictU32(c1, "control ID") == kControlMuteId);
  CHECK(dictU32(c1, "class") == kFourccMute && dictBits(c1, "class") == 32u);
  CHECK(dictU32(c1, "base class") == kFourccTogl && dictBits(c1, "base class") == 32u);
  CHECK(dictU32(c1, "scope") == kFourccOutp && dictBits(c1, "scope") == 32u);

  OSDictionary *c2 = arrayDict(controls, 2u);
  CHECK(c2 != nullptr && c2->getCount() == 5u);
  CHECK(dictU32(c2, "control ID") == kControlDataMuteId);
  CHECK(dictU32(c2, "class") == kFourccDmut && dictBits(c2, "class") == 32u);
  CHECK(dictU32(c2, "base class") == kFourccTogl && dictBits(c2, "base class") == 32u);
  CHECK(dictU32(c2, "scope") == kFourccOutp && dictBits(c2, "scope") == 32u);

  OSDictionary *c3 = arrayDict(controls, 3u);
  CHECK(c3 != nullptr && c3->getCount() == 6u);
  CHECK(dictU32(c3, "control ID") == 316u);
  CHECK(dictU32(c3, "class") == kFourccSlct && dictBits(c3, "class") == 32u);
  CHECK(dictU32(c3, "base class") == kFourccSlct && dictBits(c3, "base class") == 32u);
  CHECK(dictU32(c3, "scope") == kFourccGlob && dictBits(c3, "scope") == 32u);
  OSArray *sels = OSDynamicCast(OSArray,
      c3 == nullptr ? nullptr : c3->getObject("selectors"));
  CHECK(sels != nullptr && sels->getCount() == 2u);
  OSDictionary *s0 = arrayDict(sels, 0u);
  OSDictionary *s1 = arrayDict(sels, 1u);
  CHECK(dictU32(s0, "value") == kFourccDsrC && dictBits(s0, "value") == 32u &&
        OSDynamicCast(OSString, s0 == nullptr ? nullptr : s0->getObject("value")) == nullptr &&
        dictStr(s0, "name") == "Data Source" && dictU32(s0, "kind") == 0u);
  CHECK(dictU32(s1, "value") == kFourccSpkr && dictBits(s1, "value") == 32u &&
        OSDynamicCast(OSString, s1 == nullptr ? nullptr : s1->getObject("value")) == nullptr &&
        dictStr(s1, "name") == "Speaker" && dictU32(s1, "kind") == 0u);

  /* P1/P2 start log on this boot: 1 budget-raised line (selector
   * failure / client / 4CC note / memory / runtime budgets 8 -> 32 and
   * the selector statistics budget 8 -> 64), the 7 once-per-boot
   * UNVERIFIED lines and 15 v3 config lines; start ok is suppressed by
   * the spent start budget (1 line). */
  CHECK(mock_log_count() == 23u);
  /* line 0 is the tail of the budget line split by the config log writer */
  CHECK(std::strstr(mock_log_line(0u), "log budget raised to 32 lines") != nullptr);
  CHECK(mock_log_contains("log budget raised to 32 lines") == 1u);
  CHECK(mock_log_contains("selector statistics log budget raised to 64 lines") == 1u);
  CHECK(mock_log_contains("start ok") == 0u);
  CHECK(mock_log_contains("UNVERIFIED registration") == 1u);
  CHECK(mock_log_contains("UNVERIFIED Engine Running") == 1u);
  CHECK(mock_log_contains("UNVERIFIED 4CC notifications") == 1u);
  CHECK(mock_log_contains("UNVERIFIED selectors") == 1u);
  CHECK(mock_log_contains("UNVERIFIED transport type") == 1u);
  CHECK(mock_log_contains("UNVERIFIED ASBD wire layout") == 1u);
  CHECK(mock_log_contains("UNVERIFIED pump") == 1u);
  CHECK(mock_log_contains("gate=1") == 1u);
  CHECK(mock_log_contains("status_layout=40") == 1u);
  CHECK(mock_log_contains("level_id=305") == 1u);
  CHECK(mock_log_contains("mute_id=303") == 1u);
  CHECK(mock_log_contains("data_mute_id=304") == 1u);
  CHECK(mock_log_contains("output_stream_id=2") == 1u);
  CHECK(mock_log_contains("input_stream_id=1") == 1u);
  CHECK(mock_log_contains("format_flags=2147483652") == 1u);
  CHECK(mock_log_contains("map_stream_base=268435456") == 1u);
  CHECK(mock_log_contains("map_exchange_base=536870912") == 1u);
  CHECK(mock_log_contains("map_control_base=805306368") == 1u);
  CHECK(mock_log_contains("mute_class=mute") == 1u);
  CHECK(mock_log_contains("buffer_mapping_options=1") == 1u);
  CHECK(mock_log_contains("pump_period_us=10000") == 1u);
  CHECK(mock_log_contains("device_uid=com.kimitk.QcomAudioNullSinkV3") == 1u);
  CHECK(native_qcom_audio_stats.logs_written == 23u);
  CHECK(native_qcom_audio_stats.logs_suppressed == suppressedBefore + 1u);

  /* P2 (v4): start() MUST NOT create a work loop or arm the pump timer
   * before ml_processor_register / IOCPUInterruptController. The pump
   * starts lazily only when deviceStart or SetStreamActive is called. */
  CHECK(native_qcom_audio_stats.pump_started == 0u);
  CHECK(native_qcom_audio_stats.pump_start_failures == 0u);
  CHECK(!dev->pumpArmed());
  CHECK(dev->pumpTicks() == 0u);
  CHECK(mock_timer_live() == 0u);
  CHECK(mock_workloop_live() == 0u);
  CHECK(mock_timer_add_calls() == 0u);
  CHECK(mock_timer_settimeout_calls() == 0u);
  CHECK(mock_timer_settimeout_us_total() == 0u);

  const uint32_t suppressedAfterFirstStart = native_qcom_audio_stats.logs_suppressed;

  /* a second start on the same boot: the UNVERIFIED block is not repeated */
  {
    KimitkAudioNullSinkDevice *dev2 = new KimitkAudioNullSinkDevice;
    CHECK(dev2 != nullptr);
    CHECK(dev2->init(nullptr));
    CHECK(dev2->start(nullptr));
    CHECK(mock_log_contains("UNVERIFIED registration") == 1u);
    /* the second start on the same boot adds exactly 8 suppressed lines:
     * the 7 once-per-boot UNVERIFIED block lines (logOnce, not repeated)
     * plus the start ok line (the 8-line start budget is spent). The
     * budget raise does not log again (caps are already at 32 / 64), and
     * the v3 config block (15 lines, outside the budgets, as at HEAD)
     * prints again. No timer is created in start(). */
    CHECK(native_qcom_audio_stats.logs_suppressed == suppressedAfterFirstStart + 8u);
    CHECK(mock_log_count() == 23u + 15u);
    CHECK(mock_log_contains("gate=1") == 2u);
    CHECK(native_qcom_audio_stats.registered == 2u);
    CHECK(native_qcom_audio_stats.pump_started == 0u);
    CHECK(mock_timer_live() == 0u);
    CHECK(mock_workloop_live() == 0u);
    dev2->stop(nullptr);
    CHECK(mock_timer_live() == 0u);
    CHECK(mock_timer_cancel_calls() == 0u);
    CHECK(mock_timer_remove_calls() == 0u);
    CHECK(native_qcom_audio_stats.pump_stopped == 0u);
    dev2->release();
    /* dev2 added 99 objects (no timer, no work loop) and freed them all;
     * the live count returns to the 102 of dev1. */
    CHECK(mock_new_live() == 105u);
  }
  mock_reset_lifecycle_counters();
  mock_log_clear();
  const uint32_t allocBase = mock_iomalloc_total();
  const uint32_t newBase = mock_new_total();
  const uint32_t bufBase = mock_buf_total();
  const uint32_t lockBase = mock_iolock_total();

  /* ---- 4. newUserClient ---- */
  {
    IOUserClient *uc = nullptr;
    CHECK(dev->newUserClient(0, nullptr, 0, nullptr) == kIOReturnBadArgument);
    CHECK(dev->newUserClient(0, nullptr, 1, &uc) == kIOReturnUnsupported);
    CHECK(uc == nullptr);
    CHECK(native_qcom_audio_stats.client_open_refused == 1u);
    CHECK(native_qcom_audio_stats.client_open == 0u);

    /* the 5-argument form delegates to the 4-argument form */
    CHECK(dev->newUserClient(0, nullptr, 0, nullptr, &uc) == kIOReturnSuccess);
    CHECK(uc != nullptr);
    CHECK(OSDynamicCast(KimitkAudioNullSinkUserClient, uc) != nullptr);
    CHECK(mock_object_conforms(uc, "KimitkAudioNullSinkUserClient"));
    CHECK(mock_object_conforms(uc, "IOAudio2DeviceUserClient"));
    CHECK(mock_object_conforms(uc, "IOUserClient"));
    CHECK(native_qcom_audio_stats.client_open == 1u);
    CHECK(mock_attach_calls() == 1u);
    CHECK(mock_super_start_calls() == 1u);
    CHECK(dev->clients() == 1u);
    CHECK(mock_log_contains("newUserClient ok type 0") == 1u);
    /* this client is closed and released here; only the outer client
     * below stays open for the selector and memory tests */
    if (uc != nullptr) {
      CHECK(uc->clientClose() == kIOReturnSuccess);
      CHECK(dev->clients() == 0u);
      CHECK(native_qcom_audio_stats.client_close == 1u);
      uc->release();
    }
  }
  IOUserClient *uc = nullptr;
  CHECK(dev->newUserClient(0, nullptr, 0, &uc) == kIOReturnSuccess);
  CHECK(uc != nullptr);
  if (uc == nullptr) {
    return;
  }

  /* ---- 7. registerNotificationPort: P3, port saved and armed, nothing
   * sent at registration time ---- */
  {
    const uint32_t before = mock_new_total();
    KimitkAudioNullSinkUserClient *nuc =
        OSDynamicCast(KimitkAudioNullSinkUserClient, uc);
    CHECK(nuc != nullptr);
    CHECK(mock_note_count() == 0u);
    CHECK(uc->registerNotificationPort(MACH_PORT_NULL, 0u,
                                       static_cast<io_user_reference_t>(0u)) ==
          kIOReturnBadArgument);
    CHECK(nuc != nullptr && nuc->notifyPort() == MACH_PORT_NULL);
    CHECK(uc->registerNotificationPort(0x103u, 2u,
                                       static_cast<io_user_reference_t>(9u)) ==
          kIOReturnSuccess);
    CHECK(nuc != nullptr && nuc->notifyPort() == 0x103u);
    CHECK(nuc != nullptr && nuc->notifyType() == 2u);
    CHECK(native_qcom_audio_stats.notify_ports == 2u);
    CHECK(native_qcom_audio_stats.notes_sent == 0u);
    CHECK(mock_note_count() == 0u);
    CHECK(mock_new_total() == before);
    /* client budget (8 lines): 1 type refusal + 1 client open + 1 refusal
     * line + 1 port line = 4, so both are logged */
    CHECK(mock_log_contains("registerNotificationPort accepted") == 1u);
    CHECK(mock_log_contains("port_set=1") == 1u);
    /* the LP64 overload saves the port as well */
    CHECK(uc->registerNotificationPort(0x104u, 3u,
                                       static_cast<UInt32>(9u)) ==
          kIOReturnSuccess);
    CHECK(nuc != nullptr && nuc->notifyPort() == 0x104u);
    CHECK(mock_log_contains("registerNotificationPort accepted") == 2u);
  }

  /* ---- 6. clientMemoryForType ---- */
  {
    IOOptionBits options = 0x5a5a;
    IOMemoryDescriptor *mem = nullptr;

    CHECK(uc->clientMemoryForType(0u, &options, nullptr) == kIOReturnBadArgument);

    /* status page: kernel/user shared IOBufferMemoryDescriptor hosting 40 B live wire bytes */
    CHECK(uc->clientMemoryForType(0u, &options, &mem) == kIOReturnSuccess);
    CHECK(mem != nullptr);
    CHECK(options == 0);
    if (mem != nullptr) {
      CHECK(OSDynamicCast(IOBufferMemoryDescriptor, mem) != nullptr);
      CHECK(mem->getLength() >= kStatusV2Bytes);
      CHECK(mem->getDirection() == kIODirectionInOut);
      uint8_t *wire = static_cast<uint8_t *>(mem->getBytesNoCopy());
      CHECK(wire != nullptr);
      if (wire != nullptr && core != nullptr) {
        CHECK(wire == core->status_mapped->wire);
        CHECK(wire != core->status.wire);
        CHECK(loadLe64(wire + 0x10) % 2u == 0u); /* even seed after publish */
        /* the HAL write-back lands in the core's live status page */
        storeLe64(wire + 0x18, 0x1122334455667788ull);
        storeLe64(wire + 0x20, 0x0fedcba987654321ull);
        StatusRead r;
        CHECK(qcomAudioNullSinkStatusRead(core, &r) == kOk);
        CHECK(r.position_a == 0x1122334455667788ull);
        CHECK(r.position_b == 0x0fedcba987654321ull);
        CHECK(r.seed % 2u == 0u);
      }
      mem->release();
    }
    CHECK(native_qcom_audio_stats.memory_maps[0] == 1u);
    /* options pointer may be null */
    mem = nullptr;
    CHECK(uc->clientMemoryForType(0u, nullptr, &mem) == kIOReturnSuccess);
    CHECK(mem != nullptr && mem->getLength() >= kStatusV2Bytes);
    if (mem != nullptr) {
      mem->release();
    }
    CHECK(native_qcom_audio_stats.memory_maps[0] == 2u);

    /* stream ring: 65536 B static buffer, options from the stream dict */
    options = 0x5a5a;
    mem = nullptr;
    CHECK(uc->clientMemoryForType(streamMemType(kDefaultStreamId), &options, &mem) ==
          kIOReturnSuccess);
    CHECK(mem != nullptr);
    CHECK(options == static_cast<IOOptionBits>(kDefaultBufferMappingOptions));
    if (mem != nullptr) {
      CHECK(mem->getLength() == kRingBytes);
      CHECK(mem->getBytesNoCopy() == dev->ringBytes());
      mem->release();
    }
    CHECK(native_qcom_audio_stats.memory_maps[1] == 1u);
    CHECK(mock_log_contains("stream ring mapped") == 1u);

    /* input stream ring: 32768 B zero-filled silence buffer */
    options = 0x5a5a;
    mem = nullptr;
    CHECK(uc->clientMemoryForType(streamMemType(kDefaultInputStreamId), &options, &mem) ==
          kIOReturnSuccess);
    CHECK(mem != nullptr);
    CHECK(options == static_cast<IOOptionBits>(kDefaultBufferMappingOptions));
    if (mem != nullptr) {
      CHECK(mem->getLength() == kInputRingBytes);
      CHECK(mem->getBytesNoCopy() == dev->inputRingBytes());
      mem->release();
    }
    CHECK(native_qcom_audio_stats.memory_maps[1] == 2u);

    /* other stream id: refused */
    options = 0x5a5a;
    mem = reinterpret_cast<IOMemoryDescriptor *>(0x1);
    CHECK(uc->clientMemoryForType(streamMemType(3u), &options, &mem) ==
          kIOReturnNotFound);
    CHECK(mem == nullptr);

    /* exchange and control blocks: no backing buffer in v3, refused */
    const uint32_t refusedBefore = native_qcom_audio_stats.memory_refused;
    CHECK(uc->clientMemoryForType(exchangeMemType(5u), &options, &mem) ==
          kIOReturnUnsupported);
    CHECK(uc->clientMemoryForType(controlMemType(7u), &options, &mem) ==
          kIOReturnUnsupported);
    CHECK(uc->clientMemoryForType(exchangeMemType(0u), &options, &mem) ==
          kIOReturnUnsupported);
    CHECK(uc->clientMemoryForType(controlMemType(0u), &options, &mem) ==
          kIOReturnUnsupported);
    /* 0x80000004 is a format flags value, never a memoryType */
    CHECK(uc->clientMemoryForType(0x80000004u, &options, &mem) ==
          kIOReturnUnsupported);
    CHECK(uc->clientMemoryForType(0x40000000u, &options, &mem) ==
          kIOReturnUnsupported);
    CHECK(uc->clientMemoryForType(0xffffffffu, &options, &mem) ==
          kIOReturnUnsupported);
    CHECK(mem == nullptr);
    CHECK(native_qcom_audio_stats.memory_refused == refusedBefore + 7u);
    CHECK(native_qcom_audio_stats.memory_maps[2] == 0u);
    CHECK(native_qcom_audio_stats.memory_maps[3] == 0u);
  }

  /* ---- 5. externalMethod selector 0..12 ---- */
  {
    SelArgs s;

    /* selector 0: start */
    selInit(&s);
    CHECK(selCall(uc, kSelectorStart, &s) == kIOReturnSuccess);
    CHECK(core != nullptr && core->start_calls == 1u);
    CHECK(core != nullptr && core->notifications == 1u);
    CHECK(core != nullptr && core->sink.started == 1u);
    CHECK(dev->pumpArmed());
    CHECK(native_qcom_audio_stats.pump_started == 1u);
    CHECK(mock_timer_live() == 1u);
    CHECK(mock_workloop_live() == 1u);
    CHECK(mock_log_contains("selector 0 ok, semantics UNVERIFIED") == 1u);

    /* selector 1: end */
    selInit(&s);
    CHECK(selCall(uc, kSelectorEnd, &s) == kIOReturnSuccess);
    CHECK(core != nullptr && core->end_calls == 1u);
    CHECK(core != nullptr && core->sink.started == 0u);
    CHECK(!dev->pumpArmed());
    CHECK(native_qcom_audio_stats.pump_stopped == 1u);
    CHECK(mock_timer_live() == 0u);
    CHECK(mock_workloop_live() == 0u);
    CHECK(mock_log_contains("selector 1 ok, semantics UNVERIFIED") == 1u);

    /* selector 2: setControlValue {control_id, value} -> new value */
    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = kControlLevelId;
    s.scalarsIn[1] = 50u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnSuccess);
    CHECK(s.scalarsOut[0] == 50u);
    CHECK(core != nullptr && deviceLevel(core) == 50u);

    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = kControlMuteId;
    s.scalarsIn[1] = 1u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnSuccess);
    CHECK(s.scalarsOut[0] == 1u);
    CHECK(core != nullptr && core->sink.volume.muted == 1u);

    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = kControlDataMuteId;
    s.scalarsIn[1] = 1u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnSuccess);
    CHECK(s.scalarsOut[0] == 1u);

    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = 999u;
    s.scalarsIn[1] = 0u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnNotFound);

    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = kControlLevelId;
    s.scalarsIn[1] = 101u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnBadArgument);

    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = kControlMuteId;
    s.scalarsIn[1] = 2u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnBadArgument);

    /* restore: level 100, unmuted */
    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = kControlLevelId;
    s.scalarsIn[1] = 100u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnSuccess);
    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = kControlMuteId;
    s.scalarsIn[1] = 0u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnSuccess);
    CHECK(core != nullptr && deviceLevel(core) == 100u && core->sink.volume.muted == 0u);

    /* selector 3: performConfigChange, 32-byte struct in */
    selInit(&s);
    s.args.structureInputSize = 32u;
    s.structIn[0] = 0x11;
    CHECK(selCall(uc, kSelectorPerformConfigChange, &s) == kIOReturnSuccess);
    CHECK(core != nullptr && core->config_changes == 1u);
    selInit(&s);
    s.args.structureInputSize = 31u;
    CHECK(selCall(uc, kSelectorPerformConfigChange, &s) == kIOReturnBadArgument);

    /* Selector 4 consumes an 8-byte nominal Q32.32 rate and no output.
     * Status remains mapped exclusively through clientMemoryForType(0). */
    selInit(&s);
    s.args.scalarOutputCount = 1u;
    s.args.structureOutputSize = 8u;
    CHECK(selCall(uc, kSelectorMapEngineStatus, &s) == kIOReturnBadArgument);
    /* block 4 mapped the status page twice through clientMemoryForType 0 */
    CHECK(core != nullptr && core->status_maps == 2u);
    /* Supported fixed rate, zero scalar/struct outputs. */
    selInit(&s);
    s.args.structureInputSize = 8u;
    storeLe64(s.structIn, sampleRateQ32(kSampleRateHz));
    CHECK(selCall(uc, kSelectorMapEngineStatus, &s) == kIOReturnSuccess);
    CHECK(s.args.structureOutputSize == 0u);
    CHECK(loadLe64(s.structIn) == sampleRateQ32(kSampleRateHz));
    CHECK(core != nullptr && core->status_maps == 2u);
    /* the core's deviceMapMemory: output + input stream maps in block 4 */
    CHECK(core != nullptr && core->map_calls == 2u);
    /* scalar only (no struct out): the core shape check refuses */
    selInit(&s);
    s.args.scalarOutputCount = 1u;
    CHECK(selCall(uc, kSelectorMapEngineStatus, &s) == kIOReturnBadArgument);
    /* no output at all: the core shape check refuses */
    selInit(&s);
    CHECK(selCall(uc, kSelectorMapEngineStatus, &s) == kIOReturnBadArgument);
    /* struct out of 4 bytes: not exactly 8 */
    selInit(&s);
    s.args.scalarOutputCount = 1u;
    s.args.structureOutputSize = 4u;
    CHECK(selCall(uc, kSelectorMapEngineStatus, &s) == kIOReturnBadArgument);
    /* two scalar outputs: variable only relaxes the input side */
    selInit(&s);
    s.args.scalarOutputCount = 2u;
    s.args.structureOutputSize = 8u;
    s.scalarsOut[0] = 0x55555555ull; /* never written by the core */
    s.scalarsOut[1] = 0x66666666ull;
    CHECK(selCall(uc, kSelectorMapEngineStatus, &s) == kIOReturnBadArgument);
    CHECK(s.scalarsOut[0] == 0x55555555ull);
    CHECK(s.scalarsOut[1] == 0x66666666ull);
    CHECK(core != nullptr && core->status_maps == 2u);
    /* an 8-byte output is requested but the buffer is null: shape
     * mismatch, never written through null */
    selInit(&s);
    s.args.scalarOutputCount = 1u;
    s.args.structureOutputSize = 8u;
    s.nullStructOut = true;
    CHECK(selCall(uc, kSelectorMapEngineStatus, &s) == kIOReturnBadArgument);
    CHECK(s.args.structureOutputSize == 8u);
    CHECK(core != nullptr && core->status_maps == 2u);
    /* Old output-only form is refused even with a null output pointer. */
    selInit(&s);
    s.args.structureOutputSize = 8u;
    s.nullStructOut = true;
    CHECK(selCall(uc, kSelectorMapEngineStatus, &s) == kIOReturnBadArgument);
    CHECK(s.args.structureOutputSize == 8u);
    CHECK(core != nullptr && core->status_maps == 2u);
    /* map_calls still only the two deviceMapMemory stream calls */
    CHECK(core != nullptr && core->map_calls == 2u);

    /* selector 5: streamID + Q32.32-first, 40-byte wire format */
    selInit(&s);
    s.args.scalarInputCount = 1u;
    s.scalarsIn[0] = kDefaultStreamId;
    s.args.structureInputSize = 40u;
    buildAsbd(s.structIn, kFormatFlags, sampleRateQ32(kSampleRateHz));
    CHECK(selCall(uc, kSelectorSetStreamCurrentFormat, &s) == kIOReturnSuccess);
    CHECK(core != nullptr && core->format_changes == 1u);

    selInit(&s);
    s.args.scalarInputCount = 1u;
    s.scalarsIn[0] = kDefaultStreamId;
    s.args.structureInputSize = 40u;
    buildAsbd(s.structIn, 0x00000004u, sampleRateQ32(kSampleRateHz)); /* flags mismatch */
    CHECK(selCall(uc, kSelectorSetStreamCurrentFormat, &s) == kIOReturnUnsupported);

    selInit(&s);
    s.args.scalarInputCount = 1u;
    s.scalarsIn[0] = kDefaultStreamId;
    s.args.structureInputSize = 40u;
    buildAsbd(s.structIn, kFormatFlags, sampleRateQ32(44100u));
    CHECK(selCall(uc, kSelectorSetStreamCurrentFormat, &s) == kIOReturnUnsupported);

    selInit(&s);
    s.args.structureInputSize = 39u;
    CHECK(selCall(uc, kSelectorSetStreamCurrentFormat, &s) == kIOReturnBadArgument);

    selInit(&s);
    s.args.structureInputSize = 40u;
    s.nullStructIn = true; /* null input, size 40 */
    CHECK(selCall(uc, kSelectorSetStreamCurrentFormat, &s) == kIOReturnBadArgument);
    CHECK(core != nullptr && core->format_changes == 1u);

    /* selector 6: setStreamActive {stream_id, active} */
    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.scalarsIn[0] = kDefaultStreamId;
    s.scalarsIn[1] = 1u;
    CHECK(selCall(uc, kSelectorSetStreamActive, &s) == kIOReturnSuccess);
    CHECK(core != nullptr && core->sink.active == 1u);

    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.scalarsIn[0] = 3u;
    s.scalarsIn[1] = 1u;
    CHECK(selCall(uc, kSelectorSetStreamActive, &s) == kIOReturnNotFound);

    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.scalarsIn[0] = kDefaultStreamId;
    s.scalarsIn[1] = 0u;
    CHECK(selCall(uc, kSelectorSetStreamActive, &s) == kIOReturnSuccess);
    CHECK(core != nullptr && core->sink.active == 0u);

    /* selector 7: mapIOBufferForStream {stream_id, a, b} -> frames, bytes */
    selInit(&s);
    s.args.scalarInputCount = 3u;
    s.args.scalarOutputCount = 2u;
    s.scalarsIn[0] = kDefaultStreamId;
    CHECK(selCall(uc, kSelectorMapIOBufferForStream, &s) == kIOReturnSuccess);
    CHECK(s.scalarsOut[0] == kIoBufferFrameSize);
    CHECK(s.scalarsOut[1] == kRingBytes);
    /* one map_calls from selector 7 output, two from deviceMapMemory */
    CHECK(core != nullptr && core->map_calls == 3u);

    /* input stream active + mapIOBufferForStream */
    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.scalarsIn[0] = kDefaultInputStreamId;
    s.scalarsIn[1] = 1u;
    CHECK(selCall(uc, kSelectorSetStreamActive, &s) == kIOReturnSuccess);
    CHECK(core != nullptr && core->input_stream_active == 1u);

    selInit(&s);
    s.args.scalarInputCount = 3u;
    s.args.scalarOutputCount = 2u;
    s.scalarsIn[0] = kDefaultInputStreamId;
    CHECK(selCall(uc, kSelectorMapIOBufferForStream, &s) == kIOReturnSuccess);
    CHECK(s.scalarsOut[0] == kIoBufferFrameSize);
    CHECK(s.scalarsOut[1] == kInputRingBytes);
    CHECK(core != nullptr && core->map_calls == 4u);

    selInit(&s);
    s.args.scalarInputCount = 3u;
    s.args.scalarOutputCount = 2u;
    s.scalarsIn[0] = 3u;
    CHECK(selCall(uc, kSelectorMapIOBufferForStream, &s) == kIOReturnNotFound);

    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.scalarsIn[0] = kDefaultStreamId;
    CHECK(selCall(uc, kSelectorMapIOBufferForStream, &s) == kIOReturnBadArgument);

    /* selector 10: observed 1-in/1-out; no invented return semantics. */
    selInit(&s);
    s.args.scalarInputCount = 1u;
    s.args.scalarOutputCount = 1u;
    s.scalarsOut[0] = 0x55555555u;
    s.scalarsIn[0] = 0u;
    CHECK(selCall(uc, kSelectorStartIOWithFlags, &s) == kIOReturnUnsupported);
    CHECK(core != nullptr && core->start_io_calls == 0u);
    CHECK(core != nullptr && core->sink.io_running == 0u);
    CHECK(core != nullptr && core->sink.start_io_flags == 0u);
    CHECK(s.scalarsOut[0] == 0x55555555u);

    selInit(&s);
    s.args.scalarInputCount = 1u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = 7u;
    CHECK(selCall(uc, kSelectorStartIOWithFlags, &s) == kIOReturnUnsupported);
    CHECK(core != nullptr && core->sink.start_io_flags == 0u);

    /* Selector 8 N=1: exactly 8B struct input, >=4B struct output,
     * zero scalars. Extra output capacity is not an extra value. */
    {
      const uint32_t extBefore = native_qcom_audio_stats.selector_ext_ok;
      selInit(&s);
      s.args.structureInputSize = 8u;
      s.args.structureOutputSize = 4u;
      storeLe32(s.structIn, kControlLevelId);
      storeLe32(s.structIn + 4u, 60u);
      CHECK(selCall(uc, kSelectorSetControlValueExtended, &s) == kIOReturnSuccess);
      CHECK(loadLe32(s.structOut) == 60u);
      CHECK(s.args.structureOutputSize == 4u);
      CHECK(core != nullptr && deviceLevel(core) == 60u);
      CHECK(native_qcom_audio_stats.selector_ext_ok == extBefore + 1u);
      CHECK(mock_log_contains("selector 8 ok: N=1 struct") == 1u);
      /* Larger output capacity still returns exactly one actual value. */
      selInit(&s);
      s.args.structureInputSize = 8u;
      s.args.structureOutputSize = 8u;
      storeLe32(s.structIn, kControlLevelId);
      storeLe32(s.structIn + 4u, 61u);
      storeLe32(s.structOut + 4u, 0xdeadbeefu);
      CHECK(selCall(uc, kSelectorSetControlValueExtended, &s) == kIOReturnSuccess);
      CHECK(loadLe32(s.structOut) == 61u);
      CHECK(loadLe32(s.structOut + 4u) == 0xdeadbeefu);
      CHECK(s.args.structureOutputSize == 4u);
      CHECK(native_qcom_audio_stats.selector_ext_ok == extBefore + 2u);
      /* core refusal through the same path (level 101) */
      selInit(&s);
      s.args.structureInputSize = 8u;
      s.args.structureOutputSize = 4u;
      storeLe32(s.structIn, kControlLevelId);
      storeLe32(s.structIn + 4u, 101u);
      CHECK(selCall(uc, kSelectorSetControlValueExtended, &s) == kIOReturnBadArgument);
      CHECK(native_qcom_audio_stats.selector_ext_ok == extBefore + 2u);
    }

    /* selectors 9, 11, 12: semantics unverified, refused with the reason
     * logged and counted; selector 8 with a bad shape is refused too */
    const uint32_t unknownBefore = native_qcom_audio_stats.selector_unknown;
    selInit(&s);
    CHECK(selCall(uc, kSelectorSetControlValueExtended, &s) == kIOReturnBadArgument);
    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.args.structureOutputSize = 8u;
    CHECK(selCall(uc, kSelectorSetControlValueExtended, &s) == kIOReturnBadArgument);
    selInit(&s);
    s.args.scalarInputCount = 3u;
    CHECK(selCall(uc, kSelectorSelector9, &s) == kIOReturnUnsupported);
    selInit(&s);
    s.args.scalarInputCount = 2u;
    CHECK(selCall(uc, kSelectorSelector9, &s) == kIOReturnBadArgument);
    selInit(&s);
    s.args.scalarInputCount = 1u;
    s.args.scalarOutputCount = 1u;
    CHECK(selCall(uc, kSelectorSelector11, &s) == kIOReturnUnsupported);
    /* Selector 12 takes 2 scalars, second Q32.32; semantics fail closed. */
    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.scalarsIn[1] = sampleRateQ32(kSampleRateHz);
    CHECK(selCall(uc, kSelectorSelector12, &s) == kIOReturnUnsupported);
    /* Old 1-scalar/8-byte-output form is a shape mismatch. */
    selInit(&s);
    s.args.scalarInputCount = 1u;
    s.args.structureOutputSize = 8u;
    CHECK(selCall(uc, kSelectorSelector12, &s) == kIOReturnBadArgument);
    /* Calls in this block: selector 8 with 0 scalars and with an 8-byte
     * struct out (2 shape mismatches, never reach the core), 9 in=3
     * (table shape: core refuses kErrSelector, counted), 9 in=2 (shape
     * mismatch, never reaches the core), 11 in=1/out=1 (core
     * refuses, counted), 12 in=2 (core refuses, counted),
     * 12 in=1 + 8-byte struct out (shape mismatch, never reaches the
     * core) = 7 selector_unknown: 3 refused by the core, 4 shape
     * mismatches */
    CHECK(native_qcom_audio_stats.selector_unknown == unknownBefore + 7u);
    CHECK(native_qcom_audio_stats.selector_refused_9 == 1u);
    CHECK(native_qcom_audio_stats.selector_refused_11 == 1u);
    CHECK(native_qcom_audio_stats.selector_refused_12 == 1u);
    CHECK(mock_log_contains("selector 9 refused with kErrSelector") == 1u);
    CHECK(mock_log_contains("selector 11 refused with kErrSelector") == 1u);
    CHECK(mock_log_contains("selector 12 refused with kErrSelector") == 1u);
    /* "selector 8 shape mismatch" is its own string, logged twice;
     * "shape mismatch, UNVERIFIED selector" is logged by selectors 9 and
     * 12 shape mismatches = 2 */
    CHECK(mock_log_contains("shape mismatch, UNVERIFIED selector") == 2u);
    /* 11 with its observed table shape: the core refuses with
     * kErrSelector, the shell logs and counts the reason */
    selInit(&s);
    s.args.scalarInputCount = 1u;
    s.args.scalarOutputCount = 1u;
    CHECK(selCall(uc, kSelectorSelector11, &s) == kIOReturnUnsupported);
    CHECK(native_qcom_audio_stats.selector_refused_11 == 2u);
    CHECK(mock_log_contains("selector 11 refused with kErrSelector") == 2u);
    CHECK(native_qcom_audio_stats.selector_unknown == unknownBefore + 8u);
    CHECK(core != nullptr && core->start_calls == 1u); /* untouched */
    CHECK(core != nullptr && core->end_calls == 1u);

    /* unknown selectors */
    selInit(&s);
    CHECK(selCall(uc, kSelectorCount, &s) == kIOReturnUnsupported);
    selInit(&s);
    CHECK(selCall(uc, 0xffffffffu, &s) == kIOReturnUnsupported);
    CHECK(core != nullptr && core->rejected_selectors >= 8u);

    /* wrong shapes and malformed arguments */
    selInit(&s);
    s.args.scalarInputCount = 1u;
    s.scalarsIn[0] = kControlLevelId;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnBadArgument);

    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.structureInputSize = 1u;
    s.scalarsIn[0] = kControlLevelId;
    s.scalarsIn[1] = 10u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnBadArgument);

    selInit(&s);
    s.args.scalarInputCount = 5u; /* beyond kScalarMax */
    CHECK(selCall(uc, kSelectorStartIOWithFlags, &s) == kIOReturnBadArgument);

    selInit(&s);
    s.args.scalarOutputCount = 5u;
    CHECK(selCall(uc, kSelectorMapIOBufferForStream, &s) == kIOReturnBadArgument);

    selInit(&s);
    s.args.scalarInputCount = 1u;
    s.nullScalarIn = true;
    CHECK(selCall(uc, kSelectorStartIOWithFlags, &s) == kIOReturnBadArgument);

    selInit(&s);
    s.args.scalarOutputCount = 1u;
    s.nullScalarOut = true;
    CHECK(selCall(uc, kSelectorMapEngineStatus, &s) == kIOReturnBadArgument);

    selInit(&s);
    s.args.structureInputSize = 0x100000000ull;
    CHECK(selCall(uc, kSelectorPerformConfigChange, &s) == kIOReturnBadArgument);

    /* descriptor backed arguments are refused, never copied */
    selInit(&s);
    s.args.structureInputSize = 32u;
    s.args.structureInputDescriptor =
        reinterpret_cast<IOMemoryDescriptor *>(0x1);
    CHECK(selCall(uc, kSelectorPerformConfigChange, &s) == kIOReturnUnsupported);

    selInit(&s);
    s.args.structureOutputSize = 8u;
    s.args.scalarOutputCount = 1u;
    s.args.structureOutputDescriptor =
        reinterpret_cast<IOMemoryDescriptor *>(0x1);
    CHECK(selCall(uc, kSelectorMapEngineStatus, &s) == kIOReturnUnsupported);

    /* zero core/buffer/lock allocation on the whole externalMethod path.
     * Two user clients were created in block 4 (closed and released there).
     * Lazy pump timers/workloops (created on selector 0 / SetStreamActive)
     * account for 6 OSObject allocations across start/stop cycles. */
    CHECK(mock_new_total() == newBase + 8u);
    CHECK(mock_iomalloc_total() == allocBase);
    CHECK(mock_buf_total() == bufBase);
    CHECK(mock_iolock_total() == lockBase);
    /* Exact accounting for these 57 calls: 17 successes, 10 unsupported
     * semantic/shape refusals, 30 other failures. No calls are dropped. */
    CHECK(native_qcom_audio_stats.external_calls == 57u);
    CHECK(native_qcom_audio_stats.selector_ok == 17u);
    CHECK(native_qcom_audio_stats.selector_unknown == 10u);
    CHECK(native_qcom_audio_stats.selector_failed == 30u);
    CHECK(native_qcom_audio_stats.selector_failed + native_qcom_audio_stats.selector_ok +
              native_qcom_audio_stats.selector_unknown ==
          native_qcom_audio_stats.external_calls);
    /* P1: after the start succeeded the selector-failure budget is 32
     * lines per boot (8 -> 32), so the twelve "core status" lines, the two
     * descriptor-backed refusals, the scalar-count refusals and the two
     * unknown-selector lines are all logged in order, never more than 32 */
    CHECK(mock_log_contains("unknown: out of 0..12") == 2u);
    CHECK(mock_log_contains("descriptor backed argument") == 2u);
    CHECK(mock_log_contains("refused: scalar count") >= 1u);
    CHECK(logLinePrefixCount("Y35A-AUDIO: selector ") > 0u);
    /* every externalMethod call has one statistics line sel=<n> in=<n>
     * out=<n> rc=<n> (P1), bounded by the 32-line budget */
    const uint32_t statLines = logLinePrefixCount("Y35A-AUDIO: sel=");
    CHECK(statLines == native_qcom_audio_stats.external_calls);
    CHECK(statLines == 57u);
    CHECK(statLines <= kLogLinesSelectorStatBudget);
    CHECK(mock_log_contains("sel=0 in=0 out=0 rc=0") == 1u);
    /* Selector 4 succeeds only for the supported 8-byte rate input. */
    CHECK(mock_log_contains("sel=4 in=0 out=0 rc=0") == 1u);
    CHECK(mock_log_contains("sel=9 in=3 out=0 rc=3758097095") == 1u);
    /* every failed core call (status != kOk and not kErrSelector, not a
     * selector 9/11/12 refusal, not a shape mismatch of 8 or 4) logs one
     * "core status" line: selector 2 (2, 3, 3, 3, 2 x5, 11 x2), 3 (11),
     * 5 (5, 11), 6 (6), 7 (6, 11), 8 (3) = 12, bounded by the 32-line
     * selector failure budget */
    CHECK(mock_log_contains("core status") == 12u);
    /* selectors 9 and 12 shape mismatches (2), plus selector 8's own
     * "selector 8 shape mismatch" line x2 (separate string) */
    CHECK(mock_log_contains("shape mismatch, UNVERIFIED selector") == 2u);
    CHECK(mock_log_contains("selector 0 ok, semantics UNVERIFIED") == 1u);
    CHECK(mock_log_contains("selector 1 ok, semantics UNVERIFIED") == 1u);
    /* handshake budget is capped at kLogHandshakeLines (16): 2 status maps +
     * first 14 externalMethod lines, never spamming across 52 calls. */
    CHECK(mock_log_contains("clientMemoryForType status ok") == 2u);
    CHECK(mock_log_contains("handshake sel=") == kLogHandshakeLines - 2u);
  }

  /* ---- V1..V8 judge criteria (KIMITK-v136-live31-hud-and-swrt-deep-rca
   * section "V1-V8"). Device-side proxies: the judge runs these on the
   * phone; here the shell's half of each criterion is pinned. ---- */
  {
    KimitkAudioNullSinkUserClient *nuc =
        OSDynamicCast(KimitkAudioNullSinkUserClient, uc);
    CHECK(nuc != nullptr);

    /* V1 registration and match: the start ok line and the client open
     * line exist; with the gate open from boot the start ok line is
     * logged (the boot-arg gate default is covered by testDefaultOff). */
    CHECK(mock_log_contains("newUserClient ok type 0") >= 1u);
    CHECK(native_qcom_audio_stats.client_open >= 1u);
    CHECK(native_qcom_audio_stats.registered >= 1u);

    /* V2 selector order: every selector call has its sel= line, and the
     * calls 0, 4, 5 and 7 each have at least one success (rc=0). The
     * valid N=1 selector 8 calls succeed; unverified 9/10/11/12 do not. */
    CHECK(mock_log_contains("sel=0 in=0 out=0 rc=0") == 1u);
    CHECK(mock_log_contains("sel=4 in=0 out=0 rc=0") == 1u);
    CHECK(mock_log_contains("sel=5 in=1 out=0 rc=0") == 1u);
    CHECK(mock_log_contains("sel=7 in=3 out=2 rc=0") == 2u);
    CHECK(mock_log_contains("sel=7 in=2 out=0 rc=3758097090") == 1u);
    {
      /* the sel= lines in log order: the first line of each call is the
       * one that starts with the prefix */
      uint32_t selLines = 0u;
      uint32_t selOrder[64];
      const uint32_t total = mock_log_count();
      for (uint32_t i = 0u; i < total && selLines < 64u; ++i) {
        const char *line = mock_log_line(i);
        if (std::strncmp(line, "Y35A-AUDIO: sel=", 16) != 0) {
          continue;
        }
        const char *p = std::strstr(line, "sel=");
        selOrder[selLines++] = static_cast<uint32_t>(std::strtoul(p + 4, nullptr, 10));
      }
      /* the first 64 calls of the boot are each logged (57 here) */
      CHECK(selLines == native_qcom_audio_stats.external_calls);
      CHECK(selLines == 57u);
      /* the first call is selector 0 (start) and it precedes selector 1 */
      CHECK(selLines >= 2u && selOrder[0] == 0u && selOrder[1] == 1u);
    }

    /* V3 pump: the timer fires, deviceTick advances sample_time and
     * host_time monotonically, the timer is re-armed for one pump period,
     * and 5 s after the pump started exactly one statistics line
     * "pump ticks=<n> sample_time=<t>" is logged. */
    CHECK(core != nullptr);
    if (core != nullptr && dev->pumpArmed()) {
      /* the pump advances the sink only while the stream is active
       * (sinkAdvance: active == 0 counts the frames as dropped); the
       * selector block above ended with selector 1, which deactivates
       * it, so activate stream 2 first (the HAL call is selector 7,
       * setStreamActive) */
      {
        SelArgs sa;
        selInit(&sa);
        sa.args.scalarInputCount = 2u;
        sa.scalarsIn[0] = kDefaultStreamId;
        sa.scalarsIn[1] = 1u;
        CHECK(selCall(uc, kSelectorSetStreamActive, &sa) == kIOReturnSuccess);
        CHECK(core->sink.active == 1u);
      }
      StatusRead r0;
      StatusRead r1;
      CHECK(deviceStatusRead(core, &r0) == kOk);
      const uint32_t ticks0 = dev->pumpTicks();
      const uint32_t setBefore = mock_timer_settimeout_calls();
      const uint32_t fireBefore = mock_timer_fire_calls();
      const uint32_t usBefore = mock_timer_settimeout_us_total();
      mock_advance_ns(10000000ull); /* one 10 ms pump period */
      CHECK(mock_timer_fire() == 1);
      CHECK(dev->pumpTicks() == ticks0 + 1u);
      CHECK(native_qcom_audio_stats.pump_ticks == dev->pumpTicks());
      CHECK(mock_timer_fire_calls() == fireBefore + 1u);
      /* one re-arm per tick with the configured safe period (10000 us) */
      CHECK(mock_timer_settimeout_calls() == setBefore + 1u);
      CHECK(mock_timer_settimeout_us_total() == usBefore + 10000u);
      CHECK(deviceStatusRead(core, &r1) == kOk);
      CHECK(r1.sample_time > r0.sample_time);
      CHECK(r1.host_time > r0.host_time);
      CHECK(r1.seed % 2u == 0u); /* seqlock published an even seed */
      /* sample_time advanced by one 10 ms pump period at 48 kHz = 480 frames */
      CHECK(r1.sample_time - r0.sample_time ==
            timingFramesForPeriod(core->config.pump_period_us, kSampleRateHz));
      CHECK(mock_log_contains("pump ticks=") == 0u);
      /* advance the fake clock 5 s past the pump start: exactly one line */
      mock_advance_ns(kPumpStatDelayNs);
      CHECK(mock_timer_fire() == 1);
      CHECK(mock_log_contains("pump ticks=") == 1u);
      CHECK(mock_log_contains("sample_time=") >= 1u);
      CHECK(dev->pumpStatLogged());
      const uint32_t ticksNow = dev->pumpTicks();
      CHECK(ticksNow == ticks0 + 2u);
      /* the statistics line carries the tick count at that moment */
      char needle[64];
      std::snprintf(needle, sizeof(needle), "pump ticks=%u",
                    static_cast<unsigned>(ticksNow));
      CHECK(mock_log_contains(needle) == 1u);
      /* one per boot: a further tick past 5 s logs nothing */
      mock_advance_ns(10000000ull);
      CHECK(mock_timer_fire() == 1);
      CHECK(mock_log_contains("pump ticks=") == 1u);
    }

    /* V4 is running: selector 0 set the property true, selector 1 false */
    CHECK(native_qcom_audio_stats.is_running == 0u);
    CHECK(native_qcom_audio_stats.running_true == 1u);
    CHECK(native_qcom_audio_stats.running_false == 1u);
    bool runningNow = true;
    CHECK(propBool(dev, "is running", &runningNow) && !runningNow);
    CHECK(mock_log_contains("is running=true") == 1u);
    CHECK(mock_log_contains("is running=false") == 1u);

    /* V5 HUD (device side): the levl control exists with its range map,
     * and a level change (selector 2 and selector 8) emits a 4CC cval
     * note with the new value as payload on the registered port. */
    CHECK(kNoteCval == 0x6376616cu && kNoteProp == 0x70726f70u);
    CHECK(kNoteGoin == 0x676f696eu && kNoteConf == 0x636f6e66u);
    OSArray *controlsNow = propArray(dev, "controls");
    OSDictionary *levl = arrayDict(controlsNow, 0u);
    CHECK(levl != nullptr && dictU32(levl, "control ID") == kControlLevelId);
    CHECK(levl != nullptr && dictU32(levl, "class") == kFourccLevl);
    OSArray *rmNow = OSDynamicCast(OSArray, levl == nullptr ? nullptr
                                                            : levl->getObject("range map"));
    CHECK(rmNow != nullptr && rmNow->getCount() == 1u);
    CHECK(dictU32(arrayDict(rmNow, 0u), "integer steps") == kVolumeMax);

    mock_note_clear();
    /* the counters are per boot and the selector block above already
     * sent notes (level 50, mute, the selector 8 levels), so each
     * counter is checked as a delta */
    const uint32_t notesBefore = native_qcom_audio_stats.notes_sent;
    const uint32_t cvalBefore = native_qcom_audio_stats.note_cval;
    const uint32_t propBefore = native_qcom_audio_stats.note_prop;
    CHECK(cvalBefore > 0u && propBefore == 0u);
    SelArgs s;
    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = kControlLevelId;
    s.scalarsIn[1] = 37u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnSuccess);
    CHECK(s.scalarsOut[0] == 37u);
    CHECK(mock_note_count() == 1u);
    CHECK(mock_note_contains(kNoteCval) == 1u);
    checkCvalWire(kControlLevelId, 37u);
    {
      uint32_t port = 0u, type = 0u;
      unsigned long ref = 0ul;
      CHECK(mock_note_get(0u, &port, &ref, &type) == 1);
      CHECK(port == 0x104u);
      CHECK(type == kNoteCval);
      CHECK(ref == 0ul);
    }
    for (uint32_t bad = 0u; bad < 10u; ++bad) {
      selInit(&s);
      s.args.structureInputSize = 8u;
      s.args.structureOutputSize = 4u;
      storeLe32(s.structIn, kControlLevelId);
      storeLe32(s.structIn + 4u, 38u);
      std::memset(s.structOut, 0xa5, sizeof(s.structOut));
      if (bad == 0u) { s.args.structureInputSize = 7u; }
      if (bad == 1u) { s.args.structureInputSize = 12u; }
      if (bad == 2u) { s.args.structureOutputSize = 3u; }
      if (bad == 3u) { s.nullStructIn = true; }
      if (bad == 4u) { s.nullStructOut = true; }
      if (bad == 5u) { s.args.scalarInputCount = 2u; s.args.scalarOutputCount = 1u; }
      if (bad == 6u) { storeLe32(s.structIn, 999u); }
      if (bad == 7u) { storeLe32(s.structIn + 4u, 101u); }
      if (bad == 8u) { s.args.structureInputDescriptor = reinterpret_cast<IOMemoryDescriptor *>(1); }
      if (bad == 9u) { s.args.structureOutputDescriptor = reinterpret_cast<IOMemoryDescriptor *>(1); }
      mock_note_clear();
      CHECK(selCall(uc, kSelectorSetControlValueExtended, &s) != kIOReturnSuccess);
      CHECK(deviceLevel(dev->device()) == 37u);
      CHECK(mock_note_count() == 0u);
      for (uint32_t i = 0u; i < sizeof(s.structOut); ++i) { CHECK(s.structOut[i] == 0xa5); }
    }
    CHECK(mock_log_contains("Y35A-AUDIO: 4CC 6376616c sent via mach_msg_send_from_kernel_with_options") >= 1u);
    CHECK(native_qcom_audio_stats.note_cval == cvalBefore + 1u);
    CHECK(native_qcom_audio_stats.notes_sent == notesBefore + 1u);
    /* selector 8 (extended set control value) sends the same cval note */
    mock_note_clear();
    selInit(&s);
    s.args.structureInputSize = 8u;
    s.args.structureOutputSize = 4u;
    storeLe32(s.structIn, kControlLevelId);
    storeLe32(s.structIn + 4u, 38u);
    CHECK(selCall(uc, kSelectorSetControlValueExtended, &s) == kIOReturnSuccess);
    CHECK(mock_note_count() == 1u && mock_note_contains(kNoteCval) == 1u);
    CHECK(native_qcom_audio_stats.note_cval == cvalBefore + 2u);
    checkCvalWire(kControlLevelId, 38u);
    /* A mute value change is cval, never a property-selector payload. */
    mock_note_clear();
    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = kControlMuteId;
    s.scalarsIn[1] = 1u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnSuccess);
    CHECK(mock_note_count() == 1u && mock_note_contains(kNoteCval) == 1u);
    CHECK(native_qcom_audio_stats.note_prop == propBefore);
    checkCvalWire(kControlMuteId, 1u);
    /* restore unmuted and full level (the following checks read them) */
    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = kControlMuteId;
    s.scalarsIn[1] = 0u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnSuccess);
    selInit(&s);
    s.args.scalarInputCount = 2u;
    s.args.scalarOutputCount = 1u;
    s.scalarsIn[0] = kControlLevelId;
    s.scalarsIn[1] = 100u;
    CHECK(selCall(uc, kSelectorSetControlValue, &s) == kIOReturnSuccess);
    CHECK(core != nullptr && deviceLevel(core) == 100u &&
          core->sink.volume.muted == 0u);

    /* selector 0 and 1 send goin and conf; with the port registered the
     * notes go out, with no port they are skipped and counted */
    mock_note_clear();
    const uint32_t goinBefore = native_qcom_audio_stats.note_goin;
    const uint32_t confBefore = native_qcom_audio_stats.note_conf;
    selInit(&s);
    CHECK(selCall(uc, kSelectorStart, &s) == kIOReturnSuccess);
    CHECK(mock_note_count() == 1u && mock_note_contains(kNoteGoin) == 1u);
    CHECK(native_qcom_audio_stats.note_goin == goinBefore + 1u);
    CHECK(native_qcom_audio_stats.is_running == 1u);
    bool runningAgain = false;
    CHECK(propBool(dev, "is running", &runningAgain) && runningAgain);
    CHECK(mock_log_contains("is running=true") == 2u);
    selInit(&s);
    CHECK(selCall(uc, kSelectorEnd, &s) == kIOReturnSuccess);
    CHECK(mock_note_count() == 2u && mock_note_contains(kNoteConf) == 1u);
    CHECK(native_qcom_audio_stats.note_conf == confBefore + 1u);
    CHECK(native_qcom_audio_stats.is_running == 0u);
    CHECK(mock_log_contains("is running=false") == 2u);

    /* clearNotificationPort releases the registered port: the next
     * note is skipped (counted) and nothing reaches mach_msg_send */
    mock_note_clear();
    if (nuc != nullptr) {
      nuc->clearNotificationPort();
    }
    CHECK(nuc != nullptr && nuc->notifyPort() == MACH_PORT_NULL);
    const uint32_t skippedBefore = native_qcom_audio_stats.note_skipped;
    selInit(&s);
    CHECK(selCall(uc, kSelectorStart, &s) == kIOReturnSuccess);
    CHECK(mock_note_count() == 0u);
    CHECK(native_qcom_audio_stats.note_skipped == skippedBefore + 1u);
    /* the driver prints the 4CC in decimal (%u of 0x676f696e = goin) */
    char noPortLine[96];
    std::snprintf(noPortLine, sizeof(noPortLine),
                  "note %u skipped: no notification port",
                  static_cast<unsigned>(kNoteGoin));
    CHECK(mock_log_contains(noPortLine) == 1u);
    /* the runtime budget (32) has room: goin(1) + cval lines are logged */
    selInit(&s);
    CHECK(selCall(uc, kSelectorEnd, &s) == kIOReturnSuccess);
    CHECK(native_qcom_audio_stats.note_skipped == skippedBefore + 2u);

    /* the counters still add up: every selector call has its sel= line,
     * and the statistics budget (64 per boot) caps the lines. This block
     * made 14 selector calls, which can push the boot past 64 (57 before
     * it). The lines are exactly min(calls, 64) and the first 64 calls of
     * the boot are each logged: the selector block alone (57 calls) was
     * all inside the budget. */
    const uint32_t callsNow = native_qcom_audio_stats.external_calls;
    const uint32_t selLines = logLinePrefixCount("Y35A-AUDIO: sel=");
    CHECK(callsNow > 57u);
#if Y35A_AUDIO_SEL01_6_DIAG
    CHECK(selLines == 70u);
    CHECK(selLines <= 70u);
#else
    const uint32_t expectSel = (callsNow < kLogLinesSelectorStatBudget)
                                   ? callsNow
                                   : kLogLinesSelectorStatBudget;
    CHECK(selLines == expectSel);
    CHECK(selLines <= kLogLinesSelectorStatBudget);
#endif
    {
      /* log order of the sel= lines equals the call order: the sel=<n>
       * values are the selector sequence of the calls, in order */
      uint32_t seen = 0u;
      const uint32_t total = mock_log_count();
#if Y35A_AUDIO_SEL01_6_DIAG
      const uint32_t selSeenBound = 70u;
#else
      const uint32_t selSeenBound = 64u;
#endif
      for (uint32_t i = 0u; i < total && seen < selSeenBound; ++i) {
        const char *line = mock_log_line(i);
        if (std::strncmp(line, "Y35A-AUDIO: sel=", 16) != 0) {
          continue;
        }
        const char *p = std::strstr(line, "sel=");
        const uint32_t sel = static_cast<uint32_t>(std::strtoul(p + 4, nullptr, 10));
        if (seen < 2u) {
          CHECK(sel == seen); /* call 0 is selector 0, call 1 selector 1 */
        }
        seen++;
      }
      CHECK(seen == selLines);
    }

    /* V6 / V7 (touch, Home reset, coordinate matrix): device-side
     * proxies. The audio shell has no touch path; nothing in the audio
     * shell writes an IORegistry touch or HID property. The HID and touch
     * driver lines are judged on the phone. Here: the audio shell does
     * not own, create or modify any property outside its own list. */
    CHECK(dev->getProperty("device UID") != nullptr);
    CHECK(dev->getProperty("input streams") != nullptr);
    CHECK(dev->getProperty("output streams") != nullptr);
    CHECK(dev->getProperty("controls") != nullptr);
    CHECK(dev->getProperty("is private") != nullptr);
    CHECK(dev->getProperty("transport type") != nullptr);
    CHECK(dev->getProperty("io buffer frame size") != nullptr);
    CHECK(dev->getProperty("is running") != nullptr);
    /* the touch / HID namespace is untouched: the property table holds
     * exactly the 8 keys published at start */
    CHECK(dev->getPropertyTable() != nullptr &&
          dev->getPropertyTable()->getCount() == 8u);

    /* V8 log budget: the whole run stays far below the 2000-line window
     * and the audio keywords are present; the runtime lines are bounded */
    CHECK(mock_log_count() < 2000u);
    CHECK(native_qcom_audio_stats.logs_written + native_qcom_audio_stats.logs_suppressed <=
          2000u);
    CHECK(mock_log_contains("Y35A-AUDIO: ") == mock_log_count());
    CHECK(mock_log_contains("newUserClient ok type 0") >= 1u);
    CHECK(mock_log_contains("sel=0 in=0 out=0 rc=0") >= 1u);
    CHECK(mock_log_contains("is running=true") >= 1u);
    CHECK(mock_log_contains("pump ticks=") == 1u);

    /* zero core/buffer/lock hot-path allocation. V5 called selector 0 while
     * the pump was already armed (idempotent), selector 1 (stopPump),
     * selector 0 (startPump, +2 OSObjects), then selector 1 (stopPump). */
    CHECK(mock_new_total() == newBase + 10u);
    CHECK(mock_iomalloc_total() == allocBase);
    CHECK(mock_buf_total() == bufBase);
    CHECK(mock_iolock_total() == lockBase);
  }

  /* ---- 8. lifecycle ---- */
  {
    CHECK(uc->clientClose() == kIOReturnSuccess);
    /* the block 4 client closed, then this one */
    CHECK(native_qcom_audio_stats.client_close == 2u);
    CHECK(dev->clients() == 0u);
    CHECK(mock_terminate_calls() == 2u);
    CHECK(uc->clientClose() == kIOReturnSuccess); /* second close is a no-op */
    CHECK(native_qcom_audio_stats.client_close == 2u);
    CHECK(dev->clients() == 0u);
    CHECK(mock_terminate_calls() == 3u);
    uc->release();
  }
  {
    IOUserClient *uc2 = nullptr;
    CHECK(dev->newUserClient(0, nullptr, 0, &uc2) == kIOReturnSuccess);
    CHECK(uc2 != nullptr);
    if (uc2 != nullptr) {
      CHECK(dev->clients() == 1u);
      CHECK(uc2->clientClose() == kIOReturnSuccess);
      CHECK(native_qcom_audio_stats.client_close == 3u);
      CHECK(dev->clients() == 0u);
      uc2->release();
    }
    CHECK(native_qcom_audio_stats.client_open == 3u);
  }

  /* stop: no new client, no memory mapping */
  dev->stop(nullptr);
  /* one stop for dev2 (second-start block) and one for dev */
  CHECK(native_qcom_audio_stats.stop_calls == 2u);
  /* the lifecycle counters were reset after dev2's stop */
  CHECK(mock_super_stop_calls() == 1u);
  CHECK(!dev->startedLocked());
  {
    IOUserClient *uc3 = nullptr;
    CHECK(dev->newUserClient(0, nullptr, 0, &uc3) == kIOReturnNotReady);
    CHECK(uc3 == nullptr);
    IOOptionBits options = 0;
    IOMemoryDescriptor *mem = nullptr;
    CHECK(dev->mapClientMemory(0u, &options, &mem) == kIOReturnNotReady);
    CHECK(mem == nullptr);
  }
  dev->release();
  CHECK(mock_new_live() == 2u);
  CHECK(mock_iomalloc_live() == 0u);
  CHECK(mock_iolock_live() == 0u);
  CHECK(mock_buf_live() == 0u);
  CHECK(mock_iofree_unknown() == 0u);
  CHECK(mock_iolock_lock_calls() == mock_iolock_unlock_calls());
  mock_reset_boot_arg();
}

}  // namespace

int main() {
  mock_register_meta(IOService::metaClass());
  mock_register_meta(IOUserClient::metaClass());
  mock_register_meta(IOAudio2Device::metaClass());
  mock_register_meta(IOAudio2DeviceUserClient::metaClass());
  mock_register_meta(KimitkAudioNullSinkDevice::metaClass());
  mock_register_meta(KimitkAudioNullSinkUserClient::metaClass());
  mock_register_meta(OSBoolean::metaClass());
  mock_register_meta(OSNumber::metaClass());
  mock_register_meta(OSString::metaClass());
  mock_register_meta(OSArray::metaClass());
  mock_register_meta(OSDictionary::metaClass());

  testColdStartAbi();
  testGateDecision();
  testDefaultOff();
  testEnabled();

  std::printf("host driver test: %d checks, %d failures\n", g_checks,
              g_failures);
  return g_failures == 0 ? 0 : 1;
}
