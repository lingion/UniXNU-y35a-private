/*
 * y35a_pd1502_wcnss_rpm_tz_abi_v145.h
 *
 * PD1502 WCNSS: TrustZone PAS (id 6) and RPM-SMD regulator vote ABI, recovered
 * offline from the factory 32-bit ARM kernel, DTB10 and the public wcnss.mdt.
 *
 * NOT SILICON VERIFIED.  silicon_verified_total = 0.
 *
 * This header issues no SMC, touches no MMIO, opens no SMD channel and
 * includes nothing.  It only holds constants and, when explicitly enabled,
 * pure functions that fill caller memory.  Every builder is disabled unless
 * Y35A_WRT_ENABLE is defined to 1.
 *
 * Provenance (kernel virtual addresses refer to the factory Image):
 *   pil_init_image_trusted c03e61d0, pil_mem_setup_trusted c03e5b60,
 *   pil_auth_and_reset c03e60c8, pil_shutdown_trusted c03e5ed0,
 *   is_scm_armv8 c03cf00c, scm_call2 c03cf0b4, scm_call_common c03cf258,
 *   scm_call c03cf37c, __scm_call_armv8_32 c03cee10,
 *   msm_rpm_send_data c03ca3c4, msm_rpm_smd_work c03c9678,
 *   rpm_vreg_string_to_int c03f9408, rpm_vreg_set_voltage_corner c03f8720,
 *   pronto_vregs_pronto_v2 c1062d88, iris_vregs_pronto_v2 c1062c54.
 */
#ifndef Y35A_PD1502_WCNSS_RPM_TZ_ABI_V145_H
#define Y35A_PD1502_WCNSS_RPM_TZ_ABI_V145_H

#ifndef Y35A_WRT_ENABLE
#define Y35A_WRT_ENABLE 0
#endif

#if defined(__cplusplus)
#define Y35A_WRT_ASSERT(c, m) static_assert(c, m)
#else
#define Y35A_WRT_ASSERT(c, m) _Static_assert(c, m)
#endif

typedef unsigned int y35a_wrt_u32;
Y35A_WRT_ASSERT(sizeof(y35a_wrt_u32) == 4, "u32 width");

#define Y35A_WRT_SILICON_VERIFIED_TOTAL 0

enum y35a_wrt_status {
    Y35A_WRT_OK = 0,
    Y35A_WRT_E_DISABLED = -1,
    Y35A_WRT_E_ARG = -2,
    Y35A_WRT_E_CONVENTION = -3,
    Y35A_WRT_E_SPACE = -4,
    Y35A_WRT_E_NACK = -5,
    Y35A_WRT_E_BAD_ACK = -6
};

/* ---------------------------------------------------------------- memory -- */

#define Y35A_WRT_PAS_ID                 6u          /* DTB10 qcom,pas-id */
#define Y35A_WRT_CARVEOUT_BASE          0x8bd00000u /* pheripheral_region@0 */
#define Y35A_WRT_CARVEOUT_SIZE          0x00600000u
#define Y35A_WRT_MEM_SETUP_ADDR         0x8bd00000u
#define Y35A_WRT_MEM_SETUP_SIZE         0x005e0000u /* from wcnss.mdt phdrs */
#define Y35A_WRT_LINK_BASE              0x8b600000u /* link only, never load */
#define Y35A_WRT_MDT_LEN                7260u
#define Y35A_WRT_PROXY_TIMEOUT_MS       10000u
#define Y35A_WRT_SMEM_CRASH_ITEM        422u        /* qcom,smem-id */

Y35A_WRT_ASSERT(Y35A_WRT_PAS_ID == 6u, "WCNSS is PAS 6");
Y35A_WRT_ASSERT(Y35A_WRT_CARVEOUT_BASE == 0x8bd00000u, "carveout base");
Y35A_WRT_ASSERT(Y35A_WRT_MEM_SETUP_ADDR == 0x8bd00000u, "load base");
Y35A_WRT_ASSERT(Y35A_WRT_MEM_SETUP_SIZE == 0x005e0000u, "load span");
Y35A_WRT_ASSERT(Y35A_WRT_MEM_SETUP_ADDR != Y35A_WRT_LINK_BASE,
                "link base is not a load address");
