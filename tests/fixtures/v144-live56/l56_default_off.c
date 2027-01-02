/* With the compile gate left at its default, nothing is loaded or printed. */
#include <assert.h>
#include <stdio.h>
#include "y35a_live56_tsens_ro_v1.h"

static unsigned int touched;

static int model_read32(void *ctx, uint32_t pa, uint32_t *value)
{
    (void)ctx;
    (void)pa;
    *value = 1u;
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
    const y35a_l56_ops_t ops = {NULL, model_read32, model_emit};

    assert(Y35A_L56_TSENS_ENABLE == 0);
    y35a_l56_run(&ops);
    assert(touched == 0u);
    puts("L56_DEFAULT_OFF_OK");
    return 0;
}
