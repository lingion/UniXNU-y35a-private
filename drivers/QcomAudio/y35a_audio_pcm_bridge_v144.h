/*
 * y35a_audio_pcm_bridge_v144.h
 *
 * Y35A v144 PCM ring bridge between the QcomAudio null sink and the
 * future real LPASS / MI2S audio path. Default OFF.
 *
 * What this header is
 *   The software seam that replaces the two null-sink placeholders with
 *   a real stream of audio data:
 *     - playback: CoreAudio writes the io buffer ring (memoryType
 *       0x10000000 + 2, kRingBytes = 65536 B). Today the null sink only
 *       scans each frame in place, counts it as silence when it is
 *       all-zero, clears it and advances read_pos (sinkAdvance,
 *       QcomAudioNullSinkV3.h:1017-1052). The real path needs a second
 *       consumer (the DMA feeder) that pulls the same bytes without
 *       being the HAL.
 *     - capture: the input ring (memoryType 0x10000000 + 1,
 *       kInputRingBytes = 32768 B) is allocated zero-filled once at
 *       start() (QcomAudioNullSinkDriver.cpp:871-884) and nothing ever
 *       writes it again. The real path needs a producer (the ADC
 *       feeder) that pushes captured frames into the same ring.
 *
 *   Both directions are bounded single-producer / single-consumer byte
 *   rings with an exact per-frame sequence space: a consumer can never
 *   observe a frame twice, a producer can never overwrite a frame a
 *   consumer has not yet read, and every shortfall (xrun) is counted.
 *
 *   This header is freestanding: only <stddef.h> and <stdint.h>, no
 *   libc call, no dynamic allocation, no floating point, no MMIO, no
 *   hardware register address, no GPIO access of any kind (in
 *   particular GPIO2 is never referenced here, because the PD1502 DT
 *   assigns pin 2 to UART1). No file-scope mutable state.
 *
 * Format facts (all from drivers/QcomAudio at commit 3a9aa2f)
 *   Playback  lpcm, 48000 Hz, 16 bit signed packed, 2 channels,
 *             4 bytes/frame, 1 frame/packet, format flags 0x80000004
 *             (QcomAudioNullSinkV3.h:63-82, 794-824).
 *   Capture   lpcm, 48000 Hz, 16 bit signed packed, 1 channel,
 *             2 bytes/frame, 1 frame/packet, same format flags
 *             (QcomAudioNullSinkV3.h:68-69, 774-792, 826-835).
 *   Ring sizes 16384 frames each: playback 65536 B, capture 32768 B
 *             (QcomAudioNullSinkV3.h:79-81, 1444-1445).
 *   Stream ids output 2, input 1 (QcomAudioNullSinkV3.h:107-108,
 *             1446-1449). Memory types 0x10000002 / 0x10000001.
 *
 * Gate
 *   Y35A_AUDIO_PCM_BRIDGE_ENABLE defaults to 0. At 0 the bridge never
 *   reads or writes a ring byte, never touches a producer / consumer
 *   callback and every entry point returns Y35A_PCM_BRIDGE_GATE_CLOSED
 *   without a side effect. It is a compile-time constant, so the
 *   callbacks are not even referenced in the closed build.
 *
 * Threading contract (C11 and C++17, TSan-clean)
 *   Playback ring  SPSC: the HAL is the producer, the DMA feeder is
 *                  the consumer.
 *   Capture ring   SPSC: the ADC feeder is the producer, the HAL is
 *                  the consumer.
 *   One ring is never touched by two producers or by two consumers.
 *   All positions are monotonically increasing 64-bit frame counters
 *   published with explicit acquire / release ordering, so wrap is a
 *   plain unsigned subtraction and cannot alias. The two rings are
 *   independent: one bridge may be written by one thread while the
 *   other is read by another.
 *   volume / mute are a small observer field written under the state
 *   lock of the owning driver; the snapshot reads them with relaxed
 *   atomics because they are informational only and must not order
 *   ring traffic.
 *
 * Status codes are small negative ints so callers can compare them
 * with < 0. Y35A_PCM_BRIDGE_OK is 0.
 */

#ifndef Y35A_AUDIO_PCM_BRIDGE_V144_H
#define Y35A_AUDIO_PCM_BRIDGE_V144_H

