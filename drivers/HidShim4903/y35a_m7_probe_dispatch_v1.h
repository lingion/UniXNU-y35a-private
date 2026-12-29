#ifndef Y35A_M7_PROBE_DISPATCH_V1_H
#define Y35A_M7_PROBE_DISPATCH_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct y35a_a306_ops_v10;

enum y35a_m7_bit_v1 {
    Y35A_M7_A306_M1 = 1u << 0,
    Y35A_M7_AUDIO_V5 = 1u << 1,
    Y35A_M7_WCNSS_V2 = 1u << 2,
    Y35A_M7_PSHOLD_STATUS_RO = 1u << 3,
    Y35A_M7_KNOWN = 0x0f
};

enum y35a_m7_status_v1 {
    Y35A_M7_STOP = -1,
    Y35A_M7_HOLD = 0,
    Y35A_M7_PASS = 1
};

typedef enum y35a_m7_status_v1 (*y35a_m7_probe_ro_v1)(void *ctx);

/* Bind synchronous, side-effect-free status queries only. The caller owns
 * immutable bindings and must verify read safety for each subsystem. */
struct y35a_m7_probes_v1 {
    const struct y35a_a306_ops_v10 *a306_m1;
    void *ctx;
    y35a_m7_probe_ro_v1 audio_v5_ro;       /* rail and mux inspection only */
    y35a_m7_probe_ro_v1 wcnss_v2_ro;       /* firmware layout inspection only */
    y35a_m7_probe_ro_v1 pshold_status_ro;  /* status only */
};

struct y35a_m7_result_v1 {
    uint8_t requested;
    uint8_t passed;
    uint8_t held;
    uint8_t stopped;
    uint8_t invalid;
};

/* Pass the raw XNU command line and its readable capacity including NUL.
 * At most 255 text bytes, unquoted tokens separated by spaces or tabs.
 * One y35a_m7=<hex> accepts 1..8 digits with optional 0x. Missing means off.
 * Invalid input disables the entire mask before any callback. Selected
 * probes run independently in bit order. Missing bindings report HOLD. */
struct y35a_m7_result_v1 y35a_m7_probe_dispatch_v1(
    const char *boot_args, size_t capacity, const struct y35a_m7_probes_v1 *probes);

#ifdef __cplusplus
}
#endif
#endif
