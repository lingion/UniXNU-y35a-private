// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// QcomAudioNullSinkDriver -- thin IOAudio2Device kernel shell around
// qcom_audio_nullsink (QcomAudioNullSinkV3).
//
// Default off. Only a present, non-zero boot-arg y35a_audio_nullsink opens
// the gate (v3 bootArgParse: absent, parse failure or 0 keep it closed).
// With the gate closed start() returns false before any registration,
// allocation, property or log output.
//
// Class names: see QcomAudioNullSinkDriver.cpp, "Class names".
//   IOAudio2Device, IOAudio2DeviceUserClient  declared here with the real
//                                             inheritance (no IOAudio2Family
//                                             source exists in the 4903 tree)
//   KimitkAudioNullSinkDevice                 registered IOService subclass
//   KimitkAudioNullSinkUserClient             its user client subclass
//
// The implementation includes only XNU 4903 IOKit headers and
// QcomAudioNullSinkV3.h. The host test compiles the same translation unit
// against v136-staging-pack/iokit-shell/mock_iokit/.

#ifndef QCOM_AUDIO_NULLSINK_DRIVER_H
#define QCOM_AUDIO_NULLSINK_DRIVER_H

#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>

#include "QcomAudioNullSinkV3.h"

namespace qcom_audio_nullsink_driver {

enum : uint32_t {
  /* IORegistry "transport type" FourCC ('null').
   * 16G102 VirtualAudio.plugin CreatePhysicalDevice (0x1b2520..0x1b2854)
   * rejects 0 and returns NULL, so Device_HAL_Common (0x19dd34) never takes
   * hog mode ('oink') and HALS_IOA2Device never calls IOServiceOpen.
   * 'null' (0x6e756c6c) enters NullDevice (0x388128 -> bl 0x19dd34). */
  kTransportTypeNull = 0x6e756c6cu,
  /* IOAudio2DeviceUserClient open type. The HAL opens one type. */
  kUserClientType = 0u,
  /* IOLog lines per event kind per boot (start attempts, selector notes,
   * selector failures, client opens, memory mappings). */
  kLogLinesPerPhase = 8u,
  /* Capped handshake trace lines (clientMemoryForType status + externalMethod)
   * per boot so 16G102 bring-up shapes are visible without log spam. */
  kLogHandshakeLines = 16u,
  /* IOBufferMemoryDescriptor alignment request for the PCM ring. IOKit
   * rounds it up to the kernel page size. */
  kRingAlignment = 4096u
};

struct DriverStats {
  uint32_t start_calls;         /* start() entries */
  uint32_t gate_closed;         /* gate closed: start() returned false, nothing else */
  uint32_t start_failures;      /* gate open, start() failed */
  uint32_t registered;          /* gate open, registerService() called */
  uint32_t stop_calls;
  uint32_t client_open;         /* newUserClient succeeded */
  uint32_t client_open_refused; /* newUserClient refused (not started) */
  uint32_t client_close;
  uint32_t memory_maps[4];      /* index: status, stream, exchange, control */
  uint32_t memory_refused;      /* unsupported type, wrong stream or not ready */
  uint32_t external_calls;      /* all selectors */
  uint32_t selector_ok;         /* core returned kOk */
  uint32_t selector_failed;     /* core returned another status, or shell refused */
  uint32_t selector_unknown;    /* 8, 9, 11, 12: semantics unverified */
  uint32_t notify_ports;        /* registerNotificationPort calls */
  uint32_t notes_sent;          /* 4CC notifications: none, always 0 */
  uint32_t logs_written;        /* IOLog lines written by this shell */
  uint32_t logs_suppressed;     /* lines past the per-event budget */
};

/* One gate decision. ops->parse is PE_parse_boot_argn. Returns 1 only
 * when the argument is present and non-zero. */
int gateOpenFromBootArg(const qcom_audio_nullsink::BootArgOps *ops);

/* Host test only: clears the per-boot log budgets and the once-per-boot
 * UNVERIFIED block flag so that independent test cases start from a fresh
 * boot state. The kernel build never calls it (no timer reset is offered
 * to the driver). */
void resetLogBudgetsForTest();

}  // namespace qcom_audio_nullsink_driver

