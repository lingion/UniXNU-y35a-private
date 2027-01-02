#ifndef Y35A_WCNSS_DXE_PIL_REGS_V2_V144_H
#define Y35A_WCNSS_DXE_PIL_REGS_V2_V144_H

/* Offline register contract v2 for WCNSS DXE channels, PRONTO CCU select and CH_CTRL fields on Y35A (PD1502).
 * Increment on v1 (y35a_wcnss_dxe_pil_regs_v144.h): adds the PRONTO CCU IRQ select, CH_CTRL bit fields,
 * and the four channel CH_CTRL defaults.
 * Source: Linux v6.12 dxe.h macros (WCN36xx_DXE_CH_CTRL_*, channel defaults, WCN36XX_CCU_DXE_INT_SELECT_PRONTO),
 * evaluated by a macro parser in AWS-ZEK (AWS-ZEK-dxe-ctrl-report.md, 2027-01-02).
 * The upstream descriptor comment disagrees with its own macros on 5 fields; the macros are used here.
 * Every value stays UNVERIFIED_ON_PD1502 until the PD1502 driver is shown to use it.
 * No MMIO, no allocator, no floating point, no mutable static.
 * Both gates default to 0. With ENABLE 0 every validator returns Y35A_WCNSS_DXE_PIL_ERR_GATE_CLOSED.
 * MMIO_ENABLE 0 blocks any future MMIO consumer (Y35A_WCNSS_DXE_PIL_ERR_MMIO_GATE).
 * Error mapping for the v2 validators: CCU address mismatch -> ERR_PMU_ADDR; CCU window -> ERR_WINDOW;
 * CH_CTRL default, XTYPE or field conflict -> ERR_TABLE.
 * IRQ flags stay raw 0 (opaque). Upstream requests IRQF_TRIGGER_HIGH, the mainline DTS says LEVEL_HIGH.
 * The PD1502 trigger policy is UNVERIFIED_ON_PD1502 and is not decided here.
 * Shared rails, all UNVERIFIED_ON_PD1502:
 *   CX: MDSS, GCC, USB, MSS.
 *   MX: MSS (mapped to L3 on this board, not L5 or L7).
 *   L5: SDCC1 vdd-io, WCD vdda-h and vdd-pa, SPI USB, SMB358, IRIS vdddig.
 *   L7: USB HSUSB_1p8, MSS vdd_pll, VDDPX, IRIS_VDDXO, PRONTO_PLL.
 * UNVERIFIED_ON_PD1502: CH_CTRL bit semantics, descriptor hardware alignment, PRONTO CCU select effect,
 * ED_INT/DONE_INT naming (mapped to INE_ED/INE_DONE), DXE IRQ SPI 145/146.
 * Passing these validators proves this contract only, never hardware readiness. */

#include <stddef.h>
#include <stdint.h>

#ifndef Y35A_WCNSS_DXE_PIL_REGS_ENABLE
#define Y35A_WCNSS_DXE_PIL_REGS_ENABLE 0
#endif
#ifndef Y35A_WCNSS_DXE_PIL_REGS_MMIO_ENABLE
#define Y35A_WCNSS_DXE_PIL_REGS_MMIO_ENABLE 0
#endif
#if Y35A_WCNSS_DXE_PIL_REGS_ENABLE != 0 && Y35A_WCNSS_DXE_PIL_REGS_ENABLE != 1
#error Y35A_WCNSS_DXE_PIL_REGS_ENABLE_must_be_0_or_1
#endif
#if Y35A_WCNSS_DXE_PIL_REGS_MMIO_ENABLE != 0 && Y35A_WCNSS_DXE_PIL_REGS_MMIO_ENABLE != 1
#error Y35A_WCNSS_DXE_PIL_REGS_MMIO_ENABLE_must_be_0_or_1
#endif

#define Y35A_WCNSS_DXE_PIL_ERR_GATE_CLOSED (-5690)
#define Y35A_WCNSS_DXE_PIL_ERR_NULL (-5691)
#define Y35A_WCNSS_DXE_PIL_ERR_CHANNEL_OFFSET (-5692)
#define Y35A_WCNSS_DXE_PIL_ERR_DESC_SIZE (-5693)
#define Y35A_WCNSS_DXE_PIL_ERR_DESC_ALIGN (-5694)
#define Y35A_WCNSS_DXE_PIL_ERR_PMU_ADDR (-5695)
#define Y35A_WCNSS_DXE_PIL_ERR_SPARE_ADDR (-5696)
#define Y35A_WCNSS_DXE_PIL_ERR_WINDOW (-5697)
#define Y35A_WCNSS_DXE_PIL_ERR_MMIO_GATE (-5698)
#define Y35A_WCNSS_DXE_PIL_ERR_TABLE (-5699)

