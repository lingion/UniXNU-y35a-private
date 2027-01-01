// SPDX-License-Identifier: BSD-2-Clause-Patent
// Negative compile case: the read-only core exposes no RTC write API, so this
// program must fail to compile. It is never linked or run.
#include "Pd1502RtcVibSensorsRoCore.h"
int main() {
  pd1502_ro::RtcSummary r = {};
  return pd1502_ro::rtcWrite(1, 1, 0x6000u, 4u, &r);
}
