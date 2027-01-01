// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef QCOM_SDCC2_RO_DEVICE_H
#define QCOM_SDCC2_RO_DEVICE_H

#include <IOKit/IOService.h>
#include <IOKit/IOLocks.h>
#include "QcomSdcc2RoCore.h"

// Exact XNU IOService ABI. Not a storage-family driver and not a replacement
// for the existing SDHC1/SDHC2 drivers. No user client, no IRQ, no DMA.
class QcomSdcc2RoDevice : public IOService {
  OSDeclareDefaultStructors(QcomSdcc2RoDevice)
public:
  bool init(OSDictionary *dictionary = nullptr) override;
  void free() override;
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  // Platform caller must serialize configuration with start/stop and must
  // supply a boot-args buffer valid until start() returns. The buffer is
  // copied into a bounded fixed-size field; the read callback and its ctx
  // stay caller-owned and are used only during start().
  IOReturn configureReadOnly(const char *bootargs, size_t capacity,
                             unsigned dtb_identity_attested,
                             unsigned hc_access_attested,
                             y35a_sdcc2_read_fn read, void *ctx);
  bool copySummary(qcom_sdcc2_ro::Summary *out);
  bool running();
private:
  bool publishProperties();
  void releaseResources();
  IOLock *_lock;
  qcom_sdcc2_ro::Summary _summary;
  char _bootargs[Y35A_SDCC2_BOOTARGS_MAX];
  size_t _bootargs_capacity;
  unsigned _dtb_identity_attested;
  unsigned _hc_access_attested;
  y35a_sdcc2_read_fn _read;
  void *_ctx;
  bool _started;
};

extern "C" {
struct QcomSdcc2RoStats { uint32_t starts; uint32_t registered; uint32_t stops; };
extern QcomSdcc2RoStats native_qcom_sdcc2_ro_stats;
}
#endif
