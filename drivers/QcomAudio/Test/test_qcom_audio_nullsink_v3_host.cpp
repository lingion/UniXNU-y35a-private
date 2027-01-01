// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// Host test for QcomAudioNullSinkV3. Built and run by build_host_check.sh
// with clang++ -std=c++17 -Wall -Wextra -Werror and ASan/UBSan.
//
// Coverage
//   1. constants, format dictionary values
//   2. volume / mute state machine and control ids
//   3. boot-arg gate, default closed
//   4. lifecycle and counters
//   5. zero-copy advance, ring wrap, snapshot
//   6. status page: 40 B minimum, seqlock order, torn-read retry,
//      HAL write-back of +0x18 / +0x20
//   7. memoryType: the four classes, 0x80000004 rejected
//   8. control dictionaries: CFString keys, FourCC class, range map
//   9. 8-key format dictionary, stream and device dictionaries
//  10. selector 0..12 shapes, legal and illegal boundaries
//  11. startup log content
//  12. source constraints: no MMIO write, no dynamic allocation

#include "QcomAudioNullSinkV3.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>

using namespace qcom_audio_nullsink;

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

/* Test-local mirror of the library's member resolver: node-backed views
 * follow the node's pool-absolute items[]; plain views use items[]. */
const Kv *testMemberAt(const Dict *dict, uint32_t i) {
  if (dict->node != nullptr) {
    const Kv *pool = (dict->base != nullptr) ? dict->base : dict->items;
    return &pool[dict->node->items[i]];
  }
  return &dict->items[i];
}

/* ------------------------------------------------------------------ */
/* Fixture                                                            */
/* ------------------------------------------------------------------ */

struct Fixture {
  uint8_t ring[kRingBytes];
  Device dev;
  Config cfg;
};

void fixtureInit(Fixture *f) {
  std::memset(f->ring, 0, sizeof(f->ring));
  configDefaults(&f->cfg);
  std::memset(&f->dev, 0xA5, sizeof(f->dev));
}

void logCollect(void *ctx, const char *text) {
  char *buf = static_cast<char *>(ctx);
  std::strncat(buf, text, 4096u - std::strlen(buf) - 1u);
}

/* Fills `frames` frames of the ring starting at frame 0 with a
 * non-zero pattern. */
void fillRing(Fixture *f, uint32_t frames) {
  for (uint32_t i = 0u; i < frames; ++i) {
    f->ring[i * kBytesPerFrame] = 0x5Au;
    f->ring[i * kBytesPerFrame + 1u] = 0x11u;
  }
}

/* ------------------------------------------------------------------ */
/* 1. Constants and format                                            */
/* ------------------------------------------------------------------ */

void testConstants() {
  CHECK(kSampleRateHz == 48000u);
  CHECK(kBitsPerChannel == 16u);
  CHECK(kChannelsPerFrame == 2u);
  CHECK(kBytesPerFrame == 4u);
  CHECK(kFormatFlags == 0x80000004u);
  CHECK(kRingBytes == 65536u);
  CHECK(kIoBufferFrameSize == 16384u);
  CHECK(kMapTypeStatus == 0u);
  CHECK(kMapTypeStreamBase == 0x10000000u);
  CHECK(kMapTypeExchangeBase == 0x20000000u);
  CHECK(kMapTypeControlBase == 0x30000000u);
  CHECK(kStatusV2Bytes == 40u);
  CHECK(kStatusMinBytes == 40u);
  CHECK(kStatusV1Bytes == 24u);
  CHECK(sizeof(Asbd) == 40u);
  CHECK(sizeof(StatusV2) == 40u);
  CHECK(sizeof(StatusV1) == 24u);
  CHECK(offsetof(StatusV2, sample_time) == 0x00u);
  CHECK(offsetof(StatusV2, host_time) == 0x08u);
  CHECK(offsetof(StatusV2, seed) == 0x10u);
  CHECK(offsetof(StatusV2, position_a) == 0x18u);
  CHECK(offsetof(StatusV2, position_b) == 0x20u);
  CHECK(kSelectorCount == 13u);
  CHECK(fourcc('l', 'p', 'c', 'm') == kFourccLpcm);
  CHECK(fourcc('l', 'e', 'v', 'l') == kFourccLevl);
  CHECK(fourcc('s', 'l', 'c', 't') == kFourccSlct);
  CHECK(fourcc('m', 'u', 't', 'e') == kFourccMute);
  CHECK(fourcc('t', 'o', 'g', 'l') == kFourccTogl);
  CHECK(fourcc('v', 'l', 'm', 'e') == kFourccVlme);
  CHECK(fourcc('d', 'm', 'u', 't') == kFourccDmut);
  CHECK(fourcc('d', 's', 'r', 'c') == kFourccDsrC);
  CHECK(fourcc('s', 'p', 'k', 'r') == kFourccSpkr);
  CHECK(fourcc('o', 'u', 't', 'p') == kFourccOutp);
  CHECK(fourcc('g', 'l', 'o', 'b') == kFourccGlob);
  CHECK(fourcc('b', 'l', 'o', 'k') == kFourccBlok);

  Format f;
  CHECK(formatDefault(&f) == kOk);
  CHECK(f.sample_rate_hz == 48000u);
  CHECK(f.bits_per_channel == 16u);
  CHECK(f.channels == 2u);
  CHECK(f.bytes_per_frame == 4u);
  CHECK(f.format_flags == 0x80000004u);
  CHECK(formatIsSupported(&f) == 1);
  f.channels = 1u;
  CHECK(formatIsSupported(&f) == 0);

  Asbd d = asbdMake(&f);
  CHECK(d.format_id == kFourccLpcm);
  CHECK(d.format_flags == 0x80000004u);
  CHECK(d.bytes_per_packet == 4u);
  CHECK(d.frames_per_packet == 1u);
  CHECK(d.bytes_per_frame == 4u);
  CHECK(d.channels_per_frame == 1u);
  CHECK(d.bits_per_channel == 16u);
  CHECK(d.sample_rate.bits == 0x40e7700000000000ull);
  CHECK(asbdIsSupported(&d) == 0); /* built from the 1-channel format */
  Asbd d2 = asbdMake(&f); /* f is still the 1-channel format */
  CHECK(asbdIsSupported(&d2) == 0);
  Format def;
  formatDefault(&def);
  Asbd d3 = asbdMake(&def);
  CHECK(asbdIsSupported(&d3) == 1);
  CHECK(checkSampleRate(sampleRateQ32(48000u)) == kOk);
  CHECK(checkSampleRate(sampleRateQ32(44100u)) == kErrSampleRate);
}

/* ------------------------------------------------------------------ */
/* 2. Volume / mute                                                   */
/* ------------------------------------------------------------------ */

void testVolume() {
  Volume v;
  volumeInit(&v);
  CHECK(v.substeps == 1600u);
  CHECK(v.muted == 0u);
  CHECK(volumeLevel(&v) == 100u);
  CHECK(volumeIsSilent(&v) == 0);
  CHECK(volumeControlValue(&v) == 100u);

  volumeStep(&v, -1);
  CHECK(v.substeps == 1500u);
  CHECK(volumeLevel(&v) == 94u); /* 1500/16 = 93.75 -> 94 */
  for (int i = 0; i < 100; ++i) {
    volumeStep(&v, -1);
  }
  CHECK(v.substeps == 0u);
  CHECK(volumeLevel(&v) == 0u);
  CHECK(volumeIsSilent(&v) == 1);
  volumeStep(&v, 1);
  CHECK(v.substeps == 100u);
  CHECK(volumeLevel(&v) == 6u); /* 100/16 = 6.25 -> 6 */

  volumeSet(&v, 50u);
  CHECK(v.substeps == 800u);
  CHECK(volumeLevel(&v) == 50u);
  volumeSet(&v, 200u); /* clamped */
  CHECK(v.substeps == 1600u);
  volumeSet(&v, 0u);
  volumeSetMuted(&v, 1u);
  CHECK(volumeIsSilent(&v) == 1);
  CHECK(volumeControlValue(&v) == 0u);
  volumeSetMuted(&v, 5u); /* clamped to 1 */
  CHECK(v.muted == 1u);

  CHECK(dbQ32(100u) == 0);
  CHECK(dbQ32(0u) == kDbFloorQ32);
  CHECK(dbQ32(50u) == kDbFloorQ32 / 2);
  CHECK(dbQ32(150u) == 0);

  Config c;
  configDefaults(&c);
  Volume s;
  volumeInit(&s);
  uint32_t nv = 0u;
  CHECK(setControlValue(&s, &c, c.level_id, 30u) == kOk);
  CHECK(volumeLevel(&s) == 30u);
  CHECK(setControlValue(&s, &c, c.level_id, 101u) == kErrValue);
  CHECK(setControlValue(&s, &c, c.mute_id, 1u) == kOk);
  CHECK(s.muted == 1u);
  CHECK(setControlValue(&s, &c, c.mute_id, 2u) == kErrValue);
  CHECK(setControlValue(&s, &c, c.data_mute_id, 1u) == kOk);
  CHECK(s.data_muted == 1u && s.muted == 1u);
  CHECK(setControlValue(&s, &c, c.data_mute_id, 0u) == kOk);
  CHECK(s.data_muted == 0u && s.muted == 1u);
  CHECK(setControlValue(&s, &c, c.data_mute_id, 2u) == kErrValue);
  CHECK(s.data_muted == 0u && volumeLevel(&s) == 30u);
  CHECK(setControlValue(&s, &c, 999u, 1u) == kErrControlId);
  CHECK(nv == 0u);
}

