/* Default build (compile gate untouched): every entry point must be inert. */
#include <stdio.h>

#include "y35a_live54_qup46_ro_v144.h"

#if Y35A_L54_QUP46_ENABLE != 0
#error "the default of the compile gate must be 0"
#endif

static int accesses;
static int r32(void *c, uint32_t p, uint32_t *v) { (void)c; (void)p; *v = 0; ++accesses; return 0; }
static int w32(void *c, uint32_t p, uint32_t v) { (void)c; (void)p; (void)v; ++accesses; return 0; }
static void dly(void *c, uint32_t u) { (void)c; (void)u; ++accesses; }
static void emit(void *c, const char *l) { (void)c; (void)l; ++accesses; }

int main(void)
{
    y35a_q46_ops_t o = {0, r32, w32, dly, emit};
    y35a_q46_smb_report_t smb;
    y35a_q46_tfa_report_t tfa;
    y35a_q46_run_t r;
    uint32_t mask;
    int bad = 0;

    for (mask = 0; mask <= 0x3ffu; ++mask) {
        y35a_q46_run(&o, mask);
        bad += y35a_q46_run_smb358(&o, mask, &smb, &r) != Y35A_Q46_ERR_DISABLED;
        bad += y35a_q46_run_tfa9897(&o, mask, &tfa, &r) != Y35A_Q46_ERR_DISABLED;
    }
    printf("default-off masks=1024 accesses=%d bad=%d\n", accesses, bad);
    return accesses || bad;
}
