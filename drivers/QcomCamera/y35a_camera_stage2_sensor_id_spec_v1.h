/*
 * y35a_camera_stage2_sensor_id_spec_v1.h
 *
 * Camera Stage-2 sensor-ID readiness: the pre-power truth table for the
 * three PD1502 camera candidates named by the vendor device tree
 * (samsung_s5k3m2xx @0x5a, truly_s5k5e2 @0x20, truly_cm9461 @0x6c).
 *
 * Every value below is transcribed from the vendor DTB text
 *   /Volumes/Mobile/unixnu-research/evidence/y35a-20261102/dtb10-stock.dts
 * (8699 lines, SHA-256 4b2a7fda53ab9b4a69aa3bf9c1247feb7f767b577612914b353f076b391a8714),
 * the same file KIMITK-J and XINGCHI-K used. Line numbers in the comments are
 * lines of that text. Nothing here is guessed.
 *
 * This header is a specification only. It contains no register write, no
 * clock or power control, no interrupt ack and no bus access of any kind.
 * Every attestation stays 0: the three sensors are NOT identified, the CCI
 * clock is NOT ready, sensor power is NOT ready and the device tree is NOT
 * verified against silicon. The ID-read gate below therefore refuses by
 * default and can only be opened by a caller that supplies real evidence.
 *
 * Two things the device tree does NOT carry, and which stay UNVERIFIED:
 *   1. sensor chip-ID registers and expected values (dtb10 has none);
 *   2. GPIO drive polarity semantics. The tree only gives numeric
 *      qcom,gpio-req-tbl-flags and a power-sequence cfg value; the
 *      meaning of those numbers is a driver convention, not a DT fact.
 */
#ifndef Y35A_CAMERA_STAGE2_SENSOR_ID_SPEC_V1_H
#define Y35A_CAMERA_STAGE2_SENSOR_ID_SPEC_V1_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Provenance tags                                                     */
/* ------------------------------------------------------------------ */
#define Y35A_CAM2_PROV_PD1502_DT 1u /* read from dtb10-stock.dts text */
#define Y35A_CAM2_PROV_UNVERIFIED 0u /* no PD1502 source at all        */

/* ------------------------------------------------------------------ */
/* Attestation: all zero. These are the live facts as of this task.    */
/* ------------------------------------------------------------------ */
#define Y35A_CAM2_SENSOR_VERIFIED 0u
#define Y35A_CAM2_CCI_CLK_READY 0u
#define Y35A_CAM2_SENSOR_POWER_READY 0u
#define Y35A_CAM2_DT_VERIFIED 0u

/* ------------------------------------------------------------------ */
/* Shared PD1502_DT facts                                              */
/* ------------------------------------------------------------------ */

/* dtb10-stock.dts:5173 qcom,gcc@1800000 phandle 0x42, #clock-cells 1.
 * dtb10-stock.dts:768  msm_gpio controller phandle 0x48, #gpio-cells 2. */
#define Y35A_CAM2_GCC_PHANDLE 0x42u
#define Y35A_CAM2_GPIO_PHANDLE 0x48u
#define Y35A_CAM2_PINCTRL_PHANDLE 0x3fu

/* dtb10-stock.dts:2675-2677 qcom,cci@1b0c000 clock block. */
#define Y35A_CAM2_CCI_SRC_CLK_ID 0x822f3d97u
#define Y35A_CAM2_CCI_AHB_CLK_ID 0xa81c11bau
#define Y35A_CAM2_CCI_CLK_ID 0xb7dd8824u
#define Y35A_CAM2_CAMSS_TOP_AHB_CLK_ID 0x4e814a78u
#define Y35A_CAM2_CAMSS_AHB_CLK_ID 0x9894b414u
#define Y35A_CAM2_CCI_SRC_CLK_HZ 0x124f800u /* 19,200,000 */
#define Y35A_CAM2_CCI_AHB_CLK_HZ 0x4c4b400u /* 80,000,000 */
#define Y35A_CAM2_CCI_CLK_HZ 0x0u

/* dtb10-stock.dts:2791/2862/2958/2997/3031 sensor clock IDs. */
#define Y35A_CAM2_REAR_CAM_SRC_CLK_ID 0x266b3853u
#define Y35A_CAM2_REAR_CAM_CLK_ID 0x80902debu
#define Y35A_CAM2_FRONT_CAM_SRC_CLK_ID 0xa73cad0cu
#define Y35A_CAM2_FRONT_CAM_CLK_ID 0x5002d85fu

/* dtb10-stock.dts:2788/2859/2955 sensor_cam_mclk cfg value. */
#define Y35A_CAM2_MCLK_HZ 0x16c6140u /* 23,880,000 */

/* dtb10-stock.dts:2672-2673 CCI pinmux and gpio table. */
#define Y35A_CAM2_CCI_PIN_DATA0 0x1du /* 29 */
#define Y35A_CAM2_CCI_PIN_CLK0 0x1eu /* 30 */
#define Y35A_CAM2_CCI_PIN_FUNC 0x01u

/* dtb10-stock.dts:2669 CCI window, 2671 interrupt. */
#define Y35A_CAM2_CCI_PA 0x01b0c000u
#define Y35A_CAM2_CCI_LEN 0x00001000u
#define Y35A_CAM2_CCI_IRQ 0x32u