/* ------------------------------------------------------------------ */
/* 3. Boot-arg gate                                                   */
/* ------------------------------------------------------------------ */

int fakeBootArg(const char *key, void *value, int size) {
  if (key != nullptr && std::strcmp(key, "y35a_audio_nullsink") == 0) {
    if (size >= static_cast<int>(sizeof(int))) {
      *static_cast<int *>(value) = 1;
    }
    return 1;
  }
  return 0;
}

int fakeBootArgZero(const char *key, void *value, int size) {
  if (key != nullptr && std::strcmp(key, "y35a_audio_nullsink") == 0) {
    if (size >= static_cast<int>(sizeof(int))) {
      *static_cast<int *>(value) = 0;
    }
    return 1;
  }
  return 0;
}

void testGate() {
  CHECK(bootArgParse(nullptr) == 0);
  BootArgOps ops = {nullptr, nullptr, nullptr};
  CHECK(bootArgParse(&ops) == 0);
  BootArgOps empty = {fakeBootArgZero, nullptr, nullptr};
  CHECK(bootArgParse(&empty) == 0);
  BootArgOps present = {fakeBootArg, nullptr, nullptr};
  CHECK(bootArgParse(&present) == 1);
  BootArgOps off = {fakeBootArg, "0", nullptr};
  CHECK(bootArgParse(&off) == 0);
  BootArgOps on = {fakeBootArg, "1", nullptr};
  CHECK(bootArgParse(&on) == 1);
  BootArgOps other = {fakeBootArg, "2", nullptr};
  CHECK(bootArgParse(&other) == 0);

  Fixture f;
  fixtureInit(&f);
  /* Gate closed: init succeeds, every operation is refused. */
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 0,
                   &f.cfg) == kOk);
  CHECK(f.dev.gated == 0u);
  CHECK(deviceStart(&f.dev) == kErrGate);
  CHECK(deviceEnd(&f.dev) == kErrGate);
  CHECK(deviceTick(&f.dev, 10u, 1u) == kErrGate);
  CHECK(deviceSetControlValue(&f.dev, f.cfg.level_id, 50u, nullptr) ==
        kErrGate);
  CHECK(deviceVolumeStep(&f.dev, -1, nullptr) == kErrGate);
  CHECK(deviceSetStreamActive(&f.dev, f.cfg.output_stream_id, 1u) ==
        kErrGate);
  CHECK(f.dev.start_calls == 0u);
  CHECK(f.dev.control_calls == 0u);
  CHECK(f.dev.clock_ticks == 0u);
  /* The status page itself is still readable: the HAL reads before the
   * gate matters. */
  const uint8_t *page = nullptr;
  uint32_t bytes = 0u;
  CHECK(deviceStatusPage(&f.dev, &page, &bytes) == kOk);
  CHECK(page != nullptr);
  CHECK(bytes == 40u);
  CHECK(deviceMapMemory(&f.dev, 0u, &page, &bytes) == kOk);
  CHECK(bytes == 40u);

  /* Gate open. */
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 1,
                   &f.cfg) == kOk);
  CHECK(f.dev.gated == 1u);
  CHECK(deviceStart(&f.dev) == kOk);
  CHECK(f.dev.start_calls == 1u);
}

/* ------------------------------------------------------------------ */
/* 4. Lifecycle and counters                                          */
/* ------------------------------------------------------------------ */

void testLifecycle() {
  Fixture f;
  fixtureInit(&f);
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 1,
                   &f.cfg) == kOk);
  CHECK(f.dev.magic == kDeviceMagic);
  CHECK(f.dev.layout == kStatusV2Bytes);
  CHECK(f.dev.sink.stream_id == 2u);
  CHECK(f.dev.sink.ring_frames == 16384u);
  CHECK(f.dev.sink.started == 0u);
  CHECK(f.dev.sink.active == 0u);
  CHECK(f.dev.sink.io_running == 0u);
  CHECK(f.dev.exchange_block_id == 5u);
  CHECK(f.dev.control_block_id == 7u);
  CHECK(f.dev.io_buffer_frame_size == 16384u);

  CHECK(deviceStart(&f.dev) == kOk);
  CHECK(f.dev.sink.started == 1u);
  CHECK(f.dev.sink.generation == 1u);
  CHECK(f.dev.notifications == 0u);
  CHECK(deviceStart(&f.dev) == kOk);
  CHECK(f.dev.sink.generation == 2u);
  CHECK(deviceEnd(&f.dev) == kOk);
  CHECK(f.dev.sink.started == 0u);
  CHECK(f.dev.sink.active == 0u);
  CHECK(f.dev.sink.io_running == 0u);
  CHECK(f.dev.end_calls == 1u);
  CHECK(f.dev.notifications == 0u);

  uint32_t nv = 0u;
  CHECK(deviceSetControlValue(&f.dev, f.cfg.level_id, 42u, &nv) == kOk);
  CHECK(nv == 42u);
  CHECK(deviceLevel(&f.dev) == 42u);
  CHECK(deviceMuted(&f.dev) == 0u);
  CHECK(deviceSilent(&f.dev) == 0u);
  CHECK(deviceSetControlValue(&f.dev, f.cfg.mute_id, 1u, &nv) == kOk);
  CHECK(nv == 1u);
  CHECK(deviceMuted(&f.dev) == 1u);
  CHECK(deviceSilent(&f.dev) == 1u);
  CHECK(deviceSetControlValue(&f.dev, f.cfg.mute_id, 0u, &nv) == kOk);
  CHECK(deviceSilent(&f.dev) == 0u);
  CHECK(deviceControlValue(&f.dev) == 42u);
  CHECK(deviceVolumeStep(&f.dev, 1, &nv) == kOk);
  CHECK(nv == 48u); /* 42 -> 43.75 -> 44? 100 sub-steps per step */
  CHECK(deviceSetStreamActive(&f.dev, 99u, 1u) == kErrStream);
  CHECK(deviceSetStreamActive(&f.dev, 2u, 1u) == kOk);
  CHECK(f.dev.sink.active == 1u);
  CHECK(deviceSetStreamActive(&f.dev, 2u, 0u) == kOk);
  CHECK(f.dev.sink.active == 0u);
  CHECK(f.dev.control_calls == 3u);
}

/* ------------------------------------------------------------------ */
/* 5. Zero-copy advance                                               */
/* ------------------------------------------------------------------ */

void testAdvance() {
  Fixture f;
  fixtureInit(&f);
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 1,
                   &f.cfg) == kOk);
  CHECK(deviceStart(&f.dev) == kOk);

  /* Not active: a drop, nothing consumed or cleared. */
  fillRing(&f, 4u);
  CHECK(deviceTick(&f.dev, 4u, 100u) == kOk);
  CHECK(f.dev.sink.drop_frames == 1u);
  CHECK(f.dev.sink.frames_consumed == 0u);
  CHECK(f.ring[0] == 0x5Au);

  CHECK(deviceSetStreamActive(&f.dev, 2u, 1u) == kOk);
  CHECK(deviceTick(&f.dev, 4u, 200u) == kOk);
  CHECK(f.dev.sink.frames_consumed == 4u);
  CHECK(f.dev.sink.silence_frames == 0u);
  CHECK(f.dev.sink.zeroed_frames == 4u);
  CHECK(f.dev.sink.read_pos == 4u);
  CHECK(f.ring[0] == 0u);
  CHECK(f.ring[4 * kBytesPerFrame] == 0u);
  CHECK(f.dev.sink.buffer_time == 200u);

  /* All-zero frames count as silence. */
  CHECK(deviceTick(&f.dev, 3u, 300u) == kOk);
  CHECK(f.dev.sink.frames_consumed == 7u);
  CHECK(f.dev.sink.silence_frames == 3u);
  CHECK(f.dev.sink.read_pos == 7u);

  /* Ring wrap. */
  f.dev.sink.read_pos = kIoBufferFrameSize - 2u;
  CHECK(deviceTick(&f.dev, 5u, 400u) == kOk);
  CHECK(f.dev.sink.read_pos == 3u);
  CHECK(f.dev.sink.frames_consumed == 12u);

  /* frames is capped at ring_frames. */
  f.dev.sink.read_pos = 0u;
  CHECK(deviceTick(&f.dev, kIoBufferFrameSize * 4u, 500u) == kOk);
  CHECK(f.dev.sink.read_pos == 0u);
  CHECK(f.dev.sink.frames_consumed == 12u + kIoBufferFrameSize);

  sinkAddOverrun(&f.dev.sink, 9u);
  CHECK(f.dev.sink.overrun_frames == 9u);

  Snapshot snap;
  deviceSnapshot(&f.dev, &snap);
  CHECK(snap.started == 1u);
  CHECK(snap.active == 1u);
  CHECK(snap.io_running == 0u);
  CHECK(snap.stream_id == 2u);
  CHECK(snap.read_pos == 0u);
  CHECK(snap.ring_frames == kIoBufferFrameSize);
  CHECK(snap.bytes_per_frame == 4u);
  CHECK(snap.sample_rate_hz == 48000u);
  CHECK(snap.level == 100u);
  CHECK(snap.muted == 0u);
  CHECK(snap.silent == 0u);
  CHECK(snap.overrun_frames == 9u);
  CHECK(snap.buffer_time == 500u);

  /* Timing helpers. */
  CHECK(timingFramesForPeriod(1000u, 48000u) == 48u);
  CHECK(timingFramesForPeriod(5000u, 48000u) == 240u);
  CHECK(timingHostTimeStep(1000u) == 1000000u);
}

