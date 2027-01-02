/*
 * y35a_live53_bsd_init_wire_v144.h
 *
 * DRAFT. NO_GO_UNVERIFIED_ON_SILICON. hardware_verified = 0. kernel_built = 0.
 * Header-only. Host-mock verification only. Not included by any device image.
 *
 * Wires only the pure-read live-53 path into one bind surface. Every MMIO
 * access is one 32-bit volatile load through y35a_live52_hw_ro_u2_mmio_slot,
 * whose address whitelist is the helper's. There is no store, no write
 * primitive, no heap and no stdio. Summary lines go to a caller callback.
 *
 * Gates. All must be open before any MMIO:
 *   compile  Y35A_LIVE53_WIRE_V144_ENABLE (default 0, only 0 or 1).
 *   boot     y35a_live52_ro=1 and y35a_batt_ro=1, each exactly one
 *            whitespace-delimited token. Duplicates, malformed values, bare
 *            keys and embedded NUL close the gate.
 *   address  GPIO9 IN_OUT 0x01009004 is UNVERIFIED_ON_PD1502 and is refused
 *            unless Y35A_LIVE53_WIRE_ALLOW_UNVERIFIED_GPIO9 is 1 (default 0).
 *
 * Page budget. ml_io_map is injected through y35a_live53_wire_io_map_fn,
 * with signature uintptr_t (uint32_t phys, uint32_t size). At most 16 calls
 * per instance, failed calls included. ml_io_map has no unmap.
 *
 * Earlylog. y35a_live53_wire_earlylog_probe_all reads GPIO38_IN_OUT,
 * QUP4_HW_VERSION and QUP6_HW_VERSION in that order. It passes one
 * NUL-terminated ASCII line per probe to log_line:
 *   Y35A_LIVE53_V144 probe=<name> addr=0x<8 hex> rc=<dec> raw_rc=<dec> value=<0x<8 hex> | NONE>
 * rc is the slot return code. raw_rc is the last code from the injected map
 * and read path. A closed gate still emits three lines, each with value=NONE.
 *
 * Error codes -5725..-5729. -5739 stays reserved.
 */
#ifndef Y35A_LIVE53_BSD_INIT_WIRE_V144_H
#define Y35A_LIVE53_BSD_INIT_WIRE_V144_H

#include <stddef.h>
#include <stdint.h>

#ifndef Y35A_LIVE53_WIRE_V144_ENABLE
#define Y35A_LIVE53_WIRE_V144_ENABLE 0
#endif
#if Y35A_LIVE53_WIRE_V144_ENABLE != 0 && Y35A_LIVE53_WIRE_V144_ENABLE != 1
#error "Y35A_LIVE53_WIRE_V144_ENABLE must be 0 or 1"
#endif

#ifndef Y35A_LIVE53_WIRE_ALLOW_UNVERIFIED_GPIO9
#define Y35A_LIVE53_WIRE_ALLOW_UNVERIFIED_GPIO9 0
#endif
#if Y35A_LIVE53_WIRE_ALLOW_UNVERIFIED_GPIO9 != 0 && Y35A_LIVE53_WIRE_ALLOW_UNVERIFIED_GPIO9 != 1
#error "Y35A_LIVE53_WIRE_ALLOW_UNVERIFIED_GPIO9 must be 0 or 1"
#endif

#define Y35A_LIVE52_HW_RO_U2_ENABLE Y35A_LIVE53_WIRE_V144_ENABLE
#define Y35A_LIVE52_HW_RO_U2_ALLOW_UNVERIFIED_3F 0
#include "y35a_live52_hw_ro_helpers_unified_v2_draft.h"

#define Y35A_LIVE53_WIRE_OK 0
#define Y35A_LIVE53_WIRE_ERR_NULL_ARG (-5725)
#define Y35A_LIVE53_WIRE_ERR_GATED (-5726)
#define Y35A_LIVE53_WIRE_ERR_PAGE_CAP (-5727)
#define Y35A_LIVE53_WIRE_ERR_MAP_FAILED (-5728)
#define Y35A_LIVE53_WIRE_ERR_ADDR_REFUSED (-5729)

