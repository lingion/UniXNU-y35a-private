/* Default build (compile gate untouched): every entry point must be inert. */
#include <stdio.h>

#include "y35a_live55_audio_ro_probe_v1.h"

#if Y35A_L55_AUDIO_RO_ENABLE != 0
#error "the default of the compile gate must be 0"
#endif

static int accesses;
static int r32(void *c, uint32_t p, uint32_t *v) { (void)c; (void)p; *v = 0; ++accesses; return 0; }
static void emit(void *c, const char *l) { (void)c; (void)l; ++accesses; }

int main(void)
{
    const y35a_a55_ops_t o = {0, r32, emit};
    y35a_a55_report_t rep;
    uint32_t mask;
    int bad = 0;

    for (mask = 0; mask <= 0x3ffu; ++mask) {
        y35a_a55_run(&o, mask);
        bad += y35a_a55_snapshot(&o, mask, &rep) != Y35A_A55_DISABLED;
    }
    printf("default-off masks=1024 accesses=%d bad=%d\n", accesses, bad);
    return accesses || bad;
}