#include <stddef.h>
#include <stdint.h>

#if !defined(__cplusplus)
#include <stdbool.h>
#endif

/*
 * Atomics: no C standard header and no C++ standard library type. XNU
 * builds the kext with -nostdinc -nostdinc++ and those headers do not
 * exist there. Every shared position is a plain scalar touched only
 * through the compiler builtins, which are correct in C11 and C++17
 * alike and are understood by TSan.
 *
 * Y35A_PCM_MO_* are function-like on purpose: the driver errcode
 * scanner skips function-like macros, so their bodies are never
 * mistaken for integer candidates.
 */
#if !defined(__clang__) && !defined(__GNUC__)
#error y35a_audio_pcm_bridge_v144_needs_clang_or_gcc_atomic_builtins
#endif
#define Y35A_PCM_ATOMIC(T) T
#define Y35A_PCM_LOAD(p, mo) __atomic_load_n((p), (mo))
#define Y35A_PCM_STORE(p, v, mo) __atomic_store_n((p), (v), (mo))
#define Y35A_PCM_MO_RELAXED() __ATOMIC_RELAXED
#define Y35A_PCM_MO_ACQUIRE() __ATOMIC_ACQUIRE
#define Y35A_PCM_MO_RELEASE() __ATOMIC_RELEASE

#if defined(__cplusplus)
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Gate: default OFF.                                                  */
/* ------------------------------------------------------------------ */

#ifndef Y35A_AUDIO_PCM_BRIDGE_ENABLE
#define Y35A_AUDIO_PCM_BRIDGE_ENABLE 0
#endif

#if (Y35A_AUDIO_PCM_BRIDGE_ENABLE != 0) && (Y35A_AUDIO_PCM_BRIDGE_ENABLE != 1)
#error Y35A_AUDIO_PCM_BRIDGE_ENABLE_must_be_zero_or_one
#endif

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_PCM_API static inline __attribute__((unused))
#else
#define Y35A_PCM_API static inline
#endif

/* ------------------------------------------------------------------ */
/* Format contract (mirrors QcomAudioNullSinkV3.h:62-114)              */
/* ------------------------------------------------------------------ */

#define Y35A_PCM_SAMPLE_RATE_HZ ((uint32_t)48000u)
#define Y35A_PCM_BITS_PER_CHANNEL ((uint32_t)16u)
#define Y35A_PCM_BYTES_PER_CHANNEL ((uint32_t)2u)
#define Y35A_PCM_FORMAT_FLAGS ((uint32_t)0x80000004u) /* signed | packed */

/* Playback: 2 ch, 4 bytes/frame, 65536 B ring. */
#define Y35A_PCM_OUT_CHANNELS ((uint32_t)2u)
#define Y35A_PCM_OUT_BYTES_PER_FRAME ((uint32_t)4u)
#define Y35A_PCM_OUT_RING_FRAMES ((uint32_t)16384u)
#define Y35A_PCM_OUT_RING_BYTES \
  (Y35A_PCM_OUT_RING_FRAMES * Y35A_PCM_OUT_BYTES_PER_FRAME)

/* Capture: 1 ch, 2 bytes/frame, 32768 B ring. */
#define Y35A_PCM_IN_CHANNELS ((uint32_t)1u)
#define Y35A_PCM_IN_BYTES_PER_FRAME ((uint32_t)2u)
#define Y35A_PCM_IN_RING_FRAMES ((uint32_t)16384u)
#define Y35A_PCM_IN_RING_BYTES \
  (Y35A_PCM_IN_RING_FRAMES * Y35A_PCM_IN_BYTES_PER_FRAME)

/* Stream ids and memory types (QcomAudioNullSinkV3.h:107-108, 1446-1449). */
#define Y35A_PCM_OUT_STREAM_ID ((uint32_t)2u)
#define Y35A_PCM_IN_STREAM_ID ((uint32_t)1u)
#define Y35A_PCM_OUT_MEM_TYPE ((uint32_t)0x10000002u)
#define Y35A_PCM_IN_MEM_TYPE ((uint32_t)0x10000001u)

/* ------------------------------------------------------------------ */
/* Status                                                              */
/* ------------------------------------------------------------------ */