Y35A_WRT_ASSERT(Y35A_WRT_MEM_SETUP_ADDR + Y35A_WRT_MEM_SETUP_SIZE ==
                0x8c2e0000u, "load end");
Y35A_WRT_ASSERT(Y35A_WRT_MEM_SETUP_SIZE <= Y35A_WRT_CARVEOUT_SIZE,
                "load span fits carveout");

/* ------------------------------------------------------------- TZ / SCM -- */

#define Y35A_WRT_SVC_PIL                2u
#define Y35A_WRT_CMD_INIT_IMAGE         1u
#define Y35A_WRT_CMD_MEM_SETUP          2u
#define Y35A_WRT_CMD_AUTH_AND_RESET     5u
#define Y35A_WRT_CMD_SHUTDOWN           6u

/* SiP, SMC32, yielding (bit31 clear): 0x02000000 | svc << 8 | cmd */
#define Y35A_WRT_SIP_FNID(s, c)         (0x02000000u | ((s) << 8) | (c))
#define Y35A_WRT_FN_INIT_IMAGE          0x02000201u
#define Y35A_WRT_FN_MEM_SETUP           0x02000202u
#define Y35A_WRT_FN_AUTH_AND_RESET      0x02000205u
#define Y35A_WRT_FN_SHUTDOWN            0x02000206u

#define Y35A_WRT_ARGINFO_INIT_IMAGE     0x82u /* 2 args: value, rw buffer */
#define Y35A_WRT_ARGINFO_MEM_SETUP      0x03u /* 3 values */
#define Y35A_WRT_ARGINFO_AUTH           0x01u
#define Y35A_WRT_ARGINFO_SHUTDOWN       0x01u

/* legacy command id: svc << 10 | cmd */
#define Y35A_WRT_LEGACY_ID(s, c)        (((s) << 10) | (c))
#define Y35A_WRT_LEGACY_SMC_R0          1u
#define Y35A_WRT_LEGACY_CMD_HDR_LEN     0x10u
#define Y35A_WRT_LEGACY_RSP_HDR_LEN     0x0cu
#define Y35A_WRT_LEGACY_RSP_LEN         4u

#define Y35A_WRT_SCM_PROBE_FNID         0x82000601u
#define Y35A_WRT_SCM_INTERRUPTED        1u
#define Y35A_WRT_SCM_EBUSY_LEGACY       (-55)
#define Y35A_WRT_SCM_EBUSY_SMC32        (-12)
#define Y35A_WRT_SCM_BUSY_SLEEP_MS      30u
#define Y35A_WRT_SCM_BUSY_SLEEPS        61u

Y35A_WRT_ASSERT(Y35A_WRT_SIP_FNID(2u, 1u) == Y35A_WRT_FN_INIT_IMAGE, "fn 1");
Y35A_WRT_ASSERT(Y35A_WRT_SIP_FNID(2u, 2u) == Y35A_WRT_FN_MEM_SETUP, "fn 2");
Y35A_WRT_ASSERT(Y35A_WRT_SIP_FNID(2u, 5u) == Y35A_WRT_FN_AUTH_AND_RESET,
                "fn 5");
Y35A_WRT_ASSERT(Y35A_WRT_SIP_FNID(2u, 6u) == Y35A_WRT_FN_SHUTDOWN, "fn 6");

enum y35a_wrt_convention {
    Y35A_WRT_CONV_UNKNOWN = 0,
    Y35A_WRT_CONV_LEGACY = 1,
    Y35A_WRT_CONV_SMC32 = 2
};

enum y35a_wrt_pas_op {
    Y35A_WRT_PAS_INIT_IMAGE = 0,
    Y35A_WRT_PAS_MEM_SETUP = 1,
    Y35A_WRT_PAS_AUTH_AND_RESET = 2,
    Y35A_WRT_PAS_SHUTDOWN = 3
};