#if defined(__cplusplus)
#define Y35A_WCNSS_DXE_PIL_ASSERT(c, m) static_assert((c), m)
#else
#define Y35A_WCNSS_DXE_PIL_ASSERT(c, m) _Static_assert((c), m)
#endif

#define Y35A_WCNSS_DXE_BASE 0x0a202000ULL
#define Y35A_WCNSS_DXE_CH_COUNT 4u
#define Y35A_WCNSS_DXE_CH_STEP 0x40u
#define Y35A_WCNSS_DXE_CH_BASE_OFF 0x400u

#define Y35A_WCNSS_DXE_TX_LOW_IDX 0u
#define Y35A_WCNSS_DXE_TX_HIGH_IDX 1u
#define Y35A_WCNSS_DXE_RX_LOW_IDX 2u
#define Y35A_WCNSS_DXE_RX_HIGH_IDX 3u

#define Y35A_WCNSS_DXE_TX_LOW_DMA 0u
#define Y35A_WCNSS_DXE_TX_HIGH_DMA 4u
#define Y35A_WCNSS_DXE_RX_LOW_DMA 1u
#define Y35A_WCNSS_DXE_RX_HIGH_DMA 3u

#define Y35A_WCNSS_DXE_TX_LOW_OFF 0x400u
#define Y35A_WCNSS_DXE_TX_HIGH_OFF 0x500u
#define Y35A_WCNSS_DXE_RX_LOW_OFF 0x440u
#define Y35A_WCNSS_DXE_RX_HIGH_OFF 0x4c0u

#define Y35A_WCNSS_DXE_CH_CTRL_OFF 0x00u
#define Y35A_WCNSS_DXE_CH_STATUS_OFF 0x04u
#define Y35A_WCNSS_DXE_CH_SRC_OFF 0x0cu
#define Y35A_WCNSS_DXE_CH_DEST_OFF 0x14u
#define Y35A_WCNSS_DXE_CH_NEXT_OFF 0x1cu

#define Y35A_WCNSS_DXE_DESC_SIZE 32u
#define Y35A_WCNSS_DXE_DESC_ALIGN 4u

#define Y35A_WCNSS_DXE_TX_SPI 145u
#define Y35A_WCNSS_DXE_RX_SPI 146u
#define Y35A_WCNSS_DXE_TX_INTID 177u
#define Y35A_WCNSS_DXE_RX_INTID 178u
#define Y35A_WCNSS_DXE_IRQ_FLAGS_RAW 0u
#define Y35A_WCNSS_DXE_IRQ_LEVEL_HIGH_UPSTREAM 4u

#define Y35A_WCNSS_PMU_BASE 0x0a21b000ULL
#define Y35A_WCNSS_PMU_SIZE 0x3000ULL
#define Y35A_WCNSS_PMU_CFG_OFF 0x1004u
#define Y35A_WCNSS_PMU_SPARE_OFF 0x1088u
#define Y35A_WCNSS_PMU_CFG_ADDR 0x0a21c004ULL
#define Y35A_WCNSS_PMU_SPARE_ADDR 0x0a21c088ULL

Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_DXE_TX_LOW_OFF == Y35A_WCNSS_DXE_CH_BASE_OFF + Y35A_WCNSS_DXE_TX_LOW_DMA * Y35A_WCNSS_DXE_CH_STEP, "tx_low_offset_formula");
Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_DXE_TX_HIGH_OFF == Y35A_WCNSS_DXE_CH_BASE_OFF + Y35A_WCNSS_DXE_TX_HIGH_DMA * Y35A_WCNSS_DXE_CH_STEP, "tx_high_offset_formula");
Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_DXE_RX_LOW_OFF == Y35A_WCNSS_DXE_CH_BASE_OFF + Y35A_WCNSS_DXE_RX_LOW_DMA * Y35A_WCNSS_DXE_CH_STEP, "rx_low_offset_formula");
Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_DXE_RX_HIGH_OFF == Y35A_WCNSS_DXE_CH_BASE_OFF + Y35A_WCNSS_DXE_RX_HIGH_DMA * Y35A_WCNSS_DXE_CH_STEP, "rx_high_offset_formula");
Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_DXE_TX_INTID == Y35A_WCNSS_DXE_TX_SPI + 32u, "tx_intid_is_spi_plus_32");
Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_DXE_RX_INTID == Y35A_WCNSS_DXE_RX_SPI + 32u, "rx_intid_is_spi_plus_32");
Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_PMU_BASE + Y35A_WCNSS_PMU_CFG_OFF == Y35A_WCNSS_PMU_CFG_ADDR, "pmu_cfg_addr");
Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_PMU_BASE + Y35A_WCNSS_PMU_SPARE_OFF == Y35A_WCNSS_PMU_SPARE_ADDR, "pmu_spare_addr");
Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_PMU_CFG_OFF < Y35A_WCNSS_PMU_SIZE, "pmu_cfg_in_window");
Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_PMU_SPARE_OFF < Y35A_WCNSS_PMU_SIZE, "pmu_spare_in_window");