/* Minimal IOAudio2Family stand-ins. The 4903 tree has no IOAudio2Family
 * source; the classes are declared with the real inheritance
 * (IOAudio2Device : IOService, IOAudio2DeviceUserClient : IOUserClient) so
 * IOObjectConformsTo(service, "IOAudio2Device") is true for every
 * registered subclass. */
class IOAudio2Device : public IOService {
  OSDeclareDefaultStructors(IOAudio2Device)
};

class IOAudio2DeviceUserClient : public IOUserClient {
  OSDeclareDefaultStructors(IOAudio2DeviceUserClient)
};

class KimitkAudioNullSinkUserClient;

class KimitkAudioNullSinkDevice : public IOAudio2Device {
  OSDeclareDefaultStructors(KimitkAudioNullSinkDevice)

 public:
  bool init(OSDictionary *dictionary = 0) override;
  void free() override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;

  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         OSDictionary *properties,
                         IOUserClient **handler) override;
  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         IOUserClient **handler) override;

  /* User-client memory router (clientMemoryForType).
   *   0                    -> the 40 B status page (live wire bytes)
   *   0x10000000 + stream  -> the static PCM ring (only the output stream)
   *   0x20000000 + block   -> exchange block: no backing buffer (refused)
   *   0x30000000 | block   -> control block: no backing buffer (refused)
   * Anything else is refused. Caller owns the returned reference. */
  IOReturn mapClientMemory(UInt32 type, IOOptionBits *options,
                           IOMemoryDescriptor **memory);

  /* Serialises every core call: externalMethod and the memory router. */
  void lockState();
  void unlockState();
  /* Call with the state lock held. */
  bool startedLocked() const;

  /* v3 device: kernel-allocated in start(), freed in free(). */
  qcom_audio_nullsink::Device *device() const { return _device; }
  uint32_t outputStreamId() const;
  uint32_t inputStreamId() const;
  const uint8_t *ringBytes() const { return _ring; }
  const uint8_t *inputRingBytes() const { return _inputRing; }

  /* IORegistry properties mirroring the v3 device dictionary. */
  bool publishProperties();

  void noteClientOpen();
  void noteClientClosed();
  uint32_t clients() const { return _clients; } /* open clients, read only */

 private:
  bool failStart(IOService *provider);
  bool clientAllowed();
  void releaseResources();
  IOMemoryDescriptor *copyStatusMemoryLocked();

  IOLock *_lock;
  qcom_audio_nullsink::Device *_device;
  uint8_t *_ring;                 /* kRingBytes, owned by _ringMem */
  uint32_t _ringFrames;
  IOBufferMemoryDescriptor *_ringMem; /* wraps _ring for the output stream */
  uint8_t *_inputRing;            /* kInputRingBytes, zero-filled silence */
  uint32_t _inputRingFrames;
  IOBufferMemoryDescriptor *_inputRingMem; /* wraps _inputRing for input */
  IOMemoryDescriptor *_statusMem; /* wraps status_mapped->wire (40 B), made once */
  bool _started;                  /* registerService() was called */
  uint32_t _clients;
};

class KimitkAudioNullSinkUserClient : public IOAudio2DeviceUserClient {
  OSDeclareDefaultStructors(KimitkAudioNullSinkUserClient)

 public:
  bool initWithTask(task_t owningTask, void *securityID, UInt32 type) override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  void free() override;
  IOReturn clientClose() override;

  IOReturn registerNotificationPort(mach_port_t port, UInt32 type,
                                    io_user_reference_t refCon) override;
#if __LP64__
  IOReturn registerNotificationPort(mach_port_t port, UInt32 type,
                                    UInt32 refCon) override;
#endif
  IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options,
                               IOMemoryDescriptor **memory) override;
  IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                          IOExternalMethodDispatch *dispatch, OSObject *target,
                          void *reference) override;

 private:
  void releaseOwner();

  KimitkAudioNullSinkDevice *_owner;
  bool _closed; /* clientClose() ran: noteClientClosed() sent once */
};

/* Filled in by the driver at link time (C linkage: one instance per
 * kernel link, like the other y35a drivers' native_* counters). */
extern "C" {
extern qcom_audio_nullsink_driver::DriverStats native_qcom_audio_stats;
}

#endif  // QCOM_AUDIO_NULLSINK_DRIVER_H
