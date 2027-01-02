/* SPDX-License-Identifier: BSD-2-Clause
 * Host contract test for the Y35A TSENS thermal bridge. Compiles as C11 and C++17.
 */
#include "../y35a_tsens_thermal_bridge.h"
#include <stdio.h>
#include <string.h>

static unsigned checks;
static unsigned failures;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    ++failures; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); } } while (0)

struct fake_bus {
    unsigned calls;
    uint32_t last_address;
    uint32_t word;
    int fail;
};

static int fake_read32(void *ctx, uint32_t address, uint32_t *word)
{
    struct fake_bus *bus = (struct fake_bus *)ctx;
    bus->calls++;
    bus->last_address = address;
    if (bus->fail)
        return -1;
    *word = bus->word;
    return 0;
}

static void test_gate_default_closed(void)
{
    struct fake_bus bus;
    y35a_tsens_bridge_io io;
    uint16_t raw = 0xAAAu;
    int32_t mc = 0x55555;
    int level = 0x7;
    y35a_tsens_bridge_coeff coeff = { 1000, 0, 1 };
    y35a_tsens_bridge_state state;
    memset(&bus, 0, sizeof(bus));
    io.read32 = fake_read32;
    io.ctx = &bus;
    y35a_tsens_bridge_state_init(&state);
    CHECK(!y35a_tsens_bridge_gate_open(0, 1));
    CHECK(!y35a_tsens_bridge_gate_open(1, 0));
    CHECK(!y35a_tsens_bridge_gate_open(1, 2));
    CHECK(y35a_tsens_bridge_gate_open(1, 1));
    CHECK(y35a_tsens_bridge_read_code(0, 1, &io, 0, &raw) == Y35A_TSENS_BRIDGE_GATE_CLOSED);
    CHECK(y35a_tsens_bridge_read_code(1, 0, &io, 0, &raw) == Y35A_TSENS_BRIDGE_GATE_CLOSED);
    CHECK(y35a_tsens_bridge_sample(0, 1, &io, 0, &coeff, &state, &mc, &level) == Y35A_TSENS_BRIDGE_GATE_CLOSED);
    CHECK(bus.calls == 0);
    CHECK(raw == 0xAAAu);
    CHECK(mc == 0x55555);
    CHECK(level == 0x7);
    CHECK(state.level == Y35A_TSENS_BRIDGE_LEVEL_OK);
}

static void test_unbound_and_args(void)
{
    struct fake_bus bus;
    y35a_tsens_bridge_io io;
    uint16_t raw = 0;
    memset(&bus, 0, sizeof(bus));
    io.read32 = NULL;
    io.ctx = &bus;
    CHECK(y35a_tsens_bridge_read_code(1, 1, &io, 0, &raw) == Y35A_TSENS_BRIDGE_UNBOUND);
    CHECK(raw == 0);
    CHECK(y35a_tsens_bridge_read_code(1, 1, NULL, 0, &raw) == Y35A_TSENS_BRIDGE_BAD_ARGUMENT);
    io.read32 = fake_read32;
    CHECK(y35a_tsens_bridge_read_code(1, 1, &io, 0, NULL) == Y35A_TSENS_BRIDGE_BAD_ARGUMENT);
    CHECK(y35a_tsens_bridge_read_code(1, 1, &io, 5, &raw) == Y35A_TSENS_BRIDGE_SLOT_OUT_OF_RANGE);
    CHECK(bus.calls == 0);
}

static void test_whitelist_and_extract(void)
{
    struct fake_bus bus;
    y35a_tsens_bridge_io io;
    uint16_t raw = 0;
    unsigned slot;
    const uint32_t expected[5] = { 0x004a9030u, 0x004a9034u, 0x004a9038u, 0x004a9040u, 0x004a9044u };
    memset(&bus, 0, sizeof(bus));
    io.read32 = fake_read32;
    io.ctx = &bus;
    for (slot = 0; slot < 5; ++slot) {
        CHECK(y35a_tsens_bridge_read_code(1, 1, &io, slot, &raw) == Y35A_TSENS_BRIDGE_SUCCESS);
        CHECK(bus.last_address == expected[slot]);
    }
    bus.word = 0xFFFFFC2Au;
    CHECK(y35a_tsens_bridge_read_code(1, 1, &io, 0, &raw) == Y35A_TSENS_BRIDGE_SUCCESS);
    CHECK(raw == 0x02Au);
    bus.fail = 1;
    CHECK(y35a_tsens_bridge_read_code(1, 1, &io, 0, &raw) == Y35A_TSENS_BRIDGE_READ_FAILED);
}

static void test_code_to_mc(void)
{
    y35a_tsens_bridge_coeff coeff = { 1000, 0, 1 };
    y35a_tsens_bridge_coeff invalid = { 1000, 0, 0 };
    y35a_tsens_bridge_coeff zero_slope = { 0, 0, 1 };
    int32_t mc = 0;
    CHECK(y35a_tsens_bridge_code_to_mc(&coeff, 0x3FFu, &mc) == Y35A_TSENS_BRIDGE_SUCCESS);
    CHECK(y35a_tsens_bridge_code_to_mc(&coeff, 0x400u, &mc) == Y35A_TSENS_BRIDGE_CODE_OUT_OF_RANGE);
    CHECK(y35a_tsens_bridge_code_to_mc(&invalid, 10u, &mc) == Y35A_TSENS_BRIDGE_NO_COEFFICIENT);
    CHECK(y35a_tsens_bridge_code_to_mc(&zero_slope, 10u, &mc) == Y35A_TSENS_BRIDGE_NO_COEFFICIENT);
    CHECK(y35a_tsens_bridge_code_to_mc(NULL, 10u, &mc) == Y35A_TSENS_BRIDGE_BAD_ARGUMENT);
}