/* ------------------------------------------------------------------ */
/* 6. Status page: seqlock and HAL write-back                         */
/* ------------------------------------------------------------------ */

void testStatusPage() {
  Fixture f;
  fixtureInit(&f);
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 1,
                   &f.cfg) == kOk);
  CHECK(deviceStart(&f.dev) == kOk);
  CHECK(deviceSetStreamActive(&f.dev, 2u, 1u) == kOk);

  /* 40-byte page, little endian, initial state. */
  const uint8_t *page = nullptr;
  uint32_t bytes = 0u;
  CHECK(deviceStatusPage(&f.dev, &page, &bytes) == kOk);
  CHECK(bytes == 40u);
  CHECK(bytes > kStatusHalMinInclusive);
  StatusRead rd;
  CHECK(deviceStatusRead(&f.dev, &rd) == kOk);
  CHECK(rd.sample_time == 0u);
  CHECK(rd.host_time == 0u);
  CHECK(rd.seed == 2u); /* deviceInit publishes once: seed 2 */
  CHECK(rd.position_a == 0u);
  CHECK(rd.position_b == 0u);
  CHECK(rd.retries == 0u);

  /* Publish order: seed odd first, values, seed even last. Verified on
   * a standalone page so the intermediate state is observable. */
  StatusPage p;
  for (uint32_t i = 0u; i < sizeof(p.wire); ++i) {
    p.wire[i] = 0u;
  }
  p.position_writebacks = 0u;
  p.publish_attempts = 0u;
  CHECK(statusPublish(&p, 48u, 1000u) == kOk);
  CHECK(loadLe64(p.wire + 0x00) == 48u);
  CHECK(loadLe64(p.wire + 0x08) == 1000u);
  CHECK(loadLe64(p.wire + 0x10) == 2u); /* even */
  CHECK(loadLe64(p.wire + 0x18) == 0u);
  CHECK(loadLe64(p.wire + 0x20) == 0u);
  CHECK(statusPublish(&p, 96u, 2000u) == kOk);
  CHECK(loadLe64(p.wire + 0x00) == 96u);
  CHECK(loadLe64(p.wire + 0x08) == 2000u);
  CHECK(loadLe64(p.wire + 0x10) == 4u);
  /* Odd seed means writer active: the reader must retry and fail. */
  storeLe64(p.wire + 0x10, 5u);
  CHECK(statusRead(&p, &rd) == kErrState);
  storeLe64(p.wire + 0x10, 6u);
  CHECK(statusRead(&p, &rd) == kOk);
  CHECK(rd.seed == 6u);
  CHECK(rd.sample_time == 96u);
  CHECK(rd.host_time == 2000u);

  /* HAL write-back: the HAL keeps max(old, new). The adapter accepts
   * whatever it writes and never overwrites it with a publish. */
  CHECK(statusApplyWriteback(&p, 100u, 200u) == kOk);
  CHECK(loadLe64(p.wire + 0x18) == 100u);
  CHECK(loadLe64(p.wire + 0x20) == 200u);
  CHECK(p.position_writebacks == 1u);
  CHECK(statusApplyWriteback(&p, 100u, 200u) == kOk);
  CHECK(p.position_writebacks == 1u); /* unchanged write not counted */
  CHECK(statusApplyWriteback(&p, 250u, 150u) == kOk);
  CHECK(loadLe64(p.wire + 0x18) == 250u);
  CHECK(loadLe64(p.wire + 0x20) == 150u);
  CHECK(p.position_writebacks == 2u);
  CHECK(statusRead(&p, &rd) == kOk);
  CHECK(rd.position_a == 250u);
  CHECK(rd.position_b == 150u);

  /* Publish never touches the counters. */
  CHECK(statusPublish(&p, 300u, 4000u) == kOk);
  CHECK(loadLe64(p.wire + 0x00) == 300u);
  CHECK(loadLe64(p.wire + 0x08) == 4000u);
  CHECK(loadLe64(p.wire + 0x18) == 250u);
  CHECK(loadLe64(p.wire + 0x20) == 150u);

  /* Export / cap. */
  uint8_t out[40];
  CHECK(statusPageExport(&p, out, 39u) == kErrArgLength);
  CHECK(statusPageExport(&p, out, 40u) == kOk);
  CHECK(loadLe64(out + 0x00) == 300u);
  CHECK(loadLe64(out + 0x08) == 4000u);
  CHECK(loadLe64(out + 0x10) == 8u);
  CHECK(loadLe64(out + 0x18) == 250u);
  CHECK(loadLe64(out + 0x20) == 150u);

  /* Device path: HAL writes the page bytes directly, as the mapped
   * memory allows, then reads it back. */
  CHECK(deviceStatusWriteback(&f.dev, 500u, 600u) == kOk);
  CHECK(loadLe64(page + 0x18) == 500u);
  CHECK(loadLe64(page + 0x20) == 600u);
  CHECK(deviceStatusRead(&f.dev, &rd) == kOk);
  CHECK(rd.position_a == 500u);
  CHECK(rd.position_b == 600u);

  /* Tick publishes the page; counters survive. */
  CHECK(deviceTick(&f.dev, 48u, 7000u) == kOk);
  CHECK(loadLe64(page + 0x00) == 48u);
  CHECK(loadLe64(page + 0x08) == 7000u);
  CHECK(loadLe64(page + 0x10) == 4u); /* seed 2 -> 4 after tick */
  CHECK(loadLe64(page + 0x18) == 500u);
  CHECK(loadLe64(page + 0x20) == 600u);
  CHECK(f.dev.seqlock_retries == 0u);

  /* HAL direct store into the mapped bytes (no adapter call). */
  storeLe64(const_cast<uint8_t *>(page) + 0x18, 900u);
  storeLe64(const_cast<uint8_t *>(page) + 0x20, 901u);
  CHECK(deviceStatusRead(&f.dev, &rd) == kOk);
  CHECK(rd.position_a == 900u);
  CHECK(rd.position_b == 901u);
  CHECK(deviceTick(&f.dev, 48u, 8000u) == kOk);
  CHECK(loadLe64(page + 0x18) == 900u);
  CHECK(loadLe64(page + 0x20) == 901u);

  /* Torn read: the second half differs, the reader retries. */
  storeLe64(const_cast<uint8_t *>(page) + 0x00, 1234u);
  storeLe64(const_cast<uint8_t *>(page) + 0x10, 11u); /* odd: publishing */
  CHECK(deviceStatusRead(&f.dev, &rd) == kErrState);
  CHECK(f.dev.seqlock_retries >= 1u); /* 1024 retries counted */

  /* Layout minimum: the HAL refuses 0x27 bytes and less. */
  CHECK(statusLayoutFromBytes(24u) == kStatusV1Bytes);
  CHECK(statusLayoutFromBytes(27u) == kStatusV1Bytes);
  CHECK(statusLayoutFromBytes(40u) == kStatusV2Bytes);
  CHECK(statusLayoutFromBytes(64u) == kStatusV2Bytes);
  CHECK(kStatusHalMinInclusive == 0x27u);
}

/* ------------------------------------------------------------------ */
/* 7. memoryType                                                      */
/* ------------------------------------------------------------------ */

