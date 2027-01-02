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
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOWorkLoop.h>

#include "QcomAudioNullSinkV3.h"
#include "../QcomQupI2c/y35a_tfa9897_ro_core.h"
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
#include "y35a_audio_pcm_bridge_v144.h"
#include "y35a_audio_pcm_bridge_wire_v144.h"
#endif

namespace qcom_audio_nullsink_driver {

enum : uint32_t {
  /* IORegistry "transport type" FourCC ('null').
   * 16G102 VirtualAudio.plugin CreatePhysicalDevice (0x1b2520..0x1b28c4)
   * has nine switch values over 'tran' ('airp' 'blue' 'dprt' 'hdmi'
   * 'mbus' 'null' 'strk' 'usb ' 'vlri') and returns NULL otherwise,
   * so Device_HAL_Common (0x19dd34) never takes hog mode ('oink') and
   * HALS_IOA2Device never calls IOServiceOpen. 'null' (0x6e756c6c)
   * enters NullDevice (0x388128 -> bl 0x19dd34 at 0x388130). */
  kTransportTypeNull = 0x6e756c6cu,
  /* IOAudio2DeviceUserClient open type. The HAL opens one type. */
  kUserClientType = 0u,
  /* IOLog lines per event kind per boot before the start succeeds (start
   * attempts, selector notes, selector failures, client opens, memory
   * mappings). */
  kLogLinesPerPhase = 8u,
  /* Capped handshake trace lines (clientMemoryForType status + externalMethod)
   * per boot so 16G102 bring-up shapes are visible without log spam. */
  kLogHandshakeLines = 16u,
  /* P1: after the start succeeded the selector notes and the memory
   * mappings get kLogLinesPerPhase * 4 lines (32) per boot. The budget
   * only grows: the HAL's first open consumes most of the initial 8. */
  kLogLinesSelectorBudget = 32u,
  /* P1: one statistics line per selector call (V2 needs the whole sel=
   * sequence of 0 to 12 in order). 64 lines per boot after the start
   * succeeded; the budget only grows. */
  kLogLinesSelectorStatBudget = 64u,
  /* IOBufferMemoryDescriptor alignment request for the PCM ring. IOKit
   * rounds it up to the kernel page size. */
  kRingAlignment = 4096u,
  /* Safe non-storm pump period (10 ms = 100 Hz) used by the shell instead
   * of the v3 core's 1000 us default. The pure v3 core stays unchanged. */
  kPumpPeriodUs = 10000u
};

/* V3 judge: the pump prints one statistics line 5 s after it started. */
constexpr uint64_t kPumpStatDelayNs = 5000000000ull;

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
  uint32_t notes_sent;          /* 4CC notifications sent via mach_msg_send_from_kernel_with_options */
  uint32_t logs_written;        /* IOLog lines written by this shell */
  uint32_t logs_suppressed;     /* lines past the per-event budget */
  /* P2 pump. */
  uint32_t pump_started;        /* pump timer installed on deviceStart / SetStreamActive */
  uint32_t pump_start_failures; /* work loop or timer could not be installed */
  uint32_t pump_ticks;          /* deviceTick() calls made by the pump */
  uint32_t pump_stopped;        /* pump timers cancelled and removed */
  /* P3 running state. */
  uint32_t running_true;        /* "is running" set to true (selector 0) */
  uint32_t running_false;       /* "is running" set to false (selector 1, stop) */
  uint32_t is_running;          /* current value of the property, 0 or 1 */
  /* P3 4CC notifications by class (all go through mach_msg_send_from_kernel_with_options). */
  uint32_t note_goin;           /* selector 0 ok */
  uint32_t note_halt;           /* never sent: no halt trigger in the evidence */
  uint32_t note_prop;           /* mute or data mute changed */
  uint32_t note_cval;           /* level changed (selector 2 or 8 ok) */
  uint32_t note_conf;           /* selector 1 ok */
  uint32_t note_skipped;        /* trigger fired with no notification port */
  uint32_t note_refused;        /* mach_msg_send_from_kernel_with_options returned an error */
  /* P3 selector disposition. */
  uint32_t selector_ext_ok;     /* selector 8 answered like selector 2 */
  uint32_t selector_refused_9;  /* selector 9 refused, reason logged */
  uint32_t selector_refused_11; /* selector 11 refused, reason logged */
  uint32_t selector_refused_12; /* selector 12 refused, reason logged */
};

/* One gate decision. ops->parse is PE_parse_boot_argn. Returns 1 only
 * when the argument is present and non-zero. */
int gateOpenFromBootArg(const qcom_audio_nullsink::BootArgOps *ops);