/* Decode r0/r1 returned by the factory probe call.  The factory decides at
 * run time; PD1502's answer is unknown offline. */
static inline int y35a_wrt_scm_classify(y35a_wrt_u32 r0, y35a_wrt_u32 r1)
{
    if (!Y35A_WRT_ENABLE)
        return Y35A_WRT_CONV_UNKNOWN;
    return (r0 == 0u && r1 != 0u) ? Y35A_WRT_CONV_SMC32
                                  : Y35A_WRT_CONV_LEGACY;
}

static inline int y35a_wrt_mdata_ok(y35a_wrt_u32 phys)
{
    y35a_wrt_u32 end;

    if (phys == 0u || (phys & 0xfffu) != 0u)
        return 0;
    if (phys > 0xffffffffu - Y35A_WRT_MDT_LEN)
        return 0;
    end = phys + Y35A_WRT_MDT_LEN;
    return end <= Y35A_WRT_CARVEOUT_BASE ||
           phys >= Y35A_WRT_CARVEOUT_BASE + Y35A_WRT_CARVEOUT_SIZE;
}

/* args[] gets the values in call order; returns the argument count. */
static inline int y35a_wrt_pas_args(int op, y35a_wrt_u32 mdata_phys,
                                    y35a_wrt_u32 args[3])
{
    args[0] = Y35A_WRT_PAS_ID;
    args[1] = 0u;
    args[2] = 0u;
    switch (op) {
    case Y35A_WRT_PAS_INIT_IMAGE:
        if (!y35a_wrt_mdata_ok(mdata_phys))
            return Y35A_WRT_E_ARG;
        args[1] = mdata_phys;
        return 2;
    case Y35A_WRT_PAS_MEM_SETUP:
        args[1] = Y35A_WRT_MEM_SETUP_ADDR;
        args[2] = Y35A_WRT_MEM_SETUP_SIZE;
        return 3;
    case Y35A_WRT_PAS_AUTH_AND_RESET:
    case Y35A_WRT_PAS_SHUTDOWN:
        return 1;
    default:
        return Y35A_WRT_E_ARG;
    }
}

static inline y35a_wrt_u32 y35a_wrt_pas_cmd(int op)
{
    return op == Y35A_WRT_PAS_INIT_IMAGE ? Y35A_WRT_CMD_INIT_IMAGE
         : op == Y35A_WRT_PAS_MEM_SETUP ? Y35A_WRT_CMD_MEM_SETUP
         : op == Y35A_WRT_PAS_AUTH_AND_RESET ? Y35A_WRT_CMD_AUTH_AND_RESET
         : Y35A_WRT_CMD_SHUTDOWN;
}

/* SMC32 register image r0..r6 for `smc #0`.  TZ status returns in r1,
 * the transport code in r0. */
static inline int y35a_wrt_pas_smc32_regs(int conv, int op,
                                          y35a_wrt_u32 mdata_phys,
                                          y35a_wrt_u32 regs[7])
{
    y35a_wrt_u32 args[3];
    int n, i;

    if (!Y35A_WRT_ENABLE)
        return Y35A_WRT_E_DISABLED;
    if (conv != Y35A_WRT_CONV_SMC32)
        return Y35A_WRT_E_CONVENTION;
    if (!regs)
        return Y35A_WRT_E_ARG;
    n = y35a_wrt_pas_args(op, mdata_phys, args);
    if (n < 0)
        return n;
    for (i = 0; i < 7; i++)
        regs[i] = 0u;
    regs[0] = Y35A_WRT_SIP_FNID(Y35A_WRT_SVC_PIL, y35a_wrt_pas_cmd(op));
    regs[1] = n == 2 ? Y35A_WRT_ARGINFO_INIT_IMAGE : (y35a_wrt_u32)n;
    for (i = 0; i < n; i++)
        regs[2 + i] = args[i];
    return Y35A_WRT_OK;
}