#define Y35A_WCNSS_PRONTO_CCU_BASE 0x0a204000ULL
#define Y35A_WCNSS_PRONTO_CCU_SIZE 0x2000ULL
#define Y35A_WCNSS_PRONTO_CCU_DXE_INT_SELECT_OFF 0x10dcULL
#define Y35A_WCNSS_PRONTO_CCU_IRQ_SEL 0x0a2050dcULL

Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_PRONTO_CCU_BASE + Y35A_WCNSS_PRONTO_CCU_DXE_INT_SELECT_OFF == Y35A_WCNSS_PRONTO_CCU_IRQ_SEL, "pronto_ccu_irq_sel_addr");
Y35A_WCNSS_DXE_PIL_ASSERT(Y35A_WCNSS_PRONTO_CCU_DXE_INT_SELECT_OFF < Y35A_WCNSS_PRONTO_CCU_SIZE, "pronto_ccu_off_in_window");

#define Y35A_WCNSS_CH_CTRL_EN (1u << 0)
#define Y35A_WCNSS_CH_CTRL_XTYPE_SHIFT 1u
#define Y35A_WCNSS_CH_CTRL_XTYPE_MASK 0x3u
#define Y35A_WCNSS_CH_CTRL_EOP (1u << 3)
#define Y35A_WCNSS_CH_CTRL_BDH (1u << 4)
#define Y35A_WCNSS_CH_CTRL_SIQ (1u << 5)
#define Y35A_WCNSS_CH_CTRL_DIQ (1u << 6)
#define Y35A_WCNSS_CH_CTRL_PIQ (1u << 7)
#define Y35A_WCNSS_CH_CTRL_PDU_REL (1u << 8)
#define Y35A_WCNSS_CH_CTRL_BTHLD_SEL_SHIFT 9u
#define Y35A_WCNSS_CH_CTRL_BTHLD_SEL_MASK 0xfu
#define Y35A_WCNSS_CH_CTRL_PRIO_SHIFT 13u
#define Y35A_WCNSS_CH_CTRL_PRIO_MASK 0x7u
#define Y35A_WCNSS_CH_CTRL_STOP (1u << 16)
#define Y35A_WCNSS_CH_CTRL_INE_ED (1u << 17)
#define Y35A_WCNSS_CH_CTRL_INE_ERR (1u << 18)
#define Y35A_WCNSS_CH_CTRL_INE_DONE (1u << 19)
#define Y35A_WCNSS_CH_CTRL_EDEN (1u << 20)
#define Y35A_WCNSS_CH_CTRL_EDVEN (1u << 21)
#define Y35A_WCNSS_CH_CTRL_SEL_SHIFT 22u
#define Y35A_WCNSS_CH_CTRL_SEL_MASK 0xfu
#define Y35A_WCNSS_CH_CTRL_ENDIANNESS (1u << 26)
#define Y35A_WCNSS_CH_CTRL_ABORT (1u << 27)
#define Y35A_WCNSS_CH_CTRL_DFMT (1u << 28)
#define Y35A_WCNSS_CH_CTRL_BDT_IDX_SHIFT 29u
#define Y35A_WCNSS_CH_CTRL_BDT_IDX_MASK 0x3u
#define Y35A_WCNSS_CH_CTRL_SWAP (1u << 31)