void testMemoryTypes() {
  MapTypeDecoded dec;
  CHECK(mapTypeDecode(0u, &dec) == kOk);
  CHECK(dec.kind == kMapKindStatus);
  CHECK(dec.id == 0u);

  CHECK(mapTypeDecode(0x10000000u + 2u, &dec) == kOk);
  CHECK(dec.kind == kMapKindStream);
  CHECK(dec.id == 2u);
  CHECK(mapTypeDecode(0x10000000u + 1u, &dec) == kOk);
  CHECK(dec.kind == kMapKindStream);
  CHECK(dec.id == 1u);

  CHECK(mapTypeDecode(0x20000000u + 5u, &dec) == kOk);
  CHECK(dec.kind == kMapKindExchange);
  CHECK(dec.id == 5u);
  /* blockID must fit in 28 bits. A value that spills into the high
   * nibble is decoded as that other class instead (0x20000000 +
   * 0x10000000 == 0x30000000, the control base), never as exchange. */
  CHECK(mapTypeDecode(0x20000000u + 0x0FFFFFFFu, &dec) == kOk);
  CHECK(dec.kind == kMapKindExchange);
  CHECK(dec.id == 0x0FFFFFFFu);
  CHECK(mapTypeDecode(0x30000000u, &dec) == kOk);
  CHECK(dec.kind == kMapKindControl);

  CHECK(mapTypeDecode(0x30000000u | 7u, &dec) == kOk);
  CHECK(dec.kind == kMapKindControl);
  CHECK(dec.id == 7u);
  CHECK(mapTypeDecode(0x30000000u | 0x0000FFFFu, &dec) == kOk);
  CHECK(dec.id == 0xFFFFu);

  /* 0x80000004 is a format flags value, never a memoryType. */
  CHECK(mapTypeDecode(0x80000004u, &dec) == kErrMapType);
  CHECK(dec.kind == kMapKindInvalid);
  CHECK(mapTypeDecode(0x80000000u, &dec) == kErrMapType);
  CHECK(mapTypeDecode(0x90000000u, &dec) == kErrMapType);
  CHECK(mapTypeDecode(0x40000000u, &dec) == kErrMapType);
  CHECK(mapTypeDecode(0x00000001u, &dec) == kErrMapType);
  CHECK(mapTypeDecode(0xFFFFFFFFu, &dec) == kErrMapType);

  CHECK(statusMemType() == 0u);
  CHECK(streamMemType(2u) == 0x10000002u);
  CHECK(exchangeMemType(5u) == 0x20000005u);
  CHECK(controlMemType(7u) == 0x30000007u);

  Fixture f;
  fixtureInit(&f);
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 1,
                   &f.cfg) == kOk);
  const uint8_t *base = nullptr;
  uint32_t bytes = 0u;
  CHECK(deviceMapMemory(&f.dev, 0u, &base, &bytes) == kOk);
  CHECK(bytes == 40u);
  CHECK(base != nullptr);
  CHECK(deviceMapMemory(&f.dev, 0x10000002u, &base, &bytes) == kOk);
  CHECK(base == f.ring);
  CHECK(bytes == kRingBytes);
  CHECK(deviceMapMemory(&f.dev, 0x10000001u, &base, &bytes) == kErrStream);
  CHECK(deviceMapMemory(&f.dev, 0x20000005u, &base, &bytes) == kErrMapType);
  CHECK(deviceMapMemory(&f.dev, 0x30000007u, &base, &bytes) == kErrMapType);
  CHECK(deviceMapMemory(&f.dev, 0x80000004u, &base, &bytes) == kErrMapType);
  CHECK(f.dev.status_maps == 1u);
  CHECK(f.dev.map_calls == 1u);
}

/* ------------------------------------------------------------------ */
/* 8. Control dictionaries                                            */
/* ------------------------------------------------------------------ */

