// SPDX-License-Identifier: BSD-2-Clause-Patent
// Negative compile case: there is no vibrator control or enable API.
#include "Pd1502RtcVibSensorsRoCore.h"
int main() {
  pd1502_ro::VibSummary v = {};
  return pd1502_ro::vibratorEnable(1, 1, 1, &v);
}