#define Y35A_LIVE53_WIRE_MAP_BUDGET 16u
#define Y35A_LIVE53_WIRE_PAGE_SIZE 0x1000u
#define Y35A_LIVE53_WIRE_PAGE_MASK 0x0fffu
#define Y35A_LIVE53_WIRE_KEY_LIVE52 "y35a_live52_ro"
#define Y35A_LIVE53_WIRE_KEY_BATT "y35a_batt_ro"
#define Y35A_LIVE53_WIRE_LINE_MAX 160u
#define Y35A_LIVE53_WIRE_TAG "Y35A_LIVE53_V144"

typedef uintptr_t (*y35a_live53_wire_io_map_fn)(uint32_t phys, uint32_t size);
typedef void (*y35a_live53_wire_log_line_fn)(const char *line);

typedef struct y35a_live53_wire_page {
    uint32_t phys_page;
    uintptr_t va;
} y35a_live53_wire_page_t;

typedef struct y35a_live53_wire {
    int armed;
    int last_raw_rc;
    y35a_live53_wire_io_map_fn map;
    uint32_t map_calls;
    uint32_t page_count;
    y35a_live53_wire_page_t pages[Y35A_LIVE53_WIRE_MAP_BUDGET];
    y35a_live52_hw_ro_u2_gate_t u2_gate;
    y35a_live52_hw_ro_u2_mmio_t mmio;
} y35a_live53_wire_t;

typedef struct y35a_live53_wire_line {
    char text[Y35A_LIVE53_WIRE_LINE_MAX];
    size_t len;
    int overflow;
} y35a_live53_wire_line_t;

static inline int
y35a_live53_wire_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

static inline int
y35a_live53_wire_token_once(const char *args, size_t size, const char *key, size_t key_size)
{
    size_t i = 0u;
    unsigned matches = 0u;

    if (args == NULL) return 0;
    while (i < size) {
        size_t start;
        size_t n;
        size_t j;

        if (args[i] == '\0') return 0;
        if (y35a_live53_wire_space(args[i])) { ++i; continue; }
        start = i;
        while (i < size && !y35a_live53_wire_space(args[i])) {
            if (args[i] == '\0') return 0;
            ++i;
        }
        n = i - start;
        if (n < key_size) continue;
        for (j = 0u; j < key_size && args[start + j] == key[j]; ++j) {}
        if (j != key_size) continue;
        if (n != key_size && args[start + key_size] != '=') continue;
        if (n != key_size + 2u || args[start + key_size] != '=' ||
            args[start + key_size + 1u] != '1' || matches != 0u) return 0;
        ++matches;
    }
    return matches == 1u;
}

static inline int
y35a_live53_wire_bootargs_open(const char *args, size_t size)
{
    if (args == NULL) return 0;
    return y35a_live53_wire_token_once(args, size, Y35A_LIVE53_WIRE_KEY_LIVE52,
                                       sizeof(Y35A_LIVE53_WIRE_KEY_LIVE52) - 1u) &&
           y35a_live53_wire_token_once(args, size, Y35A_LIVE53_WIRE_KEY_BATT,
                                       sizeof(Y35A_LIVE53_WIRE_KEY_BATT) - 1u);
}

static inline int
y35a_live53_wire_addr_allowed(uint32_t addr)
{
    if (addr == Y35A_LIVE52_HW_RO_U2_GPIO38_IN_OUT) return 1;
    if (addr == Y35A_LIVE52_HW_RO_U2_QUP4_HWVER || addr == Y35A_LIVE52_HW_RO_U2_QUP6_HWVER) return 1;
    if (addr == Y35A_LIVE52_HW_RO_U2_GPIO9_IN_OUT) return Y35A_LIVE53_WIRE_ALLOW_UNVERIFIED_GPIO9 == 1;
    return 0;
}

