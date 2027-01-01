/*
 * y35a_audio_spmi_ro_cb_v144.h
 *
 * Draft v144. Default-closed, READ-ONLY SPMI callback mount for the
 * QcomAudio null-sink path on PD1502 (vivo Y35A). Not compiled into the
 * driver; this draft only declares the gate, the whitelist and the read
 * entry point that a later change would wire to spmi_read.
 *
 * Gates (both must hold, otherwise no callback is ever reachable):
 *   1. Compile time: Y35A_AUDIO_SPMI_RO_ENABLE must be defined as 1.
 *      The default is 0.
 *   2. Run time: the caller passes boot_gate_open = 1 only when the
 *      boot-arg is present and non-zero.
 *
 * Whitelist: SID 1, addresses 0xf000..0xf1ff (CDC_D 0xf000/0x100 and
 * CDC_A 0xf100/0x100, the same pages as y35a_pm8916_mic_codec_ro_v2.h).
 * One byte per request. The only accepted op is READ.
 *
 * Return codes: 0 on success, -4700..-4707 on refusal or failure.
 * -4708 and -4709 are reserved for this draft family and unused here.
 *
 * Freestanding: C11 and C++17, includes only <stddef.h> and <stdint.h>,
 * no dynamic allocation, no MMIO address, no write function.
 */

#ifndef Y35A_AUDIO_SPMI_RO_CB_V144_H
#define Y35A_AUDIO_SPMI_RO_CB_V144_H

#include <stddef.h>
#include <stdint.h>

#ifndef Y35A_AUDIO_SPMI_RO_ENABLE
#define Y35A_AUDIO_SPMI_RO_ENABLE 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_AUDIO_SPMI_RO_API static inline __attribute__((unused))
#else
#define Y35A_AUDIO_SPMI_RO_API static inline
#endif

#define Y35A_AUDIO_SPMI_RO_ERR_GATE_CLOSED (-4700)
#define Y35A_AUDIO_SPMI_RO_ERR_NULL_ARG (-4701)
#define Y35A_AUDIO_SPMI_RO_ERR_NO_CALLBACK (-4702)
#define Y35A_AUDIO_SPMI_RO_ERR_SID_REJECTED (-4703)
#define Y35A_AUDIO_SPMI_RO_ERR_ADDR_REJECTED (-4704)
#define Y35A_AUDIO_SPMI_RO_ERR_OP_REJECTED (-4705)
#define Y35A_AUDIO_SPMI_RO_ERR_LENGTH_REJECTED (-4706)
#define Y35A_AUDIO_SPMI_RO_ERR_CALLBACK_IO (-4707)

#define Y35A_AUDIO_SPMI_RO_OP_READ ((uint8_t)1u)
#define Y35A_AUDIO_SPMI_RO_SID ((uint8_t)1u)
#define Y35A_AUDIO_SPMI_RO_ADDR_LO ((uint16_t)0xf000u)
#define Y35A_AUDIO_SPMI_RO_ADDR_HI ((uint16_t)0xf1ffu)

typedef int (*y35a_audio_spmi_read_fn)(void *ctx, uint8_t sid, uint16_t addr,
                                       uint8_t *out_byte);

typedef struct {
  y35a_audio_spmi_read_fn read;
  void *ctx;
} y35a_audio_spmi_ro_cb_t;

Y35A_AUDIO_SPMI_RO_API void y35a_audio_spmi_ro_cb_clear(
    y35a_audio_spmi_ro_cb_t *cb) {
  if (cb != NULL) {
    cb->read = NULL;
    cb->ctx = NULL;
  }
}

Y35A_AUDIO_SPMI_RO_API int y35a_audio_spmi_ro_mount(
    y35a_audio_spmi_ro_cb_t *out, int boot_gate_open,
    y35a_audio_spmi_read_fn read_fn, void *ctx) {
  if (out == NULL) {
    return Y35A_AUDIO_SPMI_RO_ERR_NULL_ARG;
  }
  y35a_audio_spmi_ro_cb_clear(out);
  if (Y35A_AUDIO_SPMI_RO_ENABLE != 1) {
    return Y35A_AUDIO_SPMI_RO_ERR_GATE_CLOSED;
  }
  if (boot_gate_open == 0) {
    return Y35A_AUDIO_SPMI_RO_ERR_GATE_CLOSED;
  }
  if (read_fn == NULL) {
    return Y35A_AUDIO_SPMI_RO_ERR_NULL_ARG;
  }
  out->read = read_fn;
  out->ctx = ctx;
  return 0;
}

Y35A_AUDIO_SPMI_RO_API int y35a_audio_spmi_ro_addr_allowed(uint8_t sid,
                                                           uint16_t addr) {
  if (sid != Y35A_AUDIO_SPMI_RO_SID) {
    return 0;
  }
  return (addr >= Y35A_AUDIO_SPMI_RO_ADDR_LO &&
          addr <= Y35A_AUDIO_SPMI_RO_ADDR_HI)
             ? 1
             : 0;
}

Y35A_AUDIO_SPMI_RO_API int y35a_audio_spmi_ro_read(
    const y35a_audio_spmi_ro_cb_t *cb, uint8_t op, uint8_t sid, uint16_t addr,
    uint16_t len, uint8_t *out_byte) {
  int rc;

  if (out_byte == NULL || cb == NULL) {
    return Y35A_AUDIO_SPMI_RO_ERR_NULL_ARG;
  }
  *out_byte = 0u;
  if (Y35A_AUDIO_SPMI_RO_ENABLE != 1) {
    return Y35A_AUDIO_SPMI_RO_ERR_GATE_CLOSED;
  }
  if (cb->read == NULL) {
    return Y35A_AUDIO_SPMI_RO_ERR_NO_CALLBACK;
  }
  if (op != Y35A_AUDIO_SPMI_RO_OP_READ) {
    return Y35A_AUDIO_SPMI_RO_ERR_OP_REJECTED;
  }
  if (len != 1u) {
    return Y35A_AUDIO_SPMI_RO_ERR_LENGTH_REJECTED;
  }
  if (sid != Y35A_AUDIO_SPMI_RO_SID) {
    return Y35A_AUDIO_SPMI_RO_ERR_SID_REJECTED;
  }
  if (y35a_audio_spmi_ro_addr_allowed(sid, addr) == 0) {
    return Y35A_AUDIO_SPMI_RO_ERR_ADDR_REJECTED;
  }
  rc = cb->read(cb->ctx, sid, addr, out_byte);
  if (rc != 0) {
    *out_byte = 0u;
    return Y35A_AUDIO_SPMI_RO_ERR_CALLBACK_IO;
  }
  return 0;
}

Y35A_AUDIO_SPMI_RO_API int y35a_audio_spmi_ro_write_permitted(void) {
  return 0;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_AUDIO_SPMI_RO_CB_V144_H */
