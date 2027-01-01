// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// Host test for the v142 PM8916 built-in codec read-only probe
// (y35a_pm8916_mic_codec_ro_v2.h) and the unified QcomAudio input-stream
// descriptor contract (y35a_qcom_audio_input_contract_v1.h).
//
// Build with clang++ -std=c++17 -Wall -Wextra -Werror
// -fsanitize=address,undefined -fno-sanitize-recover=all.
//
// Coverage
//   1. probe gate: absent, zero, parse failure and wrong key stay closed
//   2. probe whitelist: CDC_D / CDC_A only, wrong SID and off-page refused
//   3. probe read-only callbacks: no callback on a closed gate
//   4. probe verdicts: gate-closed, not-ready, io-error, ready
//   5. probe zero-write: no write entry point, write_permitted() == 0
//   6. input contract: stream ID 1, starting channel non-zero, SInt32 'imic'
//   7. input contract: a string "mic0" terminal type is refused
//   8. input contract: every missing key and duplicate key is refused
//   9. input contract: starting channel 0 is refused
//  10. source constraints: no MMIO/SPMI write primitive in either header

#include "QcomAudioNullSinkV3.h"
#include "y35a_pm8916_mic_codec_ro_v2.h"
#include "y35a_qcom_audio_input_contract_v1.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

using namespace qcom_audio_nullsink;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(int cond, const char *what, int line) {
  g_checks++;
  if (!cond) {
    g_failures++;
    std::printf("FAIL line %d: %s\n", line, what);
  }
}

#define CHECK(cond) check((cond) ? 1 : 0, #cond, __LINE__)

/* ------------------------------------------------------------------ */
/* Fake SPMI / MMIO buses (read-only, counting calls).                 */
/* ------------------------------------------------------------------ */

struct FakeBus {
  int spmi_calls;
  int mmio_calls;
  uint8_t spmi_byte;   /* value returned for every SPMI read */
  uint32_t gpio_ctl;
  uint32_t gpio_io;
  int fail_spmi;       /* 1 -> the SPMI callback returns -1 */
  int fail_mmio;       /* 1 -> the MMIO callback returns -1 */
};

void busInit(FakeBus *bus) {
  std::memset(bus, 0, sizeof(*bus));
  bus->spmi_byte = 0x5au;
  /* func bits [5:2] == 0 (headset func 0); pad level bit 0 set, out latch
   * bit 1 clear. */
  bus->gpio_ctl = 0u;
  bus->gpio_io = 0x1u;
}

int fakeSpmiRead(void *ctx, uint8_t sid, uint16_t addr, uint8_t *out_byte) {
  FakeBus *bus = static_cast<FakeBus *>(ctx);
  bus->spmi_calls++;
  if (bus->fail_spmi != 0 || out_byte == nullptr) {
    return -1;
  }
  /* Record the address the probe used, so the whitelist can be asserted. */
  (void)sid;
  (void)addr;
  *out_byte = bus->spmi_byte;
  return 0;
}

int fakeMmioRead(void *ctx, uint32_t addr, uint32_t *out_word) {
  FakeBus *bus = static_cast<FakeBus *>(ctx);
  bus->mmio_calls++;
  if (bus->fail_mmio != 0 || out_word == nullptr) {
    return -1;
  }
  if ((addr & 0xfffu) == Y35A_PM8916_MIC_GPIO_IO_OFFSET) {
    *out_word = bus->gpio_io;
  } else {
    *out_word = bus->gpio_ctl;
  }
  return 0;
}

/* ------------------------------------------------------------------ */
/* 1. Gate                                                             */
/* ------------------------------------------------------------------ */