/* Legacy command buffer.  Returns the byte length (command header, arguments,
 * zeroed response header and response word) or a negative status.  The caller
 * cleans it from dcache and issues r0=1, r1=&context_id, r2=phys(buf). */
static inline int y35a_wrt_pas_legacy_cmd(int conv, int op,
                                          y35a_wrt_u32 mdata_phys,
                                          y35a_wrt_u32 *buf,
                                          y35a_wrt_u32 buf_words)
{
    y35a_wrt_u32 args[3];
    y35a_wrt_u32 cmd_len, total, words, i;
    int n;

    if (!Y35A_WRT_ENABLE)
        return Y35A_WRT_E_DISABLED;
    if (conv != Y35A_WRT_CONV_LEGACY)
        return Y35A_WRT_E_CONVENTION;
    if (!buf)
        return Y35A_WRT_E_ARG;
    n = y35a_wrt_pas_args(op, mdata_phys, args);
    if (n < 0)
        return n;
    cmd_len = (y35a_wrt_u32)n * 4u;
    total = Y35A_WRT_LEGACY_CMD_HDR_LEN + cmd_len +
            Y35A_WRT_LEGACY_RSP_HDR_LEN + Y35A_WRT_LEGACY_RSP_LEN;
    words = total / 4u;
    if (buf_words < words)
        return Y35A_WRT_E_SPACE;
    for (i = 0; i < words; i++)
        buf[i] = 0u;
    buf[0] = total;
    buf[1] = Y35A_WRT_LEGACY_CMD_HDR_LEN;
    buf[2] = Y35A_WRT_LEGACY_CMD_HDR_LEN + cmd_len;
    buf[3] = Y35A_WRT_LEGACY_ID(Y35A_WRT_SVC_PIL, y35a_wrt_pas_cmd(op));
    for (i = 0; i < (y35a_wrt_u32)n; i++)
        buf[4u + i] = args[i];
    return (int)total;
}

/* Success needs both the transport code and the TZ status word to be zero. */
static inline int y35a_wrt_pas_succeeded(int transport_rc,
                                         y35a_wrt_u32 tz_status)
{
    return Y35A_WRT_ENABLE && transport_rc == 0 && tz_status == 0u;
}

/* Negative secure-world code to Linux errno value, as CSWTCH.143. */
static inline int y35a_wrt_scm_remap(int err)
{
    switch (err) {
    case -55: return -55;
    case -12: return -12;
    case -5:  return -12;
    case -4:  return -95;
    case -1:  return -5;
    default:  return -22;
    }
}

/* ----------------------------------------------------------- RPM / SMD -- */

#define Y35A_WRT_RPM_SMD_CHANNEL        "rpm_requests"
#define Y35A_WRT_RPM_SMD_EDGE           15u
#define Y35A_WRT_RPM_REQ_MAGIC          0x00716572u /* "req\0" */
#define Y35A_WRT_RPM_SET_ACTIVE         0u
#define Y35A_WRT_RPM_SET_SLEEP          1u
#define Y35A_WRT_RPM_MSG_HDR_LEN        20u
#define Y35A_WRT_RPM_FIRST_MSG_ID       2u
#define Y35A_WRT_RPM_ACK_OK_LEN         12u
#define Y35A_WRT_RPM_ERR_KEY            0x00727265u /* "err\0" */

#define Y35A_WRT_4CC(a, b, c, d)                                            \
    ((y35a_wrt_u32)(a) | ((y35a_wrt_u32)(b) << 8) |                         \
     ((y35a_wrt_u32)(c) << 16) | ((y35a_wrt_u32)(d) << 24))

#define Y35A_WRT_TYPE_LDOA              0x616f646cu /* "ldoa" */
#define Y35A_WRT_TYPE_SMPA              0x61706d73u /* "smpa" */
#define Y35A_WRT_KEY_SWEN               0x6e657773u /* "swen" */
#define Y35A_WRT_KEY_UV                 0x00007675u /* "uv"   */
#define Y35A_WRT_KEY_MA                 0x0000616du /* "ma"   */
#define Y35A_WRT_KEY_CORN               0x6e726f63u /* "corn" */

