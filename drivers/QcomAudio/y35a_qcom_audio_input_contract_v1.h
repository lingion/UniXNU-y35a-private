/*
 * y35a_qcom_audio_input_contract_v1.h
 *
 * Single source of truth for the QcomAudio input-stream descriptor
 * contract (the "input streams" array member of the device dictionary).
 *
 * What the 16G102 user-space evidence pins (see the v142 audio transport
 * RCA report section 3):
 *   - "stream ID"                CFNumber SInt32, device-defined, 1
 *   - "buffer mapping options"   CFNumber SInt32, 1
 *   - "starting channel"         CFNumber SInt32, must be non-zero;
 *                                the kernel writes 1 and refuses 0
 *                                (QcomAudioNullSinkV3.cpp:831-834)
 *   - "terminal type"            CFNumber SInt32 FourCC, 'imic' for an
 *                                internal microphone
 *   - "available formats"        CFArray of format range dictionaries
 *   - "current format"           CFDictionary, 8 keys
 *
 * What the evidence does NOT pin, and what this file therefore does not
 * claim:
 *   - whether the user-space HAL accepts the integer FourCC 'imic'
 *     (0x696d6963) for "terminal type"; the kernel side writes it, the
 *     user-space acceptance is UNVERIFIED;
 *   - whether the user-space HAL rejects "starting channel" = 0; the
 *     getter was not seen to test the value, so 0 is refused here on the
 *     kernel-side rule only;
 *   - any MBHC or MICBIAS bit, see y35a_pm8916_mic_codec_ro_v2.h.
 *
 * This header does not build a dictionary; it validates one. The caller
 * passes a flat key/value view so the same code serves the v3 pool, the
 * v137 bridge and the tests without depending on any of them.
 *
 * Freestanding: C11 and C++17, includes only <stddef.h> and <stdint.h>,
 * no libc call, no dynamic allocation, no floating point.
 */

#ifndef Y35A_QCOM_AUDIO_INPUT_CONTRACT_V1_H
#define Y35A_QCOM_AUDIO_INPUT_CONTRACT_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#define Y35A_QCOM_INPUT_API static inline __attribute__((unused))
#else
#define Y35A_QCOM_INPUT_API static inline
#endif

/* Contract values. */
#define Y35A_QCOM_INPUT_STREAM_ID ((uint32_t)1u)
#define Y35A_QCOM_INPUT_STARTING_CHANNEL ((uint32_t)1u)
#define Y35A_QCOM_INPUT_MAPPING_OPTIONS ((uint32_t)1u)
#define Y35A_QCOM_INPUT_TERMINAL_IMIC ((uint32_t)0x696d6963u) /* 'imic' */
#define Y35A_QCOM_INPUT_TERMINAL_EMIC ((uint32_t)0x656d6963u) /* 'emic' */
#define Y35A_QCOM_INPUT_STREAM_KEY_COUNT ((uint32_t)6u)

/* The six stream-dictionary keys, in the order the contract lists them. */
enum y35a_qcom_input_key {
  Y35A_QCOM_INPUT_KEY_STREAM_ID = 0,
  Y35A_QCOM_INPUT_KEY_MAPPING_OPTIONS = 1,
  Y35A_QCOM_INPUT_KEY_STARTING_CHANNEL = 2,
  Y35A_QCOM_INPUT_KEY_TERMINAL_TYPE = 3,
  Y35A_QCOM_INPUT_KEY_AVAILABLE_FORMATS = 4,
  Y35A_QCOM_INPUT_KEY_CURRENT_FORMAT = 5,
  Y35A_QCOM_INPUT_KEY_COUNT = 6
};

Y35A_QCOM_INPUT_API const char *y35a_qcom_input_key_name(
    enum y35a_qcom_input_key key) {
  switch (key) {
  case Y35A_QCOM_INPUT_KEY_STREAM_ID:
    return "stream ID";
  case Y35A_QCOM_INPUT_KEY_MAPPING_OPTIONS:
    return "buffer mapping options";
  case Y35A_QCOM_INPUT_KEY_STARTING_CHANNEL:
    return "starting channel";
  case Y35A_QCOM_INPUT_KEY_TERMINAL_TYPE:
    return "terminal type";
  case Y35A_QCOM_INPUT_KEY_AVAILABLE_FORMATS:
    return "available formats";
  case Y35A_QCOM_INPUT_KEY_CURRENT_FORMAT:
    return "current format";
  default:
    return "";
  }
}

