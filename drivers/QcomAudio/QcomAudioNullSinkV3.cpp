// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// QcomAudioNullSinkV3.cpp -- adapter glue: device lifecycle, selector
// dispatch, status page publishing, CFString-keyed dictionary
// construction and validation, startup log. No IOKit type, no MMIO, no
// dynamic allocation, no libc call.

#include "QcomAudioNullSinkV3.h"

namespace qcom_audio_nullsink {

namespace {

/* ------------------------------------------------------------------ */
/* Tiny string helpers (no libc)                                      */
/* ------------------------------------------------------------------ */

uint32_t strLen(const char *s) {
  uint32_t n = 0u;
  if (s == nullptr) {
    return 0u;
  }
  while (s[n] != '\0') {
    n++;
  }
  return n;
}

int strEq(const char *a, const char *b) {
  if (a == nullptr || b == nullptr) {
    return 0;
  }
  uint32_t i = 0u;
  while (a[i] != '\0' && b[i] != '\0') {
    if (a[i] != b[i]) {
      return 0;
    }
    i++;
  }
  return a[i] == b[i];
}

int isFourccChar(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
         (c >= '0' && c <= '9');
}

/* ------------------------------------------------------------------ */
/* Dictionary pool builder                                            */
/* ------------------------------------------------------------------ */

void bInit(Builder *b, DescPool *pool) {
  b->pool = pool;
  b->count = 0u;
  b->failed = 0;
}

uint16_t bAdd(Builder *b) {
  if (b->failed != 0 || b->pool == nullptr || b->count >= kDescPoolItems) {
    b->failed = 1;
    return 0u;
  }
  const uint16_t idx = static_cast<uint16_t>(b->count);
  Kv *k = &b->pool->items[idx];
  k->key = nullptr;
  k->text = nullptr;
  k->text_len = 0u;
  k->kind = kValueNone;
  k->num_lo = 0u;
  k->num_hi = 0u;
  k->count = 0u;
  for (uint32_t i = 0u; i < kDeviceDictItems; ++i) {
    k->items[i] = 0u;
  }
  b->count++;
  return idx;
}

/* Node setters; each fills the node it returns. */
uint16_t bSint32(Builder *b, const char *key, uint32_t value) {
  const uint16_t idx = bAdd(b);
  if (b->failed == 0) {
    Kv *k = &b->pool->items[idx];
    k->key = key;
    k->kind = kValueSint32;
    k->num_lo = value;
  }
  return idx;
}

uint16_t bUint64(Builder *b, const char *key, uint64_t value) {
  const uint16_t idx = bAdd(b);
  if (b->failed == 0) {
    Kv *k = &b->pool->items[idx];
    k->key = key;
    k->kind = kValueUint64;
    k->num_lo = static_cast<uint32_t>(value);
    k->num_hi = static_cast<uint32_t>(value >> 32);
  }
  return idx;
}

uint16_t bBool(Builder *b, const char *key, uint32_t value) {
  const uint16_t idx = bAdd(b);
  if (b->failed == 0) {
    Kv *k = &b->pool->items[idx];
    k->key = key;
    k->kind = kValueBool;
    k->num_lo = (value != 0u) ? 1u : 0u;
  }
  return idx;
}

uint16_t bString(Builder *b, const char *key, const char *text) {
  const uint16_t idx = bAdd(b);
  if (b->failed == 0) {
    Kv *k = &b->pool->items[idx];
    k->key = key;
    k->kind = kValueString;
    k->text = text;
    k->text_len = static_cast<uint16_t>(strLen(text));
  }
  return idx;
}

uint16_t bArray(Builder *b, const char *key, const uint16_t *members,
                uint32_t count) {
  const uint16_t idx = bAdd(b);
  if (b->failed == 0) {
    Kv *k = &b->pool->items[idx];
    k->key = key;
    k->kind = kValueArray;
    k->count = count;
    for (uint32_t i = 0u; i < count; ++i) {
      k->items[i] = members[i];
    }
  }
  return idx;
}

uint16_t bDict(Builder *b, const char *key, const uint16_t *members,
               uint32_t count) {
  const uint16_t idx = bAdd(b);
  if (b->failed == 0) {
    Kv *k = &b->pool->items[idx];
    k->key = key;
    k->kind = kValueDict;
    k->count = count;
    for (uint32_t i = 0u; i < count; ++i) {
      k->items[i] = members[i];
    }
  }
  return idx;
}

/* ------------------------------------------------------------------ */
/* Control definitions (static, FourCC class / base class)            */
/* ------------------------------------------------------------------ */

/* Level control: class levl, base class vlme, range map 0..100. */
const ControlDef kLevelControl = {QCOM_AUDIO_NULLSINK_LEVEL_ID,
                                  "levl",
                                  "vlme",
                                  "outp",
                                  0u,
                                  kFourccLevl,
                                  kFourccVlme,
                                  kFourccOutp,
                                  {0u, 0u, 0u, 0u, 0u, 0u},
                                  0u};

/* Mute control: class from Config::mute_class ("mute" per the 16G102
 * report, "togl" as the alternative), base class togl. */
ControlDef muteControlDef(const Config *cfg) {
  ControlDef def = {cfg->mute_id,  cfg->mute_class, "togl",
                    "outp",        0u,
                    kFourccMute,    kFourccTogl,      kFourccOutp,
                    {0u, 0u, 0u, 0u, 0u, 0u}, 0u};
  if (cfg->mute_class != nullptr && cfg->mute_class[0] == 't') {
    def.class_fourcc = kFourccTogl;
  }
  return def;
}

/* Data mute control: class dmut, base class togl. */
ControlDef dataMuteControlDef(const Config *cfg) {
  ControlDef def = {cfg->data_mute_id, "dmut", "togl",
                    "outp",            0u,
                    kFourccDmut,       kFourccTogl, kFourccOutp,
                    {0u, 0u, 0u, 0u, 0u, 0u}, 0u};
  return def;
}

/* Selector control: class slct, base class slct, scope glob. */
const ControlDef kSelectorControl = {316u,
                                     "slct",
                                     "slct",
                                     "glob",
                                     0u,
                                     kFourccSlct,
                                     kFourccSlct,
                                     kFourccGlob,
                                     {0u, 0u, 0u, 0u, 0u, 0u},
                                     0u};

/* Built-in exchange block (memoryType 0x20000000 + block ID) and
 * control block (memoryType 0x30000000 | block ID). */
const uint32_t kExchangeBlockId = 5u;
const uint32_t kControlBlockId = 7u;

/* Writes the level control dictionary (16G102: integer FourCC keys,
 * SInt32 value/minimum value/maximum value and range map wrapped in a
 * CFArray of CFDictionary). */
void writeLevel(Builder *b, const char *key, uint32_t control_id,
                uint16_t *root) {
  const uint16_t rm[4] = {bSint32(b, "start int value", kVolumeMin),
                          bUint64(b, "start db value",
                                  static_cast<uint64_t>(kDbFloorQ32)),
                          bSint32(b, "integer steps", kVolumeMax),
                          bUint64(b, "db per step",
                                  static_cast<uint64_t>(kDbPerStepQ32))};
  const uint16_t rm_entry = bDict(b, nullptr, rm, 4u);
  const uint16_t rm_arr[1] = {rm_entry};
  const uint16_t m[9] = {bSint32(b, "control ID", control_id),
                         bSint32(b, "class", kFourccLevl),
                         bSint32(b, "base class", kFourccVlme),
                         bSint32(b, "scope", kFourccOutp),
                         bSint32(b, "element", kControlElementMain),
                         bArray(b, "range map", rm_arr, 1u),
                         bSint32(b, "value", kVolumeMax),
                         bSint32(b, "minimum value", kVolumeMin),
                         bSint32(b, "maximum value", kVolumeMax)};
  *root = bDict(b, key, m, 9u);
}

/* Writes a mute / data-mute control dictionary (5 keys, integer FourCCs). */
void writeMute(Builder *b, const char *key, uint32_t control_id,
               uint32_t class_fourcc, uint16_t *root) {
  const uint16_t m[5] = {bSint32(b, "control ID", control_id),
                         bSint32(b, "class", class_fourcc),
                         bSint32(b, "base class", kFourccTogl),
                         bSint32(b, "scope", kFourccOutp),
                         bSint32(b, "element", kControlElementMain)};
  *root = bDict(b, key, m, 5u);
}

/* Writes the selector control dictionary with two selectors. */
void writeSelector(Builder *b, const char *key, uint32_t control_id,
                   uint16_t *root) {
  const uint16_t e0[3] = {bSint32(b, "value", kFourccDsrC),
                          bString(b, "name", "Data Source"),
                          bSint32(b, "kind", 0u)};
  const uint16_t d0 = bDict(b, nullptr, e0, 3u);
  const uint16_t e1[3] = {bSint32(b, "value", kFourccSpkr),
                          bString(b, "name", "Speaker"),
                          bSint32(b, "kind", 0u)};
  const uint16_t d1 = bDict(b, nullptr, e1, 3u);
  const uint16_t sels[2] = {d0, d1};
  const uint16_t arr = bArray(b, "selectors", sels, 2u);
  const uint16_t m[6] = {bSint32(b, "control ID", control_id),
                         bSint32(b, "class", kFourccSlct),
                         bSint32(b, "base class", kFourccSlct),
                         bSint32(b, "scope", kFourccGlob),
                         bSint32(b, "element", kControlElementMain), arr};
  *root = bDict(b, key, m, 6u);
}

/* Writes one 8-key current format dictionary (format ID is SInt32 FourCC). */
uint16_t writeFormat(Builder *b, const char *key, const Format *fmt) {
  const uint64_t rate = sampleRateQ32(fmt->sample_rate_hz);
  const uint16_t m[8] = {bUint64(b, "sample rate", rate),
                         bSint32(b, "format ID", kFourccLpcm),
                         bSint32(b, "format flags", fmt->format_flags),
                         bSint32(b, "bytes per packet", fmt->bytes_per_frame),
                         bSint32(b, "frames per packet", kFramesPerPacket),
                         bSint32(b, "bytes per frame", fmt->bytes_per_frame),
                         bSint32(b, "channels per frame", fmt->channels),
                         bSint32(b, "bits per channel",
                                 fmt->bits_per_channel)};
  return bDict(b, key, m, 8u);
}

/* Writes one 9-key available format range dictionary (ReadStreamFormatRangeDict). */
uint16_t writeFormatRange(Builder *b, const char *key, const Format *fmt) {
  const uint64_t rate = sampleRateQ32(fmt->sample_rate_hz);
  const uint16_t m[9] = {bUint64(b, "min sample rate", rate),
                         bUint64(b, "max sample rate", rate),
                         bSint32(b, "format ID", kFourccLpcm),
                         bSint32(b, "format flags", fmt->format_flags),
                         bSint32(b, "bytes per packet", fmt->bytes_per_frame),
                         bSint32(b, "frames per packet", kFramesPerPacket),
                         bSint32(b, "bytes per frame", fmt->bytes_per_frame),
                         bSint32(b, "channels per frame", fmt->channels),
                         bSint32(b, "bits per channel",
                                 fmt->bits_per_channel)};
  return bDict(b, key, m, 9u);
}

/* Writes a stream dictionary: 4 stream keys + 9-key available formats array
 * + 8-key current format. */
void writeStream(Builder *b, const char *key, uint32_t stream_id,
                 uint32_t mapping_options, uint32_t terminal_type,
                 const Format *fmt, uint16_t *root) {
  const uint16_t avail_fmt = writeFormatRange(b, nullptr, fmt);
  const uint16_t avail_arr[1] = {avail_fmt};
  const uint16_t arr = bArray(b, "available formats", avail_arr, 1u);
  const uint16_t cur = writeFormat(b, "current format", fmt);
  const uint16_t m[6] = {bSint32(b, "stream ID", stream_id),
                         bSint32(b, "buffer mapping options",
                                 mapping_options),
                         /* 16G102 HAL 0x1842e8214 reads 'starting channel'
                          * via 0x184258ea4; a missing key yields 0
                          * (0x1842e83a4). Any nonzero value satisfies it. */
                         bSint32(b, "starting channel", 1u),
                         bSint32(b, "terminal type", terminal_type), arr, cur};
  *root = bDict(b, key, m, 6u);
}

} /* namespace */

/* ------------------------------------------------------------------ */
/* FourCC helpers                                                     */
/* ------------------------------------------------------------------ */

Status fourccFromString(const char *text, uint32_t flags, FourccResult *out) {
  if (text == nullptr || out == nullptr) {
    return kErrNull;
  }
  out->value = 0u;
  out->length = 0u;
  out->valid = 0u;
  out->chars = 0u;
  uint32_t n = 0u;
  while (text[n] != '\0' && n < 255u) {
    n++;
  }
  out->length = static_cast<uint8_t>(n);
  if ((flags & kFourccRejectEmpty) != 0u && n == 0u) {
    return kErrValue;
  }
  uint32_t value = 0u;
  uint32_t collected = 0u;
  for (uint32_t i = 0u; i < n; ++i) {
    const char c = text[i];
    if (isFourccChar(c)) {
      value = (value << 8) | static_cast<uint32_t>(static_cast<uint8_t>(c));
      collected++;
    } else if ((flags & kFourccStrictCase) != 0u) {
      return kErrValue;
    }
  }
  out->value = value;
  out->chars = static_cast<uint8_t>(collected);
  out->valid = (collected == 4u) ? 1u : 0u;
  return (collected == 4u) ? kOk : kErrValue;
}

Status controlClassFourcc(const char *text, uint32_t *out) {
  if (text == nullptr || out == nullptr) {
    return kErrNull;
  }
  FourccResult r;
  if (fourccFromString(text, kFourccStrictCase | kFourccRejectEmpty, &r) !=
          kOk ||
      r.valid == 0u) {
    return kErrValue;
  }
  *out = r.value;
  return kOk;
}

/* ------------------------------------------------------------------ */
/* Dictionary accessors                                               */
/* ------------------------------------------------------------------ */

/* Resolve the i-th member of a view. Node-backed views follow the node's
 * items[] pool-absolute indices against `base`; plain views use the
 * contiguous run at `items`. */
static const Kv *memberAt(const Dict *dict, uint32_t i) {
  if (dict->node != nullptr) {
    const Kv *pool = (dict->base != nullptr) ? dict->base : dict->items;
    return &pool[dict->node->items[i]];
  }
  return &dict->items[i];
}

const Kv *dictFind(const Dict *dict, const char *key) {
  if (dict == nullptr || key == nullptr) {
    return nullptr;
  }
  if (dict->node == nullptr && dict->items == nullptr) {
    return nullptr;
  }
  for (uint32_t i = 0u; i < dict->count; ++i) {
    const Kv *m = memberAt(dict, i);
    if (strEq(m->key, key)) {
      return m;
    }
  }
  return nullptr;
}

Status dictString(const Dict *dict, const char *key, const char **text,
                  uint32_t *len) {
  const Kv *k = dictFind(dict, key);
  if (k == nullptr) {
    return kErrNull;
  }
  if (k->kind != kValueString || k->text == nullptr) {
    return kErrValue;
  }
  if (text != nullptr) {
    *text = k->text;
  }
  if (len != nullptr) {
    *len = k->text_len;
  }
  return kOk;
}

Status dictSint32(const Dict *dict, const char *key, uint32_t *out) {
  const Kv *k = dictFind(dict, key);
  if (k == nullptr) {
    return kErrNull;
  }
  if (k->kind != kValueSint32) {
    return kErrValue;
  }
  if (out != nullptr) {
    *out = k->num_lo;
  }
  return kOk;
}

Status dictUint64(const Dict *dict, const char *key, uint64_t *out) {
  const Kv *k = dictFind(dict, key);
  if (k == nullptr) {
    return kErrNull;
  }
  if (k->kind != kValueUint64) {
    return kErrValue;
  }
  if (out != nullptr) {
    *out = (static_cast<uint64_t>(k->num_hi) << 32) | k->num_lo;
  }
  return kOk;
}

Status dictBool(const Dict *dict, const char *key, uint32_t *out) {
  const Kv *k = dictFind(dict, key);
  if (k == nullptr) {
    return kErrNull;
  }
  if (k->kind != kValueBool) {
    return kErrValue;
  }
  if (out != nullptr) {
    *out = k->num_lo;
  }
  return kOk;
}

Status dictArray(const Dict *dict, const char *key, Dict *out) {
  const Kv *k = dictFind(dict, key);
  if (k == nullptr) {
    return kErrNull;
  }
  if (k->kind != kValueArray) {
    return kErrValue;
  }
  if (out != nullptr) {
    out->base = (dict->base != nullptr) ? dict->base : dict->items;
    out->items = dict->items;
    out->count = k->count;
  }
  return kOk;
}

Status dictDict(const Dict *dict, const char *key, Dict *out) {
  const Kv *k = dictFind(dict, key);
  if (k == nullptr) {
    return kErrNull;
  }
  if (k->kind != kValueDict) {
    return kErrValue;
  }
  if (out != nullptr) {
    out->base = (dict->base != nullptr) ? dict->base : dict->items;
    out->items = dict->items;
    out->count = k->count;
  }
  return kOk;
}

/* Child view of an Array node: node-backed, members resolved through the
 * array node's items[] pool-absolute indices. */
Status dictArrayItems(const Dict *dict, const char *key, Dict *out) {
  const Kv *k = dictFind(dict, key);
  if (k == nullptr) {
    return kErrNull;
  }
  if (k->kind != kValueArray) {
    return kErrValue;
  }
  if (out != nullptr) {
    out->base = (dict->base != nullptr) ? dict->base : dict->items;
    out->items = nullptr;
    out->node = k;
    out->count = k->count;
  }
  return kOk;
}

/* Child view of a Dict node: node-backed, members resolved through the
 * dict node's items[] pool-absolute indices. */
Status dictMembers(const Dict *dict, const char *key, Dict *out) {
  const Kv *k = dictFind(dict, key);
  if (k == nullptr) {
    return kErrNull;
  }
  if (k->kind != kValueDict) {
    return kErrValue;
  }
  if (out != nullptr) {
    out->base = (dict->base != nullptr) ? dict->base : dict->items;
    out->items = nullptr;
    out->node = k;
    out->count = k->count;
  }
  return kOk;
}

/* ------------------------------------------------------------------ */
/* Control and dictionary validators                                  */
/* ------------------------------------------------------------------ */

Status controlDefValidate(const ControlDef *def) {
  if (def == nullptr) {
    return kErrNull;
  }
  if (def->class_name == nullptr || def->base_class_name == nullptr ||
      def->scope_name == nullptr) {
    return kErrValue;
  }
  FourccResult r;
  if (fourccFromString(def->class_name, kFourccStrictCase, &r) != kOk ||
      r.valid == 0u || r.value != def->class_fourcc) {
    return kErrValue;
  }
  if (fourccFromString(def->base_class_name, kFourccStrictCase, &r) != kOk ||
      r.valid == 0u || r.value != def->base_class_fourcc) {
    return kErrValue;
  }
  if (fourccFromString(def->scope_name, kFourccStrictCase, &r) != kOk ||
      r.valid == 0u || r.value != def->scope_fourcc) {
    return kErrValue;
  }
  if (def->selector_count > kPropertySelectorsMax) {
    return kErrArgLength;
  }
  return kOk;
}

Status rangeMapValidate(const RangeMap *map) {
  if (map == nullptr) {
    return kErrNull;
  }
  if (map->start_int_value > kVolumeMax ||
      map->integer_steps != kVolumeMax) {
    return kErrValue;
  }
  if (map->start_db_value != kDbFloorQ32 ||
      map->db_per_step != kDbPerStepQ32) {
    return kErrValue;
  }
  return kOk;
}

Status controlDictValidate(const Dict *dict, const ControlDef *def) {
  if (dict == nullptr || def == nullptr) {
    return kErrNull;
  }
  if (controlDefValidate(def) != kOk) {
    return kErrValue;
  }
  uint32_t v = 0u;
  if (dictSint32(dict, "control ID", &v) != kOk || v != def->control_id) {
    return kErrValue;
  }
  if (dictSint32(dict, "class", &v) != kOk || v != def->class_fourcc) {
    return kErrValue;
  }
  if (dictSint32(dict, "base class", &v) != kOk || v != def->base_class_fourcc) {
    return kErrValue;
  }
  if (dictSint32(dict, "scope", &v) != kOk || v != def->scope_fourcc) {
    return kErrValue;
  }
  if (dictSint32(dict, "element", &v) != kOk || v != def->element) {
    return kErrValue;
  }
  /* `property selectors` is optional in the 16G102 consumer contract: the
   * HAL reads it when present and truncates to 6; when a definition declares
   * selectors the dictionary must carry them. */
  if (def->selector_count == 0u) {
    return kOk;
  }
  Dict sel;
  if (dictArrayItems(dict, "property selectors", &sel) != kOk ||
      sel.count != def->selector_count) {
    return kErrValue;
  }
  for (uint32_t i = 0u; i < sel.count; ++i) {
    const Kv *m = memberAt(&sel, i);
    if (m->kind != kValueSint32 ||
        m->num_lo != def->property_selectors[i]) {
      return kErrValue;
    }
  }
  return kOk;
}

/* 9 keys of a level control dictionary: the 5 control keys, the range
 * map array, value, minimum value and maximum value. */
Status levelDictValidate(const Dict *dict) {
  if (dict == nullptr) {
    return kErrNull;
  }
  if (controlDictValidate(dict, &kLevelControl) != kOk) {
    return kErrValue;
  }
  uint32_t value = 0u;
  uint32_t minimum = 0u;
  uint32_t maximum = 0u;
  if (dictSint32(dict, "value", &value) != kOk ||
      dictSint32(dict, "minimum value", &minimum) != kOk ||
      dictSint32(dict, "maximum value", &maximum) != kOk) {
    return kErrValue;
  }
  if (minimum != kVolumeMin || maximum != kVolumeMax ||
      value < minimum || value > maximum) {
    return kErrValue;
  }
  Dict rm_arr;
  if (dictArrayItems(dict, "range map", &rm_arr) != kOk || rm_arr.count == 0u) {
    return kErrValue;
  }
  const Kv *rm_node = memberAt(&rm_arr, 0u);
  if (rm_node->kind != kValueDict) {
    return kErrValue;
  }
  Dict rm;
  rm.base = rm_arr.base;
  rm.items = nullptr;
  rm.node = rm_node;
  rm.count = rm_node->count;
  uint32_t start_int = 0u;
  uint32_t steps = 0u;
  uint64_t start_db = 0u;
  uint64_t per_step = 0u;
  if (dictSint32(&rm, "start int value", &start_int) != kOk ||
      dictUint64(&rm, "start db value", &start_db) != kOk ||
      dictSint32(&rm, "integer steps", &steps) != kOk ||
      dictUint64(&rm, "db per step", &per_step) != kOk) {
    return kErrValue;
  }
  RangeMap seen;
  seen.start_int_value = start_int;
  seen.start_db_value = static_cast<int64_t>(start_db);
  seen.integer_steps = steps;
  seen.db_per_step = static_cast<int64_t>(per_step);
  return rangeMapValidate(&seen);
}

/* 5 keys of a mute / data-mute control (integer FourCC fields). */
Status muteDictValidate(const Dict *dict, uint32_t class_fourcc,
                        uint32_t base_fourcc) {
  if (dict == nullptr) {
    return kErrNull;
  }
  uint32_t v = 0u;
  if (dictSint32(dict, "control ID", &v) != kOk) {
    return kErrValue;
  }
  if (dictSint32(dict, "class", &v) != kOk || v != class_fourcc) {
    return kErrValue;
  }
  if (dictSint32(dict, "base class", &v) != kOk || v != base_fourcc) {
    return kErrValue;
  }
  if (dictSint32(dict, "scope", &v) != kOk || v != kControlScopeOutput) {
    return kErrValue;
  }
  if (dictSint32(dict, "element", &v) != kOk) {
    return kErrValue;
  }
  return kOk;
}

/* 6 keys of the selector control: class slct, base slct, scope glob,
 * selectors array of two dicts each with value + name + kind. */
Status selectorDictValidate(const Dict *dict) {
  if (dict == nullptr) {
    return kErrNull;
  }
  if (controlDictValidate(dict, &kSelectorControl) != kOk) {
    return kErrValue;
  }
  Dict arr;
  if (dictArrayItems(dict, "selectors", &arr) != kOk || arr.count < 2u) {
    return kErrValue;
  }
  for (uint32_t i = 0u; i < 2u; ++i) {
    const Kv *item = memberAt(&arr, i);
    if (item->kind != kValueDict || item->count != 3u) {
      return kErrValue;
    }
    Dict entry;
    entry.base = arr.base;
    entry.items = nullptr;
    entry.node = item;
    entry.count = item->count;
    const char *name = nullptr;
    uint32_t value = 0u;
    uint32_t kind = 0u;
    if (dictString(&entry, "name", &name, nullptr) != kOk || name[0] == '\0') {
      return kErrValue;
    }
    if (dictSint32(&entry, "value", &value) != kOk || value == 0u) {
      return kErrValue;
    }
    if (dictSint32(&entry, "kind", &kind) != kOk) {
      return kErrValue;
    }
  }
  return kOk;
}

/* 8 keys of the current format dictionary (format ID is SInt32 FourCC). */
Status formatDictValidate(const Dict *dict, const Format *expect) {
  if (dict == nullptr || expect == nullptr) {
    return kErrNull;
  }
  if (dict->count != 8u) {
    return kErrValue;
  }
  uint64_t rate = 0u;
  if (dictUint64(dict, "sample rate", &rate) != kOk ||
      rate != sampleRateQ32(expect->sample_rate_hz)) {
    return kErrValue;
  }
  uint32_t v = 0u;
  if (dictSint32(dict, "format ID", &v) != kOk || v != kFourccLpcm) {
    return kErrValue;
  }
  if (dictSint32(dict, "format flags", &v) != kOk ||
      v != expect->format_flags) {
    return kErrValue;
  }
  if (dictSint32(dict, "bytes per packet", &v) != kOk ||
      v != expect->bytes_per_frame) {
    return kErrValue;
  }
  if (dictSint32(dict, "frames per packet", &v) != kOk ||
      v != kFramesPerPacket) {
    return kErrValue;
  }
  if (dictSint32(dict, "bytes per frame", &v) != kOk ||
      v != expect->bytes_per_frame) {
    return kErrValue;
  }
  if (dictSint32(dict, "channels per frame", &v) != kOk ||
      v != expect->channels) {
    return kErrValue;
  }
  if (dictSint32(dict, "bits per channel", &v) != kOk ||
      v != expect->bits_per_channel) {
    return kErrValue;
  }
  return kOk;
}

/* 9 keys of an available format range dictionary (ReadStreamFormatRangeDict). */
Status formatRangeDictValidate(const Dict *dict, const Format *expect) {
  if (dict == nullptr || expect == nullptr) {
    return kErrNull;
  }
  if (dict->count != 9u) {
    return kErrValue;
  }
  const uint64_t expected_rate = sampleRateQ32(expect->sample_rate_hz);
  uint64_t min_rate = 0u;
  uint64_t max_rate = 0u;
  if (dictUint64(dict, "min sample rate", &min_rate) != kOk ||
      min_rate != expected_rate) {
    return kErrValue;
  }
  if (dictUint64(dict, "max sample rate", &max_rate) != kOk ||
      max_rate != expected_rate) {
    return kErrValue;
  }
  uint32_t v = 0u;
  if (dictSint32(dict, "format ID", &v) != kOk || v != kFourccLpcm) {
    return kErrValue;
  }
  if (dictSint32(dict, "format flags", &v) != kOk ||
      v != expect->format_flags) {
    return kErrValue;
  }
  if (dictSint32(dict, "bytes per packet", &v) != kOk ||
      v != expect->bytes_per_frame) {
    return kErrValue;
  }
  if (dictSint32(dict, "frames per packet", &v) != kOk ||
      v != kFramesPerPacket) {
    return kErrValue;
  }
  if (dictSint32(dict, "bytes per frame", &v) != kOk ||
      v != expect->bytes_per_frame) {
    return kErrValue;
  }
  if (dictSint32(dict, "channels per frame", &v) != kOk ||
      v != expect->channels) {
    return kErrValue;
  }
  if (dictSint32(dict, "bits per channel", &v) != kOk ||
      v != expect->bits_per_channel) {
    return kErrValue;
  }
  return kOk;
}

/* Stream dictionary: 4 stream keys + 9-key available formats + 8-key current format. */
Status streamDictValidate(const Dict *dict, const Format *expect,
                          uint32_t expected_stream_id,
                          uint32_t expected_mapping_options,
                          uint32_t expected_terminal_type) {
  if (dict == nullptr || expect == nullptr) {
    return kErrNull;
  }
  uint32_t id = 0u;
  if (dictSint32(dict, "stream ID", &id) != kOk ||
      id != expected_stream_id) {
    return kErrValue;
  }
  uint32_t opts = 0u;
  if (dictSint32(dict, "buffer mapping options", &opts) != kOk ||
      opts != expected_mapping_options) {
    return kErrValue;
  }
  uint32_t v = 0u;
  /* HAL getter returns 0 on a missing key, so 0 is never a valid channel. */
  if (dictSint32(dict, "starting channel", &v) != kOk || v == 0u) {
    return kErrValue;
  }
  uint32_t term = 0u;
  if (dictSint32(dict, "terminal type", &term) != kOk ||
      term != expected_terminal_type) {
    return kErrValue;
  }
  Dict fmts;
  if (dictArrayItems(dict, "available formats", &fmts) != kOk ||
      fmts.count == 0u) {
    return kErrValue;
  }
  const Kv *f = memberAt(&fmts, 0);
  if (f->kind != kValueDict) {
    return kErrValue;
  }
  Dict format;
  format.base = fmts.base;
  format.items = nullptr;
  format.node = f;
  format.count = f->count;
  if (formatRangeDictValidate(&format, expect) != kOk) {
    return kErrValue;
  }
  Dict cur;
  if (dictMembers(dict, "current format", &cur) != kOk ||
      formatDictValidate(&cur, expect) != kOk) {
    return kErrValue;
  }
  return kOk;
}

/* Unified input-stream descriptor contract. The three rules this file
 * enforces on the input stream, in one place:
 *   stream ID            SInt32, equals expected_stream_id (default 1)
 *   starting channel     SInt32, non-zero; the contract value is 1
 *   terminal type        SInt32 FourCC, equals 'imic'
 * The terminal type is a CFNumber SInt32, never a string: a string
 * "mic0" fails with kErrValue. */
Status inputStreamContractVerify(const Dict *stream,
                                 uint32_t expected_stream_id,
                                 uint32_t *out_stream_id,
                                 uint32_t *out_starting_channel,
                                 uint32_t *out_terminal_type) {
  uint32_t id = 0u;
  uint32_t channel = 0u;
  uint32_t term = 0u;

  if (stream == nullptr) {
    return kErrNull;
  }
  if (dictSint32(stream, "stream ID", &id) != kOk ||
      id != expected_stream_id) {
    return kErrValue;
  }
  if (dictSint32(stream, "starting channel", &channel) != kOk ||
      channel == 0u) {
    return kErrValue;
  }
  if (dictSint32(stream, "terminal type", &term) != kOk ||
      term != kInputTerminalTypeFourcc) {
    return kErrValue;
  }
  if (out_stream_id != nullptr) {
    *out_stream_id = id;
  }
  if (out_starting_channel != nullptr) {
    *out_starting_channel = channel;
  }
  if (out_terminal_type != nullptr) {
    *out_terminal_type = term;
  }
  return kOk;
}

/* ------------------------------------------------------------------ */
/* Device dictionary construction                                     */
/* ------------------------------------------------------------------ */

Status deviceDescBuild(DeviceDesc *desc, const Config *cfg, Builder *b) {
  if (desc == nullptr || cfg == nullptr) {
    return kErrNull;
  }
  if (configValidate(cfg) != kOk) {
    return kErrValue;
  }
  desc->config = *cfg;
  formatDefault(&desc->format);
  desc->format.format_flags = cfg->format_flags;
  inputFormatDefault(&desc->input_format);
  desc->input_format.format_flags = cfg->format_flags;

  uint16_t root = 0u;
  uint16_t stream = 0u;
  uint16_t in_stream = 0u;
  uint16_t format_node = 0u;
  uint16_t level = 0u;
  uint16_t mute = 0u;
  uint16_t dmut = 0u;
  uint16_t sel = 0u;
  uint16_t exch = 0u;
  uint16_t ctrl = 0u;

  writeStream(b, nullptr, cfg->output_stream_id, cfg->buffer_mapping_options,
              kFourccIspk, &desc->format, &stream);
  writeStream(b, nullptr, cfg->input_stream_id, cfg->buffer_mapping_options,
              kFourccImic, &desc->input_format, &in_stream);
  format_node = writeFormat(b, nullptr, &desc->format);
  writeLevel(b, nullptr, cfg->level_id, &level);
  const ControlDef mute_def = muteControlDef(cfg);
  writeMute(b, nullptr, cfg->mute_id, mute_def.class_fourcc, &mute);
  writeMute(b, nullptr, cfg->data_mute_id, kFourccDmut, &dmut);
  writeSelector(b, nullptr, kSelectorControl.control_id, &sel);

  const uint16_t ex_m[3] = {bSint32(b, "block ID", kExchangeBlockId),
                            bSint32(b, "class", kFourccBlok),
                            bSint32(b, "mapping options",
                                    cfg->buffer_mapping_options)};
  exch = bDict(b, nullptr, ex_m, 3u);
  const uint16_t ct_m[3] = {bSint32(b, "block ID", kControlBlockId),
                            bSint32(b, "class", kFourccBlok),
                            bSint32(b, "mapping options",
                                    cfg->buffer_mapping_options)};
  ctrl = bDict(b, nullptr, ct_m, 3u);

  /* Device dictionary members must be contiguous so deviceDict can
   * return a plain {items, count} view: class, device UID, is private,
   * output streams array, input streams array, controls array, then root. */
  const uint16_t outs[1] = {stream};
  const uint16_t ins[1] = {in_stream};
  const uint16_t controls[4] = {level, mute, dmut, sel};
  const uint16_t cls_node = bString(b, "class", "IOAudio2Device");
  const uint16_t uid_node = bString(b, "device UID", cfg->device_uid);
  const uint16_t priv_node = bBool(b, "is private", 0u);
  const uint16_t out_arr = bArray(b, "output streams", outs, 1u);
  const uint16_t in_arr = bArray(b, "input streams", ins, 1u);
  const uint16_t ctrl_arr = bArray(b, "controls", controls, 4u);
  const uint16_t dev[6] = {cls_node, uid_node, priv_node,
                           out_arr, in_arr, ctrl_arr};
  root = bDict(b, "device", dev, 6u);

  desc->device_root = root;
  desc->stream_root = stream;
  desc->input_stream_root = in_stream;
  desc->format_root = format_node;
  desc->level_root = level;
  desc->mute_root = mute;
  desc->dmut_root = dmut;
  desc->selector_root = sel;
  desc->exchange_root = exch;
  desc->control_root = ctrl;
  desc->pool = b->pool;
  if (b->failed == 0) {
    b->pool->count = b->count;
    return kOk;
  }
  return kErrArgLength;
}

/* ------------------------------------------------------------------ */
/* Device dictionary validators                                       */
/* ------------------------------------------------------------------ */

Status deviceDictValidate(const Dict *dict, const Config *cfg,
                          const Format *expect) {
  if (dict == nullptr || cfg == nullptr || expect == nullptr) {
    return kErrNull;
  }
  const char *uid = nullptr;
  if (dictString(dict, "device UID", &uid, nullptr) != kOk ||
      !strEq(uid, cfg->device_uid)) {
    return kErrValue;
  }
  uint32_t priv = 1u;
  if (dictBool(dict, "is private", &priv) != kOk || priv != 0u) {
    return kErrValue;
  }
  const char *cls = nullptr;
  if (dictString(dict, "class", &cls, nullptr) != kOk ||
      !strEq(cls, "IOAudio2Device")) {
    return kErrValue;
  }
  Dict outs;
  if (dictArrayItems(dict, "output streams", &outs) != kOk ||
      outs.count == 0u || memberAt(&outs, 0)->kind != kValueDict) {
    return kErrValue;
  }
  Dict stream;
  stream.base = outs.base;
  stream.items = nullptr;
  stream.node = memberAt(&outs, 0);
  stream.count = memberAt(&outs, 0)->count;
  if (streamDictValidate(&stream, expect, cfg->output_stream_id,
                         cfg->buffer_mapping_options, kFourccIspk) != kOk) {
    return kErrValue;
  }
  Dict ins;
  if (dictArrayItems(dict, "input streams", &ins) != kOk ||
      ins.count == 0u || memberAt(&ins, 0)->kind != kValueDict) {
    return kErrValue;
  }
  Dict in_stream;
  in_stream.base = ins.base;
  in_stream.items = nullptr;
  in_stream.node = memberAt(&ins, 0);
  in_stream.count = memberAt(&ins, 0)->count;
  Format in_expect;
  inputFormatDefault(&in_expect);
  in_expect.format_flags = expect->format_flags;
  if (streamDictValidate(&in_stream, &in_expect, cfg->input_stream_id,
                         cfg->buffer_mapping_options, kFourccImic) != kOk) {
    return kErrValue;
  }
  if (inputStreamContractVerify(&in_stream, cfg->input_stream_id,
                                nullptr, nullptr, nullptr) != kOk) {
    return kErrValue;
  }
  Dict ctrl;
  if (dictArrayItems(dict, "controls", &ctrl) != kOk || ctrl.count < 4u) {
    return kErrValue;
  }
  const ControlDef mute_def = muteControlDef(cfg);
  const ControlDef dmut_def = dataMuteControlDef(cfg);
  for (uint32_t i = 0u; i < ctrl.count; ++i) {
    const Kv *entry = memberAt(&ctrl, i);
    if (entry->kind != kValueDict) {
      return kErrValue;
    }
    Dict one;
    one.base = ctrl.base;
    one.items = nullptr;
    one.node = entry;
    one.count = entry->count;
    Status st = kErrValue;
    if (i == 0u) {
      st = controlDictValidate(&one, &kLevelControl);
    } else if (i == 1u) {
      st = controlDictValidate(&one, &mute_def);
    } else if (i == 2u) {
      st = controlDictValidate(&one, &dmut_def);
    } else {
      st = controlDictValidate(&one, &kSelectorControl);
    }
    if (st != kOk) {
      return kErrValue;
    }
  }
  return kOk;
}

/* ------------------------------------------------------------------ */
/* memoryType decode (3)                                              */
/* ------------------------------------------------------------------ */

Status mapTypeDecode(uint32_t memory_type, MapTypeDecoded *out) {
  if (out == nullptr) {
    return kErrNull;
  }
  out->kind = kMapKindInvalid;
  out->id = 0u;
  if (memory_type == kMapTypeStatus) {
    out->kind = kMapKindStatus;
    return kOk;
  }
  if ((memory_type & 0xf0000000u) == kMapTypeStreamBase) {
    out->kind = kMapKindStream;
    out->id = memory_type - kMapTypeStreamBase;
    return kOk;
  }
  if ((memory_type & 0xf0000000u) == kMapTypeExchangeBase) {
    out->kind = kMapKindExchange;
    out->id = memory_type - kMapTypeExchangeBase;
    if ((out->id >> 28) != 0u) {
      out->kind = kMapKindInvalid;
      out->id = 0u;
      return kErrMapType;
    }
    return kOk;
  }
  if ((memory_type & 0xf0000000u) == kMapTypeControlBase) {
    out->kind = kMapKindControl;
    out->id = memory_type & ~kMapTypeControlBase;
    return kOk;
  }
  /* 0x80000004 and every other type outside the four formulas. */
  return kErrMapType;
}

/* ------------------------------------------------------------------ */
/* Device lifecycle                                                   */
/* ------------------------------------------------------------------ */

uint32_t statusLayoutFromBytes(uint32_t bytes) {
  if (bytes >= kStatusV2Bytes) {
    return kStatusV2Bytes;
  }
  if (bytes >= kStatusV1Bytes) {
    return kStatusV1Bytes;
  }
  return 0u;
}

Status deviceInit(Device *d, uint8_t *ring, uint32_t ring_frames,
                  uint32_t layout, int gated, const Config *cfg) {
  if (d == nullptr || ring == nullptr || cfg == nullptr) {
    return kErrNull;
  }
  if (configValidate(cfg) != kOk) {
    return kErrValue;
  }
  if (layout != kStatusV1Bytes && layout != kStatusV2Bytes) {
    return kErrArgLength;
  }
  /* Reset the whole struct without a libc memset. */
  for (size_t i = 0u; i < sizeof(Device); ++i) {
    reinterpret_cast<uint8_t *>(d)[i] = 0u;
  }
  d->magic = kDeviceMagic;
  d->gated = (gated != 0) ? 1u : 0u;
  d->layout = layout;
  d->config = *cfg;
  d->status_mapped = &d->status;
  d->has_input_stream = 1u;
  d->exchange_block_id = kExchangeBlockId;
  d->control_block_id = kControlBlockId;
  d->io_buffer_frame_size = kIoBufferFrameSize;
  sinkInit(&d->sink, ring, ring_frames, cfg->output_stream_id);
  statusPublish(&d->status, 0u, 0u);
  return kOk;
}

Status deviceSetInputRing(Device *d, const uint8_t *ring,
                          uint32_t ring_frames) {
  if (d == nullptr || ring == nullptr || ring_frames == 0u) {
    return kErrNull;
  }
  d->has_input_stream = 1u;
  d->input_ring = ring;
  d->input_ring_frames = ring_frames;
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  /* v144 PCM bridge: the capture direction fills this ring. */
  d->sink.pcm_in_ring = const_cast<uint8_t *>(ring);
  d->sink.pcm_in_ring_frames = ring_frames;
#endif
  return kOk;
}

Status deviceStart(Device *d) {
  if (d == nullptr) {
    return kErrNull;
  }
  if (d->gated == 0u) {
    return kErrGate;
  }
  d->start_calls++;
  sinkStart(&d->sink);
  return kOk;
}

Status deviceEnd(Device *d) {
  if (d == nullptr) {
    return kErrNull;
  }
  if (d->gated == 0u) {
    return kErrGate;
  }
  d->end_calls++;
  sinkEnd(&d->sink);
  return kOk;
}

Status deviceSetStreamFormat(Device *d, uint32_t stream_id, const Asbd *asbd) {
  if (d == nullptr) {
    return kErrNull;
  }
  if (d->gated == 0u) {
    return kErrGate;
  }
  if (stream_id == d->config.output_stream_id) {
    const Status st = sinkSetStreamFormat(&d->sink, stream_id, asbd);
    if (st == kOk) {
      d->format_changes++;
    }
    return st;
  }
  if (d->has_input_stream != 0u && stream_id == d->config.input_stream_id) {
    if (!inputAsbdIsSupported(asbd)) {
      return kErrFormat;
    }
    d->input_format_changes++;
    d->format_changes++;
    return kOk;
  }
  return kErrStream;
}

Status deviceSetStreamActive(Device *d, uint32_t stream_id, uint32_t active) {
  if (d == nullptr) {
    return kErrNull;
  }
  if (d->gated == 0u) {
    return kErrGate;
  }
  if (stream_id == d->config.output_stream_id) {
    return sinkSetStreamActive(&d->sink, stream_id, active);
  }
  if (d->has_input_stream != 0u && stream_id == d->config.input_stream_id) {
    d->input_stream_active = (active != 0u) ? 1u : 0u;
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
    d->sink.pcm_in_active = d->input_stream_active;
#endif
    return kOk;
  }
  return kErrStream;
}

Status deviceSetControlValue(Device *d, uint32_t control_id, uint32_t value,
                             uint32_t *new_value) {
  if (d == nullptr) {
    return kErrNull;
  }
  if (d->gated == 0u) {
    return kErrGate;
  }
  d->control_calls++;
  const Status st = setControlValue(&d->sink.volume, &d->config, control_id,
                                    value);
  if (st == kOk && new_value != nullptr) {
    if (control_id == d->config.level_id) {
      *new_value = volumeLevel(&d->sink.volume);
    } else if (control_id == d->config.mute_id) {
      *new_value = d->sink.volume.muted;
    } else if (control_id == d->config.data_mute_id) {
      *new_value = d->sink.volume.data_muted;
    } else {
      *new_value = value;
    }
  }
  return st;
}

Status deviceVolumeStep(Device *d, int direction, uint32_t *new_value) {
  if (d == nullptr) {
    return kErrNull;
  }
  if (d->gated == 0u) {
    return kErrGate;
  }
  volumeStep(&d->sink.volume, direction);
  if (new_value != nullptr) {
    *new_value = volumeLevel(&d->sink.volume);
  }
  return kOk;
}

uint32_t deviceLevel(const Device *d) {
  return (d == nullptr) ? 0u : volumeLevel(&d->sink.volume);
}

uint32_t deviceMuted(const Device *d) {
  return (d == nullptr) ? 0u : d->sink.volume.muted;
}

uint32_t deviceSilent(const Device *d) {
  return (d == nullptr) ? 0u
                        : static_cast<uint32_t>(volumeIsSilent(&d->sink.volume));
}

uint32_t deviceControlValue(const Device *d) {
  return (d == nullptr) ? 0u : volumeControlValue(&d->sink.volume);
}

/* Pump tick: advance the sink by `frames` (0 means one pump period at
 * the device rate) and publish the status page with the seqlock. */
Status deviceTick(Device *d, uint32_t frames, uint64_t host_time) {
  if (d == nullptr) {
    return kErrNull;
  }
  if (d->gated == 0u) {
    return kErrGate;
  }
  if (frames == 0u) {
    frames = timingFramesForPeriod(d->config.pump_period_us,
                                   d->sink.format.sample_rate_hz);
  }
#if Y35A_AUDIO_PCM_BRIDGE_ENABLE
  /* v144 PCM bridge: mirror the sink volume state (read only) before the
   * advance that publishes playback and captures input. */
  if (d->sink.pcm_wire_volume != nullptr) {
    d->sink.pcm_wire_volume(d->sink.pcm_wire_ctx, volumeLevel(&d->sink.volume),
                            d->sink.volume.muted, d->sink.volume.data_muted);
  }
#endif
  sinkAdvance(&d->sink, frames, host_time);
  d->device_clock_ns += timingHostTimeStep(d->config.pump_period_us);
  d->clock_ticks++;
  /* The counters at +0x18 / +0x20 are HAL-owned; publishing only
   * touches sample_time, host_time and seed. */
  statusPublish(d->status_mapped, d->sink.frames_consumed, host_time);
  return kOk;
}

/* Map-memory request with the four contract types. Type 0 (status) and
 * the stream buffer are the only mappings this adapter serves; the
 * exchange and control blocks are announced in the dictionaries and
 * are not backed by a buffer here. */
Status deviceMapMemory(Device *d, uint32_t type, const uint8_t **base,
                       uint32_t *bytes) {
  if (d == nullptr || base == nullptr || bytes == nullptr) {
    return kErrNull;
  }
  MapTypeDecoded dec;
  const Status st = mapTypeDecode(type, &dec);
  if (st != kOk) {
    return st;
  }
  if (dec.kind == kMapKindStatus) {
    *base = d->status_mapped->wire;
    *bytes = kStatusV2Bytes;
    d->status_maps++;
    return kOk;
  }
  if (dec.kind == kMapKindStream) {
    if (dec.id == d->sink.stream_id) {
      *base = d->sink.ring;
      *bytes = d->sink.ring_frames * d->sink.format.bytes_per_frame;
      d->map_calls++;
      return kOk;
    }
    if (d->has_input_stream != 0u && d->input_ring != nullptr &&
        dec.id == d->config.input_stream_id) {
      *base = d->input_ring;
      *bytes = d->input_ring_frames * kInputBytesPerFrame;
      d->map_calls++;
      return kOk;
    }
    return kErrStream;
  }
  /* Exchange / control blocks: announced, not backed by a mapping. */
  *base = nullptr;
  *bytes = 0u;
  return kErrMapType;
}

Status deviceStatusPage(Device *d, const uint8_t **page, uint32_t *bytes) {
  if (d == nullptr || page == nullptr || bytes == nullptr) {
    return kErrNull;
  }
  *page = d->status_mapped->wire;
  *bytes = kStatusV2Bytes;
  return kOk;
}

Status deviceStatusWriteback(Device *d, uint64_t position_a,
                             uint64_t position_b) {
  if (d == nullptr) {
    return kErrNull;
  }
  return statusApplyWriteback(d->status_mapped, position_a, position_b);
}

Status deviceStatusRead(Device *d, StatusRead *out) {
  if (d == nullptr || out == nullptr) {
    return kErrNull;
  }
  const uint32_t before = d->seqlock_retries;
  const Status st = statusRead(d->status_mapped, out);
  d->seqlock_retries = before + out->retries;
  return st;
}

Status deviceDict(const Device *d, Dict *out) {
  if (d == nullptr || out == nullptr) {
    return kErrNull;
  }
  const DescPool *pool = &d->pool;
  if (pool->count == 0u || d->desc.device_root >= pool->count) {
    return kErrState;
  }
  const Kv *root = &pool->items[d->desc.device_root];
  if (root->kind != kValueDict) {
    return kErrState;
  }
  out->base = pool->items;
  out->items = &pool->items[root->items[0]];
  out->count = root->count;
  out->node = nullptr;
  return kOk;
}

Status deviceDescribe(Device *d) {
  if (d == nullptr) {
    return kErrNull;
  }
  Builder b;
  bInit(&b, &d->pool);
  return deviceDescBuild(&d->desc, &d->config, &b);
}

void deviceSnapshot(const Device *d, Snapshot *out) {
  if (d == nullptr || out == nullptr) {
    return;
  }
  snapshotGet(&d->sink, out);
}

/* ------------------------------------------------------------------ */
/* Selector dispatch                                                  */
/* ------------------------------------------------------------------ */

Status deviceDispatch(Device *d, uint32_t selector, uint32_t scalar_in,
                      uint32_t struct_in_bytes, const uint32_t *scalars,
                      uint32_t scalar_out, uint32_t struct_out_bytes,
                      uint32_t *scalar_out_values, const Asbd *asbd,
                      uint32_t *result, const uint8_t *structure_input) {
  if (d == nullptr) {
    return kErrNull;
  }
  if (d->magic != kDeviceMagic) {
    return kErrState;
  }
  if (selector >= kSelectorCount) {
    d->rejected_selectors++;
    return kErrSelector;
  }
  const Status in_st = selectorCheckInput(selector, scalar_in,
                                          struct_in_bytes);
  if (in_st != kOk) {
    d->rejected_selectors++;
    return in_st;
  }
  const Status out_st = selectorCheckOutput(selector, scalar_out,
                                            struct_out_bytes);
  if (out_st != kOk) {
    d->rejected_selectors++;
    return out_st;
  }
  if (d->gated == 0u) {
    return kErrGate;
  }
  if (result != nullptr) {
    *result = 0u;
  }
  switch (selector) {
    case kSelectorStart: {
      const Status st = deviceStart(d);
      if (st == kOk) {
        d->notifications++;
      }
      return st;
    }
    case kSelectorEnd: {
      const Status st = deviceEnd(d);
      if (st == kOk) {
        d->notifications++;
      }
      return st;
    }
    case kSelectorSetControlValue:
    case kSelectorSetControlValueExtended: {
      const bool extended = selector == kSelectorSetControlValueExtended;
      if ((extended && structure_input == nullptr) ||
          (!extended && scalars == nullptr) || scalar_out_values == nullptr) {
        return kErrNull;
      }
      const uint32_t control_id = extended ? loadLe32(structure_input) : scalars[0];
      const uint32_t value = extended ? loadLe32(structure_input + 4u) : scalars[1];
      uint32_t nv = 0u;
      const Status st = deviceSetControlValue(d, control_id, value, &nv);
      if (st == kOk) {
        if (scalar_out_values != nullptr) {
          scalar_out_values[0] = nv;
        }
        d->notifications++;
      }
      return st;
    }
    case kSelectorPerformConfigChange: {
      if (struct_in_bytes != 32u) {
        return kErrArgLength;
      }
      d->config_changes++;
      return kOk;
    }
    case kSelectorSetNominalSampleRate: {
      /* EngineStatus is mapped through clientMemoryForType(0). The
       * null sink supports only its existing fixed 48kHz nominal rate. */
      return structure_input == nullptr ? kErrNull
                                        : checkSampleRate(loadLe64(structure_input));
    }
    case kSelectorSetStreamCurrentFormat: {
      if (asbd == nullptr || scalars == nullptr || struct_in_bytes != 40u) {
        return kErrArgLength;
      }
      return deviceSetStreamFormat(d, scalars[0], asbd);
    }
    case kSelectorSetStreamActive: {
      if (scalars == nullptr) {
        return kErrNull;
      }
      return deviceSetStreamActive(d, scalars[0], scalars[1]);
    }
    case kSelectorMapIOBufferForStream: {
      if (scalars == nullptr) {
        return kErrNull;
      }
      if (scalars[0] == d->config.output_stream_id) {
        if (scalar_out_values != nullptr) {
          scalar_out_values[0] = kIoBufferFrameSize;
          scalar_out_values[1] = kRingBytes;
        }
        d->map_calls++;
        return kOk;
      }
      if (d->has_input_stream != 0u && d->input_ring != nullptr &&
          scalars[0] == d->config.input_stream_id) {
        if (scalar_out_values != nullptr) {
          scalar_out_values[0] = d->input_ring_frames;
          scalar_out_values[1] = d->input_ring_frames * kInputBytesPerFrame;
        }
        d->map_calls++;
        return kOk;
      }
      return kErrStream;
    }
    case kSelectorStartIOWithFlags: /* legacy name; no proven return value */
    case kSelectorSelector9:
    case kSelectorSelector11:
    case kSelectorSelector12:
      /* Handlers not pinned by the 16G102 evidence: fail closed. */
      d->rejected_selectors++;
      return kErrSelector;
    default:
      d->rejected_selectors++;
      return kErrSelector;
  }
}

/* ------------------------------------------------------------------ */
/* Startup log                                                        */
/* ------------------------------------------------------------------ */

namespace {

void logPutText(const LogSink *sink, const char *text) {
  if (sink == nullptr || sink->write == nullptr || text == nullptr) {
    return;
  }
  sink->write(sink->ctx, text);
}

void logPutU32(const LogSink *sink, uint32_t v) {
  char buf[11];
  uint32_t n = 0u;
  if (v == 0u) {
    buf[n++] = '0';
  } else {
    char rev[10];
    uint32_t r = 0u;
    while (v > 0u && r < 10u) {
      rev[r++] = static_cast<char>('0' + (v % 10u));
      v /= 10u;
    }
    while (r > 0u) {
      buf[n++] = rev[--r];
    }
  }
  buf[n] = '\0';
  logPutText(sink, buf);
}

void logLine(const LogSink *sink, const char *label, uint32_t value) {
  logPutText(sink, label);
  logPutText(sink, "=");
  logPutU32(sink, value);
  logPutText(sink, "\n");
}

void logLineText(const LogSink *sink, const char *label, const char *text) {
  logPutText(sink, label);
  logPutText(sink, "=");
  logPutText(sink, text);
  logPutText(sink, "\n");
}

} /* namespace */

void configLog(const Device *d, const LogSink *sink) {
  if (d == nullptr || sink == nullptr) {
    return;
  }
  const Config *c = &d->config;
  logLine(sink, "gate", d->gated);
  logLine(sink, "status_layout", d->layout);
  logLine(sink, "level_id", c->level_id);
  logLine(sink, "mute_id", c->mute_id);
  logLine(sink, "data_mute_id", c->data_mute_id);
  logLine(sink, "output_stream_id", c->output_stream_id);
  logLine(sink, "input_stream_id", c->input_stream_id);
  logLine(sink, "format_flags", c->format_flags);
  logLine(sink, "map_stream_base", c->map_stream_base);
  logLine(sink, "map_exchange_base", c->map_exchange_base);
  logLine(sink, "map_control_base", c->map_control_base);
  logLineText(sink, "mute_class", c->mute_class);
  logLine(sink, "buffer_mapping_options", c->buffer_mapping_options);
  logLine(sink, "pump_period_us", c->pump_period_us);
  logLineText(sink, "device_uid", c->device_uid);
}

/* ------------------------------------------------------------------ */
/* API table                                                          */
/* ------------------------------------------------------------------ */

const Api api = {deviceInit,
                 deviceStart,
                 deviceEnd,
                 deviceSetStreamFormat,
                 deviceSetStreamActive,
                 deviceSetControlValue,
                 deviceVolumeStep,
                 deviceTick,
                 deviceMapMemory,
                 deviceStatusPage,
                 deviceStatusWriteback,
                 deviceStatusRead,
                 deviceDict,
                 deviceDescribe,
                 deviceSnapshot,
                 deviceDispatch,
                 configLog,
                 bootArgParse};

} /* namespace qcom_audio_nullsink */
