/* With the compile gate left at its default, no mask reaches a load. */
#include <assert.h>
#include <stdio.h>
#include "y35a_live55_hw_probes_v1.h"

static unsigned int touched;

static int model_read32(void *ctx, uint32_t pa, uint32_t *value)
{
    (void)ctx;
    (void)pa;
    *value = 0u;
    ++touched;
    return 0;
}

static void model_emit(void *ctx, const char *line)
{
    (void)ctx;
    (void)line;
    ++touched;
}

int main(void)
{
    const y35a_l55_ops_t ops = {NULL, model_read32, model_emit};
    uint32_t mask;

    assert(Y35A_L55_HW_PROBES_ENABLE == 0);
    for (mask = 0u; mask <= 32u; ++mask) y35a_l55_run(&ops, mask);
    assert(touched == 0u);
    puts("L55_DEFAULT_OFF_OK");
    return 0;
}