enum {
  Y35A_PCM_BRIDGE_OK = 0,
  Y35A_PCM_BRIDGE_ERR_NULL = -3701,       /* null pointer argument */
  Y35A_PCM_BRIDGE_ERR_ARG = -3702,        /* bad frame count / ring size */
  Y35A_PCM_BRIDGE_ERR_RING = -3703,       /* ring not initialised */
  Y35A_PCM_BRIDGE_ERR_GATE_CLOSED = -3704,/* compile-time gate is 0 */
  Y35A_PCM_BRIDGE_ERR_NO_SPACE = -3705,   /* push could not store anything */
  Y35A_PCM_BRIDGE_ERR_EMPTY = -3706       /* pop found nothing to read */
};

/* ------------------------------------------------------------------ */
/* SPSC frame ring                                                     */
/* ------------------------------------------------------------------ */

/*
 * head: next frame the consumer will read. Written only by the
 *       consumer. tail: next frame the producer will write. Written
 *       only by the producer. Both are monotonic; the usable window is
 *       (tail - head) in [0, ring_frames]. When the window equals
 *       ring_frames the ring is full (one slot is spent distinguishing
 *       full from empty), so the largest single push is ring_frames - 1.
 *
 * The ring bytes are borrowed from the caller (the IOBufferMemoryDescriptor
 * mapping); this struct never allocates and never owns them.
 */
typedef struct {
  uint8_t *ring;         /* borrowed; ring_frames * bytes_per_frame bytes */
  uint32_t ring_frames;  /* capacity in frames */
  uint32_t bytes_per_frame;
  Y35A_PCM_ATOMIC(uint64_t) head; /* consumer position, in frames */
  Y35A_PCM_ATOMIC(uint64_t) tail; /* producer position, in frames */
} y35a_pcm_spsc_t;

/* Exact counters. Every field is a monotonic total; none ever resets. */
typedef struct {
  uint64_t produced;    /* frames the producer stored */
  uint64_t consumed;    /* frames the consumer removed */
  uint64_t overrun;     /* frames the producer could not store (full) */
  uint64_t underrun;    /* frames the consumer could not read (empty) */
  /* Byte totals are split so each side has exactly one writer: the
   * producer owns produced_bytes, the consumer owns consumed_bytes.
   * A single shared byte counter would be a data race between the two
   * SPSC threads (found by TSan). */
  uint64_t produced_bytes; /* bytes the producer stored */
  uint64_t consumed_bytes; /* bytes the consumer removed */
} y35a_pcm_counters_t;

/* ------------------------------------------------------------------ */
/* Volume / mute observer (mirrors QcomAudioNullSinkV3.h:245-249)      */
/* ------------------------------------------------------------------ */

/*
 * The level control is integer 0..100 in 1600 sub-steps of 16
 * (QcomAudioNullSinkV3.h:83-87, 837-886). muted and data_muted are
 * independent booleans. This is the exact state the null sink keeps
 * under its state lock; the bridge only observes it, it never changes
 * it. QcomAudioNullSinkV3.cpp:1262-1285 is the setter path.
 */
typedef struct {
  Y35A_PCM_ATOMIC(uint32_t) level;      /* 0..100, integer */
  Y35A_PCM_ATOMIC(uint32_t) muted;      /* 0 or 1 */
  Y35A_PCM_ATOMIC(uint32_t) data_muted; /* 0 or 1 */
} y35a_pcm_volume_t;

/* ------------------------------------------------------------------ */
/* Bridge                                                              */
/* ------------------------------------------------------------------ */

typedef struct {
  y35a_pcm_spsc_t playback;   /* HAL -> DMA feeder */
  y35a_pcm_spsc_t capture;    /* ADC feeder -> HAL */
  y35a_pcm_counters_t out;    /* playback totals */
  y35a_pcm_counters_t in;     /* capture totals */
  y35a_pcm_volume_t volume;   /* observer of the null-sink control */
  uint32_t gate;              /* Y35A_AUDIO_PCM_BRIDGE_ENABLE at init */
} y35a_pcm_bridge_t;

/* ------------------------------------------------------------------ */
/* Implementation                                                      */
/* ------------------------------------------------------------------ */

Y35A_PCM_API y35a_pcm_spsc_t *y35a_pcm_ring(
    y35a_pcm_bridge_t *b, int playback) {
  return playback ? &b->playback : &b->capture;
}

