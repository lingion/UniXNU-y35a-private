#ifndef Y35A_CMDLINE_BITMAP_V1_H
#define Y35A_CMDLINE_BITMAP_V1_H

/*
 * Y35A v141 compact boot-arg gate bitmap (spec header, host-verifiable).
 *
 * Problem: the XNU 4903 boot_args.CommandLine field is BOOT_LINE_LENGTH=256
 * bytes including the NUL terminator, so the ASCII content is capped at 255
 * bytes (scripts/y35a/boot_layout.py:38, scripts/y35a/package_native.py:82,
 * verify_untethered_boot_prereqs_v2.py:100 MAX_CMDLINE=255). The v140
 * untethered-v2 image already uses 243 bytes, leaving 12 bytes. Every v141
 * candidate gate key is far longer than that, so this header specifies a
 * single 16-bit hexadecimal bitmap key "y35a_g=<hex>" that replaces the
 * comma-free long gate tokens while keeping every legacy key working.
 *
 * Wire rules (all fail-closed, no dynamic allocation, C99/C++11 floor):
 *   - "y35a_g=<hex>": 1..8 hex digits, optional 0x/0X prefix, case
 *     insensitive. Absent means 0 (every gate off).
 *   - Unknown bitmap bits (outside Y35A_GATE_KNOWN_MASK) are ignored and
 *     reported in state.unknown_bits. They never open a gate.
 *   - A second "y35a_g" token, an empty value, a non-hex value, more than
 *     8 digits or a bare key invalidates the whole line: valid=0, mask=0.
 *   - Legacy keys "<key>=1" set their bit, "<key>=0" clear their bit,
 *     regardless of token order versus the bitmap (explicit legacy wins).
 *     A conflicting pair "<key>=1" and "<key>=0" invalidates the whole line.
 *     Other legacy values (for example "=2") are ignored without error.
 *   - Tokens are separated by spaces or tabs. Any character outside
 *     0x21..0x7e (other than the separators), a quote or a backslash
 *     invalidates the whole line. A NUL must exist within min(capacity,
 *     256) bytes; capacity includes the NUL, matching the XNU line.
 *
 * Special cases that the bitmap cannot replace (must stay literal tokens):
 *   - "y35a_hid_edgemask=<32-bit hex>": value key with its own whitelist
 *     (bits 11/12/13/18 and 24..27 only, mirror y35a_edgemask_from_raw).
 *   - "y35a_phys_buttons=1": HidShimEventService.cpp physicalButtonsRequested()
 *     requires the raw token AND y35a_m7 bit 10; bitmap bit 15 only mirrors
 *     the parsed state and cannot satisfy the raw-token check by itself.
 *   - "y35a_m7=<hex>": separate v2 mask contract, unchanged.
 *
 * v141 packing budget: with the mandatory base line (139 bytes, below) plus
 * " y35a_hid_edgemask=0x0f043800" (29 bytes) plus " y35a_g=ffff" (12 bytes)
 * every gate is explicitly on at exactly 180 bytes, leaving 75 bytes against
 * the 255-byte hard limit. Emit the bitmap without the "0x" prefix; the
 * prefixed spelling would be 182 bytes and violates this budget.
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* XNU 4903 BOOT_LINE_LENGTH: 256 bytes including the NUL terminator. */
#define Y35A_CMDLINE_FIELD_SIZE 256u
#define Y35A_CMDLINE_HARD_LIMIT 255u

/* v141 packing budget for any fully-open variant. */
#define Y35A_CMDLINE_BUDGET_LIMIT 180u

#define Y35A_GATE_BITMAP_KEY "y35a_g"
#define Y35A_GATE_EDGEMASK_KEY "y35a_hid_edgemask"

/* Mirror of hidwire12::kDigEdgeAllowedBits (HidEventWire12.h:421). */
#define Y35A_EDGEMASK_ALLOWED_BITS 0x0f043800u