Y35A_WRT_ASSERT(Y35A_WRT_4CC('l', 'd', 'o', 'a') == Y35A_WRT_TYPE_LDOA, "ldoa");
Y35A_WRT_ASSERT(Y35A_WRT_4CC('s', 'm', 'p', 'a') == Y35A_WRT_TYPE_SMPA, "smpa");
Y35A_WRT_ASSERT(Y35A_WRT_4CC('s', 'w', 'e', 'n') == Y35A_WRT_KEY_SWEN, "swen");
Y35A_WRT_ASSERT(Y35A_WRT_4CC('u', 'v', 0, 0) == Y35A_WRT_KEY_UV, "uv");
Y35A_WRT_ASSERT(Y35A_WRT_4CC('m', 'a', 0, 0) == Y35A_WRT_KEY_MA, "ma");
Y35A_WRT_ASSERT(Y35A_WRT_4CC('c', 'o', 'r', 'n') == Y35A_WRT_KEY_CORN, "corn");
Y35A_WRT_ASSERT(Y35A_WRT_4CC('r', 'e', 'q', 0) == Y35A_WRT_RPM_REQ_MAGIC,
                "req");
Y35A_WRT_ASSERT(Y35A_WRT_4CC('e', 'r', 'r', 0) == Y35A_WRT_RPM_ERR_KEY, "err");

/* Framework corner 1..7 goes on the wire as corner - 1 (0..6). */
#define Y35A_WRT_CX_FRAMEWORK_CORNER    5u
#define Y35A_WRT_CX_RPM_CORN            (Y35A_WRT_CX_FRAMEWORK_CORNER - 1u)
Y35A_WRT_ASSERT(Y35A_WRT_CX_RPM_CORN == 4u, "corn is zero based");

/*
 * X(name, type, id, level_key, level, load_ma, shared_with_other_apps_users,
 *   max_level_on_wire_from_DTB10)
 * Order is the factory power-on order: core L3, CX, L7 then iris L7, S3, L9,
 * L5.  L7 appears once; its 10 mA is the iris-vddxo load.  The PIL proxy vote
 * adds Y35A_WRT_L7_PLL_PROXY_MA on L7 until the proxy is released.
 */
#define Y35A_WRT_RAILS(X)                                                   \
    X(L3_MX,   Y35A_WRT_TYPE_LDOA, 3u, Y35A_WRT_KEY_UV,   1287500u,   0u, 1, 1287500u) \
    X(S1_CX,   Y35A_WRT_TYPE_SMPA, 1u, Y35A_WRT_KEY_CORN, 4u,         0u, 1, 6u)       \
    X(L7_PXXO, Y35A_WRT_TYPE_LDOA, 7u, Y35A_WRT_KEY_UV,   1800000u,  10u, 1, 1800000u) \
    X(S3_RFA,  Y35A_WRT_TYPE_SMPA, 3u, Y35A_WRT_KEY_UV,   1300000u, 100u, 0, 1300000u) \
    X(L9_PA,   Y35A_WRT_TYPE_LDOA, 9u, Y35A_WRT_KEY_UV,   3300000u, 515u, 0, 3300000u) \
    X(L5_DIG,  Y35A_WRT_TYPE_LDOA, 5u, Y35A_WRT_KEY_UV,   1800000u,  10u, 1, 1800000u)

#define Y35A_WRT_L7_PLL_PROXY_MA        18u

/* Spelled out (not X-macro generated) so the tree's error-code scanner can
 * parse every enumerator.  The assert below and the switch in
 * y35a_wrt_rail_get() keep this list and Y35A_WRT_RAILS in step. */