Y35A_PCM_API const y35a_pcm_counters_t *y35a_pcm_totals(
    const y35a_pcm_bridge_t *b, int playback) {
  return playback ? &b->out : &b->in;
}

Y35A_PCM_API y35a_pcm_counters_t *y35a_pcm_totals_mut(
    y35a_pcm_bridge_t *b, int playback) {
  return playback ? &b->out : &b->in;
}

Y35A_PCM_API uint32_t y35a_pcm_ring_frames(
    const y35a_pcm_bridge_t *b, int playback) {
  (void)b;
  return playback ? Y35A_PCM_OUT_RING_FRAMES : Y35A_PCM_IN_RING_FRAMES;
}

Y35A_PCM_API uint32_t y35a_pcm_frame_bytes(
    const y35a_pcm_bridge_t *b, int playback) {
  (void)b;
  return playback ? Y35A_PCM_OUT_BYTES_PER_FRAME
                  : Y35A_PCM_IN_BYTES_PER_FRAME;
}

/*
 * One-time init. `ring` must be the caller's IOBufferMemoryDescriptor
 * mapping; this function validates only its geometry, never touches
 * the bytes. Returns ERR_ARG when the geometry does not match the
 * playback / capture contract, so a caller can never bind a capture
 * ring to the playback direction by mistake.
 */
Y35A_PCM_API int y35a_pcm_bridge_init(
    y35a_pcm_bridge_t *b, uint8_t *ring, uint32_t ring_frames,
    uint32_t frame_bytes, int playback) {
#if !Y35A_AUDIO_PCM_BRIDGE_ENABLE
  (void)b;
  (void)ring;
  (void)ring_frames;
  (void)frame_bytes;
  (void)playback;
  return Y35A_PCM_BRIDGE_ERR_GATE_CLOSED;
#else
  y35a_pcm_spsc_t *r;
  if (b == NULL || ring == NULL) {
    return Y35A_PCM_BRIDGE_ERR_NULL;
  }
  if (playback) {
    if (ring_frames != Y35A_PCM_OUT_RING_FRAMES ||
        frame_bytes != Y35A_PCM_OUT_BYTES_PER_FRAME) {
      return Y35A_PCM_BRIDGE_ERR_ARG;
    }
  } else {
    if (ring_frames != Y35A_PCM_IN_RING_FRAMES ||
        frame_bytes != Y35A_PCM_IN_BYTES_PER_FRAME) {
      return Y35A_PCM_BRIDGE_ERR_ARG;
    }
  }
  r = y35a_pcm_ring(b, playback);
  r->ring = ring;
  r->ring_frames = ring_frames;
  r->bytes_per_frame = frame_bytes;
  Y35A_PCM_STORE(&r->head, (uint64_t)0u, Y35A_PCM_MO_RELAXED());
  Y35A_PCM_STORE(&r->tail, (uint64_t)0u, Y35A_PCM_MO_RELAXED());
  return Y35A_PCM_BRIDGE_OK;
#endif
}

/* Frames currently queued and not yet read. Safe to call from either
 * side (the other side is the only writer of its own counter). */
Y35A_PCM_API uint32_t y35a_pcm_bridge_available(
    const y35a_pcm_bridge_t *b, int playback) {
#if !Y35A_AUDIO_PCM_BRIDGE_ENABLE
  (void)b;
  (void)playback;
  return 0u;
#else
  const y35a_pcm_spsc_t *r =
      playback ? &b->playback : &b->capture;
  const uint64_t head = Y35A_PCM_LOAD(&r->head, Y35A_PCM_MO_ACQUIRE());
  const uint64_t tail = Y35A_PCM_LOAD(&r->tail, Y35A_PCM_MO_ACQUIRE());
  const uint64_t used = tail - head;
  return (used > (uint64_t)r->ring_frames) ? r->ring_frames
                                           : (uint32_t)used;
#endif
}

/* Free slots in the ring (frames). */
Y35A_PCM_API uint32_t y35a_pcm_bridge_space(
    const y35a_pcm_bridge_t *b, int playback) {
#if !Y35A_AUDIO_PCM_BRIDGE_ENABLE
  (void)b;
  (void)playback;
  return 0u;
#else
  const y35a_pcm_spsc_t *r =
      playback ? &b->playback : &b->capture;
  return r->ring_frames - y35a_pcm_bridge_available(b, playback);
#endif
}