#define Y35A_WCNSS_CH_CTRL_XTYPE_H2H 0u
#define Y35A_WCNSS_CH_CTRL_XTYPE_H2B 2u
#define Y35A_WCNSS_CH_CTRL_XTYPE_B2H 3u

#define Y35A_WCNSS_CH_CTRL_XTYPE_FIELD (Y35A_WCNSS_CH_CTRL_XTYPE_MASK << Y35A_WCNSS_CH_CTRL_XTYPE_SHIFT)
#define Y35A_WCNSS_CH_CTRL_BTHLD_SEL_FIELD (Y35A_WCNSS_CH_CTRL_BTHLD_SEL_MASK << Y35A_WCNSS_CH_CTRL_BTHLD_SEL_SHIFT)
#define Y35A_WCNSS_CH_CTRL_PRIO_FIELD (Y35A_WCNSS_CH_CTRL_PRIO_MASK << Y35A_WCNSS_CH_CTRL_PRIO_SHIFT)
#define Y35A_WCNSS_CH_CTRL_SEL_FIELD (Y35A_WCNSS_CH_CTRL_SEL_MASK << Y35A_WCNSS_CH_CTRL_SEL_SHIFT)

#define Y35A_WCNSS_CH_CTRL_DEFAULT_TX_LOW 0x843e8b4du
#define Y35A_WCNSS_CH_CTRL_DEFAULT_TX_HIGH 0x853ecf4du
#define Y35A_WCNSS_CH_CTRL_DEFAULT_RX_LOW 0x847ead2fu
#define Y35A_WCNSS_CH_CTRL_DEFAULT_RX_HIGH 0x84fed12fu

struct y35a_wcnss_dxe_desc {
    uint32_t ctrl;
    uint32_t fr_len;
    uint32_t src_addr_l;
    uint32_t dst_addr_l;
    uint32_t phy_next_l;
    uint32_t src_addr_h;
    uint32_t dst_addr_h;
    uint32_t phy_next_h;
};

Y35A_WCNSS_DXE_PIL_ASSERT(sizeof(struct y35a_wcnss_dxe_desc) == Y35A_WCNSS_DXE_DESC_SIZE, "dxe_desc_must_be_32_bytes");
Y35A_WCNSS_DXE_PIL_ASSERT(offsetof(struct y35a_wcnss_dxe_desc, ctrl) == 0u, "desc_ctrl_at_0");
Y35A_WCNSS_DXE_PIL_ASSERT(offsetof(struct y35a_wcnss_dxe_desc, fr_len) == 4u, "desc_fr_len_at_4");
Y35A_WCNSS_DXE_PIL_ASSERT(offsetof(struct y35a_wcnss_dxe_desc, src_addr_l) == 8u, "desc_src_l_at_8");
Y35A_WCNSS_DXE_PIL_ASSERT(offsetof(struct y35a_wcnss_dxe_desc, dst_addr_l) == 12u, "desc_dst_l_at_12");
Y35A_WCNSS_DXE_PIL_ASSERT(offsetof(struct y35a_wcnss_dxe_desc, phy_next_l) == 16u, "desc_next_l_at_16");
Y35A_WCNSS_DXE_PIL_ASSERT(offsetof(struct y35a_wcnss_dxe_desc, src_addr_h) == 20u, "desc_src_h_at_20");
Y35A_WCNSS_DXE_PIL_ASSERT(offsetof(struct y35a_wcnss_dxe_desc, dst_addr_h) == 24u, "desc_dst_h_at_24");
Y35A_WCNSS_DXE_PIL_ASSERT(offsetof(struct y35a_wcnss_dxe_desc, phy_next_h) == 28u, "desc_next_h_at_28");

static inline int y35a_wcnss_dxe_pil_regs_gate(void)
{
    return Y35A_WCNSS_DXE_PIL_REGS_ENABLE == 1 ? 0 : Y35A_WCNSS_DXE_PIL_ERR_GATE_CLOSED;
}

static inline int y35a_wcnss_dxe_pil_regs_mmio_gate(void)
{
    int rc = y35a_wcnss_dxe_pil_regs_gate();
    if (rc != 0) {
        return rc;
    }
    return Y35A_WCNSS_DXE_PIL_REGS_MMIO_ENABLE == 1 ? 0 : Y35A_WCNSS_DXE_PIL_ERR_MMIO_GATE;
}