static inline int
y35a_live53_wire_page_va(y35a_live53_wire_t *w, uint32_t phys, uintptr_t *out_va)
{
    uint32_t page = phys & ~Y35A_LIVE53_WIRE_PAGE_MASK;
    uint32_t idx;
    uintptr_t base;

    if (out_va != NULL) *out_va = 0u;
    if (w == NULL || out_va == NULL || w->map == NULL) return Y35A_LIVE53_WIRE_ERR_NULL_ARG;
    for (idx = 0u; idx < w->page_count; ++idx) {
        if (w->pages[idx].phys_page == page) {
            *out_va = w->pages[idx].va + (phys & Y35A_LIVE53_WIRE_PAGE_MASK);
            return Y35A_LIVE53_WIRE_OK;
        }
    }
    if (w->map_calls >= Y35A_LIVE53_WIRE_MAP_BUDGET) return Y35A_LIVE53_WIRE_ERR_PAGE_CAP;
    w->map_calls = w->map_calls + 1u;
    base = w->map(page, Y35A_LIVE53_WIRE_PAGE_SIZE);
    if (base == 0u) return Y35A_LIVE53_WIRE_ERR_MAP_FAILED;
    w->pages[w->page_count].phys_page = page;
    w->pages[w->page_count].va = base;
    w->page_count = w->page_count + 1u;
    *out_va = base + (phys & Y35A_LIVE53_WIRE_PAGE_MASK);
    return Y35A_LIVE53_WIRE_OK;
}

static inline int
y35a_live53_wire_mmio_raw_inner(y35a_live53_wire_t *w, uint32_t addr, uint32_t *out_value)
{
    uintptr_t va = 0u;
    int rc;

    if (w->armed != 1) return Y35A_LIVE53_WIRE_ERR_GATED;
    if ((addr & 3u) != 0u || !y35a_live53_wire_addr_allowed(addr)) return Y35A_LIVE53_WIRE_ERR_ADDR_REFUSED;
    rc = y35a_live53_wire_page_va(w, addr, &va);
    if (rc != Y35A_LIVE53_WIRE_OK) return rc;
    *out_value = *(const volatile uint32_t *)va;
    return Y35A_LIVE53_WIRE_OK;
}

static inline int
y35a_live53_wire_mmio_raw(void *ctx, uint32_t addr, uint32_t *out_value)
{
    y35a_live53_wire_t *w = (y35a_live53_wire_t *)ctx;
    int rc;

    if (out_value != NULL) *out_value = 0u;
    if (w == NULL || out_value == NULL) return Y35A_LIVE53_WIRE_ERR_NULL_ARG;
    rc = y35a_live53_wire_mmio_raw_inner(w, addr, out_value);
    w->last_raw_rc = rc;
    return rc;
}

static inline int
y35a_live53_wire_arm(y35a_live53_wire_t *w, const char *args, size_t size, y35a_live53_wire_io_map_fn map)
{
    uint32_t idx;

    if (w == NULL || map == NULL) return Y35A_LIVE53_WIRE_ERR_NULL_ARG;
    w->armed = 0;
    w->last_raw_rc = Y35A_LIVE53_WIRE_OK;
    w->map = map;
    w->map_calls = 0u;
    w->page_count = 0u;
    for (idx = 0u; idx < Y35A_LIVE53_WIRE_MAP_BUDGET; ++idx) {
        w->pages[idx].phys_page = 0u;
        w->pages[idx].va = 0u;
    }
    w->u2_gate.armed = 0;
    w->mmio.gate = &w->u2_gate;
    w->mmio.raw = y35a_live53_wire_mmio_raw;
    w->mmio.raw_ctx = w;
#if Y35A_LIVE53_WIRE_V144_ENABLE != 1
    (void)args;
    (void)size;
    return Y35A_LIVE53_WIRE_ERR_GATED;
#else
    if (!y35a_live53_wire_bootargs_open(args, size)) return Y35A_LIVE53_WIRE_ERR_GATED;
    w->armed = 1;
    w->u2_gate.armed = 1;
    return Y35A_LIVE53_WIRE_OK;
#endif
}

static inline int
y35a_live53_wire_read_mmio(y35a_live53_wire_t *w, uint32_t addr, uint32_t *out_value)
{
    if (w == NULL || out_value == NULL) return Y35A_LIVE53_WIRE_ERR_NULL_ARG;
    return y35a_live52_hw_ro_u2_mmio_slot(&w->mmio, addr, out_value);
}