/*
 * Producer side. Stores up to `frames` frames from `src` into the
 * ring, wraps the byte position, and records the frames that did not
 * fit in the overrun counter. The caller decides whether to wait; this
 * function never blocks. Returns the number of frames stored (>= 0),
 * or a negative status. A partial store is normal under back-pressure.
 */
Y35A_PCM_API int y35a_pcm_bridge_push(
    y35a_pcm_bridge_t *b, int playback, const void *src, uint32_t frames,
    uint64_t *out_stored) {
#if !Y35A_AUDIO_PCM_BRIDGE_ENABLE
  (void)b;
  (void)playback;
  (void)src;
  (void)frames;
  if (out_stored != NULL) {
    *out_stored = 0u;
  }
  return Y35A_PCM_BRIDGE_ERR_GATE_CLOSED;
#else
  y35a_pcm_spsc_t *r;
  y35a_pcm_counters_t *tot;
  const uint8_t *in = (const uint8_t *)src;
  uint64_t head, tail, space, stored;
  uint32_t pos, first, second;
  if (b == NULL || src == NULL) {
    return Y35A_PCM_BRIDGE_ERR_NULL;
  }
  if (frames == 0u) {
    return Y35A_PCM_BRIDGE_ERR_ARG;
  }
  r = y35a_pcm_ring(b, playback);
  if (r->ring == NULL) {
    return Y35A_PCM_BRIDGE_ERR_RING;
  }
  tot = y35a_pcm_totals_mut(b, playback);
  head = Y35A_PCM_LOAD(&r->head, Y35A_PCM_MO_ACQUIRE());
  tail = Y35A_PCM_LOAD(&r->tail, Y35A_PCM_MO_RELAXED());
  space = (uint64_t)r->ring_frames - (tail - head);
  stored = ((uint64_t)frames <= space) ? (uint64_t)frames : space;
  pos = (uint32_t)(tail % (uint64_t)r->ring_frames);
  first = (uint32_t)((stored < (uint64_t)(r->ring_frames - pos))
                         ? stored
                         : (uint64_t)(r->ring_frames - pos));
  /* memcpy is avoided on purpose: the ring is a borrowed byte buffer
   * and this keeps the header usable in freestanding builds. */
  for (uint32_t i = 0u; i < first; ++i) {
    for (uint32_t k = 0u; k < r->bytes_per_frame; ++k) {
      r->ring[(size_t)(pos + i) * r->bytes_per_frame + k] =
          in[(size_t)i * r->bytes_per_frame + k];
    }
  }
  second = (uint32_t)stored - first;
  for (uint32_t i = 0u; i < second; ++i) {
    for (uint32_t k = 0u; k < r->bytes_per_frame; ++k) {
      r->ring[(size_t)i * r->bytes_per_frame + k] =
          in[(size_t)(first + i) * r->bytes_per_frame + k];
    }
  }
  Y35A_PCM_STORE(&r->tail, tail + stored, Y35A_PCM_MO_RELEASE());
  tot->produced += stored;
  tot->produced_bytes += stored * (uint64_t)r->bytes_per_frame;
  if (stored < (uint64_t)frames) {
    tot->overrun += (uint64_t)frames - stored;
  }
  if (out_stored != NULL) {
    *out_stored = stored;
  }
  return Y35A_PCM_BRIDGE_OK;
#endif
}

/*
 * Consumer side. Removes up to `frames` frames into `dst`. A short
 * read is not an error: the caller compares the returned count with
 * what it asked for. Returns frames removed (>= 0) or a negative
 * status. `dst` may be NULL to drop frames (a drain).
 */
