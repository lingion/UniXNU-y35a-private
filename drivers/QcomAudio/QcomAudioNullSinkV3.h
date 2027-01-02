// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// QcomAudioNullSinkV3.h -- zero-MMIO null-sink audio adapter, version 3
// (16G102 final alignment). Pure adapter logic: no IOAudio2Family class,
// no IOKit type, no register address, no volatile access, no hardware
// write primitive. Includes only <stddef.h> and <stdint.h>; no libc call,
// no floating point, no dynamic allocation.
//
// Contract sources
//   KIMITK-16g102-coreaudio-consumer-contract.md (2026-12-31, unslid
//   dyld_shared_cache_arm64 of Y35A_16G102_N61_v4i.dmg, CoreAudio base
//   0x184228000). Section numbers in comments refer to that document:
//     2.1 status page must be larger than 0x27 bytes (cmp w8,#0x27)
//     2.2 +0x00 Sample Time u64, +0x08 Host Time u64, +0x10 Time Stamp
//         Seed u64; read order seed, host, sample, seed, host, sample
//     2.3 +0x18 and +0x20 are u64 position counters the HAL reads, keeps
//         the larger value of and writes back
//     2.4 Engine Running: no read found in the HAL; never assumed
//     3   memoryType: 0 status, 0x10000000+streamID stream buffer,
//         0x20000000+blockID data exchange block, 0x30000000|blockID
//         control block; 0x80000004 is a format flags value
//     4   control dictionary keys are CFString, class is a FourCC
//         (levl, slct, blok); 305/303/304 are not hard-coded
//     5   IOAudio2Device match, device UID, is private=false,
//         output streams / input streams, 8-key format dictionary
//   KIMITK-16g102-ioaudio2-contract-evidence.md: selector 0-12 call
//   shapes, 40-byte ASBD, 40-byte status page.
//
// VERIFIED_ON_16G102 (user-space consumer)
//   status page offsets and seqlock read order, position write-back,
//   the four memoryType formulas, control keys and FourCC classes,
//   range map keys, device match / dedupe / is private gate, stream and
//   format dictionary keys.
//
// UNVERIFIED_ON_16G102 (each one is an explicit Config item and appears
// in the startup log)
//   which of +0x18 / +0x20 is Client Input position (2.3)
//   Engine Running (2.4)
//   meaning of selectors 0, 1, 9, 11 and handlers of 7, 8, 12
//   acceptance of 0x80000004 as a format flags value (3)
//   4CC notifications goin/halt/prop/cval/conf (6)
//   audioDeviceStates == NULL trigger condition (5.5)
//   class FourCC of the mute control: "mute" per the 16G102 report,
//   "togl" kept as the alternative in Config::mute_class
//
// Kernel readiness: no recursion, bounded loops, fixed-size structs, no
// virtual methods, no exceptions, no RTTI, no libc, boot-arg gate
// y35a_audio_nullsink=1 default off.

#ifndef QCOM_AUDIO_NULLSINK_V3_H
#define QCOM_AUDIO_NULLSINK_V3_H

#include <stddef.h>
#include <stdint.h>

/* v144 PCM bridge gate (default OFF). At 0 the sink compiles and behaves
 * exactly like the 3a9aa2f baseline: no hook field, no call, no extra
 * include. At 1 the shell installs two hooks on the sink; sinkAdvance
 * publishes the playback frames before clearing them and fills the input
 * ring with captured frames. */
#ifndef Y35A_AUDIO_PCM_BRIDGE_ENABLE
#define Y35A_AUDIO_PCM_BRIDGE_ENABLE 0
#endif

#if (Y35A_AUDIO_PCM_BRIDGE_ENABLE != 0) && (Y35A_AUDIO_PCM_BRIDGE_ENABLE != 1)
#error Y35A_AUDIO_PCM_BRIDGE_ENABLE_must_be_zero_or_one
#endif