/* Host test only: clears the per-boot log budgets and the once-per-boot
 * UNVERIFIED block flag so that independent test cases start from a fresh
 * boot state. The kernel build never calls it (no timer reset is offered
 * to the driver). */
void resetLogBudgetsForTest();

/* Host test only: clears the process-wide pump statistics-line flag
 * (g_pumpStatLogged) and every driver statistics counter, as if a new boot
 * had started. The kernel build never calls it. */
void resetPumpStateForTest();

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

  /* P3: IORegistry "is running". Called by the user client with the state
   * lock held after selector 0 (true) or selector 1 (false) succeeded. */
  void setRunningLocked(bool running);

  void noteClientOpen();
  void noteClientClosed();
  uint32_t clients() const { return _clients; } /* open clients, read only */

  /* P2 pump state, read only (host test and diagnostics). */
  bool startPump();
  void stopPump();
  bool pumpArmed() const { return _pumpTimer != nullptr; }
  uint32_t pumpTicks() const { return _pumpTicks; }
  bool pumpStatLogged() const { return _pumpStatLogged; }
  /* Speaker state is independent of HAL null-sink volume/mute controls. */
  const y35a_tfa_pri_state &speakerState() const { return _speaker; }

#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  /* v144 PCM bridge, read only (host test and diagnostics). NULL when the
   * bridge was not allocated (gate closed or start failed). */
  const y35a_pcm_bridge_t *pcmBridge() const { return _pcmBridge; }
#endif

 private:
  bool failStart(IOService *provider);
  bool clientAllowed();
  void releaseResources();
  IOMemoryDescriptor *copyStatusMemoryLocked();

  static void onPumpTimer(OSObject *owner, IOTimerEventSource *sender);
  void pumpTick();
  void prepareSpeaker();
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  /* v144 PCM bridge: one IOMalloc block holding the bridge and both ring
   * buffers; its hooks are installed on _device->sink. Never reallocated. */
  bool wirePcmBridge();
  void freePcmBridge();
  y35a_pcm_bridge_t *_pcmBridge;
#endif
  y35a_tfa_pri_state _speaker;

  IOLock *_lock;
  IOLock *_pumpLock;
  qcom_audio_nullsink::Device *_device;
  uint8_t *_ring;                 /* kRingBytes, owned by _ringMem */
  uint32_t _ringFrames;
  IOBufferMemoryDescriptor *_ringMem; /* wraps _ring for the output stream */
  uint8_t *_inputRing;            /* kInputRingBytes, zero-filled silence */
  uint32_t _inputRingFrames;
  IOBufferMemoryDescriptor *_inputRingMem; /* wraps _inputRing for input */
  IOBufferMemoryDescriptor *_statusMem; /* kernel/user shared page hosting status_mapped */
  bool _started;                  /* registerService() was called */
  uint32_t _clients;
  /* P2 pump: one kernel timer on a private work loop, created lazily on
   * deviceStart / SetStreamActive (never in start()), cancelled in
   * deviceEnd / last clientClose / stop() / free(). */
  IOWorkLoop *_pumpLoop;
  IOTimerEventSource *_pumpTimer;
  uint64_t _pumpStartAbs;
  bool _pumpWanted; /* guarded by _lock; cleared before tearing down timer */
  bool _pumpArmed;  /* timer is armed; independent of the clock value */
  uint32_t _pumpTicks;
  bool _pumpStatLogged;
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
  void clearNotificationPort();
  IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options,
                               IOMemoryDescriptor **memory) override;
  IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                          IOExternalMethodDispatch *dispatch, OSObject *target,
                          void *reference) override;

  /* P3 notification state, read only (host test). */
  mach_port_t notifyPort() const { return _notifyPort; }
  UInt32 notifyType() const { return _notifyType; }

 private:
  void releaseOwner();
  IOReturn dispatchSelector(uint32_t selector, IOExternalMethodArguments *args);
  void emitNote(uint32_t fourcc, uint32_t ref, uint32_t controlId);

  KimitkAudioNullSinkDevice *_owner;
  bool _closed; /* clientClose() ran: noteClientClosed() sent once */
  /* P3: port registered by registerNotificationPort(); the 4CC goes into
   * msg.msgh_id via mach_msg_send_from_kernel_with_options(); cval also
   * carries the verified count and 32-byte control/value record. */
  mach_port_t _notifyPort;
  UInt32 _notifyType;
};

/* Filled in by the driver at link time (C linkage: one instance per
 * kernel link, like the other y35a drivers' native_* counters). */
extern "C" {
extern qcom_audio_nullsink_driver::DriverStats native_qcom_audio_stats;
}

#endif  // QCOM_AUDIO_NULLSINK_DRIVER_H