static inline void
y35a_live53_wire_line_put(y35a_live53_wire_line_t *line, char c)
{
    if (line->len + 1u >= Y35A_LIVE53_WIRE_LINE_MAX) {
        line->overflow = 1;
        return;
    }
    line->text[line->len] = c;
    line->len = line->len + 1u;
}

static inline void
y35a_live53_wire_line_puts(y35a_live53_wire_line_t *line, const char *s)
{
    while (*s != '\0') {
        y35a_live53_wire_line_put(line, *s);
        s = s + 1;
    }
}

static inline void
y35a_live53_wire_line_hex32(y35a_live53_wire_line_t *line, uint32_t value)
{
    const char *digits = "0123456789abcdef";
    int shift;

    y35a_live53_wire_line_puts(line, "0x");
    for (shift = 28; shift >= 0; shift = shift - 4) {
        y35a_live53_wire_line_put(line, digits[(value >> shift) & 0xfu]);
    }
}

static inline void
y35a_live53_wire_line_int(y35a_live53_wire_line_t *line, int value)
{
    char digits[12];
    size_t count = 0u;
    uint32_t magnitude;

    if (value < 0) {
        y35a_live53_wire_line_put(line, '-');
        magnitude = 0u - (uint32_t)value;
    } else {
        magnitude = (uint32_t)value;
    }
    do {
        digits[count] = (char)('0' + (magnitude % 10u));
        count = count + 1u;
        magnitude = magnitude / 10u;
    } while (magnitude != 0u);
    while (count != 0u) {
        count = count - 1u;
        y35a_live53_wire_line_put(line, digits[count]);
    }
}

static inline int
y35a_live53_wire_earlylog_probe(y35a_live53_wire_t *w, const char *name, uint32_t addr,
                                y35a_live53_wire_log_line_fn log_line)
{
    y35a_live53_wire_line_t line;
    uint32_t value = 0u;
    int rc;

    if (w == NULL || name == NULL || log_line == NULL) return Y35A_LIVE53_WIRE_ERR_NULL_ARG;
    rc = y35a_live53_wire_read_mmio(w, addr, &value);
    line.len = 0u;
    line.overflow = 0;
    y35a_live53_wire_line_puts(&line, Y35A_LIVE53_WIRE_TAG " probe=");
    y35a_live53_wire_line_puts(&line, name);
    y35a_live53_wire_line_puts(&line, " addr=");
    y35a_live53_wire_line_hex32(&line, addr);
    y35a_live53_wire_line_puts(&line, " rc=");
    y35a_live53_wire_line_int(&line, rc);
    y35a_live53_wire_line_puts(&line, " raw_rc=");
    y35a_live53_wire_line_int(&line, w->last_raw_rc);
    y35a_live53_wire_line_puts(&line, " value=");
    if (rc == Y35A_LIVE52_HW_RO_U2_OK) {
        y35a_live53_wire_line_hex32(&line, value);
    } else {
        y35a_live53_wire_line_puts(&line, "NONE");
    }
    line.text[line.len] = '\0';
    if (line.overflow == 0) log_line(line.text);
    return rc;
}

static inline int
y35a_live53_wire_earlylog_probe_all(y35a_live53_wire_t *w, y35a_live53_wire_log_line_fn log_line)
{
    int result = Y35A_LIVE53_WIRE_OK;
    int rc;

    if (w == NULL || log_line == NULL) return Y35A_LIVE53_WIRE_ERR_NULL_ARG;
    rc = y35a_live53_wire_earlylog_probe(w, "GPIO38_IN_OUT", Y35A_LIVE52_HW_RO_U2_GPIO38_IN_OUT, log_line);
    if (result == Y35A_LIVE53_WIRE_OK) result = rc;
    rc = y35a_live53_wire_earlylog_probe(w, "QUP4_HW_VERSION", Y35A_LIVE52_HW_RO_U2_QUP4_HWVER, log_line);
    if (result == Y35A_LIVE53_WIRE_OK) result = rc;
    rc = y35a_live53_wire_earlylog_probe(w, "QUP6_HW_VERSION", Y35A_LIVE52_HW_RO_U2_QUP6_HWVER, log_line);
    if (result == Y35A_LIVE53_WIRE_OK) result = rc;
    return result;
}

#endif