namespace qcom_audio_nullsink {

/* ------------------------------------------------------------------ */
/* 1. Constants                                                       */
/* ------------------------------------------------------------------ */

enum : uint32_t {
  kSampleRateHz = 48000u,
  kBitsPerChannel = 16u,
  kChannelsPerFrame = 2u,
  kBytesPerChannel = kBitsPerChannel / 8u,
  kBytesPerFrame = kBytesPerChannel * kChannelsPerFrame,
  kInputChannelsPerFrame = 1u,
  kInputBytesPerFrame = kBytesPerChannel * kInputChannelsPerFrame,
  kFramesPerPacket = 1u,
  kBytesPerPacket = kBytesPerFrame,
  /* kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked.
   * Contract 3: a format flags value, never a memoryType. */
  kSampleBitsFlag = 0x80000000u,
  kSamplePackedFlag = 0x00000004u,
  kFormatFlags = kSampleBitsFlag | kSamplePackedFlag,
  /* PCM ring: 16384 frames x 4 bytes (5420Xnu io buffer frame size).
   * Input ring: 16384 frames x 2 bytes (1 ch 16-bit safe silence). */
  kIoBufferFrameSize = 16384u,
  kRingBytes = kIoBufferFrameSize * kBytesPerFrame,
  kInputRingBytes = kIoBufferFrameSize * kInputBytesPerFrame,
  kDefaultBufferMappingOptions = 1u,
  kVolumeMin = 0u,
  kVolumeMax = 100u,
  kVolumeStepDiv = 16u,
  kVolumeSubsteps = kVolumeMax * kVolumeStepDiv,
  kVolumeStep = kVolumeMax,
  kControlLevelId = 305u,
  kControlMuteId = 303u,
  kControlDataMuteId = 304u,
  kControlScopeOutput = 0x6f757470u, /* 'outp' */
  kControlElementMain = 0u,
  /* Property selectors are truncated to 6 by the HAL (4.2). */
  kPropertySelectorsMax = 6u,
  /* memoryType formulas (3). */
  kMapTypeStatus = 0x00000000u,
  kMapTypeStreamBase = 0x10000000u,
  kMapTypeExchangeBase = 0x20000000u,
  kMapTypeControlBase = 0x30000000u,
  /* 24 is the Apple Wiki layout; the 16G102 HAL refuses any page of
   * 0x27 bytes or less (2.1). */
  kStatusV1Bytes = 24u,
  kStatusV2Bytes = 40u,
  kStatusMinBytes = 40u,
  kStatusHalMinInclusive = 0x27u,
  /* Stream ids are device-defined integers (5.3). */
  kDefaultStreamId = 2u,
  kDefaultInputStreamId = 1u,
  kDeviceDictItems = 64u,
  /* Node budget: deviceDescBuild needs about 113 nodes (output stream 25,
   * input stream 25, format 9, level 12, mute 6, dmut 6, selector 15,
   * exchange 4, control 4, device 7). 160 leaves headroom. */
  kDescPoolItems = 160u
};

constexpr uint64_t kSampleRateBits = 0x40e7700000000000ull; /* 48000.0 */

constexpr int32_t kDbFloor = -57;
constexpr int64_t kDbFloorQ32 = -245366784000ll; /* -57 << 32 */
constexpr int64_t kDbPerStepQ32 = 2448131358ll;  /* (57 << 32) / 100 */

constexpr const char *kBootArg = "y35a_audio_nullsink";

constexpr uint32_t fourcc(char a, char b, char c, char d) {
  return (static_cast<uint32_t>(static_cast<uint8_t>(a)) << 24) |
         (static_cast<uint32_t>(static_cast<uint8_t>(b)) << 16) |
         (static_cast<uint32_t>(static_cast<uint8_t>(c)) << 8) |
         static_cast<uint32_t>(static_cast<uint8_t>(d));
}

/* FourCC values (4.2 / 4.3, evidence 4). */
enum : uint32_t {
  kFourccLpcm = 0x6c70636du, /* 'lpcm' */
  kFourccLevl = 0x6c65766cu, /* 'levl' level control */
  kFourccSlct = 0x736c6374u, /* 'slct' selector control */
  kFourccBlok = 0x626c6f6bu, /* 'blok' block control */
  kFourccVlme = 0x766c6d65u, /* 'vlme' volume */
  kFourccMute = 0x6d757465u, /* 'mute' mute, per report */
  kFourccTogl = 0x746f676cu, /* 'togl' toggle base class */
  kFourccDmut = 0x646d7574u, /* 'dmut' data mute */
  kFourccDsrC = 0x64737263u, /* 'dsrc' data source */
  kFourccSpkr = 0x73706b72u, /* 'spkr' speaker */
  kFourccIspk = 0x6973706bu, /* 'ispk' internal speaker terminal type */
  kFourccImic = 0x696d6963u, /* 'imic' internal microphone terminal type */
  kFourccEmic = 0x656d6963u, /* 'emic' external microphone terminal type */
  kFourccOutp = 0x6f757470u, /* 'outp' output scope */
  kFourccGlob = 0x676c6f62u  /* 'glob' global scope */
};

/* Input-stream descriptor contract (v142 KIMITK-BT-virtualaudio-transport-rca
 * section 3). These are the values the kernel writes and validates:
 *   stream ID            SInt32 1 (kDefaultInputStreamId)
 *   starting channel     SInt32 non-zero, written as 1; 0 is refused
 *                        (QcomAudioNullSinkV3.cpp:831-834)
 *   terminal type        SInt32 FourCC 'imic' (internal microphone)
 * The user-space acceptance of the integer 'imic' value and the
 * user-space behavior for starting channel 0 are both UNVERIFIED. */
constexpr uint32_t kInputStartingChannel = 1u;
constexpr uint32_t kInputTerminalTypeFourcc = kFourccImic;

/* 4CC notifications (6; UNVERIFIED_ON_16G102). */
enum : uint32_t {
  kNoteGoin = 0x676f696eu, /* 'goin' */
  kNoteHalt = 0x68616c74u, /* 'halt' */
  kNoteProp = 0x70726f70u, /* 'prop' */
  kNoteCval = 0x6376616cu, /* 'cval' */
  kNoteConf = 0x636f6e66u  /* 'conf' */
};

/* IOAudio2DeviceUserClient externalMethod selectors, 16G102 user-space
 * call sites (evidence 3). */
enum : uint32_t {
  kSelectorStart = 0u,
  kSelectorEnd = 1u,
  kSelectorSetControlValue = 2u,
  kSelectorPerformConfigChange = 3u,
  kSelectorSetNominalSampleRate = 4u,
  kSelectorMapEngineStatus = kSelectorSetNominalSampleRate, /* legacy name */
  kSelectorSetStreamCurrentFormat = 5u,
  kSelectorSetStreamActive = 6u,
  kSelectorMapIOBufferForStream = 7u,
  kSelectorSetControlValueExtended = 8u,
  kSelectorSelector9 = 9u,
  kSelectorStartIOWithFlags = 10u,
  kSelectorSelector11 = 11u,
  kSelectorSelector12 = 12u,
  kSelectorCount = 13u
};

/* ------------------------------------------------------------------ */
/* 2. Return codes                                                    */
/* ------------------------------------------------------------------ */

enum Status {
  kOk = 0,
  kErrNull = 1,
  kErrControlId = 2,
  kErrValue = 3,
  kErrSampleRate = 4,
  kErrFormat = 5,
  kErrStream = 6,
  kErrState = 7,
  kErrSelector = 8,
  kErrGate = 9,
  kErrMapType = 10,
  kErrArgLength = 11,
  kErrArg = 12
};

/* ------------------------------------------------------------------ */
/* 3. Format descriptor                                               */
/* ------------------------------------------------------------------ */

/* Kernel ABI type (XNU AudioStreamBasicDescription; double kept
 * opaque). The 16G102 HAL sends 40 bytes here (selector 5, w5=0x28). */
struct Asbd {
  uint32_t format_id; /* 'lpcm' */
  uint32_t format_flags;
  uint32_t bytes_per_packet;
  uint32_t frames_per_packet;
  uint32_t bytes_per_frame;
  uint32_t channels_per_frame;
  uint32_t bits_per_channel;
  union {
    uint64_t bits;
    double value;
  } sample_rate;
};

struct Format {
  uint32_t sample_rate_hz;
  uint32_t bits_per_channel;
  uint32_t channels;
  uint32_t bytes_per_frame;
  uint32_t format_flags;
};

/* ------------------------------------------------------------------ */
/* 4. Volume state machine                                            */
/* ------------------------------------------------------------------ */

/* 0..100 integer volume in 1600 sub-steps (16 per unit). The integer
 * reported to the level control is sub-steps / 16 rounded to nearest.
 * One Vol+ / Vol- step moves 100 sub-steps (1/16 of the range). */
struct Volume {
  uint32_t substeps; /* 0..1600 */
  uint32_t muted;    /* 0 or 1 */
  uint32_t data_muted; /* independent software dmut control, 0 or 1 */
};

/* ------------------------------------------------------------------ */
/* 5. Zero-copy sink, counters, snapshot                              */
/* ------------------------------------------------------------------ */

/* One output stream of the null sink. The PCM ring belongs to the
 * caller (CoreAudio's io buffer). The sink reads it frame by frame in
 * place; no buffer is copied anywhere. */
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
/* v144 PCM bridge hooks, installed by the shell. The core stays free of
 * the bridge headers so its freestanding contract is unchanged; a null
 * hook is a no-op. */
typedef void (*y35a_pcm_wire_advance_fn)(
    void *ctx, const uint8_t *out_ring, uint32_t out_ring_frames,
    uint32_t out_pos, uint32_t frames, uint8_t *in_ring,
    uint32_t in_ring_frames, uint32_t in_pos, uint32_t capture_active);
typedef void (*y35a_pcm_wire_volume_fn)(void *ctx, uint32_t level,
                                        uint32_t muted, uint32_t data_muted);
#endif

struct Sink {
  const uint8_t *ring;      /* borrowed PCM ring */
  uint32_t ring_frames;     /* capacity in frames */
  uint32_t stream_id;       /* stream id this sink is registered for */
  uint32_t started;         /* 0/1: selector 0 start, selector 1 end */
  uint32_t active;          /* 0/1: selector 6 setStreamActive */
  uint32_t io_running;      /* 0/1: selector 10 startIOWithFlags */
  uint32_t read_pos;        /* next frame to consume, 0..ring_frames-1 */
  uint64_t frames_consumed; /* frames taken from the ring */
  uint64_t silence_frames;  /* consumed frames that held no user data */
  uint64_t zeroed_frames;   /* consumed frames cleared after reading */
  uint64_t drop_frames;     /* advance calls while not active */
  uint64_t overrun_frames;  /* frames reported behind the read position */
  uint32_t generation;      /* bumps on every start */
  uint64_t buffer_time;     /* host time of the last advance */
  uint32_t start_io_flags;  /* flags passed to selector 10 */
  Format format;
  Volume volume;
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  y35a_pcm_wire_advance_fn pcm_wire_advance; /* playback + capture hook */
  y35a_pcm_wire_volume_fn pcm_wire_volume;   /* volume snapshot hook */
  void *pcm_wire_ctx;                        /* borrowed bridge */
  uint8_t *pcm_in_ring;                      /* borrowed input ring */
  uint32_t pcm_in_ring_frames;               /* input ring capacity */
  uint32_t pcm_in_active;                    /* input stream active 0/1 */
#endif
};

struct Snapshot {
  uint32_t started;
  uint32_t active;
  uint32_t io_running;
  uint32_t stream_id;
  uint32_t generation;
  uint32_t read_pos;
  uint32_t ring_frames;
  uint32_t bytes_per_frame;
  uint32_t sample_rate_hz;
  uint32_t level;
  uint32_t muted;
  uint32_t silent;
  uint32_t start_io_flags;
  uint64_t frames_consumed;
  uint64_t silence_frames;
  uint64_t zeroed_frames;
  uint64_t drop_frames;
  uint64_t overrun_frames;
  uint64_t buffer_time;
};

/* Legacy 24-byte content layout: content only, never a mapping size
 * (2.1). */
struct StatusV1 {
  uint64_t buffer_sample_start;
  uint64_t buffer_time;
  uint64_t unknown;
};

/* 40-byte engine status page (2.2). The HAL reads seed, host, sample,
 * seed, host, sample and retries while the two halves differ, so the
 * writer publishes with an odd seed first and an even seed last. */
struct StatusV2 {
  uint64_t sample_time; /* +0x00 Sample Time */
  uint64_t host_time;   /* +0x08 Host Time */
  uint64_t seed;        /* +0x10 Time Stamp Seed, odd while publishing */
  uint64_t position_a;  /* +0x18 u64 position counter, HAL write-back */
  uint64_t position_b;  /* +0x20 u64 position counter, HAL write-back */
};

/* Status page state. The kernel shell maps `wire` read/write so the
 * HAL can write position_a / position_b back (2.3). The adapter never
 * caches the two counters: they live in `wire` only. */
struct StatusPage {
  uint8_t wire[kStatusV2Bytes]; /* little-endian on-wire view */
  uint32_t position_writebacks; /* HAL write-backs observed */
  uint32_t publish_attempts;    /* seqlock retries counted on read */
};

/* Live view read through the seqlock (2.2). */
struct StatusRead {
  uint64_t sample_time;
  uint64_t host_time;
  uint64_t seed;
  uint64_t position_a;
  uint64_t position_b;
  uint32_t retries;
};

/* ------------------------------------------------------------------ */
/* 6. memoryType (3)                                                  */
/* ------------------------------------------------------------------ */

enum MapKind {
  kMapKindInvalid = 0,
  kMapKindStatus = 1,
  kMapKindStream = 2,
  kMapKindExchange = 3,
  kMapKindControl = 4
};

struct MapTypeDecoded {
  uint32_t kind; /* MapKind */
  uint32_t id;   /* streamID or blockID */
};

inline uint32_t statusMemType() { return kMapTypeStatus; }
inline uint32_t streamMemType(uint32_t stream_id) {
  return kMapTypeStreamBase + stream_id;
}
inline uint32_t exchangeMemType(uint32_t block_id) {
  return kMapTypeExchangeBase + block_id;
}
inline uint32_t controlMemType(uint32_t block_id) {
  return kMapTypeControlBase | block_id;
}

/* 0x80000004 and every other 0x8xxxxxxx type are rejected: that value
 * is a format flags value, never a memoryType. blockID must fit in 28
 * bits (blockID >> 28 == 0) for the exchange type. */
Status mapTypeDecode(uint32_t memory_type, MapTypeDecoded *out);

/* ------------------------------------------------------------------ */
/* 7. CFString-keyed dictionary model (no CoreFoundation)             */
/* ------------------------------------------------------------------ */

enum ValueKind {
  kValueNone = 0,
  kValueSint32 = 1, /* CFNumber SInt32: ids, selectors, flags, counts */
  kValueUint64 = 2, /* CFNumber 64-bit: Q32.32 sample rate, dB values */
  kValueBool = 3,   /* CFBoolean */
  kValueString = 4, /* CFString */
  kValueArray = 5,  /* CFArray */
  kValueDict = 6    /* CFDictionary */
};

enum FourccFlags : uint32_t {
  kFourccStrictCase = 1u << 0, /* only [A-Za-z0-9] count as FourCC chars */
  kFourccRejectEmpty = 1u << 1 /* an empty string is a failure */
};

struct FourccResult {
  uint32_t value;
  uint8_t length; /* byte length of the string */
  uint8_t valid;  /* 1 when exactly 4 FourCC chars were collected */
  uint8_t chars;  /* FourCC characters collected */
};

/* One dictionary node. A String / Number / Bool node carries its value
 * directly; an Array node lists `count` children in `items`; a Dict
 * node lists `count` keyed pairs in `items`. All items live in one
 * caller-owned pool, so every dictionary is a {items, count} view. */
struct Kv {
  const char *key;
  const char *text; /* string value or key text */
  uint16_t text_len;
  uint8_t kind; /* ValueKind */
  uint32_t num_lo;
  uint32_t num_hi;
  uint32_t count;
  uint16_t items[kDeviceDictItems];
};

/* Dictionary view. A view is one of two shapes:
 *   - plain run: {base, items, count, node = nullptr}; members are the
 *     contiguous nodes at items[0..count-1] (a dict node's own member
 *     list when the builder kept it contiguous).
 *   - node-backed: node != nullptr; members are the nodes at the pool
 *     indices stored in node->items[0..count-1], resolved against `base`
 *     (the pool start). Array and dict nodes whose members are not
 *     contiguous use this shape.
 * A view built directly with `items` only (base == nullptr, node ==
 * nullptr) resolves children against `items`. */
struct Dict {
  const Kv *base;
  const Kv *items;
  uint32_t count;
  const Kv *node;
};

struct DescPool {
  Kv items[kDescPoolItems];
  uint32_t count;
};

/* FourCC helpers. */
Status fourccFromString(const char *text, uint32_t flags, FourccResult *out);
Status controlClassFourcc(const char *text, uint32_t *out);

/* Dictionary accessors; nullptr / kErrNull when absent, kErrValue on a
 * kind mismatch. */
const Kv *dictFind(const Dict *dict, const char *key);
Status dictString(const Dict *dict, const char *key, const char **text,
                  uint32_t *len);
Status dictSint32(const Dict *dict, const char *key, uint32_t *out);
Status dictUint64(const Dict *dict, const char *key, uint64_t *out);
Status dictBool(const Dict *dict, const char *key, uint32_t *out);
Status dictArray(const Dict *dict, const char *key, Dict *out);
Status dictDict(const Dict *dict, const char *key, Dict *out);
Status dictArrayItems(const Dict *dict, const char *key, Dict *out);
Status dictMembers(const Dict *dict, const char *key, Dict *out);

/* Control definition and validators (4). */
struct ControlDef {
  uint32_t control_id;
  const char *class_name;      /* FourCC as text, e.g. "levl" */
  const char *base_class_name; /* FourCC as text, e.g. "vlme" */
  const char *scope_name;      /* "outp" */
  uint32_t element;
  uint32_t class_fourcc;
  uint32_t base_class_fourcc;
  uint32_t scope_fourcc;
  uint32_t property_selectors[kPropertySelectorsMax];
  uint32_t selector_count;
};

struct RangeMap {
  uint32_t start_int_value;
  int64_t start_db_value; /* Q32.32 */
  uint32_t integer_steps;
  int64_t db_per_step; /* Q32.32 */
};

Status controlDefValidate(const ControlDef *def);
Status controlDictValidate(const Dict *dict, const ControlDef *def);
Status rangeMapValidate(const RangeMap *map);
Status levelDictValidate(const Dict *dict);
Status muteDictValidate(const Dict *dict, uint32_t class_fourcc,
                        uint32_t base_fourcc);
Status selectorDictValidate(const Dict *dict);
Status formatDictValidate(const Dict *dict, const Format *expect);
Status formatRangeDictValidate(const Dict *dict, const Format *expect);
Status streamDictValidate(const Dict *dict, const Format *expect,
                          uint32_t expected_stream_id,
                          uint32_t expected_mapping_options,
                          uint32_t expected_terminal_type);
/* Unified input-stream contract verifier: stream ID 1, starting channel
 * non-zero (contract value 1), terminal type SInt32 FourCC 'imic'. Fills
 * the three *_out values when the pointers are non-null. Returns kOk only
 * when every rule holds; kErrValue otherwise. */
Status inputStreamContractVerify(const Dict *stream,
                                 uint32_t expected_stream_id,
                                 uint32_t *out_stream_id,
                                 uint32_t *out_starting_channel,
                                 uint32_t *out_terminal_type);

/* ------------------------------------------------------------------ */
/* 8. Explicit config items                                           */
/* ------------------------------------------------------------------ */

#ifndef QCOM_AUDIO_NULLSINK_LEVEL_ID
#define QCOM_AUDIO_NULLSINK_LEVEL_ID 305u
#endif
#ifndef QCOM_AUDIO_NULLSINK_MUTE_ID
#define QCOM_AUDIO_NULLSINK_MUTE_ID 303u
#endif
#ifndef QCOM_AUDIO_NULLSINK_DMUT_ID
#define QCOM_AUDIO_NULLSINK_DMUT_ID 304u
#endif
#ifndef QCOM_AUDIO_NULLSINK_STREAM_ID
#define QCOM_AUDIO_NULLSINK_STREAM_ID 2u
#endif
#ifndef QCOM_AUDIO_NULLSINK_STREAM_INPUT_ID
#define QCOM_AUDIO_NULLSINK_STREAM_INPUT_ID 1u
#endif
#ifndef QCOM_AUDIO_NULLSINK_FORMAT_FLAGS
#define QCOM_AUDIO_NULLSINK_FORMAT_FLAGS 0x80000004u
#endif
#ifndef QCOM_AUDIO_NULLSINK_STATUS_LAYOUT
#define QCOM_AUDIO_NULLSINK_STATUS_LAYOUT 40u
#endif
#ifndef QCOM_AUDIO_NULLSINK_MAP_STREAM_BASE
#define QCOM_AUDIO_NULLSINK_MAP_STREAM_BASE 0x10000000u
#endif
#ifndef QCOM_AUDIO_NULLSINK_MAP_EXCHANGE_BASE
#define QCOM_AUDIO_NULLSINK_MAP_EXCHANGE_BASE 0x20000000u
#endif
#ifndef QCOM_AUDIO_NULLSINK_MAP_CONTROL_BASE
#define QCOM_AUDIO_NULLSINK_MAP_CONTROL_BASE 0x30000000u
#endif
#ifndef QCOM_AUDIO_NULLSINK_DEVICE_UID
#define QCOM_AUDIO_NULLSINK_DEVICE_UID "com.kimitk.QcomAudioNullSinkV3"
#endif
#ifndef QCOM_AUDIO_NULLSINK_BUFFER_MAPPING_OPTIONS
#define QCOM_AUDIO_NULLSINK_BUFFER_MAPPING_OPTIONS 1u
#endif
#ifndef QCOM_AUDIO_NULLSINK_MUTE_CLASS
#define QCOM_AUDIO_NULLSINK_MUTE_CLASS "mute"
#endif
#ifndef QCOM_AUDIO_NULLSINK_PUMP_PERIOD_US
#define QCOM_AUDIO_NULLSINK_PUMP_PERIOD_US 1000u
#endif

struct Config {
  uint32_t level_id;               /* device-defined control ID */
  uint32_t mute_id;                /* device-defined control ID */
  uint32_t data_mute_id;           /* device-defined control ID */
  uint32_t output_stream_id;       /* direction comes from the array */
  uint32_t input_stream_id;
  uint32_t format_flags;           /* format dict only, never memoryType */
  uint32_t status_layout;          /* 24 or 40; 40 is the HAL minimum */
  uint32_t map_stream_base;        /* 0x10000000 */
  uint32_t map_exchange_base;      /* 0x20000000 */
  uint32_t map_control_base;       /* 0x30000000 */
  const char *device_uid;          /* CFString, required by the HAL */
  uint32_t buffer_mapping_options; /* stream key, default 1 */
  const char *mute_class;          /* "mute" per report, or "togl" */
  uint32_t pump_period_us;         /* device clock advance per tick */
};

/* Device dictionary roots: indices into the pool. The device view is
 * pool.items[device_root].count entries starting at the first member. */
struct DeviceDesc {
  Config config;
  Format format;
  Format input_format;
  DescPool *pool;
  uint16_t device_root;
  uint16_t stream_root;
  uint16_t input_stream_root;
  uint16_t format_root;
  uint16_t level_root;
  uint16_t mute_root;
  uint16_t dmut_root;
  uint16_t selector_root;
  uint16_t exchange_root;
  uint16_t control_root;
};

Status deviceDictValidate(const Dict *dict, const Config *cfg,
                          const Format *expect);

inline Status configDefaults(Config *c) {
  if (c == nullptr) {
    return kErrNull;
  }
  c->level_id = QCOM_AUDIO_NULLSINK_LEVEL_ID;
  c->mute_id = QCOM_AUDIO_NULLSINK_MUTE_ID;
  c->data_mute_id = QCOM_AUDIO_NULLSINK_DMUT_ID;
  c->output_stream_id = QCOM_AUDIO_NULLSINK_STREAM_ID;
  c->input_stream_id = QCOM_AUDIO_NULLSINK_STREAM_INPUT_ID;
  c->format_flags = QCOM_AUDIO_NULLSINK_FORMAT_FLAGS;
  c->status_layout = QCOM_AUDIO_NULLSINK_STATUS_LAYOUT;
  c->map_stream_base = QCOM_AUDIO_NULLSINK_MAP_STREAM_BASE;
  c->map_exchange_base = QCOM_AUDIO_NULLSINK_MAP_EXCHANGE_BASE;
  c->map_control_base = QCOM_AUDIO_NULLSINK_MAP_CONTROL_BASE;
  c->device_uid = QCOM_AUDIO_NULLSINK_DEVICE_UID;
  c->buffer_mapping_options = QCOM_AUDIO_NULLSINK_BUFFER_MAPPING_OPTIONS;
  c->mute_class = QCOM_AUDIO_NULLSINK_MUTE_CLASS;
  c->pump_period_us = QCOM_AUDIO_NULLSINK_PUMP_PERIOD_US;
  return kOk;
}

inline Status configValidate(const Config *c) {
  if (c == nullptr) {
    return kErrNull;
  }
  if (c->level_id == c->mute_id || c->level_id == c->data_mute_id ||
      c->mute_id == c->data_mute_id) {
    return kErrValue;
  }
  if (c->output_stream_id == c->input_stream_id) {
    return kErrValue;
  }
  if (c->status_layout != kStatusV1Bytes && c->status_layout != kStatusV2Bytes) {
    return kErrValue;
  }
  if (c->format_flags == 0u) {
    return kErrValue;
  }
  if (c->map_stream_base != kMapTypeStreamBase ||
      c->map_exchange_base != kMapTypeExchangeBase ||
      c->map_control_base != kMapTypeControlBase) {
    return kErrMapType;
  }
  if (c->device_uid == nullptr || c->device_uid[0] == '\0') {
    return kErrValue;
  }
  if (c->buffer_mapping_options == 0u) {
    return kErrValue;
  }
  FourccResult r;
  if (c->mute_class == nullptr ||
      fourccFromString(c->mute_class, kFourccStrictCase | kFourccRejectEmpty,
                       &r) != kOk ||
      (r.value != kFourccMute && r.value != kFourccTogl)) {
    return kErrValue;
  }
  if (c->pump_period_us == 0u || c->pump_period_us > 100000u) {
    return kErrValue;
  }
  return kOk;
}

/* ------------------------------------------------------------------ */
/* 9. Argument shapes of the 13 selectors (16G102 user-space)         */
/* ------------------------------------------------------------------ */

struct ArgShape {
  uint32_t selector;
  uint32_t scalar_in;
  uint32_t struct_in_bytes;
  uint32_t scalar_out;
  uint32_t struct_out_bytes;
  uint8_t variable; /* 1 when the HAL call has a variable shape */
  uint8_t named;    /* 1 when the HAL has a method name next to it */
};

/* Observed 16G102 calls. Selector 8 supports only the N=1 struct form;
 * larger batches fail closed. Shapes do not establish 10/11/12 semantics. */
const ArgShape kSelectorTable[kSelectorCount] = {
    {0u, 0u, 0u, 0u, 0u, 0u, 0u},  /* 0  start */
    {1u, 0u, 0u, 0u, 0u, 0u, 0u},  /* 1  end */
    {2u, 2u, 0u, 1u, 0u, 0u, 0u},  /* 2  setControlValue */
    {3u, 0u, 32u, 0u, 0u, 0u, 1u}, /* 3  PerformConfigChange */
    {4u, 0u, 8u, 0u, 0u, 0u, 1u},  /* 4  nominal rate Q32.32 in */
    {5u, 1u, 40u, 0u, 0u, 0u, 1u}, /* 5  streamID + wire format */
    {6u, 2u, 0u, 0u, 0u, 0u, 1u},  /* 6  SetStreamActive */
    {7u, 3u, 0u, 0u, 0u, 1u, 1u},  /* 7  MapIOBufferForStream */
    {8u, 0u, 8u, 0u, 4u, 0u, 1u},  /* 8  controlID/value -> actual */
    {9u, 3u, 0u, 0u, 0u, 0u, 0u},  /* 9  unnamed */
    {10u, 1u, 0u, 1u, 0u, 0u, 0u}, /* 10 semantics unverified */
    {11u, 1u, 0u, 1u, 0u, 0u, 0u}, /* 11 semantics unverified */
    {12u, 2u, 0u, 0u, 0u, 0u, 0u}, /* 12 second scalar is Q32.32 */
};

inline const ArgShape *selectorTable() { return kSelectorTable; }

inline Status selectorCheckInput(uint32_t selector, uint32_t scalar_in,
                                 uint32_t struct_in_bytes) {
  if (selector >= kSelectorCount) {
    return kErrSelector;
  }
  const ArgShape *s = &selectorTable()[selector];
  if (s->variable != 0u) {
    if (scalar_in < s->scalar_in) {
      return kErrArgLength;
    }
  } else if (scalar_in != s->scalar_in) {
    return kErrArgLength;
  }
  if (s->struct_in_bytes == 0u) {
    if (struct_in_bytes != 0u) {
      return kErrArgLength;
    }
  } else if (struct_in_bytes != s->struct_in_bytes) {
    return kErrArgLength;
  }
  return kOk;
}

inline Status selectorCheckOutput(uint32_t selector, uint32_t scalar_out,
                                  uint32_t struct_out_bytes) {
  if (selector >= kSelectorCount) {
    return kErrSelector;
  }
  const ArgShape *s = &selectorTable()[selector];
  if (s->variable != 0u) {
    if (scalar_out < s->scalar_out) {
      return kErrArgLength;
    }
  } else if (scalar_out != s->scalar_out) {
    return kErrArgLength;
  }
  if (s->struct_out_bytes == 0u) {
    if (struct_out_bytes != 0u) {
      return kErrArgLength;
    }
  } else if (struct_out_bytes != s->struct_out_bytes) {
    return kErrArgLength;
  }
  return kOk;
}

/* ------------------------------------------------------------------ */
/* 10. Little-endian helpers (no memcpy)                              */
/* ------------------------------------------------------------------ */

inline uint32_t loadLe32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

inline uint64_t loadLe64(const uint8_t *p) {
  return static_cast<uint64_t>(loadLe32(p)) |
         (static_cast<uint64_t>(loadLe32(p + 4)) << 32);
}

inline void storeLe32(uint8_t *p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
  p[2] = static_cast<uint8_t>(v >> 16);
  p[3] = static_cast<uint8_t>(v >> 24);
}

inline void storeLe64(uint8_t *p, uint64_t v) {
  storeLe32(p, static_cast<uint32_t>(v));
  storeLe32(p + 4, static_cast<uint32_t>(v >> 32));
}

/* ------------------------------------------------------------------ */
/* 11. Core functions (inline, no libc call)                          */
/* ------------------------------------------------------------------ */

inline Status formatDefault(Format *f) {
  if (f == nullptr) {
    return kErrNull;
  }
  f->sample_rate_hz = kSampleRateHz;
  f->bits_per_channel = kBitsPerChannel;
  f->channels = kChannelsPerFrame;
  f->bytes_per_frame = kBytesPerFrame;
  f->format_flags = QCOM_AUDIO_NULLSINK_FORMAT_FLAGS;
  return kOk;
}

inline int formatIsSupported(const Format *f) {
  return f != nullptr && f->sample_rate_hz == kSampleRateHz &&
         f->bits_per_channel == kBitsPerChannel &&
         f->channels == kChannelsPerFrame &&
         f->bytes_per_frame == kBytesPerFrame &&
         f->format_flags == QCOM_AUDIO_NULLSINK_FORMAT_FLAGS;
}

inline Status inputFormatDefault(Format *f) {
  if (f == nullptr) {
    return kErrNull;
  }
  f->sample_rate_hz = kSampleRateHz;
  f->bits_per_channel = kBitsPerChannel;
  f->channels = kInputChannelsPerFrame;
  f->bytes_per_frame = kInputBytesPerFrame;
  f->format_flags = QCOM_AUDIO_NULLSINK_FORMAT_FLAGS;
  return kOk;
}

inline int inputFormatIsSupported(const Format *f) {
  return f != nullptr && f->sample_rate_hz == kSampleRateHz &&
         f->bits_per_channel == kBitsPerChannel &&
         f->channels == kInputChannelsPerFrame &&
         f->bytes_per_frame == kInputBytesPerFrame &&
         f->format_flags == QCOM_AUDIO_NULLSINK_FORMAT_FLAGS;
}

inline Asbd asbdMake(const Format *f) {
  Asbd d;
  d.format_id = kFourccLpcm;
  d.format_flags = f->format_flags;
  d.bytes_per_packet = f->bytes_per_frame * kFramesPerPacket;
  d.frames_per_packet = kFramesPerPacket;
  d.bytes_per_frame = f->bytes_per_frame;
  d.channels_per_frame = f->channels;
  d.bits_per_channel = f->bits_per_channel;
  d.sample_rate.bits = kSampleRateBits;
  return d;
}

inline uint64_t sampleRateQ32(uint32_t hz) {
  return static_cast<uint64_t>(hz) << 32;
}

inline Status checkSampleRate(uint64_t q32) {
  return (q32 == sampleRateQ32(kSampleRateHz)) ? kOk : kErrSampleRate;
}

inline int asbdIsSupported(const Asbd *d) {
  return d != nullptr && d->format_id == kFourccLpcm &&
         d->format_flags == QCOM_AUDIO_NULLSINK_FORMAT_FLAGS &&
         d->bytes_per_packet == kBytesPerPacket &&
         d->frames_per_packet == kFramesPerPacket &&
         d->bytes_per_frame == kBytesPerFrame &&
         d->channels_per_frame == kChannelsPerFrame &&
         d->bits_per_channel == kBitsPerChannel &&
         d->sample_rate.bits == kSampleRateBits;
}

inline int inputAsbdIsSupported(const Asbd *d) {
  return d != nullptr && d->format_id == kFourccLpcm &&
         d->format_flags == QCOM_AUDIO_NULLSINK_FORMAT_FLAGS &&
         d->bytes_per_packet == kInputBytesPerFrame * kFramesPerPacket &&
         d->frames_per_packet == kFramesPerPacket &&
         d->bytes_per_frame == kInputBytesPerFrame &&
         d->channels_per_frame == kInputChannelsPerFrame &&
         d->bits_per_channel == kBitsPerChannel &&
         d->sample_rate.bits == kSampleRateBits;
}

inline uint32_t volClampSubsteps(uint32_t v) {
  return (v > kVolumeSubsteps) ? kVolumeSubsteps : v;
}

inline uint32_t volInteger(uint32_t substeps) {
  return (volClampSubsteps(substeps) + (kVolumeStepDiv / 2u)) / kVolumeStepDiv;
}

inline uint32_t volFromInteger(uint32_t vol) {
  const uint32_t v = (vol > kVolumeMax) ? kVolumeMax : vol;
  return v * kVolumeStepDiv;
}

inline void volumeInit(Volume *s) {
  s->substeps = volFromInteger(kVolumeMax);
  s->muted = 0u;
  s->data_muted = 0u;
}

inline void volumeSet(Volume *s, uint32_t vol) {
  s->substeps = volFromInteger(vol);
}

inline void volumeStep(Volume *s, int direction) {
  uint32_t next = s->substeps;
  if (direction > 0) {
    next = (s->substeps > kVolumeSubsteps - kVolumeStep)
               ? kVolumeSubsteps
               : s->substeps + kVolumeStep;
  } else if (direction < 0) {
    next = (s->substeps < kVolumeStep) ? 0u : s->substeps - kVolumeStep;
  }
  s->substeps = next;
}

inline void volumeSetMuted(Volume *s, uint32_t muted) {
  s->muted = (muted != 0u) ? 1u : 0u;
}

inline uint32_t volumeLevel(const Volume *s) {
  return volInteger(s->substeps);
}

inline int volumeIsSilent(const Volume *s) {
  return s->muted != 0u || volumeLevel(s) == 0u;
}

inline uint32_t volumeControlValue(const Volume *s) {
  return (s->muted != 0u) ? 0u : volumeLevel(s);
}

/* dB value in Q32.32 for an integer volume: 100 maps to 0 dB, 0 maps to
 * the -57 dB floor. The range map in the level control uses start
 * int value 0, start db value kDbFloorQ32, integer steps 100 and
 * db per step kDbPerStepQ32. The range map is the authoritative
 * description; this helper spreads the floor exactly so 0 and 100 hit
 * the end points and 50 hits half the floor. */
inline int64_t dbQ32(uint32_t vol) {
  const uint32_t v = (vol > kVolumeMax) ? kVolumeMax : vol;
  const int64_t span = -kDbFloorQ32; /* 57 << 32 */
  return kDbFloorQ32 + (span * static_cast<int64_t>(v)) /
                           static_cast<int64_t>(kVolumeMax);
}

inline Status setControlValue(Volume *s, const Config *c, uint32_t control_id,
                              uint32_t value) {
  if (s == nullptr || c == nullptr) {
    return kErrNull;
  }
  if (control_id == c->level_id) {
    if (value > kVolumeMax) {
      return kErrValue;
    }
    volumeSet(s, value);
    return kOk;
  }
  if (control_id == c->mute_id) {
    if (value > 1u) {
      return kErrValue;
    }
    volumeSetMuted(s, value);
    return kOk;
  }
  if (control_id == c->data_mute_id) {
    if (value > 1u) {
      return kErrValue;
    }
    s->data_muted = value;
    return kOk;
  }
  return kErrControlId;
}

inline Status sinkInit(Sink *s, const uint8_t *ring, uint32_t ring_frames,
                       uint32_t stream_id) {
  if (s == nullptr || ring == nullptr || ring_frames == 0u) {
    return kErrNull;
  }
  s->ring = ring;
  s->ring_frames = ring_frames;
  s->stream_id = stream_id;
  s->started = 0u;
  s->active = 0u;
  s->io_running = 0u;
  s->read_pos = 0u;
  s->frames_consumed = 0u;
  s->silence_frames = 0u;
  s->zeroed_frames = 0u;
  s->drop_frames = 0u;
  s->overrun_frames = 0u;
  s->generation = 0u;
  s->buffer_time = 0u;
  s->start_io_flags = 0u;
  formatDefault(&s->format);
  volumeInit(&s->volume);
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  s->pcm_wire_advance = nullptr;
  s->pcm_wire_volume = nullptr;
  s->pcm_wire_ctx = nullptr;
  s->pcm_in_ring = nullptr;
  s->pcm_in_ring_frames = 0u;
  s->pcm_in_active = 0u;
#endif
  return kOk;
}

inline Status sinkStart(Sink *s) {
  if (s == nullptr) {
    return kErrNull;
  }
  s->started = 1u;
  s->generation++;
  return kOk;
}

inline Status sinkEnd(Sink *s) {
  if (s == nullptr) {
    return kErrNull;
  }
  s->started = 0u;
  s->active = 0u;
  s->io_running = 0u;
  return kOk;
}

inline Status sinkSetStreamActive(Sink *s, uint32_t stream_id,
                                  uint32_t active) {
  if (s == nullptr) {
    return kErrNull;
  }
  if (stream_id != s->stream_id) {
    return kErrStream;
  }
  s->active = (active != 0u) ? 1u : 0u;
  return kOk;
}

inline Status sinkSetStreamFormat(Sink *s, uint32_t stream_id,
                                  const Asbd *d) {
  if (s == nullptr) {
    return kErrNull;
  }
  if (stream_id != s->stream_id) {
    return kErrStream;
  }
  if (!asbdIsSupported(d)) {
    return kErrFormat;
  }
  s->format.format_flags = d->format_flags;
  return kOk;
}

inline Status sinkStartIO(Sink *s, uint32_t flags) {
  if (s == nullptr) {
    return kErrNull;
  }
  s->io_running = 1u;
  s->start_io_flags = flags;
  return kOk;
}

/* Zero-copy advance: consume `frames` frames (capped at ring_frames)
 * starting at read_pos. Each frame is examined in place, byte by byte.
 * An all-zero frame was never written by user space and counts as
 * silence; any other frame counts as consumed data. After reading, the
 * frame is cleared and read_pos wraps after ring_frames. While the
 * stream is not active the call is counted as a drop and nothing is
 * consumed or cleared. */
inline Status sinkAdvance(Sink *s, uint32_t frames, uint64_t host_time) {
  if (s == nullptr) {
    return kErrNull;
  }
  if (frames > s->ring_frames) {
    frames = s->ring_frames;
  }
  s->buffer_time = host_time;
  if (s->active == 0u) {
    s->drop_frames++;
    return kOk;
  }
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  /* v144 PCM bridge: publish the playback frames about to be cleared and
   * fill the input ring with captured frames. A null hook is a no-op. */
  if (s->pcm_wire_advance != nullptr) {
    s->pcm_wire_advance(s->pcm_wire_ctx, s->ring, s->ring_frames,
                        s->read_pos, frames, s->pcm_in_ring,
                        s->pcm_in_ring_frames, s->read_pos,
                        s->pcm_in_active);
  }
#endif
  for (uint32_t i = 0u; i < frames; ++i) {
    uint8_t *frame = const_cast<uint8_t *>(
        s->ring + static_cast<size_t>(s->read_pos) * kBytesPerFrame);
    int nonzero = 0;
    for (uint32_t k = 0u; k < kBytesPerFrame; ++k) {
      if (frame[k] != 0u) {
        nonzero = 1;
      }
    }
    if (!nonzero) {
      s->silence_frames++;
    }
    for (uint32_t k = 0u; k < kBytesPerFrame; ++k) {
      frame[k] = 0u;
    }
    s->zeroed_frames++;
    s->frames_consumed++;
    s->read_pos++;
    if (s->read_pos == s->ring_frames) {
      s->read_pos = 0u;
    }
  }
  return kOk;
}

inline void sinkAddOverrun(Sink *s, uint64_t frames) {
  if (s != nullptr) {
    s->overrun_frames += frames;
  }
}

inline void snapshotGet(const Sink *s, Snapshot *out) {
  if (s == nullptr || out == nullptr) {
    return;
  }
  out->started = s->started;
  out->active = s->active;
  out->io_running = s->io_running;
  out->stream_id = s->stream_id;
  out->generation = s->generation;
  out->read_pos = s->read_pos;
  out->ring_frames = s->ring_frames;
  out->bytes_per_frame = s->format.bytes_per_frame;
  out->sample_rate_hz = s->format.sample_rate_hz;
  out->level = volumeLevel(&s->volume);
  out->muted = s->volume.muted;
  out->silent = static_cast<uint32_t>(volumeIsSilent(&s->volume));
  out->start_io_flags = s->start_io_flags;
  out->frames_consumed = s->frames_consumed;
  out->silence_frames = s->silence_frames;
  out->zeroed_frames = s->zeroed_frames;
  out->drop_frames = s->drop_frames;
  out->overrun_frames = s->overrun_frames;
  out->buffer_time = s->buffer_time;
}

/* ------------------------------------------------------------------ */
/* 12. Status page: seqlock publish and HAL write-back                */
/* ------------------------------------------------------------------ */

/* The counters at +0x18 / +0x20 belong to the HAL. The adapter never
 * writes them; this reads the live wire bytes. */
inline Status statusRead(const StatusPage *p, StatusRead *out) {
  if (p == nullptr || out == nullptr) {
    return kErrNull;
  }
  uint32_t retries = 0u;
  for (;;) {
    /* Same read order as the 16G102 reader: seed, host, sample, seed,
     * host, sample; equal halves mean a consistent snapshot. */
    const uint64_t s1 = loadLe64(p->wire + 0x10);
    const uint64_t h1 = loadLe64(p->wire + 0x08);
    const uint64_t t1 = loadLe64(p->wire + 0x00);
    const uint64_t s2 = loadLe64(p->wire + 0x10);
    const uint64_t h2 = loadLe64(p->wire + 0x08);
    const uint64_t t2 = loadLe64(p->wire + 0x00);
    /* Odd seed: the writer is mid-publish. Retry. */
    if ((s1 & 1u) != 0u) {
      retries++;
      if (retries > 1024u) {
        out->retries = retries;
        return kErrState;
      }
      continue;
    }
    if (s1 == s2 && h1 == h2 && t1 == t2) {
      out->sample_time = t1;
      out->host_time = h1;
      out->seed = s1;
      out->position_a = loadLe64(p->wire + 0x18);
      out->position_b = loadLe64(p->wire + 0x20);
      out->retries = retries;
      return kOk;
    }
    retries++;
    if (retries > 1024u) {
      out->retries = retries;
      return kErrState;
    }
  }
}

/* Publish order: odd seed (writer active) first, values, even seed last.
 * The two position counters are left untouched. */
inline Status statusPublish(StatusPage *p, uint64_t sample_time,
                            uint64_t host_time) {
  if (p == nullptr) {
    return kErrNull;
  }
  const uint64_t seq = (loadLe64(p->wire + 0x10) + 1u) | 1u;
  storeLe64(p->wire + 0x10, seq);
  storeLe64(p->wire + 0x00, sample_time);
  storeLe64(p->wire + 0x08, host_time);
  storeLe64(p->wire + 0x10, seq + 1u);
  p->publish_attempts++;
  return kOk;
}

/* The HAL keeps max(old, new) and writes it back (2.3, 0x1842aff34,
 * 0x184237508, 0x1842376d0). The adapter accepts whatever it writes. */
inline Status statusApplyWriteback(StatusPage *p, uint64_t position_a,
                                   uint64_t position_b) {
  if (p == nullptr) {
    return kErrNull;
  }
  const uint64_t old_a = loadLe64(p->wire + 0x18);
  const uint64_t old_b = loadLe64(p->wire + 0x20);
  if (position_a != old_a || position_b != old_b) {
    p->position_writebacks++;
  }
  storeLe64(p->wire + 0x18, position_a);
  storeLe64(p->wire + 0x20, position_b);
  return kOk;
}

inline Status statusWriteback(StatusPage *p, uint64_t position_a,
                              uint64_t position_b) {
  return statusApplyWriteback(p, position_a, position_b);
}

inline Status statusPageExport(const StatusPage *p, uint8_t *out,
                               uint32_t cap) {
  if (p == nullptr || out == nullptr) {
    return kErrNull;
  }
  if (cap < kStatusV2Bytes) {
    return kErrArgLength;
  }
  for (uint32_t i = 0u; i < kStatusV2Bytes; ++i) {
    out[i] = p->wire[i];
  }
  return kOk;
}

/* ------------------------------------------------------------------ */
/* 13. Device clock                                                   */
/* ------------------------------------------------------------------ */

/* Frames per pump period at the given rate, integer arithmetic. */
inline uint32_t timingFramesForPeriod(uint32_t period_us, uint32_t rate_hz) {
  return static_cast<uint32_t>((static_cast<uint64_t>(period_us) * rate_hz) /
                               1000000ull);
}

inline uint64_t timingHostTimeStep(uint32_t period_us) {
  return static_cast<uint64_t>(period_us) * 1000ull;
}

/* ------------------------------------------------------------------ */
/* 14. Boot-arg gate                                                  */
/* ------------------------------------------------------------------ */

struct BootArgOps {
  int (*parse)(const char *key, void *value, int size); /* platform parser */
  const char *override_value; /* host/test override, highest priority */
  char *(*boot_args)(void); /* raw command line for y35a_g, optional */
};

/* Default off. Absent, a parse failure or value 0 keep the gate
 * closed; only a present, non-zero value opens it. The optional
 * boot_args field carries the raw command line for the driver shell's
 * compact y35a_g bitmap; this freestanding core only reads the legacy key. */
inline int bootArgParse(const BootArgOps *ops) {
  if (ops == nullptr) {
    return 0;
  }
  if (ops->override_value != nullptr) {
    return (ops->override_value[0] == '1' && ops->override_value[1] == '\0')
               ? 1
               : 0;
  }
  if (ops->parse == nullptr) {
    return 0;
  }
  int v = 0;
  const int present = ops->parse(kBootArg, &v, static_cast<int>(sizeof(v)));
  return (present != 0 && v != 0) ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* 15. Device adapter                                                 */
/* ------------------------------------------------------------------ */

struct Device {
  uint32_t magic; /* 'YAN3' after construction */
  uint32_t gated; /* 1 when the boot-arg gate is open */
  uint32_t layout; /* kStatusV1Bytes or kStatusV2Bytes */
  Config config;
  Sink sink;
  StatusPage status;
  StatusPage *status_mapped; /* the HAL mapping, same bytes as status */
  DescPool pool;
  DeviceDesc desc;
  uint32_t has_input_stream;
  const uint8_t *input_ring;      /* borrowed zero-filled silence ring */
  uint32_t input_ring_frames;     /* capacity in frames */
  uint32_t input_stream_active;   /* 0/1: selector 6 on input_stream_id */
  uint32_t input_format_changes;  /* input format selections */
  uint32_t exchange_block_id;
  uint32_t control_block_id;
  uint32_t io_buffer_frame_size;
  uint64_t device_clock_ns;
  /* Diagnostics for the host test and the on-device log. */
  uint32_t start_calls;
  uint32_t end_calls;
  uint32_t control_calls;
  uint32_t rejected_selectors;
  uint32_t notifications;
  uint32_t config_changes;
  uint32_t start_io_calls;
  uint32_t status_maps;
  uint32_t format_changes;
  uint32_t map_calls;
  uint32_t seqlock_retries;
  uint32_t clock_ticks;
  /* Input-stream contract snapshot, filled by inputStreamContractVerify. */
  uint32_t input_stream_id_checked;
  uint32_t input_starting_channel_checked;
  uint32_t input_terminal_type_checked;
};

enum : uint32_t { kDeviceMagic = 0x59414e33u /* 'YAN3' */ };

struct Builder {
  DescPool *pool;
  uint32_t count;
  int failed;
};

Status deviceDescBuild(DeviceDesc *desc, const Config *cfg, Builder *b);
Status deviceInit(Device *d, uint8_t *ring, uint32_t ring_frames,
                  uint32_t layout, int gated, const Config *cfg);
Status deviceSetInputRing(Device *d, const uint8_t *ring, uint32_t ring_frames);
Status deviceStart(Device *d);
Status deviceEnd(Device *d);
Status deviceSetStreamFormat(Device *d, uint32_t stream_id, const Asbd *asbd);
Status deviceSetStreamActive(Device *d, uint32_t stream_id, uint32_t active);
Status deviceSetControlValue(Device *d, uint32_t control_id, uint32_t value,
                             uint32_t *new_value);
Status deviceVolumeStep(Device *d, int direction, uint32_t *new_value);
uint32_t deviceLevel(const Device *d);
uint32_t deviceMuted(const Device *d);
uint32_t deviceSilent(const Device *d);
uint32_t deviceControlValue(const Device *d);
Status deviceTick(Device *d, uint32_t frames, uint64_t host_time);
Status deviceMapMemory(Device *d, uint32_t type, const uint8_t **base,
                       uint32_t *bytes);
Status deviceStatusPage(Device *d, const uint8_t **page, uint32_t *bytes);
Status deviceStatusWriteback(Device *d, uint64_t position_a,
                             uint64_t position_b);
Status deviceStatusRead(Device *d, StatusRead *out);
Status deviceDict(const Device *d, Dict *out);
Status deviceDescribe(Device *d);
void deviceSnapshot(const Device *d, Snapshot *out);
uint32_t statusLayoutFromBytes(uint32_t bytes);

/* Selector dispatch (the IOAudio2DeviceUserClient externalMethod
 * contract). scalar_in / struct_in_bytes are the argument shapes the
 * HAL passes; scalar_out / struct_out_bytes are the reply shapes. A
 * shape mismatch is kErrArgLength before any side effect. */
Status deviceDispatch(Device *d, uint32_t selector, uint32_t scalar_in,
                      uint32_t struct_in_bytes, const uint32_t *scalars,
                      uint32_t scalar_out, uint32_t struct_out_bytes,
                      uint32_t *scalar_out_values, const Asbd *asbd,
                      uint32_t *result,
                      const uint8_t *structure_input = nullptr);

/* ------------------------------------------------------------------ */
/* 16. Startup log                                                    */
/* ------------------------------------------------------------------ */

struct LogSink {
  void (*write)(void *ctx, const char *text);
  void *ctx;
};

void configLog(const Device *d, const LogSink *sink);

/* ------------------------------------------------------------------ */
/* 17. Function-pointer API table                                     */
/* ------------------------------------------------------------------ */

struct Api {
  Status (*init)(Device *, uint8_t *, uint32_t, uint32_t, int, const Config *);
  Status (*start)(Device *);
  Status (*end)(Device *);
  Status (*set_stream_format)(Device *, uint32_t, const Asbd *);
  Status (*set_stream_active)(Device *, uint32_t, uint32_t);
  Status (*set_control_value)(Device *, uint32_t, uint32_t, uint32_t *);
  Status (*volume_step)(Device *, int, uint32_t *);
  Status (*tick)(Device *, uint32_t, uint64_t);
  Status (*map_memory)(Device *, uint32_t, const uint8_t **, uint32_t *);
  Status (*status_page)(Device *, const uint8_t **, uint32_t *);
  Status (*status_writeback)(Device *, uint64_t, uint64_t);
  Status (*status_read)(Device *, StatusRead *);
  Status (*device_dict)(const Device *, Dict *);
  Status (*describe)(Device *);
  void (*snapshot)(const Device *, Snapshot *);
  Status (*dispatch)(Device *, uint32_t, uint32_t, uint32_t, const uint32_t *,
                     uint32_t, uint32_t, uint32_t *, const Asbd *, uint32_t *,
                     const uint8_t *);
  void (*config_log)(const Device *, const LogSink *);
  int (*boot_arg_parse)(const BootArgOps *);
};

extern const Api api;

static inline Status qcomAudioNullSinkInit(Device *d, uint8_t *ring,
                                           uint32_t ring_frames,
                                           uint32_t layout, int gated,
                                           const Config *cfg) {
  return api.init(d, ring, ring_frames, layout, gated, cfg);
}
static inline Status qcomAudioNullSinkStart(Device *d) { return api.start(d); }
static inline Status qcomAudioNullSinkEnd(Device *d) { return api.end(d); }
static inline Status qcomAudioNullSinkSetStreamFormat(Device *d,
                                                      uint32_t stream_id,
                                                      const Asbd *asbd) {
  return api.set_stream_format(d, stream_id, asbd);
}
static inline Status qcomAudioNullSinkSetStreamActive(Device *d,
                                                      uint32_t stream_id,
                                                      uint32_t active) {
  return api.set_stream_active(d, stream_id, active);
}
static inline Status qcomAudioNullSinkSetControlValue(Device *d,
                                                      uint32_t control_id,
                                                      uint32_t value,
                                                      uint32_t *new_value) {
  return api.set_control_value(d, control_id, value, new_value);
}
static inline Status qcomAudioNullSinkVolumeStep(Device *d, int direction,
                                                 uint32_t *new_value) {
  return api.volume_step(d, direction, new_value);
}
static inline Status qcomAudioNullSinkTick(Device *d, uint32_t frames,
                                           uint64_t host_time) {
  return api.tick(d, frames, host_time);
}
static inline Status qcomAudioNullSinkMapMemory(Device *d, uint32_t type,
                                                const uint8_t **base,
                                                uint32_t *bytes) {
  return api.map_memory(d, type, base, bytes);
}
static inline Status qcomAudioNullSinkStatusPage(Device *d,
                                                 const uint8_t **page,
                                                 uint32_t *bytes) {
  return api.status_page(d, page, bytes);
}
static inline Status qcomAudioNullSinkStatusWriteback(Device *d, uint64_t a,
                                                      uint64_t b) {
  return api.status_writeback(d, a, b);
}
static inline Status qcomAudioNullSinkStatusRead(Device *d, StatusRead *out) {
  return api.status_read(d, out);
}
static inline Status qcomAudioNullSinkDeviceDict(const Device *d, Dict *out) {
  return api.device_dict(d, out);
}
static inline Status qcomAudioNullSinkDescribe(Device *d) {
  return api.describe(d);
}
static inline void qcomAudioNullSinkSnapshot(const Device *d, Snapshot *out) {
  api.snapshot(d, out);
}
static inline Status qcomAudioNullSinkDispatch(
    Device *d, uint32_t selector, uint32_t scalar_in,
    uint32_t struct_in_bytes, const uint32_t *scalars, uint32_t scalar_out,
    uint32_t struct_out_bytes, uint32_t *scalar_out_values, const Asbd *asbd,
    uint32_t *result, const uint8_t *structure_input = nullptr) {
  return api.dispatch(d, selector, scalar_in, struct_in_bytes, scalars,
                      scalar_out, struct_out_bytes, scalar_out_values, asbd,
                      result, structure_input);
}
static inline void qcomAudioNullSinkConfigLog(const Device *d,
                                              const LogSink *sink) {
  api.config_log(d, sink);
}
static inline int qcomAudioNullSinkBootArgParse(const BootArgOps *ops) {
  return api.boot_arg_parse(ops);
}

/* Layout promises. */
static_assert(sizeof(Asbd) == 40u, "ASBD is 40 bytes (selector 5)");
static_assert(sizeof(StatusV1) == kStatusV1Bytes, "v1 content is 24 bytes");
static_assert(sizeof(StatusV2) == kStatusV2Bytes, "status page is 40 bytes");
static_assert(kStatusMinBytes == kStatusV2Bytes, "HAL minimum is 40 B");
static_assert(offsetof(StatusV2, sample_time) == 0x00, "Sample Time +0x00");
static_assert(offsetof(StatusV2, host_time) == 0x08, "Host Time +0x08");
static_assert(offsetof(StatusV2, seed) == 0x10, "Time Stamp Seed +0x10");
static_assert(offsetof(StatusV2, position_a) == 0x18, "position A +0x18");
static_assert(offsetof(StatusV2, position_b) == 0x20, "position B +0x20");
static_assert(kBytesPerFrame == 4u, "16-bit stereo is 4 bytes per frame");
static_assert(kInputBytesPerFrame == 2u, "16-bit mono is 2 bytes per frame");
static_assert(kFormatFlags == 0x80000004u, "signed integer and packed");
static_assert(kRingBytes == 65536u, "16384 frames x 4 bytes");
static_assert(kInputRingBytes == 32768u, "16384 frames x 2 bytes");
static_assert(kMapTypeStreamBase + kDefaultStreamId == 0x10000002u,
              "output ring map type");
static_assert(kMapTypeStreamBase + kDefaultInputStreamId == 0x10000001u,
              "input ring map type");
static_assert(kMapTypeExchangeBase + 5u == 0x20000005u,
              "data exchange block map type");
static_assert((kMapTypeControlBase | 7u) == 0x30000007u,
              "control block map type");
static_assert(kMapTypeStatus == 0u, "status page map type");
static_assert(kControlLevelId == 305u && kControlMuteId == 303u &&
                  kControlDataMuteId == 304u,
              "control ids are device-defined integers");
static_assert(kFourccLevl == fourcc('l', 'e', 'v', 'l'), "levl");
static_assert(kFourccSlct == fourcc('s', 'l', 'c', 't'), "slct");
static_assert(kFourccMute == fourcc('m', 'u', 't', 'e'), "mute");
static_assert(kFourccTogl == fourcc('t', 'o', 'g', 'l'), "togl");
static_assert(kFourccVlme == fourcc('v', 'l', 'm', 'e'), "vlme");
static_assert(kFourccDmut == fourcc('d', 'm', 'u', 't'), "dmut");
static_assert(kFourccDsrC == fourcc('d', 's', 'r', 'c'), "dsrc");
static_assert(kFourccSpkr == fourcc('s', 'p', 'k', 'r'), "spkr");
static_assert(kFourccIspk == fourcc('i', 's', 'p', 'k'), "ispk");
static_assert(kFourccImic == fourcc('i', 'm', 'i', 'c'), "imic");
static_assert(kFourccEmic == fourcc('e', 'm', 'i', 'c'), "emic");
static_assert(kFourccOutp == fourcc('o', 'u', 't', 'p'), "outp");
static_assert(kFourccGlob == fourcc('g', 'l', 'o', 'b'), "glob");
static_assert(kFourccLpcm == fourcc('l', 'p', 'c', 'm'), "lpcm");
static_assert(kSelectorCount == 13u, "13 selectors on 16G102");

} /* namespace qcom_audio_nullsink */

#endif /* QCOM_AUDIO_NULLSINK_V3_H */