static int ramp(const int32_t *inputs, const int *expected, unsigned count)
{
    y35a_tsens_bridge_state state;
    unsigned index;
    y35a_tsens_bridge_state_init(&state);
    for (index = 0; index < count; ++index) {
        if (y35a_tsens_bridge_throttle_update(&state, inputs[index]) != expected[index])
            return 0;
    }
    return 1;
}

static void test_throttle_ramp(void)
{
    const int32_t inputs[] = { 55000, 61000, 85000, 96000, 90000, 76000, 65000, 55000, 44000 };
    const int expected[] = {
        Y35A_TSENS_BRIDGE_LEVEL_OK, Y35A_TSENS_BRIDGE_LEVEL_1, Y35A_TSENS_BRIDGE_LEVEL_2,
        Y35A_TSENS_BRIDGE_LEVEL_3, Y35A_TSENS_BRIDGE_LEVEL_3, Y35A_TSENS_BRIDGE_LEVEL_2,
        Y35A_TSENS_BRIDGE_LEVEL_1, Y35A_TSENS_BRIDGE_LEVEL_1, Y35A_TSENS_BRIDGE_LEVEL_OK
    };
    CHECK(ramp(inputs, expected, 9));
}

static void test_throttle_boundaries(void)
{
    y35a_tsens_bridge_state state;
    y35a_tsens_bridge_state_init(&state);
    CHECK(y35a_tsens_bridge_throttle_update(&state, 60000) == Y35A_TSENS_BRIDGE_LEVEL_1);
    CHECK(y35a_tsens_bridge_throttle_update(&state, 50000) == Y35A_TSENS_BRIDGE_LEVEL_1);
    CHECK(y35a_tsens_bridge_throttle_update(&state, 49999) == Y35A_TSENS_BRIDGE_LEVEL_OK);
    y35a_tsens_bridge_state_init(&state);
    CHECK(y35a_tsens_bridge_throttle_update(&state, 94000) == Y35A_TSENS_BRIDGE_LEVEL_3);
    CHECK(y35a_tsens_bridge_throttle_update(&state, 79000) == Y35A_TSENS_BRIDGE_LEVEL_3);
    CHECK(y35a_tsens_bridge_throttle_update(&state, 78999) == Y35A_TSENS_BRIDGE_LEVEL_2);
}

static void test_sample_end_to_end(void)
{
    struct fake_bus bus;
    y35a_tsens_bridge_io io;
    y35a_tsens_bridge_coeff coeff = { 1000, 0, 1 };
    y35a_tsens_bridge_state state;
    int32_t mc = 0;
    int level = -1;
    memset(&bus, 0, sizeof(bus));
    io.read32 = fake_read32;
    io.ctx = &bus;
    y35a_tsens_bridge_state_init(&state);
    bus.word = 61u;
    CHECK(y35a_tsens_bridge_sample(1, 1, &io, 0, &coeff, &state, &mc, &level) == Y35A_TSENS_BRIDGE_SUCCESS);
    CHECK(mc == 61000);
    CHECK(level == Y35A_TSENS_BRIDGE_LEVEL_1);
}

static void test_bus_fault_sentinel_rejected(void)
{
    struct fake_bus bus;
    y35a_tsens_bridge_io io;
    y35a_tsens_bridge_coeff coeff = { 1000, 0, 1 };
    y35a_tsens_bridge_state state;
    uint16_t raw = 0x155u;
    int32_t mc = 0x4242;
    int level = 0x9;
    memset(&bus, 0, sizeof(bus));
    io.read32 = fake_read32;
    io.ctx = &bus;
    y35a_tsens_bridge_state_init(&state);
    bus.word = 0xFFFFFFFFu;
    CHECK(y35a_tsens_bridge_read_code(1, 1, &io, 0, &raw) == Y35A_TSENS_BRIDGE_BUS_FAULT);
    CHECK(raw == 0x155u);
    CHECK(bus.calls == 1);
    CHECK(y35a_tsens_bridge_sample(1, 1, &io, 1, &coeff, &state, &mc, &level) == Y35A_TSENS_BRIDGE_BUS_FAULT);
    CHECK(mc == 0x4242);
    CHECK(level == 0x9);
    CHECK(state.level == Y35A_TSENS_BRIDGE_LEVEL_OK);
    CHECK(bus.calls == 2);
    bus.word = 0xFFFFFFFEu;
    CHECK(y35a_tsens_bridge_read_code(1, 1, &io, 0, &raw) == Y35A_TSENS_BRIDGE_SUCCESS);
    CHECK(raw == 0x3FEu);
    bus.word = 0x3FFu;
    CHECK(y35a_tsens_bridge_read_code(1, 1, &io, 0, &raw) == Y35A_TSENS_BRIDGE_SUCCESS);
    CHECK(raw == 0x3FFu);
    bus.word = 35u;
    CHECK(y35a_tsens_bridge_sample(1, 1, &io, 2, &coeff, &state, &mc, &level) == Y35A_TSENS_BRIDGE_SUCCESS);
    CHECK(mc == 35000);
    CHECK(level == Y35A_TSENS_BRIDGE_LEVEL_OK);
}

int main(void)
{
    test_gate_default_closed();
    test_unbound_and_args();
    test_whitelist_and_extract();
    test_code_to_mc();
    test_throttle_ramp();
    test_throttle_boundaries();
    test_sample_end_to_end();
    test_bus_fault_sentinel_rejected();
    if (failures != 0) {
        fprintf(stderr, "FAILED %u of %u checks\n", failures, checks);
        return 1;
    }
    printf("ALL_TESTS_PASSED checks=%u\n", checks);
    return 0;
}