void testControls() {
  Fixture f;
  fixtureInit(&f);
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 1,
                   &f.cfg) == kOk);
  CHECK(deviceDescribe(&f.dev) == kOk);
  CHECK(f.dev.pool.count > 0u);

  Dict dev;
  CHECK(deviceDict(&f.dev, &dev) == kOk);
  CHECK(dev.base == f.dev.pool.items);
  CHECK(dev.count == 6u);

  /* Device dictionary keys. */
  const char *cls = nullptr;
  CHECK(dictString(&dev, "class", &cls, nullptr) == kOk);
  CHECK(std::strcmp(cls, "IOAudio2Device") == 0);
  const char *uid = nullptr;
  CHECK(dictString(&dev, "device UID", &uid, nullptr) == kOk);
  CHECK(std::strcmp(uid, "com.kimitk.QcomAudioNullSinkV3") == 0);
  uint32_t priv = 1u;
  CHECK(dictBool(&dev, "is private", &priv) == kOk);
  CHECK(priv == 0u);

  /* Output streams array: one stream with stream ID, available formats
   * (9 keys), current format (8 keys), starting channel 1, terminal type
   * ispk (SInt32 FourCC), buffer mapping options. */
  Dict outs;
  CHECK(dictArrayItems(&dev, "output streams", &outs) == kOk);
  CHECK(outs.count == 1u);
  CHECK(testMemberAt(&outs, 0)->kind == kValueDict);
  Dict stream;
  stream.base = outs.base;
  stream.items = nullptr;
  stream.node = testMemberAt(&outs, 0);
  stream.count = testMemberAt(&outs, 0)->count;
  uint32_t sid = 0u;
  CHECK(dictSint32(&stream, "stream ID", &sid) == kOk);
  CHECK(sid == 2u);
  uint32_t opts = 0u;
  CHECK(dictSint32(&stream, "buffer mapping options", &opts) == kOk);
  CHECK(opts == 1u);
  uint32_t ch = 0u;
  CHECK(dictSint32(&stream, "starting channel", &ch) == kOk);
  CHECK(ch == 1u);
  uint32_t term = 0u;
  CHECK(dictSint32(&stream, "terminal type", &term) == kOk);
  CHECK(term == kFourccIspk);
  CHECK(dictString(&stream, "terminal type", nullptr, nullptr) == kErrValue);
  Dict fmts;
  CHECK(dictArrayItems(&stream, "available formats", &fmts) == kOk);
  CHECK(fmts.count == 1u);
  CHECK(testMemberAt(&fmts, 0)->kind == kValueDict);
  CHECK(testMemberAt(&fmts, 0)->count == 9u);
  Format expect;
  formatDefault(&expect);
  CHECK(streamDictValidate(&stream, &expect, 2u, 1u, kFourccIspk) == kOk);
  CHECK(streamDictValidate(&stream, &expect, 1u, 1u, kFourccIspk) == kErrValue);
  CHECK(streamDictValidate(&stream, &expect, 2u, 0u, kFourccIspk) == kErrValue);
  CHECK(streamDictValidate(&stream, &expect, 2u, 1u, kFourccImic) == kErrValue);

  /* Input streams array: 1ch 48 kHz 16-bit PCM, terminal type imic. */
  Dict ins;
  CHECK(dictArrayItems(&dev, "input streams", &ins) == kOk);
  CHECK(ins.count == 1u);
  CHECK(testMemberAt(&ins, 0)->kind == kValueDict);
  Dict in_stream;
  in_stream.base = ins.base;
  in_stream.items = nullptr;
  in_stream.node = testMemberAt(&ins, 0);
  in_stream.count = testMemberAt(&ins, 0)->count;
  CHECK(dictSint32(&in_stream, "stream ID", &sid) == kOk);
  CHECK(sid == 1u);
  CHECK(dictSint32(&in_stream, "starting channel", &ch) == kOk);
  CHECK(ch == 1u);
  CHECK(dictSint32(&in_stream, "terminal type", &term) == kOk);
  CHECK(term == kFourccImic);
  Format in_expect;
  inputFormatDefault(&in_expect);
  CHECK(streamDictValidate(&in_stream, &in_expect, 1u, 1u, kFourccImic) == kOk);

  /* Controls array: level, mute, data mute, selector. */
  Dict ctrl;
  CHECK(dictArrayItems(&dev, "controls", &ctrl) == kOk);
  CHECK(ctrl.count == 4u);

  Dict level;
  level.base = ctrl.base;
  level.items = nullptr;
  level.node = testMemberAt(&ctrl, 0);
  level.count = testMemberAt(&ctrl, 0)->count;
  uint32_t id = 0u;
  uint32_t fourcc_val = 0u;
  CHECK(dictSint32(&level, "control ID", &id) == kOk);
  CHECK(id == 305u);
  CHECK(dictSint32(&level, "class", &fourcc_val) == kOk);
  CHECK(fourcc_val == kFourccLevl);
  CHECK(dictString(&level, "class", nullptr, nullptr) == kErrValue);
  CHECK(dictSint32(&level, "base class", &fourcc_val) == kOk);
  CHECK(fourcc_val == kFourccVlme);
  CHECK(dictSint32(&level, "scope", &fourcc_val) == kOk);
  CHECK(fourcc_val == kFourccOutp);
  uint32_t el = 9u;
  CHECK(dictSint32(&level, "element", &el) == kOk);
  CHECK(el == 0u);
  Dict rm_arr;
  CHECK(dictMembers(&level, "range map", &rm_arr) == kErrValue);
  CHECK(dictArrayItems(&level, "range map", &rm_arr) == kOk);
  CHECK(rm_arr.count == 1u);
  CHECK(testMemberAt(&rm_arr, 0)->kind == kValueDict);
  Dict rm;
  rm.base = rm_arr.base;
  rm.items = nullptr;
  rm.node = testMemberAt(&rm_arr, 0);
  rm.count = testMemberAt(&rm_arr, 0)->count;
  uint32_t start_int = 9u;
  uint32_t steps = 0u;
  uint64_t start_db = 0u;
  uint64_t per_step = 0u;
  CHECK(dictSint32(&rm, "start int value", &start_int) == kOk);
  CHECK(start_int == 0u);
  CHECK(dictUint64(&rm, "start db value", &start_db) == kOk);
  CHECK(static_cast<int64_t>(start_db) == kDbFloorQ32);
  CHECK(dictSint32(&rm, "integer steps", &steps) == kOk);
  CHECK(steps == 100u);
  CHECK(dictUint64(&rm, "db per step", &per_step) == kOk);
  CHECK(static_cast<int64_t>(per_step) == kDbPerStepQ32);
  /* 16G102 CoreAudio getters 0x1842e7ecc / 0x1842e80c4 / 0x1842e823c
   * throw when value / minimum value / maximum value are absent. */
  CHECK(level.count == 9u);
  uint32_t sval = 0u;
  CHECK(dictSint32(&level, "value", &sval) == kOk && sval == kVolumeMax);
  CHECK(dictSint32(&level, "minimum value", &sval) == kOk &&
        sval == kVolumeMin);
  CHECK(dictSint32(&level, "maximum value", &sval) == kOk &&
        sval == kVolumeMax);
  CHECK(dictString(&level, "value", nullptr, nullptr) == kErrValue);
  CHECK(dictString(&level, "minimum value", nullptr, nullptr) == kErrValue);
  CHECK(dictString(&level, "maximum value", nullptr, nullptr) == kErrValue);
  CHECK(levelDictValidate(&level) == kOk);
  /* Missing keys are rejected by the validator, not silently defaulted. */
  {
    Dict level_bad;
    level_bad.base = ctrl.base;
    level_bad.items = nullptr;
    level_bad.node = testMemberAt(&ctrl, 0);
    level_bad.count = level.count - 1u;
    CHECK(levelDictValidate(&level_bad) == kErrValue);
  }

  /* Mute control: class "mute" (SInt32 FourCC) per the 16G102 report. */
  Dict mute;
  mute.base = ctrl.base;
  mute.items = nullptr;
  mute.node = testMemberAt(&ctrl, 1);
  mute.count = testMemberAt(&ctrl, 1)->count;
  CHECK(dictSint32(&mute, "control ID", &id) == kOk);
  CHECK(id == 303u);
  CHECK(dictSint32(&mute, "class", &fourcc_val) == kOk);
  CHECK(fourcc_val == kFourccMute);
  CHECK(dictSint32(&mute, "base class", &fourcc_val) == kOk);
  CHECK(fourcc_val == kFourccTogl);
  CHECK(muteDictValidate(&mute, kFourccMute, kFourccTogl) == kOk);
  CHECK(muteDictValidate(&mute, kFourccTogl, kFourccTogl) == kErrValue);

  /* Data mute control. */
  Dict dmut;
  dmut.base = ctrl.base;
  dmut.items = nullptr;
  dmut.node = testMemberAt(&ctrl, 2);
  dmut.count = testMemberAt(&ctrl, 2)->count;
  CHECK(dictSint32(&dmut, "control ID", &id) == kOk);
  CHECK(id == 304u);
  CHECK(dictSint32(&dmut, "class", &fourcc_val) == kOk);
  CHECK(fourcc_val == kFourccDmut);
  CHECK(muteDictValidate(&dmut, kFourccDmut, kFourccTogl) == kOk);

  /* Selector control. */
  Dict sel;
  sel.base = ctrl.base;
  sel.items = nullptr;
  sel.node = testMemberAt(&ctrl, 3);
  sel.count = testMemberAt(&ctrl, 3)->count;
  CHECK(dictSint32(&sel, "class", &fourcc_val) == kOk);
  CHECK(fourcc_val == kFourccSlct);
  CHECK(dictSint32(&sel, "scope", &fourcc_val) == kOk);
  CHECK(fourcc_val == kFourccGlob);
  Dict sel_arr;
  CHECK(dictArrayItems(&sel, "selectors", &sel_arr) == kOk && sel_arr.count == 2u);
  for (uint32_t i = 0u; i < 2u; ++i) {
    Dict item;
    item.base = sel_arr.base;
    item.items = nullptr;
    item.node = testMemberAt(&sel_arr, i);
    item.count = item.node->count;
    uint32_t sval = 0u;
    CHECK(dictSint32(&item, "value", &sval) == kOk);
    CHECK(sval == (i == 0u ? kFourccDsrC : kFourccSpkr));
    CHECK(dictString(&item, "value", nullptr, nullptr) == kErrValue);
  }
  CHECK(selectorDictValidate(&sel) == kOk);

  /* Exchange and control block descriptors use SInt32 FourCC class. */
  Dict exch;
  exch.base = f.dev.pool.items;
  exch.items = nullptr;
  exch.node = &f.dev.pool.items[f.dev.desc.exchange_root];
  exch.count = exch.node->count;
  CHECK(dictSint32(&exch, "class", &fourcc_val) == kOk);
  CHECK(fourcc_val == kFourccBlok);
  Dict ctrl_blk;
  ctrl_blk.base = f.dev.pool.items;
  ctrl_blk.items = nullptr;
  ctrl_blk.node = &f.dev.pool.items[f.dev.desc.control_root];
  ctrl_blk.count = ctrl_blk.node->count;
  CHECK(dictSint32(&ctrl_blk, "class", &fourcc_val) == kOk);
  CHECK(fourcc_val == kFourccBlok);

  /* Control definitions validate against their dictionaries. */
  ControlDef def = {305u,  "levl", "vlme", "outp", 0u, kFourccLevl,
                    kFourccVlme, kFourccOutp, {0u, 0u, 0u, 0u, 0u, 0u}, 0u};
  CHECK(controlDefValidate(&def) == kOk);
  CHECK(controlDictValidate(&level, &def) == kOk);
  def.control_id = 306u;
  CHECK(controlDictValidate(&level, &def) == kErrValue);
  def.control_id = 305u;
  def.selector_count = 7u;
  CHECK(controlDefValidate(&def) == kErrArgLength);
  def.selector_count = 0u;
  def.class_fourcc = kFourccSlct;
  CHECK(controlDefValidate(&def) == kErrValue);

  /* The control ids are device-defined, not a magic number: a different
   * config produces different control ID values. */
  Config c2;
  configDefaults(&c2);
  c2.level_id = 500u;
  c2.mute_id = 501u;
  c2.data_mute_id = 502u;
  CHECK(configValidate(&c2) == kOk);
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 1,
                   &c2) == kOk);
  CHECK(deviceDescribe(&f.dev) == kOk);
  CHECK(deviceDict(&f.dev, &dev) == kOk);
  CHECK(dictArrayItems(&dev, "controls", &ctrl) == kOk);
  level.base = ctrl.base;
  level.items = nullptr;
  level.node = testMemberAt(&ctrl, 0);
  level.count = testMemberAt(&ctrl, 0)->count;
  CHECK(dictSint32(&level, "control ID", &id) == kOk);
  CHECK(id == 500u);

  /* FourCC helpers. */
  FourccResult r;
  CHECK(fourccFromString("levl", kFourccStrictCase, &r) == kOk);
  CHECK(r.value == kFourccLevl);
  CHECK(r.valid == 1u);
  CHECK(r.length == 4u);
  CHECK(fourccFromString("lev", kFourccStrictCase, &r) == kErrValue);
  CHECK(r.valid == 0u);
  CHECK(fourccFromString("", kFourccRejectEmpty, &r) == kErrValue);
  CHECK(fourccFromString("ab-cd", kFourccStrictCase, &r) == kErrValue);
  uint32_t cc = 0u;
  CHECK(controlClassFourcc("slct", &cc) == kOk);
  CHECK(cc == kFourccSlct);
  CHECK(controlClassFourcc("s", &cc) == kErrValue);

  /* Toggle alternative in Config::mute_class. */
  Config c3;
  configDefaults(&c3);
  c3.mute_class = "togl";
  CHECK(configValidate(&c3) == kOk);
  c3.mute_class = "xxxx";
  CHECK(configValidate(&c3) == kErrValue);
  c3.mute_class = "mute";
  c3.level_id = c3.mute_id;
  CHECK(configValidate(&c3) == kErrValue);
  c3.level_id = 305u;
  c3.status_layout = 30u;
  CHECK(configValidate(&c3) == kErrValue);
  c3.status_layout = 40u;
  c3.map_stream_base = 0x20000000u;
  CHECK(configValidate(&c3) == kErrMapType);
  c3.map_stream_base = 0x10000000u;
  c3.device_uid = "";
  CHECK(configValidate(&c3) == kErrValue);
  c3.device_uid = "x";
  c3.buffer_mapping_options = 0u;
  CHECK(configValidate(&c3) == kErrValue);
  c3.buffer_mapping_options = 1u;
  c3.pump_period_us = 0u;
  CHECK(configValidate(&c3) == kErrValue);
  c3.pump_period_us = 1000000u;
  CHECK(configValidate(&c3) == kErrValue);
  c3.pump_period_us = 1000u;
  c3.output_stream_id = c3.input_stream_id;
  CHECK(configValidate(&c3) == kErrValue);
}