/* dtb10-stock.dts:2669-2670 CCI hardware timing blocks (i2c_*_mode). */
typedef struct {
    const char *name;   /* "qcom,i2c_standard_mode" ... */
    uint16_t thigh;
    uint16_t tlow;
    uint16_t tsu_sto;
    uint16_t tsu_sta;
    uint16_t thd_dat;
    uint16_t thd_sta;
    uint16_t tbuf;
    uint16_t scl_stretch_en;
    uint16_t trdhld;
    uint16_t tsp;
} y35a_cam2_cci_timing_t;

static const y35a_cam2_cci_timing_t y35a_cam2_cci_timings[] = {
    /* dtb10-stock.dts:2686-2697 */
    {"qcom,i2c_standard_mode", 0x4e, 0x72, 0x1c, 0x1c, 0x0a, 0x4d,
     0x76, 0x00, 0x06, 0x01},
    /* dtb10-stock.dts:2700-2711 */
    {"qcom,i2c_fast_mode", 0x14, 0x1c, 0x15, 0x15, 0x0d, 0x12,
     0x20, 0x00, 0x06, 0x03},
    /* dtb10-stock.dts:2714-2725 */
    {"qcom,i2c_custom_mode", 0x0f, 0x1c, 0x15, 0x15, 0x0d, 0x12,
     0x19, 0x01, 0x06, 0x03},
};

#define Y35A_CAM2_CCI_TIMING_COUNT \
    (sizeof(y35a_cam2_cci_timings) / sizeof(y35a_cam2_cci_timings[0]))

/* ------------------------------------------------------------------ */
/* Regulators referenced by the camera nodes (PD1502_DT)               */
/* ------------------------------------------------------------------ */
typedef struct {
    const char *name;      /* regulator-name in dtb10 */
    uint32_t phandle;      /* phandle of the regulator node */
    uint32_t min_uv;
    uint32_t max_uv;
    uint32_t init_uv;
    uint32_t node_line;    /* dtb10 line of the regulator-name property */
} y35a_cam2_regulator_t;

static const y35a_cam2_regulator_t y35a_cam2_regulators[] = {
    /* dtb10-stock.dts:5783-5792 rpm-regulator-ldoa2 / regulator-l2 */
    {"8916_l2", 0x43u, 0x124f80u, 0x124f80u, 0x124f80u, 5785u},
    /* dtb10-stock.dts:5885-5894 rpm-regulator-ldoa6 / regulator-l6 */
    {"8916_l6", 0x49u, 0x1b7740u, 0x1b7740u, 0x1b7740u, 5887u},
    /* dtb10-stock.dts:5989-5998 rpm-regulator-ldoa10 / regulator-l10 */
    {"8916_l10", 0x4au, 0x2932e0u, 0x2ab980u, 0x2932e0u, 5991u},
};

#define Y35A_CAM2_REGULATOR_COUNT \
    (sizeof(y35a_cam2_regulators) / sizeof(y35a_cam2_regulators[0]))

/* gdsc supplies used by CSID / VFE / JPEG / CPP (PD1502_DT). */
typedef struct {
    const char *name;
    uint32_t phandle;
    uint32_t reg;
    uint32_t node_line;
} y35a_cam2_gdsc_t;

static const y35a_cam2_gdsc_t y35a_cam2_gdscs[] = {
    /* dtb10-stock.dts:3086-3093 qcom,gdsc@1858034 gdsc_vfe */
    {"gdsc_vfe", 0x44u, 0x1858034u, 3088u},
    /* dtb10-stock.dts:3077-3084 qcom,gdsc@185701c gdsc_jpeg */
    {"gdsc_jpeg", 0x45u, 0x185701cu, 3079u},
};

#define Y35A_CAM2_GDSC_COUNT \
    (sizeof(y35a_cam2_gdscs) / sizeof(y35a_cam2_gdscs[0]))

/* ------------------------------------------------------------------ */
/* Per-sensor tables                                                   */
/* ------------------------------------------------------------------ */
typedef struct {
    const char *name;   /* qcom,cam-vreg-name entry */
    uint32_t min_uv;
    uint32_t max_uv;
    uint32_t op_mode_ua;
    uint32_t supply_phandle; /* 0 = node gives no supply phandle */
    uint32_t line;      /* dtb10 line of qcom,cam-vreg-name */
} y35a_cam2_vreg_t;

typedef struct {
    const char *label;  /* qcom,gpio-req-tbl-label entry */
    uint8_t pin;        /* qcom,gpio-req-tbl entry 1 */
    uint8_t flags;      /* qcom,gpio-req-tbl entry 2 (convention, UNVERIFIED) */
    uint8_t role;       /* Y35A_CAM2_ROLE_* */
    uint32_t line;      /* dtb10 line of qcom,gpio-req-tbl-label */
} y35a_cam2_gpio_t;

#define Y35A_CAM2_ROLE_MCLK 0u
#define Y35A_CAM2_ROLE_RESET 1u
#define Y35A_CAM2_ROLE_STANDBY 2u
#define Y35A_CAM2_ROLE_VANA 3u
#define Y35A_CAM2_ROLE_VDIG 4u
#define Y35A_CAM2_ROLE_VIO 5u

