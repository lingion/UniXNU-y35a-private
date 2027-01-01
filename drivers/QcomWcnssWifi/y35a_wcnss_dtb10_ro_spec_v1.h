/* SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 * y35a_wcnss_dtb10_ro_spec_v1.h
 *
 * Stage-2 metadata-only wiring of the PD1502 DTB10 declarations that the
 * WCNSS / Pronto / SMB358 I2C topology depends on. Every row below was taken
 * from the pinned vendor device tree (e96ad47, DTB10 SHA-256
 * 4b2a7fda53ab9b4a69aa3bf9c1247feb7f767b577612914b353f076b391a8714); the
 * `dt_line` fields point into evidence/dtb10.dts, not into this header.
 *
 * dt_confirmed is 1 for every row: the vendor tree declares it.
 * verified is 0 for every row: no board-level run, register layout read-back,
 * side-effect check, power/clock check, I2C transport check or firmware run
 * has happened on PD1502. Declarations are NOT a safe-register whitelist.
 *
 * The table carries NO MMIO/I2C/IRQ/clock/regulator/SMD callback, NO pointer
 * conversion, NO mapping, NO volatile access and NO write entry point. The
 * only executable helpers are pure boundary predicates over the constants
 * below and a disposition that always answers HOLD. Nothing here issues a
 * hardware transaction.
 *
 * Reuse policy: this is a trimmed WCNSS slice of the independently verified
 * XINGCHI-O spec (y35a_smb358_wcnss_dtb10_ro_spec_v1.h). The numbers and the
 * row order are kept identical; the SMB358 charger, charger-parameter and
 * host-RAM fixture helpers are intentionally NOT copied.
 */
#ifndef Y35A_WCNSS_DTB10_RO_SPEC_V1_H
#define Y35A_WCNSS_DTB10_RO_SPEC_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Evidence status (kept as a struct so callers can read them) ------- */
#define Y35A_WCNSS_DT_CONFIRMED 1u
#define Y35A_WCNSS_DTB10_VERIFIED 0u
#define Y35A_WCNSS_DTB10_SOURCE_SHA256 \
  "4b2a7fda53ab9b4a69aa3bf9c1247feb7f767b577612914b353f076b391a8714"

typedef struct {
  unsigned dt_confirmed;
  unsigned verified;
  unsigned runtime_board_verified;
  unsigned register_layout_verified;
  unsigned read_side_effects_verified;
  unsigned power_clocks_verified;
  unsigned i2c_transport_verified;
  unsigned firmware_running_verified;
} y35a_wcnss_dtb10_evidence_t;

static inline y35a_wcnss_dtb10_evidence_t y35a_wcnss_dtb10_evidence_status(void) {
  y35a_wcnss_dtb10_evidence_t s = {Y35A_WCNSS_DT_CONFIRMED, Y35A_WCNSS_DTB10_VERIFIED,
                                   0, 0, 0, 0, 0, 0};
  return s;
}

/* ---- Fixed identities (DTB10 nodes and aliases) ------------------------ */
#define Y35A_WCNSS_WLAN_COMPATIBLE "qcom,wcnss_wlan"
#define Y35A_WCNSS_PIL_COMPATIBLE "qcom,pil-tz-generic"
#define Y35A_WCNSS_PIL_FIRMWARE_NAME "wcnss"
#define Y35A_WCNSS_PIL_NODE "/soc/qcom,pronto@a21b000"
#define Y35A_WCNSS_BT_ACL_PORT "APPS_RIVA_BT_ACL"
#define Y35A_WCNSS_BT_CMD_PORT "APPS_RIVA_BT_CMD"
#define Y35A_WCNSS_SMD_EDGE 6u
#define Y35A_WCNSS_SMSM_EDGE 6u
#define Y35A_WCNSS_SMP2P_REMOTE_PID 4u
#define Y35A_WCNSS_SMD_IRQ_BITMASK 0x20000u
#define Y35A_WCNSS_SMSM_IRQ_BITMASK 0x80000u
#define Y35A_WCNSS_SMP2P_IRQ_BITMASK 0x40000u
#define Y35A_WCNSS_PIL_PAS_ID 6u
#define Y35A_WCNSS_PIL_SMEM_ID 0x1a6u
#define Y35A_WCNSS_PIL_SYSMON_ID 6u
#define Y35A_WCNSS_PIL_SSCTL_INSTANCE_ID 0x13u
#define Y35A_WCNSS_PIL_PROXY_TIMEOUT_MS 10000u
#define Y35A_WCNSS_PIL_SCM_CORE_CLK_SRC_HZ 80000000u
#define Y35A_WCNSS_PIL_PROXY_UV 1800000u
#define Y35A_WCNSS_PIL_PROXY_UA 18000u
#define Y35A_WCNSS_SMB358_BUS_ALIAS 4u
#define Y35A_WCNSS_SMB358_ADDR7 0x57u
#define Y35A_WCNSS_SMB358_IRQ_GPIO 62u
#define Y35A_WCNSS_SMB358_IRQ_FLAGS 8u