/* Value kinds of the flat key/value view. */
typedef enum {
  Y35A_QCOM_VALUE_NONE = 0,
  Y35A_QCOM_VALUE_SINT32 = 1,
  Y35A_QCOM_VALUE_STRING = 2,
  Y35A_QCOM_VALUE_ARRAY = 3,
  Y35A_QCOM_VALUE_DICT = 4
} y35a_qcom_value_kind_t;

typedef struct {
  const char *key;
  y35a_qcom_value_kind_t kind;
  uint32_t sint32; /* valid when kind is SINT32 */
  uint32_t count;  /* array / dict item count, 0 otherwise */
  const char *text; /* string value when kind is STRING, may be NULL */
} y35a_qcom_kv_t;

typedef struct {
  const y35a_qcom_kv_t *items;
  uint32_t count;
} y35a_qcom_dict_view_t;

/* Why a descriptor was refused. Each code maps to one contract rule. */
typedef enum {
  Y35A_QCOM_INPUT_OK = 0,
  Y35A_QCOM_INPUT_ERR_NULL = 1,
  Y35A_QCOM_INPUT_ERR_MISSING_KEY = 2,
  Y35A_QCOM_INPUT_ERR_STREAM_ID = 3,
  Y35A_QCOM_INPUT_ERR_MAPPING_OPTIONS = 4,
  Y35A_QCOM_INPUT_ERR_STARTING_CHANNEL = 5,
  Y35A_QCOM_INPUT_ERR_TERMINAL_TYPE = 6,
  Y35A_QCOM_INPUT_ERR_AVAILABLE_FORMATS = 7,
  Y35A_QCOM_INPUT_ERR_CURRENT_FORMAT = 8,
  Y35A_QCOM_INPUT_ERR_DUPLICATE_KEY = 9
} y35a_qcom_input_status_t;

Y35A_QCOM_INPUT_API const char *y35a_qcom_input_status_reason(
    y35a_qcom_input_status_t s) {
  switch (s) {
  case Y35A_QCOM_INPUT_OK:
    return "ok";
  case Y35A_QCOM_INPUT_ERR_NULL:
    return "null";
  case Y35A_QCOM_INPUT_ERR_MISSING_KEY:
    return "missing-key";
  case Y35A_QCOM_INPUT_ERR_STREAM_ID:
    return "stream-id";
  case Y35A_QCOM_INPUT_ERR_MAPPING_OPTIONS:
    return "mapping-options";
  case Y35A_QCOM_INPUT_ERR_STARTING_CHANNEL:
    return "starting-channel";
  case Y35A_QCOM_INPUT_ERR_TERMINAL_TYPE:
    return "terminal-type";
  case Y35A_QCOM_INPUT_ERR_AVAILABLE_FORMATS:
    return "available-formats";
  case Y35A_QCOM_INPUT_ERR_CURRENT_FORMAT:
    return "current-format";
  case Y35A_QCOM_INPUT_ERR_DUPLICATE_KEY:
    return "duplicate-key";
  default:
    return "unknown";
  }
}

Y35A_QCOM_INPUT_API int y35a_qcom_text_eq(const char *a, const char *b) {
  uint32_t i = 0u;
  if (a == NULL || b == NULL) {
    return 0;
  }
  while (a[i] != '\0' && b[i] != '\0') {
    if (a[i] != b[i]) {
      return 0;
    }
    i++;
  }
  return a[i] == b[i] ? 1 : 0;
}

/* Finds one member by key. Returns NULL when the key is absent. A key
 * that appears more than once is a duplicate: the caller checks that
 * with y35a_qcom_input_count_key. */
Y35A_QCOM_INPUT_API const y35a_qcom_kv_t *y35a_qcom_input_find(
    const y35a_qcom_dict_view_t *dict, const char *key) {
  uint32_t i;
  if (dict == NULL || dict->items == NULL || key == NULL) {
    return NULL;
  }
  for (i = 0u; i < dict->count; ++i) {
    if (y35a_qcom_text_eq(dict->items[i].key, key) != 0) {
      return &dict->items[i];
    }
  }
  return NULL;
}

Y35A_QCOM_INPUT_API uint32_t y35a_qcom_input_count_key(
    const y35a_qcom_dict_view_t *dict, const char *key) {
  uint32_t i;
  uint32_t n = 0u;
  if (dict == NULL || dict->items == NULL || key == NULL) {
    return 0u;
  }
  for (i = 0u; i < dict->count; ++i) {
    if (y35a_qcom_text_eq(dict->items[i].key, key) != 0) {
      n++;
    }
  }
  return n;
}