typedef struct {
    const char *type;   /* qcom,cam-power-seq-type entry */
    const char *val;    /* qcom,cam-power-seq-val entry */
    uint32_t cfg_val;   /* qcom,cam-power-seq-cfg-val entry */
    uint32_t delay_ms;  /* qcom,cam-power-seq-delay entry (unit UNVERIFIED) */
    uint32_t line;      /* dtb10 line of qcom,cam-power-seq-type */
} y35a_cam2_pwrseq_t;

typedef struct {
    const char *name;   /* pinctrl-names entry */
    uint32_t phandle;   /* pinctrl-0 / pinctrl-1 entry */
    uint32_t line;      /* dtb10 line of pinctrl-N */
} y35a_cam2_pinctrl_t;

typedef struct {
    const char *name;       /* qcom,eeprom-name, PD1502_DT */
    const char *eeprom_node;/* dtb10 node name */
    const char *camera_node;/* "" when no qcom,camera node references it */
    uint8_t slot;           /* 0 rear, 1 front; from qcom,camera */
    uint8_t eeprom_reg;     /* first cell of reg = */
    uint8_t slave_addr7;    /* qcom,slave-addr */
    uint8_t cci_master;     /* qcom,cci-master, all 0 on PD1502 */
    uint8_t csi_lane_mask;  /* qcom,csi-lane-mask */
    uint16_t csi_lane_assign;
    uint32_t mclk_hz;
    uint8_t has_mclk_prop;  /* qcom,mclk-23880000 present */
    uint8_t isolated;       /* 1 when no camera node references it */
    uint32_t node_line;     /* dtb10 line of the eeprom node */
    uint32_t cam_src_clk_id;
    uint32_t cam_clk_id;
    const y35a_cam2_vreg_t *vregs;
    uint8_t vreg_count;
    const y35a_cam2_gpio_t *gpios;
    uint8_t gpio_count;
    const y35a_cam2_pwrseq_t *seq;
    uint8_t seq_count;
    const y35a_cam2_pinctrl_t *pinctrl;
    uint8_t pinctrl_count;
    uint8_t verified;       /* always Y35A_CAM2_SENSOR_VERIFIED (0) */
} y35a_cam2_sensor_t;

/* ---- samsung_s5k3m2xx, qcom,eeprom@0, dtb10:2737-2795 ---- */
static const y35a_cam2_vreg_t y35a_cam2_vregs_s5k3m2xx[] = {
    /* 2767-2770: cam_vio 0 / 0 / op 0, cam_vaf 2.8 V / 80 mA */
    {"cam_vio", 0x00000000u, 0x00000000u, 0x00000000u, 0x49u, 2767u},
    {"cam_vaf", 0x2ab980u, 0x2ab980u, 0x13880u, 0x4au, 2767u},
};

static const y35a_cam2_gpio_t y35a_cam2_gpios_s5k3m2xx[] = {
    /* 2775-2783 */
    {"CAMIF_MCLK", 0x1au, 0x01u, Y35A_CAM2_ROLE_MCLK, 2783u},
    {"CAM_RESET1", 0x23u, 0x00u, Y35A_CAM2_ROLE_RESET, 2783u},
    {"CAM_STANDBY", 0x22u, 0x00u, Y35A_CAM2_ROLE_STANDBY, 2783u},
    {"CAM_VANA", 0x34u, 0x00u, Y35A_CAM2_ROLE_VANA, 2783u},
    {"CAM_VDIG", 0x01u, 0x00u, Y35A_CAM2_ROLE_VDIG, 2783u},
    {"CAM_VIO", 0x10u, 0x00u, Y35A_CAM2_ROLE_VIO, 2783u},
};

static const y35a_cam2_pwrseq_t y35a_cam2_seq_s5k3m2xx[] = {
    /* 2786-2789: vio, vdig, vana, mclk, reset; 5 ms each */
    {"sensor_gpio", "sensor_gpio_vio", 0x01u, 0x05u, 2786u},
    {"sensor_gpio", "sensor_gpio_vdig", 0x01u, 0x05u, 2786u},
    {"sensor_gpio", "sensor_gpio_vana", 0x01u, 0x05u, 2786u},
    {"sensor_clk", "sensor_cam_mclk", 0x16c6140u, 0x05u, 2786u},
    {"sensor_gpio", "sensor_gpio_reset", 0x01u, 0x05u, 2786u},
};

static const y35a_cam2_pinctrl_t y35a_cam2_pinctrl_s5k3m2xx[] = {
    /* 2772-2774: cam_default 0x4b 0x4c, cam_suspend 0x4d 0x4e */
    {"cam_default", 0x4bu, 2773u},
    {"cam_default", 0x4cu, 2773u},
    {"cam_suspend", 0x4du, 2774u},
    {"cam_suspend", 0x4eu, 2774u},
};