/* ---- Windows (23, half-open [base, base+size); order is an invariant) -- */
/* The 23 entries cover the WLAN reg tuples, the PIL reg, the SMEM reg set,
 * the SMP2P reg and the firmware reserved region. `base + size` never wraps
 * in 64 bits for any row. */
typedef struct {
  const char *name;
  uint64_t base;
  uint64_t size;
  unsigned dt_line;
  unsigned dt_confirmed;
  unsigned verified;
} y35a_wcnss_window_t;

enum { Y35A_WCNSS_WINDOW_COUNT = 23 };

static const y35a_wcnss_window_t Y35A_WCNSS_WINDOWS[Y35A_WCNSS_WINDOW_COUNT] = {
    {"qup_phys_addr",        UINT64_C(0x078b8000), UINT64_C(0x1000),   6923, 1, 0},
    {"bam_phys_addr",        UINT64_C(0x07884000), UINT64_C(0x23f00),  6923, 1, 0},
    {"wcnss_mmio",           UINT64_C(0x0a000000), UINT64_C(0x280000), 6702, 1, 0},
    {"wcnss_fiq",            UINT64_C(0x0b011008), UINT64_C(0x4),      6702, 1, 0},
    {"pronto_phy_base",      UINT64_C(0x0a21b000), UINT64_C(0x3000),   6702, 1, 0},
    {"riva_phy_base",        UINT64_C(0x03204000), UINT64_C(0x100),    6702, 1, 0},
    {"riva_ccu_base",        UINT64_C(0x03200800), UINT64_C(0x200),    6702, 1, 0},
    {"pronto_a2xb_base",     UINT64_C(0x0a100400), UINT64_C(0x200),    6702, 1, 0},
    {"pronto_ccpu_base",     UINT64_C(0x0a205050), UINT64_C(0x200),    6702, 1, 0},
    {"pronto_saw2_base",     UINT64_C(0x0a219000), UINT64_C(0x20),     6702, 1, 0},
    {"wlan_tx_phy_aborts",   UINT64_C(0x0a080488), UINT64_C(0x8),      6702, 1, 0},
    {"wlan_brdg_err_source", UINT64_C(0x0a080fb0), UINT64_C(0x8),      6702, 1, 0},
    {"wlan_tx_status",       UINT64_C(0x0a08040c), UINT64_C(0x8),      6702, 1, 0},
    {"alarms_txctl",         UINT64_C(0x0a0120a8), UINT64_C(0x8),      6702, 1, 0},
    {"alarms_tactl",         UINT64_C(0x0a012448), UINT64_C(0x8),      6702, 1, 0},
    {"pronto_mcu_base",      UINT64_C(0x0a080c00), UINT64_C(0x1),      6702, 1, 0},
    {"qcom,pronto@a21b000",  UINT64_C(0x0a21b000), UINT64_C(0x3000),   8007, 1, 0},
    {"smem",                 UINT64_C(0x86300000), UINT64_C(0x100000), 5593, 1, 0},
    {"irq-reg-base",         UINT64_C(0x0b011008), UINT64_C(0x4),      5593, 1, 0},
    {"aux-mem1",             UINT64_C(0x00060000), UINT64_C(0x8000),   5593, 1, 0},
    {"smem_targ_info_reg",   UINT64_C(0x0193d000), UINT64_C(0x8),      5593, 1, 0},
    {"qcom,smp2p-wcnss",     UINT64_C(0x0b011008), UINT64_C(0x4),       589, 1, 0},
    {"pheripheral_region@0", UINT64_C(0x8bd00000), UINT64_C(0x600000), 8583, 1, 0}
};

/* ---- IRQs (9) ---------------------------------------------------------- */
/* controller 1 is GIC SPI kind 0 and INTID = number + 32; controller 0x48 is
 * TLMM and GPIO62 is NOT a direct GIC INTID. flags=0 has no trigger
 * confirmation, flags=8 is retained raw, and no level/trigger is inferred. */
typedef struct {
  const char *name;
  uint32_t controller;
  uint32_t kind;
  uint32_t number;
  uint32_t flags;
  uint32_t intid;
  unsigned dt_line;
  unsigned dt_confirmed;
  unsigned verified;
} y35a_wcnss_irq_t;