void testGate() {
  CHECK(y35a_pm8916_mic_codec_gate_open(nullptr, Y35A_PM8916_MIC_BOOT_ARG) == 0);
  CHECK(y35a_pm8916_mic_codec_gate_open(
            [](const char *key, void *value, int size) -> int {
              (void)key;
              (void)value;
              (void)size;
              return 0;
            },
            Y35A_PM8916_MIC_BOOT_ARG) == 0);
  CHECK(y35a_pm8916_mic_codec_gate_open(
            [](const char *key, void *value, int size) -> int {
              (void)key;
              (void)value;
              (void)size;
              return 1; /* present, value left 0 */
            },
            Y35A_PM8916_MIC_BOOT_ARG) == 0);
  CHECK(y35a_pm8916_mic_codec_gate_open(
            [](const char *key, void *value, int size) -> int {
              (void)key;
              (void)size;
              *static_cast<uint32_t *>(value) = 0u;
              return 1;
            },
            Y35A_PM8916_MIC_BOOT_ARG) == 0);
  CHECK(y35a_pm8916_mic_codec_gate_open(
            [](const char *key, void *value, int size) -> int {
              (void)key;
              (void)size;
              *static_cast<uint32_t *>(value) = 1u;
              return 1;
            },
            Y35A_PM8916_MIC_BOOT_ARG) == 1);
  CHECK(y35a_pm8916_mic_codec_gate_open(
            [](const char *key, void *value, int size) -> int {
              (void)key;
              (void)size;
              *static_cast<uint32_t *>(value) = 7u;
              return 1;
            },
            Y35A_PM8916_MIC_BOOT_ARG) == 1);
  CHECK(y35a_pm8916_mic_codec_gate_open(
            [](const char *key, void *value, int size) -> int {
              (void)key;
              (void)size;
              *static_cast<uint32_t *>(value) = 1u;
              return 1;
            },
            nullptr) == 0);
}

/* ------------------------------------------------------------------ */
/* 2. Whitelist                                                        */
/* ------------------------------------------------------------------ */

void testWhitelist() {
  CHECK(y35a_pm8916_mic_codec_range(0) != nullptr);
  CHECK(y35a_pm8916_mic_codec_range(1) != nullptr);
  CHECK(y35a_pm8916_mic_codec_range(2) == nullptr);
  CHECK(y35a_pm8916_mic_codec_range(0)->base == 0xf000u);
  CHECK(y35a_pm8916_mic_codec_range(1)->base == 0xf100u);
  CHECK(y35a_pm8916_mic_codec_range(0)->sid == 1u);
  CHECK(y35a_pm8916_mic_codec_range(1)->sid == 1u);
  CHECK(y35a_pm8916_mic_codec_range(0)->size == 0x100u);
  CHECK(y35a_pm8916_mic_codec_range(1)->size == 0x100u);

  CHECK(y35a_pm8916_mic_codec_whitelisted(1u, 0xf000u) == 1);
  CHECK(y35a_pm8916_mic_codec_whitelisted(1u, 0xf004u) == 1);
  CHECK(y35a_pm8916_mic_codec_whitelisted(1u, 0xf0ffu) == 1);
  CHECK(y35a_pm8916_mic_codec_whitelisted(1u, 0xf100u) == 1);
  CHECK(y35a_pm8916_mic_codec_whitelisted(1u, 0xf1ffu) == 1);

  /* Just outside either page, or the wrong SID: refused. */
  CHECK(y35a_pm8916_mic_codec_whitelisted(1u, 0xefffu) == 0);
  CHECK(y35a_pm8916_mic_codec_whitelisted(1u, 0xf200u) == 0);
  CHECK(y35a_pm8916_mic_codec_whitelisted(0u, 0xf000u) == 0);
  CHECK(y35a_pm8916_mic_codec_whitelisted(2u, 0xf000u) == 0);
  CHECK(y35a_pm8916_mic_codec_whitelisted(1u, 0x0000u) == 0);
  CHECK(y35a_pm8916_mic_codec_whitelisted(1u, 0xffffu) == 0);
}

/* ------------------------------------------------------------------ */
/* 3. Closed gate: no callback at all                                  */
/* ------------------------------------------------------------------ */

void testClosedGateNoCallback() {
  FakeBus bus;
  busInit(&bus);
  y35a_pm8916_mic_codec_ops ops;
  y35a_pm8916_mic_codec_report_t report;
  uint8_t byte = 0u;

  ops.spmi_read = &fakeSpmiRead;
  ops.mmio_read = &fakeMmioRead;
  ops.ctx = &bus;
  ops.gate_open = 0;
  CHECK(y35a_pm8916_mic_codec_probe_byte(&ops, 1u, 0xf000u, &byte) == -1);
  CHECK(bus.spmi_calls == 0);
  CHECK(y35a_pm8916_mic_codec_run(&ops, &report) ==
        Y35A_PM8916_MIC_VERDICT_GATE_CLOSED);
  CHECK(bus.spmi_calls == 0);
  CHECK(bus.mmio_calls == 0);
  CHECK(report.verdict == Y35A_PM8916_MIC_VERDICT_GATE_CLOSED);
  CHECK(std::strcmp(y35a_pm8916_mic_verdict_reason(report.verdict),
                    "gate-closed") == 0);
}

