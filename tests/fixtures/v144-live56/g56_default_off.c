/* Without Y35A_G56_GPU_ID_ENABLE the sequence makes no access at all. */
#include <assert.h>
#include <stdio.h>

#include "y35a_live56_gpu_id_v1.h"

static unsigned int calls;

static int count_read32(void *ctx, uint32_t pa, uint32_t *value)
{
    (void)ctx;
    (void)pa;
    *value = 0u;
    ++calls;
    return 0;
}

static int count_write32(void *ctx, uint32_t pa, uint32_t value)
{
    (void)ctx;
    (void)pa;
    (void)value;
    ++calls;
    return 0;
}

static void count_delay(void *ctx, uint32_t us)
{
    (void)ctx;
    (void)us;
    ++calls;
}

static void count_emit(void *ctx, const char *line)
{
    (void)ctx;
    (void)line;
    ++calls;
}

int main(void)
{
    static const y35a_g56_ops_t ops = {NULL, count_read32, count_write32, count_delay,
                                       count_emit};

    y35a_g56_run(&ops, Y35A_G56_MODE_RESTORE);
    y35a_g56_run(&ops, Y35A_G56_MODE_KEEP);
    assert(calls == 0u);
    return 0;
}