enum { Y35A_WCNSS_IRQ_COUNT = 9 };

static const y35a_wcnss_irq_t Y35A_WCNSS_IRQS[Y35A_WCNSS_IRQ_COUNT] = {
    {"smb358",            0x48, 0, 62,  8, 0,   6944, 1, 0},
    {"qup_irq",           1,    0, 98,  0, 130, 6925, 1, 0},
    {"bam_irq",           1,    0, 238, 0, 270, 6925, 1, 0},
    {"wcnss_wlantx_irq",  1,    0, 145, 0, 177, 6704, 1, 0},
    {"wcnss_wlanrx_irq",  1,    0, 146, 0, 178, 6704, 1, 0},
    {"pil_pronto",        1,    0, 149, 1, 181, 8008, 1, 0},
    {"smd_wcnss",         1,    0, 142, 1, 174, 5619, 1, 0},
    {"smsm_wcnss",        1,    0, 144, 1, 176, 5628, 1, 0},
    {"smp2p_wcnss",       1,    0, 143, 1, 175,  592, 1, 0}
};

/* ---- Clocks (11) ------------------------------------------------------- */
/* Provider IDs are opaque vendor numbers and MUST NOT be mapped to modern
 * mainline enums; 0x0a=rpmcc-8916, 0x42=gcc-8916, 0xd6=cc-debug-8916.
 * WLAN `xo` and PIL `xo` are distinct ids and MUST NOT be merged. No XO or
 * RF rate is inferred: only the PIL `scm_core_clk_src` declares 80000000 Hz. */
typedef struct {
  const char *owner;
  const char *name;
  uint32_t provider;
  uint32_t id;
  unsigned dt_line;
  unsigned dt_confirmed;
  unsigned verified;
} y35a_wcnss_clock_t;

enum { Y35A_WCNSS_CLOCK_COUNT = 11 };

static const y35a_wcnss_clock_t Y35A_WCNSS_CLOCKS[Y35A_WCNSS_CLOCK_COUNT] = {
    {"i2c4", "iface_clk",        0x42, 0x8caa5b4f, 6929, 1, 0},
    {"i2c4", "core_clk",         0x42, 0xd7f40f6f, 6929, 1, 0},
    {"wlan", "xo",               0x0a, 0x0116b76f, 6718, 1, 0},
    {"wlan", "rf_clk",           0x0a, 0x24a30992, 6718, 1, 0},
    {"wlan", "measure",          0xd6, 0x8121ac15, 6718, 1, 0},
    {"wlan", "wcnss_debug",      0x42, 0x709f430b, 6718, 1, 0},
    {"pil",  "xo",               0x0a, 0x89dae6d0, 8012, 1, 0},
    {"pil",  "scm_core_clk",     0x42, 0x00d390d2, 8012, 1, 0},
    {"pil",  "scm_iface_clk",    0x42, 0x94de4919, 8012, 1, 0},
    {"pil",  "scm_bus_clk",      0x42, 0xd4415c9b, 8012, 1, 0},
    {"pil",  "scm_core_clk_src", 0x42, 0x37a21414, 8012, 1, 0}
};

/* ---- Supplies (9) ------------------------------------------------------ */
/* min_raw/max_raw are microvolts EXCEPT voltage_corner=1, which is an
 * ordinal corner vote (8916_s1_corner 1..7) and MUST NOT be folded into uV.
 * Provider constraints and init-voltage are declarations, not measurements;
 * the PIL proxy vote 1800000 uV / 18000 uA is not a power reading. */
typedef struct {
  const char *owner;
  const char *property;
  const char *provider_name;
  uint32_t phandle;
  uint32_t min_raw;
  uint32_t max_raw;
  unsigned voltage_corner;
  unsigned dt_line;
  unsigned dt_confirmed;
  unsigned verified;
} y35a_wcnss_supply_t;

enum { Y35A_WCNSS_SUPPLY_COUNT = 9 };