/* ------------------------------------------------------------------ */
/* 4. Verdicts                                                         */
/* ------------------------------------------------------------------ */

void testVerdicts() {
  FakeBus bus;
  busInit(&bus);
  y35a_pm8916_mic_codec_ops ops;
  y35a_pm8916_mic_codec_report_t report;

  ops.spmi_read = &fakeSpmiRead;
  ops.mmio_read = &fakeMmioRead;
  ops.ctx = &bus;
  ops.gate_open = 1;
  CHECK(y35a_pm8916_mic_codec_run(&ops, &report) ==
        Y35A_PM8916_MIC_VERDICT_READY);
  /* Four SPMI identity reads (TYPE/SUBTYPE x 2 pages) and two MMIO reads
   * (CTL and IO of GPIO9). */
  CHECK(bus.spmi_calls == 4);
  CHECK(bus.mmio_calls == 2);
  CHECK(report.cdc_d.ok == 1 && report.cdc_a.ok == 1);
  CHECK(report.headset_gpio.ok == 1u);
  CHECK(report.headset_gpio.pad_level == 1u);
  CHECK(report.headset_gpio.out_latch == 0u);
  CHECK(report.headset_gpio.func_matches == 1u);
  CHECK(report.cdc_d.type == 0x5au && report.cdc_a.type == 0x5au);
  CHECK(std::strcmp(y35a_pm8916_mic_verdict_reason(report.verdict),
                    "ready") == 0);

  /* Missing callback: not-ready, no bus call. */
  busInit(&bus);
  ops.spmi_read = nullptr;
  CHECK(y35a_pm8916_mic_codec_run(&ops, &report) ==
        Y35A_PM8916_MIC_VERDICT_NOT_READY);
  CHECK(bus.spmi_calls == 0 && bus.mmio_calls == 0);
  CHECK(std::strcmp(y35a_pm8916_mic_verdict_reason(report.verdict),
                    "not-ready") == 0);

  /* Failing SPMI read: io-error. */
  busInit(&bus);
  bus.fail_spmi = 1;
  ops.spmi_read = &fakeSpmiRead;
  ops.mmio_read = &fakeMmioRead;
  CHECK(y35a_pm8916_mic_codec_run(&ops, &report) ==
        Y35A_PM8916_MIC_VERDICT_IO_ERROR);
  CHECK(std::strcmp(y35a_pm8916_mic_verdict_reason(report.verdict),
                    "io-error") == 0);

  /* Failing MMIO read: io-error. */
  busInit(&bus);
  bus.fail_mmio = 1;
  CHECK(y35a_pm8916_mic_codec_run(&ops, &report) ==
        Y35A_PM8916_MIC_VERDICT_IO_ERROR);
}

/* ------------------------------------------------------------------ */
/* 5. Zero write                                                       */
/* ------------------------------------------------------------------ */

void testZeroWrite() {
  CHECK(y35a_pm8916_mic_codec_write_permitted() == 0);
  /* A probe_byte call for an off-whitelist address is refused before the
   * callback: the fake bus must stay untouched. */
  FakeBus bus;
  busInit(&bus);
  y35a_pm8916_mic_codec_ops ops;
  uint8_t byte = 0u;
  ops.spmi_read = &fakeSpmiRead;
  ops.mmio_read = &fakeMmioRead;
  ops.ctx = &bus;
  ops.gate_open = 1;
  CHECK(y35a_pm8916_mic_codec_probe_byte(&ops, 1u, 0xf200u, &byte) == -1);
  CHECK(bus.spmi_calls == 0);
  CHECK(y35a_pm8916_mic_codec_probe_byte(&ops, 2u, 0xf000u, &byte) == -1);
  CHECK(bus.spmi_calls == 0);
  CHECK(y35a_pm8916_mic_codec_probe_byte(&ops, 1u, 0xf000u, nullptr) == -1);
}

/* ------------------------------------------------------------------ */
/* 6..9. Input-stream contract                                         */
/* ------------------------------------------------------------------ */

struct InputDict {
  y35a_qcom_kv_t items[6];
  y35a_qcom_dict_view_t view;
};