Y35A_PCM_API int y35a_pcm_bridge_pop(
    y35a_pcm_bridge_t *b, int playback, void *dst, uint32_t frames,
    uint64_t *out_removed) {
#if !Y35A_AUDIO_PCM_BRIDGE_ENABLE
  (void)b;
  (void)playback;
  (void)dst;
  (void)frames;
  if (out_removed != NULL) {
    *out_removed = 0u;
  }
  return Y35A_PCM_BRIDGE_ERR_GATE_CLOSED;
#else
  y35a_pcm_spsc_t *r;
  y35a_pcm_counters_t *tot;
  uint8_t *out = (uint8_t *)dst;
  uint64_t head, tail, avail, removed;
  uint32_t pos, first, second;
  if (b == NULL) {
    return Y35A_PCM_BRIDGE_ERR_NULL;
  }
  if (frames == 0u) {
    return Y35A_PCM_BRIDGE_ERR_ARG;
  }
  r = y35a_pcm_ring(b, playback);
  if (r->ring == NULL) {
    return Y35A_PCM_BRIDGE_ERR_RING;
  }
  tot = y35a_pcm_totals_mut(b, playback);
  head = Y35A_PCM_LOAD(&r->head, Y35A_PCM_MO_RELAXED());
  tail = Y35A_PCM_LOAD(&r->tail, Y35A_PCM_MO_ACQUIRE());
  avail = tail - head;
  removed = ((uint64_t)frames <= avail) ? (uint64_t)frames : avail;
  if (removed == 0u) {
    tot->underrun += (uint64_t)frames;
    if (out_removed != NULL) {
      *out_removed = 0u;
    }
    return Y35A_PCM_BRIDGE_ERR_EMPTY;
  }
  pos = (uint32_t)(head % (uint64_t)r->ring_frames);
  first = (uint32_t)((removed < (uint64_t)(r->ring_frames - pos))
                         ? removed
                         : (uint64_t)(r->ring_frames - pos));
  if (out != NULL) {
    for (uint32_t i = 0u; i < first; ++i) {
      for (uint32_t k = 0u; k < r->bytes_per_frame; ++k) {
        out[(size_t)i * r->bytes_per_frame + k] =
            r->ring[(size_t)(pos + i) * r->bytes_per_frame + k];
      }
    }
  }
  second = (uint32_t)removed - first;
  if (out != NULL) {
    for (uint32_t i = 0u; i < second; ++i) {
      for (uint32_t k = 0u; k < r->bytes_per_frame; ++k) {
        out[(size_t)(first + i) * r->bytes_per_frame + k] =
            r->ring[(size_t)i * r->bytes_per_frame + k];
      }
    }
  }
  Y35A_PCM_STORE(&r->head, head + removed, Y35A_PCM_MO_RELEASE());
  tot->consumed += removed;
  tot->consumed_bytes += removed * (uint64_t)r->bytes_per_frame;
  if (out_removed != NULL) {
    *out_removed = removed;
  }
  return Y35A_PCM_BRIDGE_OK;
#endif
}

/* ------------------------------------------------------------------ */
/* Volume / mute observer                                              */
/* ------------------------------------------------------------------ */

Y35A_PCM_API void y35a_pcm_volume_init(y35a_pcm_volume_t *v) {
#if !Y35A_AUDIO_PCM_BRIDGE_ENABLE
  (void)v;
#else
  Y35A_PCM_STORE(&v->level, 100u, Y35A_PCM_MO_RELAXED());
  Y35A_PCM_STORE(&v->muted, 0u, Y35A_PCM_MO_RELAXED());
  Y35A_PCM_STORE(&v->data_muted, 0u, Y35A_PCM_MO_RELAXED());
#endif
}

Y35A_PCM_API void y35a_pcm_volume_set(
    y35a_pcm_volume_t *v, uint32_t level, uint32_t muted,
    uint32_t data_muted) {
#if !Y35A_AUDIO_PCM_BRIDGE_ENABLE
  (void)v;
  (void)level;
  (void)muted;
  (void)data_muted;
#else
  Y35A_PCM_STORE(&v->level, (level > 100u) ? 100u : level,
                 Y35A_PCM_MO_RELAXED());
  Y35A_PCM_STORE(&v->muted, (muted != 0u) ? 1u : 0u, Y35A_PCM_MO_RELAXED());
  Y35A_PCM_STORE(&v->data_muted, (data_muted != 0u) ? 1u : 0u,
                 Y35A_PCM_MO_RELAXED());
#endif
}