enum y35a_gate_bit {
  Y35A_GATE_WIFI_RO            = 1u << 0,   /* y35a_wifi_ro */
  Y35A_GATE_SPMI_APID_RO       = 1u << 1,   /* y35a_spmi_apid_ro */
  Y35A_GATE_GPU_A306_UC_DRYRUN = 1u << 2,   /* y35a_gpu_a306_uc_dryrun */
  Y35A_GATE_SDCC_CACHE_DIAG    = 1u << 3,   /* y35a_sdcc_cache_diag */
  Y35A_GATE_BATT_RO            = 1u << 4,   /* y35a_batt_ro */
  Y35A_GATE_AUDIO_NULLSINK     = 1u << 5,   /* y35a_audio_nullsink */
  Y35A_GATE_GPU_A306_RO        = 1u << 6,   /* y35a_gpu_a306_ro */
  Y35A_GATE_CAM_RO             = 1u << 7,   /* y35a_cam_ro */
  Y35A_GATE_DISP_QUIET         = 1u << 8,   /* y35a_disp_quiet */
  Y35A_GATE_CTL_INJECT         = 1u << 9,   /* y35a_ctl_inject */
  Y35A_GATE_M7_RO_BIND         = 1u << 10,  /* y35a_m7_ro_bind */
  Y35A_GATE_CACHE_RW           = 1u << 11,  /* y35a_cache_rw */
  Y35A_GATE_SDCC_GPT_RO        = 1u << 12,  /* y35a_sdcc_gpt_ro */
  Y35A_GATE_M0_RO              = 1u << 13,  /* y35a_m0_ro */
  Y35A_GATE_USB_ECM            = 1u << 14,  /* y35a_usb_ecm */
  Y35A_GATE_PHYS_BUTTONS       = 1u << 15   /* y35a_phys_buttons (mirror) */
};

/* Every defined bit. Anything above bit 15 is reserved and ignored. */
#define Y35A_GATE_KNOWN_MASK 0x0000ffffu

struct y35a_gate_legacy {
  const char *key;
  size_t key_len;
  uint32_t bit;
};

struct y35a_gate_state {
  uint32_t mask;         /* resolved gates, known bits only */
  uint32_t unknown_bits; /* bitmap bits outside Y35A_GATE_KNOWN_MASK */
  uint32_t legacy_seen;  /* bits explicitly assigned via legacy "=0"/"=1" */
  int valid;             /* 1 accepted, 0 fail-closed (mask is 0) */
};

static inline int y35a_gate_is_sep(char c)
{
  return c == ' ' || c == '\t';
}

static inline int y35a_gate_char_ok(unsigned char c)
{
  return c >= 0x21u && c <= 0x7eu && c != (unsigned char)'"' &&
         c != (unsigned char)'\'' && c != (unsigned char)'\\';
}