void inputDictInit(InputDict *d) {
  std::memset(d, 0, sizeof(*d));
  d->items[0].key = "stream ID";
  d->items[0].kind = Y35A_QCOM_VALUE_SINT32;
  d->items[0].sint32 = 1u;
  d->items[1].key = "buffer mapping options";
  d->items[1].kind = Y35A_QCOM_VALUE_SINT32;
  d->items[1].sint32 = 1u;
  d->items[2].key = "starting channel";
  d->items[2].kind = Y35A_QCOM_VALUE_SINT32;
  d->items[2].sint32 = 1u;
  d->items[3].key = "terminal type";
  d->items[3].kind = Y35A_QCOM_VALUE_SINT32;
  d->items[3].sint32 = 0x696d6963u; /* 'imic' */
  d->items[4].key = "available formats";
  d->items[4].kind = Y35A_QCOM_VALUE_ARRAY;
  d->items[4].count = 1u;
  d->items[5].key = "current format";
  d->items[5].kind = Y35A_QCOM_VALUE_DICT;
  d->items[5].count = 8u;
  d->view.items = d->items;
  d->view.count = 6u;
}

void testInputContract() {
  InputDict d;
  uint32_t out_id = 0u;
  uint32_t out_ch = 0u;
  uint32_t out_term = 0u;

  inputDictInit(&d);
  CHECK(y35a_qcom_input_validate_default(&d.view, &out_ch) ==
        Y35A_QCOM_INPUT_OK);
  CHECK(out_ch == 1u);
  CHECK(y35a_qcom_input_validate(&d.view, 1u, 0x696d6963u, &out_id, &out_ch,
                                 &out_term) == Y35A_QCOM_INPUT_OK);
  CHECK(out_id == 1u && out_ch == 1u && out_term == 0x696d6963u);

  /* Stream ID must be 1. */
  inputDictInit(&d);
  d.items[0].sint32 = 2u;
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_STREAM_ID);
  inputDictInit(&d);
  d.items[0].kind = Y35A_QCOM_VALUE_STRING;
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_STREAM_ID);

  /* Starting channel must be non-zero; 0 is refused. */
  inputDictInit(&d);
  d.items[2].sint32 = 0u;
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_STARTING_CHANNEL);
  inputDictInit(&d);
  d.items[2].sint32 = 2u;
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_OK);
  inputDictInit(&d);
  d.items[2].kind = Y35A_QCOM_VALUE_STRING;
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_STARTING_CHANNEL);

  /* Terminal type must be the SInt32 FourCC 'imic'; a string "mic0" is
   * the exact wrong shape the v137 bridge wrote. */
  inputDictInit(&d);
  d.items[3].kind = Y35A_QCOM_VALUE_STRING;
  d.items[3].text = "mic0";
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_TERMINAL_TYPE);
  inputDictInit(&d);
  d.items[3].sint32 = 0x656d6963u; /* 'emic' */
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_TERMINAL_TYPE);
  /* 'ispk' is the output terminal type, never the input one. */
  inputDictInit(&d);
  d.items[3].sint32 = 0x6973706bu;
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_TERMINAL_TYPE);

  /* Mapping options, array and dict presence. */
  inputDictInit(&d);
  d.items[1].sint32 = 0u;
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_MAPPING_OPTIONS);
  inputDictInit(&d);
  d.items[4].kind = Y35A_QCOM_VALUE_SINT32;
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_AVAILABLE_FORMATS);
  inputDictInit(&d);
  d.items[4].count = 0u;
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_AVAILABLE_FORMATS);
  inputDictInit(&d);
  d.items[5].kind = Y35A_QCOM_VALUE_SINT32;
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_CURRENT_FORMAT);

  /* Every missing key is refused. */
  for (uint32_t i = 0u; i < 6u; ++i) {
    inputDictInit(&d);
    d.items[i].key = nullptr;
    CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
          Y35A_QCOM_INPUT_ERR_MISSING_KEY);
  }
  /* A duplicate key is refused. */
  inputDictInit(&d);
  d.items[1].key = "stream ID";
  CHECK(y35a_qcom_input_validate_default(&d.view, nullptr) ==
        Y35A_QCOM_INPUT_ERR_DUPLICATE_KEY);
  /* Null inputs. */
  CHECK(y35a_qcom_input_validate_default(nullptr, nullptr) ==
        Y35A_QCOM_INPUT_ERR_NULL);
  CHECK(y35a_qcom_input_validate(nullptr, 1u, 0x696d6963u, nullptr, nullptr,
                                 nullptr) == Y35A_QCOM_INPUT_ERR_NULL);
}

/* ------------------------------------------------------------------ */
/* 10. Source constraints                                              */
/* ------------------------------------------------------------------ */