static inline int y35a_wcnss_dxe_pil_regs_check_channel(uint32_t index, uint32_t offset)
{
    uint32_t expect = 0u;
    int rc = y35a_wcnss_dxe_pil_regs_gate();
    if (rc != 0) {
        return rc;
    }
    switch (index) {
    case Y35A_WCNSS_DXE_TX_LOW_IDX:
        expect = Y35A_WCNSS_DXE_TX_LOW_OFF;
        break;
    case Y35A_WCNSS_DXE_TX_HIGH_IDX:
        expect = Y35A_WCNSS_DXE_TX_HIGH_OFF;
        break;
    case Y35A_WCNSS_DXE_RX_LOW_IDX:
        expect = Y35A_WCNSS_DXE_RX_LOW_OFF;
        break;
    case Y35A_WCNSS_DXE_RX_HIGH_IDX:
        expect = Y35A_WCNSS_DXE_RX_HIGH_OFF;
        break;
    default:
        return Y35A_WCNSS_DXE_PIL_ERR_TABLE;
    }
    return offset == expect ? 0 : Y35A_WCNSS_DXE_PIL_ERR_CHANNEL_OFFSET;
}

static inline int y35a_wcnss_dxe_pil_regs_check_desc_layout(size_t size, size_t align)
{
    int rc = y35a_wcnss_dxe_pil_regs_gate();
    if (rc != 0) {
        return rc;
    }
    if (size != Y35A_WCNSS_DXE_DESC_SIZE) {
        return Y35A_WCNSS_DXE_PIL_ERR_DESC_SIZE;
    }
    if (align < Y35A_WCNSS_DXE_DESC_ALIGN || (align & (align - 1u)) != 0u) {
        return Y35A_WCNSS_DXE_PIL_ERR_DESC_ALIGN;
    }
    return 0;
}

static inline int y35a_wcnss_dxe_pil_regs_check_desc_ptr(const void *desc)
{
    int rc = y35a_wcnss_dxe_pil_regs_gate();
    if (rc != 0) {
        return rc;
    }
    if (desc == NULL) {
        return Y35A_WCNSS_DXE_PIL_ERR_NULL;
    }
    if (((uintptr_t)desc % Y35A_WCNSS_DXE_DESC_ALIGN) != 0u) {
        return Y35A_WCNSS_DXE_PIL_ERR_DESC_ALIGN;
    }
    return 0;
}

static inline int y35a_wcnss_dxe_pil_regs_check_pmu(uint64_t base, uint64_t size, uint64_t cfg, uint64_t spare)
{
    int rc = y35a_wcnss_dxe_pil_regs_gate();
    if (rc != 0) {
        return rc;
    }
    if (size != Y35A_WCNSS_PMU_SIZE) {
        return Y35A_WCNSS_DXE_PIL_ERR_WINDOW;
    }
    if (base != Y35A_WCNSS_PMU_BASE) {
        return Y35A_WCNSS_DXE_PIL_ERR_PMU_ADDR;
    }
    if (cfg != Y35A_WCNSS_PMU_CFG_ADDR) {
        return Y35A_WCNSS_DXE_PIL_ERR_PMU_ADDR;
    }
    if (spare != Y35A_WCNSS_PMU_SPARE_ADDR) {
        return Y35A_WCNSS_DXE_PIL_ERR_SPARE_ADDR;
    }
    return 0;
}

static inline int y35a_wcnss_dxe_pil_regs_mmio_allowed(void)
{
    return y35a_wcnss_dxe_pil_regs_mmio_gate();
}

static inline uint32_t y35a_wcnss_ch_ctrl_field(uint32_t value, uint32_t shift, uint32_t mask)
{
    return (value >> shift) & mask;
}