enum y35a_wrt_rail_index {
    Y35A_WRT_RAIL_L3_MX = 0,
    Y35A_WRT_RAIL_S1_CX = 1,
    Y35A_WRT_RAIL_L7_PXXO = 2,
    Y35A_WRT_RAIL_S3_RFA = 3,
    Y35A_WRT_RAIL_L9_PA = 4,
    Y35A_WRT_RAIL_L5_DIG = 5,
    Y35A_WRT_RAIL_COUNT = 6
};

#define Y35A_WRT_RAIL_ONE(n, t, i, k, v, ma, sh, mx) + 1
Y35A_WRT_ASSERT((0 Y35A_WRT_RAILS(Y35A_WRT_RAIL_ONE)) == Y35A_WRT_RAIL_COUNT,
                "rail enum covers the table");
#undef Y35A_WRT_RAIL_ONE

#define Y35A_WRT_L13_RESOURCE_ID        13u /* USB 3p3 + WCD mic bias only */

#define Y35A_WRT_RAIL_NOT_L13(n, t, i, k, v, ma, sh, mx)                        \
    Y35A_WRT_ASSERT(!((t) == Y35A_WRT_TYPE_LDOA &&                          \
                      (i) == Y35A_WRT_L13_RESOURCE_ID),                     \
                    "L13 is not a WCNSS rail");
Y35A_WRT_RAILS(Y35A_WRT_RAIL_NOT_L13)
#undef Y35A_WRT_RAIL_NOT_L13

#define Y35A_WRT_LDO_BIT(n, t, i, k, v, ma, sh, mx)                             \
    | ((t) == Y35A_WRT_TYPE_LDOA ? 1u << (i) : 0u)
#define Y35A_WRT_SMPS_BIT(n, t, i, k, v, ma, sh, mx)                            \
    | ((t) == Y35A_WRT_TYPE_SMPA ? 1u << (i) : 0u)
#define Y35A_WRT_LDO_MASK   ((1u << 3) | (1u << 5) | (1u << 7) | (1u << 9))
#define Y35A_WRT_SMPS_MASK  ((1u << 1) | (1u << 3))
Y35A_WRT_ASSERT((0u Y35A_WRT_RAILS(Y35A_WRT_LDO_BIT)) == Y35A_WRT_LDO_MASK,
                "LDO set is exactly L3 L5 L7 L9");
Y35A_WRT_ASSERT((0u Y35A_WRT_RAILS(Y35A_WRT_SMPS_BIT)) == Y35A_WRT_SMPS_MASK,
                "SMPS set is exactly S1 S3");
Y35A_WRT_ASSERT((Y35A_WRT_LDO_MASK & (1u << Y35A_WRT_L13_RESOURCE_ID)) == 0u,
                "L13 excluded");
Y35A_WRT_ASSERT(Y35A_WRT_RAIL_COUNT == 6, "six resources");

struct y35a_wrt_rail {
    y35a_wrt_u32 type, id, level_key, level, load_ma, shared, max_level;
};

static inline int y35a_wrt_rail_get(int index, struct y35a_wrt_rail *out)
{
#define Y35A_WRT_RAIL_CASE(n, t, i, k, v, ma, sh, mx)                           \
    case Y35A_WRT_RAIL_##n:                                                 \
        out->type = (t); out->id = (i); out->level_key = (k);               \
        out->level = (v); out->load_ma = (ma); out->shared = (sh);          \
        out->max_level = (mx);                                              \
        return Y35A_WRT_OK;
    if (!out)
        return Y35A_WRT_E_ARG;
    switch (index) {
    Y35A_WRT_RAILS(Y35A_WRT_RAIL_CASE)
    default:
        return Y35A_WRT_E_ARG;
    }
#undef Y35A_WRT_RAIL_CASE
}

static inline int y35a_wrt_is_wcnss_resource(y35a_wrt_u32 type, y35a_wrt_u32 id)
{
    if (id >= 32u)
        return 0;
    if (type == Y35A_WRT_TYPE_LDOA)
        return (int)((Y35A_WRT_LDO_MASK >> id) & 1u);
    if (type == Y35A_WRT_TYPE_SMPA)
        return (int)((Y35A_WRT_SMPS_MASK >> id) & 1u);
    return 0;
}