/* ---- truly_cm9461, qcom,eeprom@6d, dtb10:2797-2865 ---- */
static const y35a_cam2_vreg_t y35a_cam2_vregs_cm9461[] = {
    /* 2838-2842: vana 2.85 V, vdig 1.2 V, vio 1.8 V, vaf 0.28 V; 100 mA */
    {"cam_vana", 0x2b7cd0u, 0x2b7cd0u, 0x186a0u, 0x00u, 2838u},
    {"cam_vdig", 0x124f80u, 0x124f80u, 0x186a0u, 0x00u, 2838u},
    {"cam_vio", 0x1b7740u, 0x1b7740u, 0x186a0u, 0x00u, 2838u},
    {"cam_vaf", 0x445c0u, 0x445c0u, 0x186a0u, 0x00u, 2838u},
};

static const y35a_cam2_gpio_t y35a_cam2_gpios_cm9461[] = {
    /* 2846-2856 */
    {"CAMIF_MCLK", 0x1au, 0x01u, Y35A_CAM2_ROLE_MCLK, 2856u},
    {"CAM_RESET1", 0x23u, 0x00u, Y35A_CAM2_ROLE_RESET, 2856u},
    {"CAM_VANA", 0x34u, 0x00u, Y35A_CAM2_ROLE_VANA, 2856u},
    {"CAM_VDIG", 0x01u, 0x00u, Y35A_CAM2_ROLE_VDIG, 2856u},
    {"CAM_VIO", 0x10u, 0x00u, Y35A_CAM2_ROLE_VIO, 2856u},
    {"CAM_STANDBY", 0x22u, 0x00u, Y35A_CAM2_ROLE_STANDBY, 2856u},
};

static const y35a_cam2_pwrseq_t y35a_cam2_seq_cm9461[] = {
    /* 2857-2860: vio, vana, vdig, mclk, standby, reset; 1/1/1/5/5/10 ms */
    {"sensor_gpio", "sensor_gpio_vio", 0x01u, 0x01u, 2857u},
    {"sensor_gpio", "sensor_gpio_vana", 0x01u, 0x01u, 2857u},
    {"sensor_gpio", "sensor_gpio_vdig", 0x01u, 0x01u, 2857u},
    {"sensor_clk", "sensor_cam_mclk", 0x16c6140u, 0x05u, 2857u},
    {"sensor_gpio", "sensor_gpio_standby", 0x01u, 0x05u, 2857u},
    {"sensor_gpio", "sensor_gpio_reset", 0x01u, 0x0au, 2857u},
};

static const y35a_cam2_pinctrl_t y35a_cam2_pinctrl_cm9461[] = {
    /* 2843-2845: cam_default 0x4b 0x4c, cam_suspend 0x4d 0x4e */
    {"cam_default", 0x4bu, 2844u},
    {"cam_default", 0x4cu, 2844u},
    {"cam_suspend", 0x4du, 2845u},
    {"cam_suspend", 0x4eu, 2845u},
};

/* ---- truly_s5k5e2, qcom,eeprom@2, dtb10:2866-2962 ---- */
static const y35a_cam2_vreg_t y35a_cam2_vregs_s5k5e2[] = {
    /* 2933-2937: vdig 1.2 V, vana 2.8 V; 100 mA */
    {"cam_vdig", 0x124f80u, 0x124f80u, 0x186a0u, 0x00u, 2933u},
    {"cam_vana", 0x2ab980u, 0x2ab980u, 0x186a0u, 0x00u, 2933u},
};

static const y35a_cam2_gpio_t y35a_cam2_gpios_s5k5e2[] = {
    /* 2942-2952 */
    {"CAMIF_MCLK", 0x1bu, 0x01u, Y35A_CAM2_ROLE_MCLK, 2952u},
    {"CAM_RESET", 0x1cu, 0x00u, Y35A_CAM2_ROLE_RESET, 2952u},
    {"CAM_STANDBY", 0x21u, 0x00u, Y35A_CAM2_ROLE_STANDBY, 2952u},
    {"CAM_VANA1", 0x34u, 0x00u, Y35A_CAM2_ROLE_VANA, 2952u},
    {"CAM_VDIG1", 0x11u, 0x00u, Y35A_CAM2_ROLE_VDIG, 2952u},
    {"CAM_VIO", 0x10u, 0x00u, Y35A_CAM2_ROLE_VIO, 2952u},
};

static const y35a_cam2_pwrseq_t y35a_cam2_seq_s5k5e2[] = {
    /* 2953-2956: vio, vdig, vana, mclk, reset, standby; 5/5/5/5/10/10 ms */
    {"sensor_gpio", "sensor_gpio_vio", 0x01u, 0x05u, 2953u},
    {"sensor_gpio", "sensor_gpio_vdig", 0x01u, 0x05u, 2953u},
    {"sensor_gpio", "sensor_gpio_vana", 0x01u, 0x05u, 2953u},
    {"sensor_clk", "sensor_cam_mclk", 0x16c6140u, 0x05u, 2953u},
    {"sensor_gpio", "sensor_gpio_reset", 0x01u, 0x0au, 2953u},
    {"sensor_gpio", "sensor_gpio_standby", 0x01u, 0x0au, 2953u},
};