static inline int y35a_wcnss_dxe_pil_regs_check_ch_ctrl_fields(void)
{
    uint32_t masks[16];
    uint32_t acc = 0u;
    size_t idx = 0u;
    size_t count = 0u;
    int rc = y35a_wcnss_dxe_pil_regs_gate();
    if (rc != 0) {
        return rc;
    }
    masks[count++] = Y35A_WCNSS_CH_CTRL_EN;
    masks[count++] = Y35A_WCNSS_CH_CTRL_EOP;
    masks[count++] = Y35A_WCNSS_CH_CTRL_DIQ;
    masks[count++] = Y35A_WCNSS_CH_CTRL_SIQ;
    masks[count++] = Y35A_WCNSS_CH_CTRL_PDU_REL;
    masks[count++] = Y35A_WCNSS_CH_CTRL_INE_ED;
    masks[count++] = Y35A_WCNSS_CH_CTRL_INE_ERR;
    masks[count++] = Y35A_WCNSS_CH_CTRL_INE_DONE;
    masks[count++] = Y35A_WCNSS_CH_CTRL_EDEN;
    masks[count++] = Y35A_WCNSS_CH_CTRL_EDVEN;
    masks[count++] = Y35A_WCNSS_CH_CTRL_ENDIANNESS;
    masks[count++] = Y35A_WCNSS_CH_CTRL_SWAP;
    masks[count++] = Y35A_WCNSS_CH_CTRL_XTYPE_FIELD;
    masks[count++] = Y35A_WCNSS_CH_CTRL_BTHLD_SEL_FIELD;
    masks[count++] = Y35A_WCNSS_CH_CTRL_PRIO_FIELD;
    masks[count++] = Y35A_WCNSS_CH_CTRL_SEL_FIELD;
    for (idx = 0u; idx < count; idx++) {
        if ((acc & masks[idx]) != 0u) {
            return Y35A_WCNSS_DXE_PIL_ERR_TABLE;
        }
        acc |= masks[idx];
    }
    return 0;
}

static inline int y35a_wcnss_dxe_pil_regs_check_ch_ctrl(uint32_t index, uint32_t value)
{
    uint32_t expect = 0u;
    uint32_t xtype = 0u;
    int rc = y35a_wcnss_dxe_pil_regs_check_ch_ctrl_fields();
    if (rc != 0) {
        return rc;
    }
    switch (index) {
    case Y35A_WCNSS_DXE_TX_LOW_IDX:
        expect = Y35A_WCNSS_CH_CTRL_DEFAULT_TX_LOW;
        xtype = Y35A_WCNSS_CH_CTRL_XTYPE_H2B;
        break;
    case Y35A_WCNSS_DXE_TX_HIGH_IDX:
        expect = Y35A_WCNSS_CH_CTRL_DEFAULT_TX_HIGH;
        xtype = Y35A_WCNSS_CH_CTRL_XTYPE_H2B;
        break;
    case Y35A_WCNSS_DXE_RX_LOW_IDX:
        expect = Y35A_WCNSS_CH_CTRL_DEFAULT_RX_LOW;
        xtype = Y35A_WCNSS_CH_CTRL_XTYPE_B2H;
        break;
    case Y35A_WCNSS_DXE_RX_HIGH_IDX:
        expect = Y35A_WCNSS_CH_CTRL_DEFAULT_RX_HIGH;
        xtype = Y35A_WCNSS_CH_CTRL_XTYPE_B2H;
        break;
    default:
        return Y35A_WCNSS_DXE_PIL_ERR_TABLE;
    }
    if (value != expect) {
        return Y35A_WCNSS_DXE_PIL_ERR_TABLE;
    }
    if (y35a_wcnss_ch_ctrl_field(value, Y35A_WCNSS_CH_CTRL_XTYPE_SHIFT, Y35A_WCNSS_CH_CTRL_XTYPE_MASK) != xtype) {
        return Y35A_WCNSS_DXE_PIL_ERR_TABLE;
    }
    return 0;
}

static inline int y35a_wcnss_dxe_pil_regs_check_pronto_ccu(uint64_t ccu_base, uint64_t ccu_size, uint64_t irq_sel)
{
    int rc = y35a_wcnss_dxe_pil_regs_gate();
    if (rc != 0) {
        return rc;
    }
    if (ccu_size != Y35A_WCNSS_PRONTO_CCU_SIZE) {
        return Y35A_WCNSS_DXE_PIL_ERR_WINDOW;
    }
    if (ccu_base != Y35A_WCNSS_PRONTO_CCU_BASE) {
        return Y35A_WCNSS_DXE_PIL_ERR_PMU_ADDR;
    }
    if (ccu_base + Y35A_WCNSS_PRONTO_CCU_DXE_INT_SELECT_OFF != irq_sel) {
        return Y35A_WCNSS_DXE_PIL_ERR_PMU_ADDR;
    }
    return 0;
}

#endif