/* Validates one input-stream descriptor against the contract.
 *
 * The expected stream id and terminal type are arguments, not constants,
 * so a caller can assert the device's own values while the contract's
 * default values remain the documented ones. */
Y35A_QCOM_INPUT_API y35a_qcom_input_status_t y35a_qcom_input_validate(
    const y35a_qcom_dict_view_t *dict, uint32_t expected_stream_id,
    uint32_t expected_terminal_type, uint32_t *out_stream_id,
    uint32_t *out_starting_channel, uint32_t *out_terminal_type) {
  const y35a_qcom_kv_t *k;
  uint32_t i;

  if (dict == NULL || dict->items == NULL) {
    return Y35A_QCOM_INPUT_ERR_NULL;
  }
  for (i = 0u; i < (uint32_t)Y35A_QCOM_INPUT_KEY_COUNT; ++i) {
    const char *name = y35a_qcom_input_key_name((enum y35a_qcom_input_key)i);
    if (y35a_qcom_input_count_key(dict, name) > 1u) {
      return Y35A_QCOM_INPUT_ERR_DUPLICATE_KEY;
    }
    if (y35a_qcom_input_find(dict, name) == NULL) {
      return Y35A_QCOM_INPUT_ERR_MISSING_KEY;
    }
  }

  k = y35a_qcom_input_find(dict, "stream ID");
  if (k->kind != Y35A_QCOM_VALUE_SINT32 || k->sint32 != expected_stream_id) {
    return Y35A_QCOM_INPUT_ERR_STREAM_ID;
  }
  if (out_stream_id != NULL) {
    *out_stream_id = k->sint32;
  }

  k = y35a_qcom_input_find(dict, "buffer mapping options");
  if (k->kind != Y35A_QCOM_VALUE_SINT32 ||
      k->sint32 != Y35A_QCOM_INPUT_MAPPING_OPTIONS) {
    return Y35A_QCOM_INPUT_ERR_MAPPING_OPTIONS;
  }

  k = y35a_qcom_input_find(dict, "starting channel");
  if (k->kind != Y35A_QCOM_VALUE_SINT32 || k->sint32 == 0u) {
    return Y35A_QCOM_INPUT_ERR_STARTING_CHANNEL;
  }
  if (out_starting_channel != NULL) {
    *out_starting_channel = k->sint32;
  }

  k = y35a_qcom_input_find(dict, "terminal type");
  if (k->kind != Y35A_QCOM_VALUE_SINT32 ||
      k->sint32 != expected_terminal_type) {
    return Y35A_QCOM_INPUT_ERR_TERMINAL_TYPE;
  }
  if (out_terminal_type != NULL) {
    *out_terminal_type = k->sint32;
  }

  k = y35a_qcom_input_find(dict, "available formats");
  if (k->kind != Y35A_QCOM_VALUE_ARRAY || k->count == 0u) {
    return Y35A_QCOM_INPUT_ERR_AVAILABLE_FORMATS;
  }

  k = y35a_qcom_input_find(dict, "current format");
  if (k->kind != Y35A_QCOM_VALUE_DICT || k->count == 0u) {
    return Y35A_QCOM_INPUT_ERR_CURRENT_FORMAT;
  }

  return Y35A_QCOM_INPUT_OK;
}

/* Convenience wrapper for the contract's own default values: stream id 1,
 * terminal type 'imic'. */
Y35A_QCOM_INPUT_API y35a_qcom_input_status_t
y35a_qcom_input_validate_default(const y35a_qcom_dict_view_t *dict,
                                 uint32_t *out_starting_channel) {
  return y35a_qcom_input_validate(dict, Y35A_QCOM_INPUT_STREAM_ID,
                                  Y35A_QCOM_INPUT_TERMINAL_IMIC, NULL,
                                  out_starting_channel, NULL);
}

/* The two values the evidence does NOT pin. Returned as text so a log can
 * print them instead of guessing. */
Y35A_QCOM_INPUT_API const char *y35a_qcom_input_imic_hal_acceptance(void) {
  return "UNVERIFIED";
}

Y35A_QCOM_INPUT_API const char *y35a_qcom_input_starting_channel_zero_hal_behavior(void) {
  return "UNVERIFIED";
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_QCOM_AUDIO_INPUT_CONTRACT_V1_H */