static const y35a_cam2_pinctrl_t y35a_cam2_pinctrl_s5k5e2[] = {
    /* 2939-2941: cam_default 0x4f 0x50, cam_suspend 0x51 0x52 */
    {"cam_default", 0x4fu, 2940u},
    {"cam_default", 0x50u, 2940u},
    {"cam_suspend", 0x51u, 2941u},
    {"cam_suspend", 0x52u, 2941u},
};

/* ------------------------------------------------------------------ */
/* The three PD1502 camera candidates                                  */
/* ------------------------------------------------------------------ */
static const y35a_cam2_sensor_t y35a_cam2_sensors[] = {
    {
        "samsung_s5k3m2xx", "qcom,eeprom@0", "qcom,camera@0",
        0u, 0x5au, 0x5au, 0x00u, 0x1fu, 0x4320u, 0x16c6140u, 1u, 0u,
        2737u, 0x266b3853u, 0x80902debu,
        y35a_cam2_vregs_s5k3m2xx,
        (uint8_t)(sizeof(y35a_cam2_vregs_s5k3m2xx) / sizeof(y35a_cam2_vregs_s5k3m2xx[0])),
        y35a_cam2_gpios_s5k3m2xx,
        (uint8_t)(sizeof(y35a_cam2_gpios_s5k3m2xx) / sizeof(y35a_cam2_gpios_s5k3m2xx[0])),
        y35a_cam2_seq_s5k3m2xx,
        (uint8_t)(sizeof(y35a_cam2_seq_s5k3m2xx) / sizeof(y35a_cam2_seq_s5k3m2xx[0])),
        y35a_cam2_pinctrl_s5k3m2xx,
        (uint8_t)(sizeof(y35a_cam2_pinctrl_s5k3m2xx) / sizeof(y35a_cam2_pinctrl_s5k3m2xx[0])),
        Y35A_CAM2_SENSOR_VERIFIED,
    },
    {
        "truly_cm9461", "qcom,eeprom@6d", "",
        0u, 0x6du, 0x6cu, 0x00u, 0x1fu, 0x4320u, 0x16c6140u, 1u, 1u,
        2797u, 0x266b3853u, 0x80902debu,
        y35a_cam2_vregs_cm9461,
        (uint8_t)(sizeof(y35a_cam2_vregs_cm9461) / sizeof(y35a_cam2_vregs_cm9461[0])),
        y35a_cam2_gpios_cm9461,
        (uint8_t)(sizeof(y35a_cam2_gpios_cm9461) / sizeof(y35a_cam2_gpios_cm9461[0])),
        y35a_cam2_seq_cm9461,
        (uint8_t)(sizeof(y35a_cam2_seq_cm9461) / sizeof(y35a_cam2_seq_cm9461[0])),
        y35a_cam2_pinctrl_cm9461,
        (uint8_t)(sizeof(y35a_cam2_pinctrl_cm9461) / sizeof(y35a_cam2_pinctrl_cm9461[0])),
        Y35A_CAM2_SENSOR_VERIFIED,
    },
    {
        "truly_s5k5e2", "qcom,eeprom@2", "qcom,camera@1",
        1u, 0x02u, 0x20u, 0x00u, 0x07u, 0x4320u, 0x16c6140u, 1u, 0u,
        2866u, 0xa73cad0cu, 0x5002d85fu,
        y35a_cam2_vregs_s5k5e2,
        (uint8_t)(sizeof(y35a_cam2_vregs_s5k5e2) / sizeof(y35a_cam2_vregs_s5k5e2[0])),
        y35a_cam2_gpios_s5k5e2,
        (uint8_t)(sizeof(y35a_cam2_gpios_s5k5e2) / sizeof(y35a_cam2_gpios_s5k5e2[0])),
        y35a_cam2_seq_s5k5e2,
        (uint8_t)(sizeof(y35a_cam2_seq_s5k5e2) / sizeof(y35a_cam2_seq_s5k5e2[0])),
        y35a_cam2_pinctrl_s5k5e2,
        (uint8_t)(sizeof(y35a_cam2_pinctrl_s5k5e2) / sizeof(y35a_cam2_pinctrl_s5k5e2[0])),
        Y35A_CAM2_SENSOR_VERIFIED,
    },
};

#define Y35A_CAM2_SENSOR_COUNT \
    (sizeof(y35a_cam2_sensors) / sizeof(y35a_cam2_sensors[0]))

/* ------------------------------------------------------------------ */
/* Flash and AF dependencies (PD1502_DT)                               */
/* ------------------------------------------------------------------ */

/* dtb10:2971-2973 camera@0 points at actuator 0x53, eeprom 0x54, flash 0x55. */
#define Y35A_CAM2_ACTUATOR_PHANDLE 0x53u
#define Y35A_CAM2_EEPROM_PHANDLE_S5K3M2XX 0x54u
#define Y35A_CAM2_EEPROM_PHANDLE_S5K5E2 0x56u
#define Y35A_CAM2_FLASH_PHANDLE 0x55u

typedef struct {
    const char *label;      /* label property */
    uint8_t i2c_addr;       /* reg */
    uint32_t i2c_node_pa;   /* parent i2c controller base */
    uint32_t i2c_cell_index;
    uint32_t slave_id;      /* qcom,slave-id */
    uint8_t flash_type;
    uint8_t pin_en;         /* qcom,gpio-flash-en entry */
    uint8_t pin_now;        /* qcom,gpio-flash-now entry */
    uint8_t gpio_en_pin;
    uint8_t gpio_now_pin;
    uint32_t phandle;
    uint32_t node_line;
} y35a_cam2_flash_t;