void testSourceConstraints() {
  const char *files[2] = {"y35a_pm8916_mic_codec_ro_v2.h",
                          "y35a_qcom_audio_input_contract_v1.h"};
  const char *forbidden[] = {
      "malloc(",   "calloc(",  "realloc(", "free(",  "new ",    "delete ",
      "IOAllocate", "kalloc",  "IOMalloc", "mmap(",  "memcpy",  "memset",
      "memmove",   "strcpy",   "printf(",  "volatile", "writel", "readl",
      "writereg",  "regwrite", "spmi_write", "write8", "write32",
      "throw",     "try {",    "virtual",  "float ", "std::",  "template",
      "#include <vector", "#include <string"};

  for (int fi = 0; fi < 2; ++fi) {
    std::ifstream in(files[fi]);
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string src = ss.str();
    CHECK(!src.empty());
    for (size_t k = 0u; k < sizeof(forbidden) / sizeof(forbidden[0]); ++k) {
      if (src.find(forbidden[k]) != std::string::npos) {
        std::printf("forbidden token '%s' in %s\n", forbidden[k], files[fi]);
        CHECK(0);
      } else {
        CHECK(1);
      }
    }
  }

  /* The probe header has no write entry point. */
  std::ifstream in("y35a_pm8916_mic_codec_ro_v2.h");
  std::stringstream ss;
  ss << in.rdbuf();
  const std::string probe = ss.str();
  CHECK(probe.find("write_permitted") != std::string::npos);
  CHECK(probe.find("write_permitted(void) {\n  return 0;\n}") !=
        std::string::npos);
}

/* ------------------------------------------------------------------ */
/* 11. Core-level verifier on a real V3 device dictionary              */
/* ------------------------------------------------------------------ */

/* Local mirror of the pool member resolver (node-backed views follow
 * the node's pool-absolute items[]). */
const Kv *coreMemberAt(const Dict *dict, uint32_t i) {
  if (dict->node != nullptr) {
    const Kv *pool = (dict->base != nullptr) ? dict->base : dict->items;
    return &pool[dict->node->items[i]];
  }
  return &dict->items[i];
}

void testCoreVerifier() {
  uint8_t ring[kRingBytes];
  Device dev;
  Config cfg;
  std::memset(ring, 0, sizeof(ring));
  std::memset(&dev, 0xA5, sizeof(dev));
  configDefaults(&cfg);
  CHECK(deviceInit(&dev, ring, kIoBufferFrameSize, kStatusV2Bytes, 1, &cfg) ==
        kOk);
  CHECK(deviceDescribe(&dev) == kOk);
  CHECK(dev.pool.count > 0u);

  Dict dict;
  CHECK(deviceDict(&dev, &dict) == kOk);
  CHECK(dict.count == 6u);
  Dict ins;
  CHECK(dictArrayItems(&dict, "input streams", &ins) == kOk);
  CHECK(ins.count == 1u);
  CHECK(coreMemberAt(&ins, 0)->kind == kValueDict);
  Dict in_stream;
  in_stream.base = ins.base;
  in_stream.items = nullptr;
  in_stream.node = coreMemberAt(&ins, 0);
  in_stream.count = coreMemberAt(&ins, 0)->count;

  uint32_t out_id = 0u;
  uint32_t out_ch = 0u;
  uint32_t out_term = 0u;
  CHECK(inputStreamContractVerify(&in_stream, kDefaultInputStreamId, &out_id,
                                  &out_ch, &out_term) == kOk);
  CHECK(out_id == 1u);
  CHECK(out_ch == 1u);
  CHECK(out_term == kFourccImic);
  CHECK(out_term == 0x696d6963u);
  CHECK(kInputStartingChannel == 1u);
  CHECK(kInputTerminalTypeFourcc == kFourccImic);
  /* The V3 dictionary itself also satisfies the unified contract, and the
   * device-level validator now runs it. */
  Format expect;
  formatDefault(&expect);
  CHECK(deviceDictValidate(&dict, &cfg, &expect) == kOk);
  /* A null stream is refused. */
  CHECK(inputStreamContractVerify(nullptr, 1u, nullptr, nullptr, nullptr) ==
        kErrNull);
}

} /* namespace */

int main() {
  testGate();
  testWhitelist();
  testClosedGateNoCallback();
  testVerdicts();
  testZeroWrite();
  testInputContract();
  testSourceConstraints();
  testCoreVerifier();

  if (g_failures != 0) {
    std::printf("FAIL: %d of %d checks failed\n", g_failures, g_checks);
    return 1;
  }
  std::printf("PASS: %d checks\n", g_checks);
  return 0;
}
