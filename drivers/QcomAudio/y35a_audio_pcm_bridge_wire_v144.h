/*
 * y35a_audio_pcm_bridge_wire_v144.h
 *
 * Y35A v144 PCM bridge wire: the sink-side glue between
 * qcom_audio_nullsink (QcomAudioNullSinkV3.h) and the SPSC frame rings of
 * y35a_audio_pcm_bridge_v144.h. Default OFF.
 *
 * Gate
 *   This header is only compiled into the sink when
 *   Y35A_AUDIO_PCM_BRIDGE_ENABLE is 1. At 0 QcomAudioNullSinkV3.h does
 *   not include it at all, so the closed build never sees the atomics
 *   header, never
 *   pays a byte or a branch for it, and behaves exactly like the baseline.
 *
 * Directions (48000 Hz, 16 bit signed packed: playback 2 ch = 4 B/frame,
 * capture 1 ch = 2 B/frame; ring capacity 16384 frames each)
 *   Playback  the sink is the producer of the playback SPSC ring: every
 *             frame sinkAdvance is about to clear is pushed into the
 *             ring first, so the future DMA feeder reads the real PCM.
 *             A full ring is counted as overrun by y35a_pcm_bridge_push;
 *             the sink is never blocked.
 *   Capture   the sink is the consumer of the capture SPSC ring: each
 *             active advance pops captured frames into the input ring.
 *             A shortfall is written as honest zeros (never fabricated
 *             samples) and counted as underrun.
 *
 * This header touches no hardware: no MMIO, no register address, no GPIO
 * of any kind, no dynamic allocation, no libc call. It only moves bytes
 * between caller-owned buffers.
 */

#ifndef Y35A_AUDIO_PCM_BRIDGE_WIRE_V144_H
#define Y35A_AUDIO_PCM_BRIDGE_WIRE_V144_H

#include "y35a_audio_pcm_bridge_v144.h"

/*
 * Playback: publish `frames` frames starting at frame `pos` of the sink
 * ring (ring_frames frames of b->playback.bytes_per_frame bytes) into the
 * playback SPSC ring. `pos` wraps at ring_frames, so the source is pushed
 * in at most two contiguous runs. Returns the frames stored.
 */
Y35A_PCM_API uint32_t y35a_pcm_wire_playback(
    y35a_pcm_bridge_t *b, const uint8_t *ring, uint32_t ring_frames,
    uint32_t pos, uint32_t frames) {
  uint32_t first;
  uint32_t bpf;
  uint64_t stored = 0u;
  uint32_t total = 0u;
  if (b == NULL || ring == NULL || frames == 0u || ring_frames == 0u ||
      pos >= ring_frames) {
    return 0u;
  }
  bpf = b->playback.bytes_per_frame;
  first = ring_frames - pos;
  if (first > frames) {
    first = frames;
  }
  (void)y35a_pcm_bridge_push(b, 1, ring + (size_t)pos * bpf, first, &stored);
  total += (uint32_t)stored;
  if (frames > first) {
    (void)y35a_pcm_bridge_push(b, 1, ring, frames - first, &stored);
    total += (uint32_t)stored;
  }
  return total;
}

/*
 * Capture, one contiguous run: pop up to `want` frames from the capture
 * SPSC ring into dst[pos .. pos+want). Frames the ring did not supply are
 * zeroed, and the shortfall is counted as underrun through one empty pop
 * (y35a_pcm_bridge_pop counts the requested frames when nothing is
 * available). Returns the frames of real captured data.
 */
Y35A_PCM_API uint32_t y35a_pcm_wire_capture_run(
    y35a_pcm_bridge_t *b, uint8_t *dst, uint32_t pos, uint32_t want) {
  uint32_t bpf = b->capture.bytes_per_frame;
  uint64_t removed = 0u;
  uint32_t got = 0u;
  int rc;
  rc = y35a_pcm_bridge_pop(b, 0, dst + (size_t)pos * bpf, want, &removed);
  if (rc == Y35A_PCM_BRIDGE_OK) {
    got = (uint32_t)removed;
  }
  if (got < want) {
    for (uint32_t i = got; i < want; ++i) {
      for (uint32_t k = 0u; k < bpf; ++k) {
        dst[(size_t)(pos + i) * bpf + k] = 0u;
      }
    }
    /* An empty pop already counted `want` frames of underrun; a partial
     * pop counted none, so the shortfall is counted with one drain pop
     * on the empty ring (it stores nothing). */
    if (rc == Y35A_PCM_BRIDGE_OK) {
      (void)y35a_pcm_bridge_pop(b, 0, NULL, want - got, &removed);
    }
  }
  return got;
}

/*
 * Capture: fill `frames` frames starting at frame `pos` of the input ring
 * (ring_frames frames of b->capture.bytes_per_frame bytes) with captured
 * frames, wrapping at ring_frames. Returns the frames of real captured
 * data; the rest of the range holds zeros and is counted in in.underrun.
 */
Y35A_PCM_API uint32_t y35a_pcm_wire_capture(
    y35a_pcm_bridge_t *b, uint8_t *dst, uint32_t ring_frames, uint32_t pos,
    uint32_t frames) {
  uint32_t first;
  uint32_t total = 0u;
  if (b == NULL || dst == NULL || frames == 0u || ring_frames == 0u ||
      pos >= ring_frames) {
    return 0u;
  }
  first = ring_frames - pos;
  if (first > frames) {
    first = frames;
  }
  total += y35a_pcm_wire_capture_run(b, dst, pos, first);
  if (frames > first) {
    total += y35a_pcm_wire_capture_run(b, dst, 0u, frames - first);
  }
  return total;
}

/*
 * One active sink advance with the bridge wired in. Called from
 * sinkAdvance before the playback frames are cleared. `pos` is the sink
 * read position (0 .. ring_frames-1) and is used for both directions,
 * because the HAL reads the input ring at the same frame index.
 */
Y35A_PCM_API void y35a_pcm_wire_advance(
    y35a_pcm_bridge_t *b, const uint8_t *out_ring, uint32_t out_ring_frames,
    uint32_t out_pos, uint32_t frames, uint8_t *in_ring,
    uint32_t in_ring_frames, uint32_t in_pos, uint32_t capture_active) {
  if (b == NULL || frames == 0u) {
    return;
  }
  if (out_ring != NULL) {
    (void)y35a_pcm_wire_playback(b, out_ring, out_ring_frames, out_pos, frames);
  }
  if (in_ring != NULL && capture_active != 0u) {
    (void)y35a_pcm_wire_capture(b, in_ring, in_ring_frames, in_pos, frames);
  }
}

/*
 * Volume / mute observer: mirror the null sink's Volume state into the
 * bridge's read-only snapshot. The bridge never changes the sink state.
 */
Y35A_PCM_API void y35a_pcm_wire_volume_sync(
    y35a_pcm_bridge_t *b, uint32_t level, uint32_t muted,
    uint32_t data_muted) {
  if (b == NULL) {
    return;
  }
  y35a_pcm_volume_set(&b->volume, level, muted, data_muted);
}

#endif /* Y35A_AUDIO_PCM_BRIDGE_WIRE_V144_H */