static const y35a_cam2_flash_t y35a_cam2_flash = {
    "tps61310", 0x66u, 0x078ba000u, 0x06u, 0x66u, 0x01u,
    0x00u, 0x01u, 0x1fu, 0x20u, 0x55u, 6999u,
};

typedef struct {
    uint8_t reg;        /* qcom,actuator@18 reg */
    uint8_t cci_master;
    uint8_t cell_index;
    uint32_t phandle;
    uint32_t node_line;
} y35a_cam2_actuator_t;

static const y35a_cam2_actuator_t y35a_cam2_actuator = {
    0x18u, 0x00u, 0x03u, 0x53u, 2728u,
};

/* ------------------------------------------------------------------ */
/* Camera subsystem nodes referenced by the candidates (PD1502_DT)     */
/* ------------------------------------------------------------------ */
typedef struct {
    const char *name;
    uint32_t pa;
    uint32_t len;
    uint32_t irq;
    uint8_t cell_index;
    uint32_t node_line;
} y35a_cam2_subnode_t;

static const y35a_cam2_subnode_t y35a_cam2_subnodes[] = {
    /* 2553-2563 csiphy@1b0ac00 cell 0 irq 0x4e */
    {"qcom,csiphy@1b0ac00", 0x01b0ac00u, 0x200u, 0x4eu, 0u, 2553u},
    /* 2565-2575 csiphy@1b0b000 cell 1 irq 0x4f */
    {"qcom,csiphy@1b0b000", 0x01b0b000u, 0x200u, 0x4fu, 1u, 2565u},
    /* 2577-2589 csid@1b08000 cell 0 irq 0x33 */
    {"qcom,csid@1b08000", 0x01b08000u, 0x100u, 0x33u, 0u, 2577u},
    /* 2591-2603 csid@1b08400 cell 1 irq 0x34 */
    {"qcom,csid@1b08400", 0x01b08400u, 0x100u, 0x34u, 1u, 2591u},
    /* 2605-2615 ispif@1b0a000 irq 0x37 */
    {"qcom,ispif@1b0a000", 0x01b0a000u, 0x500u, 0x37u, 0u, 2605u},
    /* 2617-2633 vfe@1b10000 irq 0x39 */
    {"qcom,vfe@1b10000", 0x01b10000u, 0x1000u, 0x39u, 0u, 2617u},
    /* 2646-2653 irqrouter@1b00000 */
    {"qcom,irqrouter@1b00000", 0x01b00000u, 0x100u, 0x00u, 0u, 2646u},
    /* 2653-2664 cpp@1b04000 irq 0x31 */
    {"qcom,cpp@1b04000", 0x01b04000u, 0x100u, 0x31u, 0u, 2653u},
    /* 2666-3034 cci@1b0c000 irq 0x32 */
    {"qcom,cci@1b0c000", 0x01b0c000u, 0x1000u, 0x32u, 0u, 2666u},
};

#define Y35A_CAM2_SUBNODE_COUNT \
    (sizeof(y35a_cam2_subnodes) / sizeof(y35a_cam2_subnodes[0]))

/* CSID LDO supply: qcom,csi-vdd-voltage 1.2 V, qcom,mipi-csi-vdd-supply 0x43. */
#define Y35A_CAM2_CSI_VDD_UV 0x124f80u
#define Y35A_CAM2_CSI_VDD_SUPPLY_PHANDLE 0x43u

/* VFE vdd-supply 0x44 (gdsc_vfe); vfe_clk_src rate 0xfe50fb0 (266.67 MHz). */
#define Y35A_CAM2_VFE_VDD_PHANDLE 0x44u
#define Y35A_CAM2_VFE_CLK_SRC_HZ 0xfe50fb0u

/* CSIPHY timer source rate 0xbebc200 (200 MHz). */
#define Y35A_CAM2_CSIPHY_TIMER_SRC_HZ 0xbebc200u

/* ------------------------------------------------------------------ */
/* Pinctrl groups (PD1502_DT)                                          */
/* ------------------------------------------------------------------ */
typedef struct {
    const char *name;
    uint8_t pin0;
    uint8_t pin1;
    uint8_t pin_func;
    uint8_t has_second_pin;
    uint8_t output_high;    /* output-high property present */
    uint32_t default_phandle;
    uint32_t sleep_phandle;
    uint32_t node_line;
} y35a_cam2_pinctrl_group_t;