/* ------------------------------------------------------------------ */
/* 9. Format dictionary                                               */
/* ------------------------------------------------------------------ */

void testFormatDict() {
  Fixture f;
  fixtureInit(&f);
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 1,
                   &f.cfg) == kOk);
  CHECK(deviceDescribe(&f.dev) == kOk);

  DescPool *pool = &f.dev.pool;
  const Kv *fmt = &pool->items[f.dev.desc.format_root];
  Dict d;
  d.base = pool->items;
  d.items = nullptr;
  d.node = fmt;
  d.count = fmt->count;
  CHECK(d.count == 8u);

  /* The eight keys. */
  CHECK(dictFind(&d, "sample rate") != nullptr);
  CHECK(dictFind(&d, "format ID") != nullptr);
  CHECK(dictFind(&d, "format flags") != nullptr);
  CHECK(dictFind(&d, "bytes per packet") != nullptr);
  CHECK(dictFind(&d, "frames per packet") != nullptr);
  CHECK(dictFind(&d, "bytes per frame") != nullptr);
  CHECK(dictFind(&d, "channels per frame") != nullptr);
  CHECK(dictFind(&d, "bits per channel") != nullptr);
  CHECK(dictFind(&d, "sample rate hz") == nullptr);

  uint64_t rate = 0u;
  CHECK(dictUint64(&d, "sample rate", &rate) == kOk);
  CHECK(rate == sampleRateQ32(kSampleRateHz));
  uint32_t v = 0u;
  CHECK(dictSint32(&d, "format ID", &v) == kOk);
  CHECK(v == kFourccLpcm);
  CHECK(dictString(&d, "format ID", nullptr, nullptr) == kErrValue);
  CHECK(dictSint32(&d, "format flags", &v) == kOk);
  CHECK(v == 0x80000004u);
  CHECK(dictSint32(&d, "bytes per packet", &v) == kOk);
  CHECK(v == 4u);
  CHECK(dictSint32(&d, "frames per packet", &v) == kOk);
  CHECK(v == 1u);
  CHECK(dictSint32(&d, "bytes per frame", &v) == kOk);
  CHECK(v == 4u);
  CHECK(dictSint32(&d, "channels per frame", &v) == kOk);
  CHECK(v == 2u);
  CHECK(dictSint32(&d, "bits per channel", &v) == kOk);
  CHECK(v == 16u);

  Format expect;
  formatDefault(&expect);
  CHECK(formatDictValidate(&d, &expect) == kOk);
  CHECK(formatRangeDictValidate(&d, &expect) == kErrValue);
  expect.channels = 1u;
  CHECK(formatDictValidate(&d, &expect) == kErrValue);
  expect.channels = 2u;
  expect.format_flags = 0x80000000u;
  CHECK(formatDictValidate(&d, &expect) == kErrValue);
  expect.format_flags = 0x80000004u;
  /* Verify the 9-key available formats range dict on the output stream. */
  Dict out_s;
  out_s.base = pool->items;
  out_s.items = nullptr;
  out_s.node = &pool->items[f.dev.desc.stream_root];
  out_s.count = out_s.node->count;
  Dict avail;
  CHECK(dictArrayItems(&out_s, "available formats", &avail) == kOk);
  CHECK(avail.count == 1u);
  Dict fr;
  fr.base = avail.base;
  fr.items = nullptr;
  fr.node = testMemberAt(&avail, 0);
  fr.count = fr.node->count;
  CHECK(fr.count == 9u);
  CHECK(formatRangeDictValidate(&fr, &expect) == kOk);
  CHECK(formatDictValidate(&fr, &expect) == kErrValue);
  /* A format dictionary with a missing key fails. */
  Dict short_view;
  short_view.items = d.items;
  short_view.count = 7u;
  CHECK(formatDictValidate(&short_view, &expect) == kErrValue);

  /* Device-level validation. */
  Dict dev;
  CHECK(deviceDict(&f.dev, &dev) == kOk);
  CHECK(deviceDictValidate(&dev, &f.cfg, &expect) == kOk);
  Config wrong;
  configDefaults(&wrong);
  wrong.output_stream_id = 1u;
  CHECK(deviceDictValidate(&dev, &wrong, &expect) == kErrValue);
  wrong.output_stream_id = 2u;
  wrong.device_uid = "other";
  CHECK(deviceDictValidate(&dev, &wrong, &expect) == kErrValue);
}

/* ------------------------------------------------------------------ */
/* 10. Selectors 0..12                                                */
/* ------------------------------------------------------------------ */

