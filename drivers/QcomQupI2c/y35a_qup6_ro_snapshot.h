#ifndef Y35A_QUP6_RO_SNAPSHOT_H
#define Y35A_QUP6_RO_SNAPSHOT_H

#if defined(XNU_Y35A_A53) && XNU_Y35A_A53 && !defined(__ARM_16K_PG__) && \
    defined(Y35A_M0_RO_DIAG) && Y35A_M0_RO_DIAG == 1
#define Y35A_QUP6_M0_ENABLED 1
#include <stddef.h>
#include "y35a_tfa9897_ro_core.h"

#ifdef __cplusplus

class IOService;

// Linux v6.12 MSM8916 source identities only. No MMIO is performed here.
enum : uint32_t {
  Y35A_GCC_APCS_CLOCK_BRANCH_ENA_VOTE = 0x01845004,
  Y35A_GCC_BLSP1_AHB_CBCR = 0x01801008,
  Y35A_GCC_BLSP1_QUP6_I2C_APPS_CBCR = 0x01807020,
};

struct Y35aQup6GccWord {
  // Set only after a verified capture. Zero means missing, even if raw is zero.
  uint32_t verifiedPa;
  uint32_t raw;
};

// Ordinary RAM only. No live transfer, FIFO, selector write or gate read.
struct Y35aQup6Sample {
  bool gatesStable;  // All three GCC words and power stable throughout this sample.
  Y35aQup6GccWord apcsClockBranchEnaVote;
  Y35aQup6GccWord blsp1AhbCbcr;
  Y35aQup6GccWord blsp1Qup6I2cAppsCbcr;
  uint32_t powerGood;
  bool authorized;
  uint8_t reg;
  int count;  // Actual length or a negative Y35A_TFA_* error.
  uint8_t wire[2];
};

struct Y35aQup6Snapshot {
  IOService *provider;  // Held by the trusted publisher for the entire boot.
  uint32_t base;
  uint8_t addr7;
  bool rulesVerified;  // Safe capture sources and board power-good rule verified.
  y35a_tfa_rule powerRule;
  bool includeStatus;
  Y35aQup6Sample revision;
  Y35aQup6Sample status;  // Independent gate words for the optional second sample.
};

// Publish one immutable boot-lifetime RAM snapshot, including its provider identity.
bool native_qup6_ro_offer(const Y35aQup6Snapshot *snapshot);

extern "C" {
#endif
// Called only by the qualified bsdinit_task M0 stage, with the actual boot field.
// Supply at least 64 bytes of RAM. Emit only the returned byte count to the RAM ring.
size_t native_qup6_ro_consume(const char *line, size_t capacity, char *detail, size_t detailCapacity);
/* Speaker preparation uses the same immutable M0 capture and DT binding.
 * It cannot invoke the live REV transport or open any hardware write gate. */
int native_qup6_tfa9897_pri_prepare(const y35a_tfa_pri_config *config,
                                  y35a_tfa_pri_state *state);
#ifdef __cplusplus
}
#endif
#else
#define Y35A_QUP6_M0_ENABLED 0
#endif

#endif  // Y35A_QUP6_RO_SNAPSHOT_H