static const y35a_cam2_pinctrl_group_t y35a_cam2_pinctrl_groups[] = {
    /* 2205-2226 cci0_pinmux, pins 0x1d/0x1e func 1, default 0x46 sleep 0x47 */
    {"cci0_pinmux", 0x1du, 0x1eu, 0x01u, 1u, 0u, 0x46u, 0x47u, 2205u},
    /* 2226-2238 cam_sensor_mclk0 pin 0x1a func 1, default 0x4b */
    {"cam_sensor_mclk0", 0x1au, 0x00u, 0x01u, 0u, 0u, 0x4bu, 0x00u, 2226u},
    /* 2240-2251 cam_sensor_mclk0_sleep pin 0x1a, sleep 0x4d */
    {"cam_sensor_mclk0_sleep", 0x1au, 0x00u, 0x00u, 0u, 0u, 0x00u, 0x4du, 2240u},
    /* 2253-2265 cam_sensor_mclk1 pin 0x1b func 1, default 0x4f */
    {"cam_sensor_mclk1", 0x1bu, 0x00u, 0x01u, 0u, 0u, 0x4fu, 0x00u, 2253u},
    /* 2267-2278 cam_sensor_mclk1_sleep pin 0x1b, sleep 0x51 */
    {"cam_sensor_mclk1_sleep", 0x1bu, 0x00u, 0x00u, 0u, 0u, 0x00u, 0x51u, 2267u},
    /* 2280-2292 cam_sensor_rear pins 0x23/0x22 func 0, default 0x4c */
    {"cam_sensor_rear", 0x23u, 0x22u, 0x00u, 1u, 0u, 0x4cu, 0x00u, 2280u},
    /* 2294-2306 cam_sensor_rear_sleep pins 0x23/0x22, sleep 0x4e */
    {"cam_sensor_rear_sleep", 0x23u, 0x22u, 0x00u, 1u, 0u, 0x00u, 0x4eu, 2294u},
    /* 2308-2320 cam_sensor_front pins 0x1c/0x21 func 0, default 0x50 */
    {"cam_sensor_front", 0x1cu, 0x21u, 0x00u, 1u, 0u, 0x50u, 0x00u, 2308u},
    /* 2322-2334 cam_sensor_front_sleep pins 0x1c/0x21, sleep 0x52 */
    {"cam_sensor_front_sleep", 0x1cu, 0x21u, 0x00u, 1u, 0u, 0x00u, 0x52u, 2322u},
    /* 2336-2346 cam_sensor_front_reset pin 0x1c */
    {"cam_sensor_front_reset", 0x1cu, 0x00u, 0x00u, 0u, 0u, 0x00u, 0x00u, 2336u},
    /* 2348-2358 cam_sensor_front_reset_sleep pin 0x1c */
    {"cam_sensor_front_reset_sleep", 0x1cu, 0x00u, 0x00u, 0u, 0u, 0x00u, 0x00u, 2348u},
    /* 2360-2371 cam_sensor_front_standby pin 0x21, output-high */
    {"cam_sensor_front_standby", 0x21u, 0x00u, 0x00u, 0u, 1u, 0x00u, 0x00u, 2360u},
    /* 2373-2383 cam_sensor_front_standby_sleep pin 0x21 */
    {"cam_sensor_front_standby_sleep", 0x21u, 0x00u, 0x00u, 0u, 0u, 0x00u, 0x00u, 2373u},
    /* 2385-2403 cam_sensor_flash pins 0x1f/0x20, default 0xee sleep 0xef */
    {"cam_sensor_flash", 0x1fu, 0x20u, 0x00u, 1u, 0u, 0xeeu, 0xefu, 2385u},
};

#define Y35A_CAM2_PINCTRL_GROUP_COUNT \
    (sizeof(y35a_cam2_pinctrl_groups) / sizeof(y35a_cam2_pinctrl_groups[0]))

/* ------------------------------------------------------------------ */
/* Attestation and gate                                                */
/* ------------------------------------------------------------------ */
typedef struct {
    uint8_t sensor_verified;
    uint8_t cci_clk_ready;
    uint8_t sensor_power_ready;
    uint8_t dt_verified;
} y35a_cam2_attest_t;

#define Y35A_CAM2_GATE_OK 0
#define Y35A_CAM2_GATE_REFUSED ((int)-2501)
#define Y35A_CAM2_ERR_NULL ((int)-2502)
#define Y35A_CAM2_ERR_NOT_FOUND ((int)-2503)
#define Y35A_CAM2_ERR_ARG ((int)-2504)

/* Default attestation: every field 0. This is the only state a correct
 * caller can produce before silicon evidence exists. */
static inline void y35a_cam2_attest_clear(y35a_cam2_attest_t *a)
{
    if (a == NULL)
        return;
    a->sensor_verified = Y35A_CAM2_SENSOR_VERIFIED;
    a->cci_clk_ready = Y35A_CAM2_CCI_CLK_READY;
    a->sensor_power_ready = Y35A_CAM2_SENSOR_POWER_READY;
    a->dt_verified = Y35A_CAM2_DT_VERIFIED;
}

/* The Stage-2 sensor-ID read gate. Returns Y35A_CAM2_GATE_OK only when all
 * four attestations are non-zero. With the default attestation this always
 * refuses, so no caller can open a bus transaction by accident. */
static inline int y35a_cam2_id_read_gate(const y35a_cam2_attest_t *a)
{
    if (a == NULL)
        return Y35A_CAM2_ERR_NULL;
    if (a->sensor_verified == 0u || a->cci_clk_ready == 0u ||
        a->sensor_power_ready == 0u || a->dt_verified == 0u)
        return Y35A_CAM2_GATE_REFUSED;
    return Y35A_CAM2_GATE_OK;
}