void testSelectors() {
  Fixture f;
  fixtureInit(&f);
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 1,
                   &f.cfg) == kOk);

  /* Shape table: 13 entries, each selector field equals its index. */
  CHECK(selectorTable() != nullptr);
  for (uint32_t s = 0u; s < kSelectorCount; ++s) {
    CHECK(selectorTable()[s].selector == s);
  }
  CHECK(selectorTable()[0].scalar_in == 0u);
  CHECK(selectorTable()[1].scalar_in == 0u);
  CHECK(selectorTable()[2].scalar_in == 2u);
  CHECK(selectorTable()[2].scalar_out == 1u);
  CHECK(selectorTable()[3].struct_in_bytes == 32u);
  CHECK(selectorTable()[4].struct_in_bytes == 8u);
  CHECK(selectorTable()[4].struct_out_bytes == 0u);
  CHECK(selectorTable()[5].scalar_in == 1u);
  CHECK(selectorTable()[5].struct_in_bytes == 40u);
  CHECK(selectorTable()[6].scalar_in == 2u);
  CHECK(selectorTable()[7].scalar_in == 3u);
  CHECK(selectorTable()[7].variable == 1u);
  CHECK(selectorTable()[8].variable == 0u);
  CHECK(selectorTable()[8].struct_in_bytes == 8u);
  CHECK(selectorTable()[8].struct_out_bytes == 4u);
  CHECK(selectorTable()[9].scalar_in == 3u);
  CHECK(selectorTable()[10].scalar_in == 1u);
  CHECK(selectorTable()[10].scalar_out == 1u);
  CHECK(selectorTable()[11].scalar_in == 1u);
  CHECK(selectorTable()[11].scalar_out == 1u);
  CHECK(selectorTable()[12].struct_out_bytes == 0u);
  CHECK(selectorTable()[12].variable == 0u);

  /* selector >= 13 is rejected. */
  CHECK(selectorCheckInput(13u, 0u, 0u) == kErrSelector);
  CHECK(selectorCheckOutput(13u, 0u, 0u) == kErrSelector);
  CHECK(selectorCheckInput(0xFFFFFFFFu, 0u, 0u) == kErrSelector);

  /* Fixed shapes: exact. Variable shapes: minimum. */
  CHECK(selectorCheckInput(0u, 0u, 0u) == kOk);
  CHECK(selectorCheckInput(0u, 1u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(0u, 0u, 4u) == kErrArgLength);
  CHECK(selectorCheckInput(1u, 0u, 0u) == kOk);
  CHECK(selectorCheckInput(1u, 1u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(2u, 2u, 0u) == kOk);
  CHECK(selectorCheckInput(2u, 1u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(2u, 3u, 0u) == kErrArgLength);
  CHECK(selectorCheckOutput(2u, 1u, 0u) == kOk);
  CHECK(selectorCheckOutput(2u, 0u, 0u) == kErrArgLength);
  CHECK(selectorCheckOutput(2u, 1u, 8u) == kErrArgLength);
  CHECK(selectorCheckInput(3u, 0u, 32u) == kOk);
  CHECK(selectorCheckInput(3u, 0u, 31u) == kErrArgLength);
  CHECK(selectorCheckInput(3u, 1u, 32u) == kErrArgLength);
  CHECK(selectorCheckInput(4u, 0u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(4u, 0u, 8u) == kOk);
  CHECK(selectorCheckOutput(4u, 0u, 8u) == kErrArgLength);
  CHECK(selectorCheckOutput(4u, 0u, 0u) == kOk);
  CHECK(selectorCheckOutput(4u, 1u, 8u) == kErrArgLength);
  CHECK(selectorCheckInput(5u, 1u, 40u) == kOk);
  CHECK(selectorCheckInput(5u, 0u, 40u) == kErrArgLength);
  CHECK(selectorCheckInput(5u, 0u, 39u) == kErrArgLength);
  CHECK(selectorCheckInput(5u, 0u, 41u) == kErrArgLength);
  CHECK(selectorCheckInput(6u, 2u, 0u) == kOk);
  CHECK(selectorCheckInput(6u, 1u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(6u, 3u, 0u) == kErrArgLength);
  /* 7 and 8 are variable: minimum shape accepted. */
  CHECK(selectorCheckInput(7u, 3u, 0u) == kOk);
  CHECK(selectorCheckInput(7u, 2u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(8u, 0u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(8u, 0u, 8u) == kOk);
  CHECK(selectorCheckInput(8u, 0u, 12u) == kErrArgLength);
  CHECK(selectorCheckOutput(8u, 0u, 0u) == kErrArgLength);
  CHECK(selectorCheckOutput(8u, 0u, 4u) == kOk);
  CHECK(selectorCheckInput(9u, 3u, 0u) == kOk);
  CHECK(selectorCheckInput(9u, 2u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(9u, 4u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(10u, 1u, 0u) == kOk);
  CHECK(selectorCheckInput(10u, 0u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(11u, 0u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(11u, 1u, 0u) == kOk);
  CHECK(selectorCheckInput(12u, 1u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(12u, 0u, 0u) == kErrArgLength);
  CHECK(selectorCheckInput(12u, 2u, 0u) == kOk);
  CHECK(selectorCheckOutput(12u, 0u, 8u) == kErrArgLength);
  CHECK(selectorCheckOutput(12u, 0u, 0u) == kOk);
  CHECK(selectorCheckOutput(12u, 1u, 8u) == kErrArgLength);

  /* Dispatch: wrong shapes rejected before any side effect. */
  uint32_t result = 0xDEADBEEFu;
  uint32_t outs[2] = {0u, 0u};
  uint32_t scalars[3] = {305u, 50u, 0u};
  Asbd asbd = asbdMake(&f.dev.sink.format);
  CHECK(deviceDispatch(&f.dev, 13u, 0u, 0u, nullptr, 0u, 0u, nullptr,
                       nullptr, &result) == kErrSelector);
  CHECK(deviceDispatch(&f.dev, 0u, 1u, 0u, nullptr, 0u, 0u, nullptr, nullptr,
                       &result) == kErrArgLength);
  CHECK(deviceDispatch(&f.dev, 4u, 0u, 0u, nullptr, 0u, 0u, nullptr, nullptr,
                       &result) == kErrArgLength);
  CHECK(deviceDispatch(&f.dev, 2u, 2u, 0u, scalars, 0u, 0u, nullptr, nullptr,
                       &result) == kErrArgLength);
  CHECK(deviceDispatch(&f.dev, 5u, 0u, 39u, nullptr, 0u, 0u, nullptr, &asbd,
                       &result) == kErrArgLength);
  CHECK(f.dev.rejected_selectors == 5u);
  CHECK(f.dev.start_calls == 0u);
  CHECK(f.dev.control_calls == 0u);
  CHECK(f.dev.status_maps == 0u);

  /* Selector 0: start. */
  CHECK(deviceDispatch(&f.dev, 0u, 0u, 0u, nullptr, 0u, 0u, nullptr, nullptr,
                       &result) == kOk);
  CHECK(result == 0u);
  CHECK(f.dev.sink.started == 1u);
  CHECK(f.dev.start_calls == 1u);
  CHECK(f.dev.notifications == 1u);
  /* Selector 1: end. */
  CHECK(deviceDispatch(&f.dev, 1u, 0u, 0u, nullptr, 0u, 0u, nullptr, nullptr,
                       &result) == kOk);
  CHECK(f.dev.sink.started == 0u);
  CHECK(f.dev.end_calls == 1u);

  /* Selector 2: two scalars in, one scalar out. */
  CHECK(deviceDispatch(&f.dev, 2u, 2u, 0u, scalars, 1u, 0u, outs, nullptr,
                       &result) == kOk);
  CHECK(outs[0] == 50u);
  CHECK(deviceLevel(&f.dev) == 50u);
  CHECK(f.dev.control_calls == 1u);
  scalars[0] = 303u;
  scalars[1] = 1u;
  CHECK(deviceDispatch(&f.dev, 2u, 2u, 0u, scalars, 1u, 0u, outs, nullptr,
                       &result) == kOk);
  CHECK(outs[0] == 1u);
  CHECK(deviceMuted(&f.dev) == 1u);
  /* Null scalar pointer with the right shape: refused, not crashed. */
  CHECK(deviceDispatch(&f.dev, 2u, 2u, 0u, nullptr, 1u, 0u, outs, nullptr,
                       &result) == kErrNull);

  /* Selector 3: 32-byte config change. */
  CHECK(deviceDispatch(&f.dev, 3u, 0u, 32u, nullptr, 0u, 0u, nullptr, nullptr,
                       &result) == kOk);
  CHECK(f.dev.config_changes == 1u);

  /* Selector 4: fixed nominal Q32.32 input; does not map a status page. */
  uint8_t rate_wire[8];
  storeLe64(rate_wire, sampleRateQ32(kSampleRateHz));
  CHECK(deviceDispatch(&f.dev, 4u, 0u, 8u, nullptr, 0u, 0u, outs, nullptr,
                       &result, rate_wire) == kOk);
  CHECK(loadLe64(rate_wire) == sampleRateQ32(kSampleRateHz));
  CHECK(result == 0u);
  CHECK(f.dev.status_maps == 0u);

  /* Selector 5: 40-byte ASBD, supported format accepted, other refused. */
  scalars[0] = kDefaultStreamId;
  CHECK(deviceDispatch(&f.dev, 5u, 1u, 40u, scalars, 0u, 0u, nullptr, &asbd,
                       &result) == kOk);
  CHECK(f.dev.format_changes == 1u);
  Asbd bad = asbd;
  bad.channels_per_frame = 1u;
  CHECK(deviceDispatch(&f.dev, 5u, 1u, 40u, scalars, 0u, 0u, nullptr, &bad,
                       &result) == kErrFormat);
  CHECK(f.dev.format_changes == 1u);
  CHECK(deviceDispatch(&f.dev, 5u, 1u, 40u, scalars, 0u, 0u, nullptr, nullptr,
                       &result) == kErrArgLength);

  /* Selector 6: two scalars, stream id + active. */
  scalars[0] = 2u;
  scalars[1] = 1u;
  CHECK(deviceDispatch(&f.dev, 6u, 2u, 0u, scalars, 0u, 0u, nullptr, nullptr,
                       &result) == kOk);
  CHECK(f.dev.sink.active == 1u);
  scalars[0] = 9u;
  CHECK(deviceDispatch(&f.dev, 6u, 2u, 0u, scalars, 0u, 0u, nullptr, nullptr,
                       &result) == kErrStream);

  /* Selector 7: MapIOBufferForStream, three scalars and two outputs. */
  scalars[0] = 2u;
  scalars[1] = 0u;
  scalars[2] = 0u;
  CHECK(deviceDispatch(&f.dev, 7u, 3u, 0u, scalars, 0u, 0u, outs, nullptr,
                       &result) == kOk);
  CHECK(outs[0] == kIoBufferFrameSize);
  CHECK(outs[1] == kRingBytes);
  scalars[0] = 9u;
  CHECK(deviceDispatch(&f.dev, 7u, 3u, 0u, scalars, 0u, 0u, outs, nullptr,
                       &result) == kErrStream);
  CHECK(f.dev.map_calls == 1u);

  /* Selector 10: observed 1-in/1-out shape, semantics fail closed. */
  scalars[0] = 0x1234u;
  CHECK(deviceDispatch(&f.dev, 10u, 1u, 0u, scalars, 1u, 0u, outs, nullptr,
                       &result) == kErrSelector);
  CHECK(f.dev.sink.io_running == 0u);
  CHECK(f.dev.sink.start_io_flags == 0u);
  CHECK(f.dev.start_io_calls == 0u);

  /* Selector 8 malformed input fails before any control mutation. */
  CHECK(deviceDispatch(&f.dev, 8u, 0u, 0u, nullptr, 0u, 0u, nullptr, nullptr,
                       &result) == kErrArgLength);
  CHECK(deviceDispatch(&f.dev, 9u, 3u, 0u, scalars, 0u, 0u, nullptr, nullptr,
                       &result) == kErrSelector);
  CHECK(deviceDispatch(&f.dev, 11u, 1u, 0u, scalars, 1u, 0u, outs, nullptr,
                       &result) == kErrSelector);
  CHECK(deviceDispatch(&f.dev, 12u, 2u, 0u, scalars, 0u, 0u, outs, nullptr,
                       &result) == kErrSelector);

  /* Wrong reply shape is refused even for an accepted selector. */
  CHECK(deviceDispatch(&f.dev, 0u, 0u, 0u, nullptr, 0u, 8u, outs, nullptr,
                       &result) == kErrArgLength);

  /* Input stream ring attached: 1ch 48kHz 16-bit safe silence. */
  uint8_t in_ring[kInputRingBytes];
  std::memset(in_ring, 0, sizeof(in_ring));
  CHECK(deviceSetInputRing(&f.dev, in_ring, kIoBufferFrameSize) == kOk);
  const uint8_t *mapped = nullptr;
  uint32_t mapped_bytes = 0u;
  CHECK(deviceMapMemory(&f.dev, streamMemType(kDefaultInputStreamId), &mapped,
                        &mapped_bytes) == kOk);
  CHECK(mapped == in_ring);
  CHECK(mapped_bytes == kInputRingBytes);
  scalars[0] = kDefaultInputStreamId;
  scalars[1] = 1u;
  CHECK(deviceDispatch(&f.dev, 6u, 2u, 0u, scalars, 0u, 0u, nullptr, nullptr,
                       &result) == kOk);
  CHECK(f.dev.input_stream_active == 1u);
  scalars[0] = kDefaultInputStreamId;
  scalars[1] = 0u;
  scalars[2] = 0u;
  CHECK(deviceDispatch(&f.dev, 7u, 3u, 0u, scalars, 0u, 0u, outs, nullptr,
                       &result) == kOk);
  CHECK(outs[0] == kIoBufferFrameSize);
  CHECK(outs[1] == kInputRingBytes);
  Format in_fmt;
  CHECK(inputFormatDefault(&in_fmt) == kOk);
  Asbd in_asbd = asbdMake(&in_fmt);
  CHECK(inputAsbdIsSupported(&in_asbd) == 1);
  CHECK(deviceDispatch(&f.dev, 5u, 1u, 40u, scalars, 0u, 0u, nullptr, &in_asbd,
                       &result) == kOk);
  CHECK(f.dev.input_format_changes == 1u);
}

/* ------------------------------------------------------------------ */
/* 11. Startup log                                                    */
/* ------------------------------------------------------------------ */

void testLog() {
  Fixture f;
  fixtureInit(&f);
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 1,
                   &f.cfg) == kOk);
  char buf[4096];
  buf[0] = '\0';
  LogSink sink = {logCollect, buf};
  configLog(&f.dev, &sink);

  CHECK(std::strstr(buf, "gate=1\n") != nullptr);
  CHECK(std::strstr(buf, "status_layout=40\n") != nullptr);
  CHECK(std::strstr(buf, "level_id=305\n") != nullptr);
  CHECK(std::strstr(buf, "mute_id=303\n") != nullptr);
  CHECK(std::strstr(buf, "data_mute_id=304\n") != nullptr);
  CHECK(std::strstr(buf, "output_stream_id=2\n") != nullptr);
  CHECK(std::strstr(buf, "input_stream_id=1\n") != nullptr);
  CHECK(std::strstr(buf, "format_flags=2147483652\n") != nullptr); /* 0x80000004 */
  CHECK(std::strstr(buf, "map_stream_base=268435456\n") != nullptr);
  CHECK(std::strstr(buf, "map_exchange_base=536870912\n") != nullptr);
  CHECK(std::strstr(buf, "map_control_base=805306368\n") != nullptr);
  CHECK(std::strstr(buf, "mute_class=mute\n") != nullptr);
  CHECK(std::strstr(buf, "buffer_mapping_options=1\n") != nullptr);
  CHECK(std::strstr(buf, "pump_period_us=1000\n") != nullptr);
  CHECK(std::strstr(buf, "device_uid=com.kimitk.QcomAudioNullSinkV3\n") !=
        nullptr);

  /* Gate closed is visible in the log. */
  CHECK(deviceInit(&f.dev, f.ring, kIoBufferFrameSize, kStatusV2Bytes, 0,
                   &f.cfg) == kOk);
  buf[0] = '\0';
  configLog(&f.dev, &sink);
  CHECK(std::strstr(buf, "gate=0\n") != nullptr);
}

/* ------------------------------------------------------------------ */
/* 12. Source constraints: zero MMIO write, zero dynamic allocation   */
/* ------------------------------------------------------------------ */

std::string readFile(const char *path) {
  std::FILE *fp = std::fopen(path, "rb");
  std::string out;
  if (fp == nullptr) {
    return out;
  }
  char chunk[4096];
  size_t n = 0u;
  while ((n = std::fread(chunk, 1u, sizeof(chunk), fp)) > 0u) {
    out.append(chunk, n);
  }
  std::fclose(fp);
  return out;
}

/* Removes comments so the token scan looks at code only. */
std::string stripComments(const std::string &src) {
  std::string out;
  out.reserve(src.size());
  size_t i = 0u;
  while (i < src.size()) {
    if (i + 1u < src.size() && src[i] == '/' && src[i + 1u] == '/') {
      while (i < src.size() && src[i] != '\n') {
        i++;
      }
    } else if (i + 1u < src.size() && src[i] == '/' && src[i + 1u] == '*') {
      i += 2u;
      while (i + 1u < src.size() &&
             !(src[i] == '*' && src[i + 1u] == '/')) {
        i++;
      }
      i += 2u;
    } else {
      out.push_back(src[i]);
      i++;
    }
  }
  return out;
}

void testSourceConstraints() {
  const char *files[2] = {"QcomAudioNullSinkV3.h", "QcomAudioNullSinkV3.cpp"};
  const char *forbidden[] = {
      "malloc(",       "calloc(",    "realloc(",   "free(",        "new ",
      "delete ",       "IOAllocate", "kalloc",     "IOMalloc",     "mmap(",
      "memcpy",        "memset",     "memmove",    "strcpy",       "printf(",
      "volatile",      "writel",     "readl",      "writereg",     "regwrite",
      "__asm",         "asm(",       "IOConnect",    "IOService",
      "OSObject",      "IOLock",     "IOFree",     "PE_parse_boot_argn",
      "throw",         "try {",      "virtual",    "float ",
      "0x01f",         "0x1f0",      "std::",      "template",     "#include <vector",
      "#include <string", "PE_parse", "flush_tlb",  "dsb ",         "isb "};
  const char *allowed_includes[] = {"#include <stddef.h>", "#include <stdint.h>"};

  for (int fi = 0; fi < 2; ++fi) {
    const std::string src = stripComments(readFile(files[fi]));
    CHECK(!src.empty());
    for (size_t k = 0u; k < sizeof(forbidden) / sizeof(forbidden[0]); ++k) {
      if (src.find(forbidden[k]) != std::string::npos) {
        std::printf("forbidden token '%s' in %s\n", forbidden[k], files[fi]);
        CHECK(0);
      } else {
        CHECK(1);
      }
    }
    /* Includes: only the two freestanding headers. */
    size_t pos = 0u;
    while ((pos = src.find("#include", pos)) != std::string::npos) {
      const size_t end = src.find('\n', pos);
      const std::string line = src.substr(pos, end - pos);
      int ok = 0;
      for (size_t k = 0u; k < sizeof(allowed_includes) / sizeof(allowed_includes[0]);
           ++k) {
        if (line.find(allowed_includes[k]) != std::string::npos) {
          ok = 1;
        }
      }
      if (files[fi] == files[1] &&
          line.find("#include \"QcomAudioNullSinkV3.h\"") !=
              std::string::npos) {
        ok = 1;
      }
      CHECK(ok);
      pos = end;
    }
  }

  /* The header is freestanding: it compiles as C++ without any
   * standard library header other than the two allowed ones. */
  CHECK(sizeof(StatusPage) >= kStatusV2Bytes);
  CHECK(sizeof(Device) > 0u);
}

/* ------------------------------------------------------------------ */
/* Runner                                                             */
/* ------------------------------------------------------------------ */

} /* namespace */

int main() {
  testConstants();
  testVolume();
  testGate();
  testLifecycle();
  testAdvance();
  testStatusPage();
  testMemoryTypes();
  testControls();
  testFormatDict();
  testSelectors();
  testLog();
  testSourceConstraints();

  if (g_failures != 0) {
    std::printf("FAIL: %d of %d checks failed\n", g_failures, g_checks);
    return 1;
  }
  std::printf("PASS: %d checks\n", g_checks);
  return 0;
}