static const y35a_wcnss_supply_t Y35A_WCNSS_SUPPLIES[Y35A_WCNSS_SUPPLY_COUNT] = {
    {"smb358", "vcc_i2c-supply",           "8916_l5",        0xc1, 1800000, 1800000, 0, 6961, 1, 0},
    {"wlan",   "qcom,pronto-vddmx-supply", "8916_l3",        0xd0,  500000, 1287500, 0, 6706, 1, 0},
    {"wlan",   "qcom,pronto-vddcx-supply", "8916_s1_corner", 0x5a, 1,      7,       1, 6707, 1, 0},
    {"wlan",   "qcom,pronto-vddpx-supply", "8916_l7",        0xbc, 1800000, 1800000, 0, 6708, 1, 0},
    {"wlan",   "qcom,iris-vddxo-supply",   "8916_l7",        0xbc, 1800000, 1800000, 0, 6709, 1, 0},
    {"wlan",   "qcom,iris-vddrfa-supply",  "8916_s3",        0xd1, 1200000, 1300000, 0, 6710, 1, 0},
    {"wlan",   "qcom,iris-vddpa-supply",   "8916_l9",        0xd2, 3300000, 3300000, 0, 6711, 1, 0},
    {"wlan",   "qcom,iris-vdddig-supply",  "8916_l5",        0xc1, 1800000, 1800000, 0, 6712, 1, 0},
    {"pil",    "vdd_pronto_pll-supply",    "8916_l7",        0xbc, 1800000, 1800000, 0, 8009, 1, 0}
};

/* ---- Pinctrl (6 states) ------------------------------------------------ */
/* bias_kind: 0 = bias-disable property, 1 = pull-up, 2 = pull-down.
 * Consecutive pins are exactly the full tuples in DT, not derived wiring. */
typedef struct {
  const char *owner;
  const char *state;
  unsigned phandle;
  unsigned pin_provider;
  unsigned first_pin;
  unsigned pin_count;
  unsigned function;
  unsigned drive_strength;
  unsigned bias_kind;
  unsigned dt_line;
  unsigned dt_confirmed;
  unsigned verified;
} y35a_wcnss_pin_state_t;

enum { Y35A_WCNSS_PIN_STATE_COUNT = 6 };

static const y35a_wcnss_pin_state_t Y35A_WCNSS_PIN_STATES[Y35A_WCNSS_PIN_STATE_COUNT] = {
    {"i2c4",  "i2c_active",         0xe8, 0x3f, 14, 2, 2, 2, 0, 2412, 1, 0},
    {"i2c4",  "i2c_sleep",          0xe9, 0x3f, 14, 2, 2, 2, 0, 2419, 1, 0},
    {"smb358", "default",            0xea, 0x3f, 62, 1, 0, 2, 1, 2433, 1, 0},
    {"wlan",  "wcnss_default",      0xd3, 0x3f, 40, 5, 1, 6, 1, 1553, 1, 0},
    {"wlan",  "wcnss_sleep",        0xd4, 0x3f, 40, 5, 1, 2, 2, 1560, 1, 0},
    {"wlan",  "wcnss_gpio_default", 0xd5, 0x3f, 40, 5, 0, 6, 1, 1574, 1, 0}
};

/* ---- Pure boundary predicates (no I/O, no callback, no pointer escape) -- */
/* Same semantics as the XINGCHI-O xo_range_contains: width must be 1, 2 or 4
 * bytes; the address must be aligned to that width; size and end must be
 * representable and offset+width must fit in size without address wrap. */
static inline int y35a_wcnss_range_contains(uint64_t base, uint64_t size,
                                            uint64_t address, unsigned width) {
  uint64_t offset;
  if (width != 1u && width != 2u && width != 4u) return 0;
  if (size == 0u || base > UINT64_MAX - size) return 0;
  if (address < base || address % width != 0u) return 0;
  offset = address - base;
  if (offset >= size || (uint64_t)width > size - offset) return 0;
  return 1;
}

static inline const y35a_wcnss_window_t *y35a_wcnss_window_at(size_t index) {
  return index < Y35A_WCNSS_WINDOW_COUNT ? &Y35A_WCNSS_WINDOWS[index] : NULL;
}

static inline int y35a_wcnss_window_contains(size_t index, uint64_t address,
                                             unsigned width) {
  const y35a_wcnss_window_t *w = y35a_wcnss_window_at(index);
  return w != NULL && y35a_wcnss_range_contains(w->base, w->size, address, width);
}

/* Metadata-only disposition: NO input can enable a transaction. A legal
 * address inside a window still answers HOLD, because no verified register
 * layout exists and DT windows are not a read whitelist. */
enum {
  Y35A_WCNSS_GATE_CLOSED = -1,
  Y35A_WCNSS_BAD_REQUEST = -2,
  Y35A_WCNSS_HARDWARE_HOLD = -3
};

static inline int y35a_wcnss_hardware_disposition(int present, uint32_t value,
                                                  size_t window, uint64_t address,
                                                  unsigned width) {
  if (present == 0 || value != 1u) return Y35A_WCNSS_GATE_CLOSED;
  if (!y35a_wcnss_window_contains(window, address, width))
    return Y35A_WCNSS_BAD_REQUEST;
  return Y35A_WCNSS_HARDWARE_HOLD;
}

#ifdef __cplusplus
}
#endif
#endif