/* Lookup helpers. All read-only, no state. */
static inline const y35a_cam2_sensor_t *y35a_cam2_sensor_by_addr7(uint8_t addr7)
{
    size_t i;
    for (i = 0; i < Y35A_CAM2_SENSOR_COUNT; i++) {
        if (y35a_cam2_sensors[i].slave_addr7 == addr7)
            return &y35a_cam2_sensors[i];
    }
    return NULL;
}

static inline const y35a_cam2_regulator_t *y35a_cam2_regulator_by_phandle(uint32_t ph)
{
    size_t i;
    for (i = 0; i < Y35A_CAM2_REGULATOR_COUNT; i++) {
        if (y35a_cam2_regulators[i].phandle == ph)
            return &y35a_cam2_regulators[i];
    }
    return NULL;
}

static inline const y35a_cam2_regulator_t *y35a_cam2_regulator_by_name(const char *name)
{
    size_t i;
    if (name == NULL)
        return NULL;
    for (i = 0; i < Y35A_CAM2_REGULATOR_COUNT; i++) {
        if (y35a_cam2_regulators[i].name != NULL &&
            y35a_cam2_regulators[i].name[0] == name[0]) {
            size_t k = 0;
            while (name[k] != '\0' && y35a_cam2_regulators[i].name[k] != '\0' &&
                   name[k] == y35a_cam2_regulators[i].name[k])
                k++;
            if (name[k] == '\0' && y35a_cam2_regulators[i].name[k] == '\0')
                return &y35a_cam2_regulators[i];
        }
    }
    return NULL;
}

/* True when a vreg's min/max window is inside a listed regulator's range. */
static inline int y35a_cam2_vreg_in_regulator(const y35a_cam2_vreg_t *v,
                                              const y35a_cam2_regulator_t *r)
{
    if (v == NULL || r == NULL)
        return 0;
    return v->min_uv >= r->min_uv && v->max_uv <= r->max_uv;
}

static inline const y35a_cam2_gpio_t *y35a_cam2_gpio_by_role(
    const y35a_cam2_sensor_t *s, uint8_t role)
{
    size_t i;
    if (s == NULL || s->gpios == NULL)
        return NULL;
    for (i = 0; i < s->gpio_count; i++) {
        if (s->gpios[i].role == role)
            return &s->gpios[i];
    }
    return NULL;
}

static inline const y35a_cam2_pwrseq_t *y35a_cam2_seq_entry(
    const y35a_cam2_sensor_t *s, uint8_t index)
{
    if (s == NULL || s->seq == NULL || index >= s->seq_count)
        return NULL;
    return &s->seq[index];
}

static inline const y35a_cam2_vreg_t *y35a_cam2_vreg_by_name(
    const y35a_cam2_sensor_t *s, const char *name)
{
    size_t i;
    if (s == NULL || s->vregs == NULL || name == NULL)
        return NULL;
    for (i = 0; i < s->vreg_count; i++) {
        size_t k = 0;
        while (name[k] != '\0' && s->vregs[i].name[k] != '\0' &&
               name[k] == s->vregs[i].name[k])
            k++;
        if (name[k] == '\0' && s->vregs[i].name[k] == '\0')
            return &s->vregs[i];
    }
    return NULL;
}

/* The Stage-2 plan: which sensors a gate-open read would target. Returns
 * the number of targets written to out[], never more than 3. Refuses when
 * the gate is closed (returns 0 and writes nothing). */
static inline size_t y35a_cam2_id_read_plan(const y35a_cam2_attest_t *a,
                                            const y35a_cam2_sensor_t **out,
                                            size_t out_cap)
{
    size_t i;
    size_t n = 0;
    if (y35a_cam2_id_read_gate(a) != Y35A_CAM2_GATE_OK || out == NULL)
        return 0;
    for (i = 0; i < Y35A_CAM2_SENSOR_COUNT && n < out_cap; i++) {
        if (y35a_cam2_sensors[i].verified != 0u)
            continue;
        out[n++] = &y35a_cam2_sensors[i];
    }
    return n;
}

/* Cross-check: a candidate is internally consistent with the DT facts. */
static inline int y35a_cam2_sensor_consistent(const y35a_cam2_sensor_t *s)
{
    if (s == NULL)
        return 0;
    if (s->cci_master != 0u)
        return 0;
    if (s->slave_addr7 == 0u || s->slave_addr7 > 0x7fu)
        return 0;
    if (s->seq_count == 0u || s->seq == NULL)
        return 0;
    if (s->gpios == NULL || s->gpio_count == 0u)
        return 0;
    if (s->vregs == NULL || s->vreg_count == 0u)
        return 0;
    if (s->pinctrl == NULL || s->pinctrl_count == 0u)
        return 0;
    if (y35a_cam2_gpio_by_role(s, Y35A_CAM2_ROLE_MCLK) == NULL)
        return 0;
    if (y35a_cam2_gpio_by_role(s, Y35A_CAM2_ROLE_RESET) == NULL)
        return 0;
    return 1;
}

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* Y35A_CAMERA_STAGE2_SENSOR_ID_SPEC_V1_H */