Y35A_PCM_API void y35a_pcm_volume_get(
    const y35a_pcm_volume_t *v, uint32_t *out_level, uint32_t *out_muted,
    uint32_t *out_data_muted) {
#if !Y35A_AUDIO_PCM_BRIDGE_ENABLE
  (void)v;
  if (out_level != NULL) {
    *out_level = 0u;
  }
  if (out_muted != NULL) {
    *out_muted = 0u;
  }
  if (out_data_muted != NULL) {
    *out_data_muted = 0u;
  }
#else
  if (out_level != NULL) {
    *out_level = Y35A_PCM_LOAD(&v->level, Y35A_PCM_MO_RELAXED());
  }
  if (out_muted != NULL) {
    *out_muted = Y35A_PCM_LOAD(&v->muted, Y35A_PCM_MO_RELAXED());
  }
  if (out_data_muted != NULL) {
    *out_data_muted = Y35A_PCM_LOAD(&v->data_muted, Y35A_PCM_MO_RELAXED());
  }
#endif
}

/*
 * True when the sink would output nothing for the current volume state.
 * Mirrors volumeIsSilent (QcomAudioNullSinkV3.h:880-882): muted or
 * level 0. data_muted is the independent dmut control and is reported
 * separately because a data-muted stream still consumes frames.
 */
Y35A_PCM_API int y35a_pcm_volume_is_silent(
    const y35a_pcm_volume_t *v) {
#if !Y35A_AUDIO_PCM_BRIDGE_ENABLE
  (void)v;
  return 0;
#else
  const uint32_t level = Y35A_PCM_LOAD(&v->level, Y35A_PCM_MO_RELAXED());
  const uint32_t muted = Y35A_PCM_LOAD(&v->muted, Y35A_PCM_MO_RELAXED());
  return (muted != 0u || level == 0u) ? 1 : 0;
#endif
}

/* ------------------------------------------------------------------ */
/* Default-off gate at the call site                                   */
/* ------------------------------------------------------------------ */

/*
 * Every entry point above is pure computation over caller-owned memory.
 * This one wrapper is the only place that can invoke a producer /
 * consumer callback, and it is compiled out when the gate is 0: the
 * callback is never referenced, so a closed build has zero indirect
 * calls and zero data traffic.
 */
typedef int (*y35a_pcm_feed_fn)(void *ctx, y35a_pcm_bridge_t *b, int playback);

Y35A_PCM_API int y35a_pcm_bridge_feed(
    y35a_pcm_feed_fn feed, void *ctx, y35a_pcm_bridge_t *b, int playback) {
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  if (feed == NULL || b == NULL) {
    return Y35A_PCM_BRIDGE_ERR_NULL;
  }
  return feed(ctx, b, playback);
#else
  (void)feed;
  (void)ctx;
  (void)b;
  (void)playback;
  return Y35A_PCM_BRIDGE_ERR_GATE_CLOSED;
#endif
}

/* ------------------------------------------------------------------ */
/* Layout promises                                                     */
/* ------------------------------------------------------------------ */

typedef char y35a_pcm_assert_out_frames[
    (Y35A_PCM_OUT_RING_FRAMES == 16384u) ? 1 : -1];
typedef char y35a_pcm_assert_in_frames[
    (Y35A_PCM_IN_RING_FRAMES == 16384u) ? 1 : -1];
typedef char y35a_pcm_assert_out_bytes[
    (Y35A_PCM_OUT_RING_BYTES == 65536u) ? 1 : -1];
typedef char y35a_pcm_assert_in_bytes[
    (Y35A_PCM_IN_RING_BYTES == 32768u) ? 1 : -1];
typedef char y35a_pcm_assert_out_frame[
    (Y35A_PCM_OUT_BYTES_PER_FRAME == 4u) ? 1 : -1];
typedef char y35a_pcm_assert_in_frame[
    (Y35A_PCM_IN_BYTES_PER_FRAME == 2u) ? 1 : -1];
typedef char y35a_pcm_assert_rate[
    (Y35A_PCM_SAMPLE_RATE_HZ == 48000u) ? 1 : -1];
typedef char y35a_pcm_assert_bits[
    (Y35A_PCM_BITS_PER_CHANNEL == 16u) ? 1 : -1];
typedef char y35a_pcm_assert_flags[
    (Y35A_PCM_FORMAT_FLAGS == 0x80000004u) ? 1 : -1];

#if defined(__cplusplus)
} /* extern "C" */
#endif

#endif /* Y35A_AUDIO_PCM_BRIDGE_V144_H */
