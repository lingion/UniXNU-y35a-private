/* With the compile gate at its default, no access and no line happens. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "y35a_live56_bms_vadc_v1.h"

static unsigned calls;

static int load(void *ctx, uint32_t pa, uint32_t *value)
{
    (void)ctx;
    (void)pa;
    *value = 0x20010000u;
    ++calls;
    return 0;
}

static int store(void *ctx, uint32_t pa, uint32_t value)
{
    (void)ctx;
    (void)pa;
    (void)value;
    ++calls;
    return 0;
}

static void delay_us(void *ctx, uint32_t us)
{
    (void)ctx;
    (void)us;
    ++calls;
}

static void emit(void *ctx, const char *line)
{
    (void)ctx;
    (void)line;
    ++calls;
}

int main(void)
{
    const y35a_b56_ops_t ops = {0, load, store, delay_us, emit};

    y35a_b56_run(&ops);
    assert(calls == 0u);
    assert(Y35A_PM8916_BMS_VADC_ENABLE == 0);
    puts("b56_default_off ok");
    return 0;
}