/*
 * Build an active-set ENABLE vote for a fresh request handle.  There is
 * deliberately no disable builder: RPM sees one vote for the whole apps
 * master, so dropping L3/CX/L5/L7 would drop other apps consumers too.
 *
 * other_apps_ma:    summed load of all other apps-side consumers of this rail.
 * other_apps_level: highest level (uV, or wire corn) they require, 0 if none.
 *                   The vote carries the maximum of theirs and WCNSS's.
 * aggregated:       for shared rails the caller asserts that the two values
 *                   above are complete; otherwise the vote is refused.
 * Returns the number of 32-bit words written, or a negative status.
 */
static inline int y35a_wrt_rpm_enable_msg(int rail_index, y35a_wrt_u32 msg_id,
                                          y35a_wrt_u32 other_apps_ma,
                                          y35a_wrt_u32 other_apps_level,
                                          int aggregated,
                                          y35a_wrt_u32 *buf,
                                          y35a_wrt_u32 buf_words)
{
    struct y35a_wrt_rail r;
    y35a_wrt_u32 ma, level, kvps, words, data_len, w;

    if (!Y35A_WRT_ENABLE)
        return Y35A_WRT_E_DISABLED;
    if (!buf || msg_id < Y35A_WRT_RPM_FIRST_MSG_ID ||
        y35a_wrt_rail_get(rail_index, &r) != Y35A_WRT_OK)
        return Y35A_WRT_E_ARG;
    if (r.shared && !aggregated)
        return Y35A_WRT_E_ARG;
    if (other_apps_ma > 0x1fffu - r.load_ma) /* kernel "ma" range */
        return Y35A_WRT_E_ARG;
    if (other_apps_level > r.max_level)
        return Y35A_WRT_E_ARG;
    level = other_apps_level > r.level ? other_apps_level : r.level;
    ma = r.load_ma + other_apps_ma;
    kvps = ma ? 3u : 2u;
    data_len = kvps * 12u;
    words = 7u + kvps * 3u;
    if (buf_words < words)
        return Y35A_WRT_E_SPACE;
    buf[0] = Y35A_WRT_RPM_REQ_MAGIC;
    buf[1] = Y35A_WRT_RPM_MSG_HDR_LEN + data_len;
    buf[2] = msg_id;
    buf[3] = Y35A_WRT_RPM_SET_ACTIVE;
    buf[4] = r.type;
    buf[5] = r.id;
    buf[6] = data_len;
    w = 7u;
    buf[w++] = Y35A_WRT_KEY_SWEN; buf[w++] = 4u; buf[w++] = 1u;
    buf[w++] = r.level_key;       buf[w++] = 4u; buf[w++] = level;
    if (ma) {
        buf[w++] = Y35A_WRT_KEY_MA; buf[w++] = 4u; buf[w++] = ma;
    }
    return (int)words;
}

/* ACK: {type, req_len, rsc_id, msg_len, msg_id, [key, len, string]} */
static inline int y35a_wrt_rpm_ack_check(const y35a_wrt_u32 *ack,
                                         y35a_wrt_u32 words,
                                         y35a_wrt_u32 expected_msg_id)
{
    if (!Y35A_WRT_ENABLE)
        return Y35A_WRT_E_DISABLED;
    if (!ack || words < 5u || expected_msg_id < Y35A_WRT_RPM_FIRST_MSG_ID)
        return Y35A_WRT_E_ARG;
    if (ack[4] != expected_msg_id)
        return Y35A_WRT_E_BAD_ACK;
    if (ack[1] == Y35A_WRT_RPM_ACK_OK_LEN)
        return Y35A_WRT_OK;
    if (words >= 6u && ack[5] == Y35A_WRT_RPM_ERR_KEY)
        return Y35A_WRT_E_NACK;
    return Y35A_WRT_E_BAD_ACK;
}

#endif