static inline int y35a_gate_hex_digit(char c)
{
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static inline int y35a_gate_memeq(const char *a, const char *b, size_t n)
{
  size_t i;
  for (i = 0; i < n; ++i) {
    if (a[i] != b[i]) return 0;
  }
  return 1;
}

static inline const struct y35a_gate_legacy *y35a_gate_legacy_table(size_t *count)
{
  static const struct y35a_gate_legacy table[] = {
    { "y35a_wifi_ro", sizeof("y35a_wifi_ro") - 1, Y35A_GATE_WIFI_RO },
    { "y35a_spmi_apid_ro", sizeof("y35a_spmi_apid_ro") - 1, Y35A_GATE_SPMI_APID_RO },
    { "y35a_gpu_a306_uc_dryrun", sizeof("y35a_gpu_a306_uc_dryrun") - 1, Y35A_GATE_GPU_A306_UC_DRYRUN },
    { "y35a_sdcc_cache_diag", sizeof("y35a_sdcc_cache_diag") - 1, Y35A_GATE_SDCC_CACHE_DIAG },
    { "y35a_batt_ro", sizeof("y35a_batt_ro") - 1, Y35A_GATE_BATT_RO },
    { "y35a_audio_nullsink", sizeof("y35a_audio_nullsink") - 1, Y35A_GATE_AUDIO_NULLSINK },
    { "y35a_gpu_a306_ro", sizeof("y35a_gpu_a306_ro") - 1, Y35A_GATE_GPU_A306_RO },
    { "y35a_cam_ro", sizeof("y35a_cam_ro") - 1, Y35A_GATE_CAM_RO },
    { "y35a_disp_quiet", sizeof("y35a_disp_quiet") - 1, Y35A_GATE_DISP_QUIET },
    { "y35a_ctl_inject", sizeof("y35a_ctl_inject") - 1, Y35A_GATE_CTL_INJECT },
    { "y35a_m7_ro_bind", sizeof("y35a_m7_ro_bind") - 1, Y35A_GATE_M7_RO_BIND },
    { "y35a_cache_rw", sizeof("y35a_cache_rw") - 1, Y35A_GATE_CACHE_RW },
    { "y35a_sdcc_gpt_ro", sizeof("y35a_sdcc_gpt_ro") - 1, Y35A_GATE_SDCC_GPT_RO },
    { "y35a_m0_ro", sizeof("y35a_m0_ro") - 1, Y35A_GATE_M0_RO },
    { "y35a_usb_ecm", sizeof("y35a_usb_ecm") - 1, Y35A_GATE_USB_ECM },
    { "y35a_phys_buttons", sizeof("y35a_phys_buttons") - 1, Y35A_GATE_PHYS_BUTTONS }
  };
  if (count != NULL) *count = sizeof(table) / sizeof(table[0]);
  return table;
}

static inline int y35a_gate_parse_hex(const char *text, size_t len, uint32_t *out)
{
  size_t i = 0;
  size_t digits;
  uint32_t value = 0;
  if (len == 0u) return 0;
  if (len >= 2u && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) i = 2u;
  digits = len - i;
  if (digits == 0u || digits > 8u) return 0;
  for (; i < len; ++i) {
    int d = y35a_gate_hex_digit(text[i]);
    if (d < 0) return 0;
    value = (value << 4) | (uint32_t)d;
  }
  *out = value;
  return 1;
}

/* Parse the raw XNU command line. capacity includes the NUL terminator.
 * Returns 0 when the line is accepted, -1 when it is rejected (out->valid is
 * 0 and out->mask is 0, so every gate stays closed). */
static inline int y35a_gate_parse(const char *line, size_t capacity,
                                  struct y35a_gate_state *out)
{
  struct y35a_gate_state state;
  size_t limit;
  size_t nul = 0;
  size_t cursor = 0;
  uint32_t bitmap = 0u;
  uint32_t legacy_ones = 0u;
  uint32_t legacy_zeros = 0u;
  int saw_bitmap = 0;
  int found_nul = 0;
  int rc = 0;
  size_t table_count = 0;
  const struct y35a_gate_legacy *table;

  state.mask = 0u;
  state.unknown_bits = 0u;
  state.legacy_seen = 0u;
  state.valid = 0;
  if (out == NULL) return -1;
  *out = state;
  if (line == NULL || capacity == 0u) return -1;

  limit = capacity < Y35A_CMDLINE_FIELD_SIZE ? capacity : Y35A_CMDLINE_FIELD_SIZE;
  for (nul = 0; nul < limit; ++nul) {
    if (line[nul] == '\0') {
      found_nul = 1;
      break;
    }
  }
  if (!found_nul) return -1;

  while (cursor < nul) {
    size_t token_start;
    size_t token_end;
    size_t token_len;
    size_t eq;
    size_t key_len;
    size_t val_off;
    size_t val_len;
    size_t i;

    while (cursor < nul && y35a_gate_is_sep(line[cursor])) ++cursor;
    if (cursor >= nul) break;
    token_start = cursor;
    while (cursor < nul && !y35a_gate_is_sep(line[cursor])) {
      if (!y35a_gate_char_ok((unsigned char)line[cursor])) {
        rc = -1;
        goto done;
      }
      ++cursor;
    }
    token_end = cursor;
    token_len = token_end - token_start;

    eq = token_len;
    for (i = 0; i < token_len; ++i) {
      if (line[token_start + i] == '=') {
        eq = i;
        break;
      }
    }
    key_len = eq;
    val_off = token_start + eq + (eq < token_len ? 1u : 0u);
    val_len = eq < token_len ? token_len - eq - 1u : 0u;

    if (key_len == sizeof(Y35A_GATE_BITMAP_KEY) - 1 &&
        y35a_gate_memeq(line + token_start, Y35A_GATE_BITMAP_KEY, key_len)) {
      uint32_t value = 0u;
      if (saw_bitmap) {
        rc = -1;
        goto done;
      }
      saw_bitmap = 1;
      if (!y35a_gate_parse_hex(line + val_off, val_len, &value)) {
        rc = -1;
        goto done;
      }
      bitmap = value;
      state.unknown_bits = value & ~Y35A_GATE_KNOWN_MASK;
      continue;
    }

    table = y35a_gate_legacy_table(&table_count);
    for (i = 0; i < table_count; ++i) {
      if (key_len == table[i].key_len &&
          y35a_gate_memeq(line + token_start, table[i].key, key_len)) {
        if (val_len == 1u) {
          if (line[val_off] == '1') {
            legacy_ones |= table[i].bit;
            state.legacy_seen |= table[i].bit;
          } else if (line[val_off] == '0') {
            legacy_zeros |= table[i].bit;
            state.legacy_seen |= table[i].bit;
          }
        }
        break;
      }
    }
  }

  if ((legacy_ones & legacy_zeros) != 0u) {
    rc = -1;
    goto done;
  }
  state.mask = ((bitmap | legacy_ones) & ~legacy_zeros) & Y35A_GATE_KNOWN_MASK;
  state.valid = 1;

done:
  if (rc != 0) {
    state.valid = 0;
    state.mask = 0u;
  }
  *out = state;
  return rc;
}

static inline int y35a_gate_enabled(const struct y35a_gate_state *state, uint32_t bit)
{
  if (state == NULL || !state->valid) return 0;
  return (state->mask & bit) != 0u;
}

static inline int y35a_cmdline_fits_budget(size_t ascii_bytes)
{
  return ascii_bytes <= Y35A_CMDLINE_BUDGET_LIMIT;
}

/* Canonical minimal token: "y35a_g=<lowercase hex>" without the 0x prefix
 * and without leading zeros. Returns bytes written excluding the NUL, or 0
 * when cap is too small or mask has unknown bits. */
static inline size_t y35a_gate_format_bitmap(uint32_t mask, char *out, size_t cap)
{
  static const char hex[] = "0123456789abcdef";
  const size_t prefix_len = sizeof(Y35A_GATE_BITMAP_KEY); /* key + '=' */
  size_t digits = 1u;
  size_t i;
  uint32_t probe;
  if (out == NULL || (mask & ~Y35A_GATE_KNOWN_MASK) != 0u) return 0u;
  probe = mask >> 4;
  while (probe != 0u) {
    ++digits;
    probe >>= 4;
  }
  if (cap < prefix_len + digits + 1u) return 0u;
  for (i = 0; i + 1u < prefix_len; ++i) out[i] = Y35A_GATE_BITMAP_KEY[i];
  out[prefix_len - 1u] = '=';
  for (i = 0; i < digits; ++i) {
    out[prefix_len + digits - 1u - i] = hex[(mask >> (4u * i)) & 0xfu];
  }
  out[prefix_len + digits] = '\0';
  return prefix_len + digits;
}

static inline uint32_t y35a_edgemask_from_raw(uint32_t raw)
{
  if ((raw & ~Y35A_EDGEMASK_ALLOWED_BITS) != 0u) return 0u;
  return raw & Y35A_EDGEMASK_ALLOWED_BITS;
}

#ifdef __cplusplus
}
#endif
#endif
