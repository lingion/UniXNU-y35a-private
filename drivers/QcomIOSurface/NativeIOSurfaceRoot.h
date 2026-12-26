// SPDX-License-Identifier: BSD-2-Clause-Patent
// NativeIOSurfaceRoot - Phase-1 stand-in for IOSurfaceRoot. The 16G102
// framework finds the service by NAME (IOServiceNameMatching(
// "IOCoreSurfaceRoot")), opens it and handshakes with selector 0xd; without
// it every IOSurface client retries 241x and aborts. Every decision on the
// user-client path is IOSurfaceCore.h (locked by Test/iosurface_host.cpp).
#ifndef QCOMIOSURFACE_NATIVEIOSURFACEROOT_H
#define QCOMIOSURFACE_NATIVEIOSURFACEROOT_H

#include <IOKit/IOLocks.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>

#include "IOSurfaceCore.h"

class IOBufferMemoryDescriptor;
class IOMemoryMap;
class OSDictionary;

// Lightweight kernel OSObject backing a real Mach send right exported to
// userland by kSelCreateMachPort (0x22) via IOUserClient::copyPortNameForObjectInTask
// and resolved across tasks by kSelLookupFromMachPort (0x21).
class QcomIOSurfacePortToken : public OSObject {
  OSDeclareDefaultStructors(QcomIOSurfacePortToken)

 public:
  static QcomIOSurfacePortToken *withSurfaceId(uint32_t id);
  uint32_t surfaceId() const { return surfaceId_; }
  void invalidate() { surfaceId_ = 0; }

 private:
  uint32_t surfaceId_ = 0;
};

// Non-invasive QcomDisplay hook: SwapEnd may read surface pixels by id.
// Copies under the root gate with IOSurfaceCore bounds checks; returns 0 on
// success or an iosurfacecore::Err. No pointer into surface memory escapes.
extern "C" {
struct qcom_iosurface_desc {
  uint32_t id, width, height, bytesPerElement, bytesPerRow, pixelFormat, allocSize, seed;
};
uint32_t qcom_iosurface_describe(uint32_t id, struct qcom_iosurface_desc *out);
// Kernel-owned surface for QcomDisplay's default layer. Takes ONLY the root
// gate (never calls into QcomDisplay). The surface holds a permanent kernel
// ref: userspace release/clientClose cannot free it, while lookup by id via
// IOSurfaceRootUserClient works without a createPort token. 0 = success.
uint32_t qcom_iosurface_create_kernel(uint32_t w, uint32_t h, uint32_t fourcc, uint32_t *outId);
uint32_t qcom_iosurface_copy_rect(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                                  void *dst, uint64_t dstStride, uint64_t dstCap);
}

class IOSurfaceRoot : public IOService {
  OSDeclareDefaultStructors(IOSurfaceRoot)
};

class QcomIOSurfaceRoot : public IOSurfaceRoot {
  OSDeclareDefaultStructors(QcomIOSurfaceRoot)

 public:
  bool start(IOService *provider) override;
  void stop(IOService *provider) override;
  void free() override;
  IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                         IOUserClient **handler) override;

  // All *Locked methods require gate() held.
  IOLock *gate() const { return gate_; }
  iosurfacecore::Table &tableLocked() { return table_; }
  IOReturn createLocked(const iosurfacecore::CreateParams &p, uint32_t *id,
                        IOBufferMemoryDescriptor *snapshot = nullptr);
  IOReturn releaseLocked(uint32_t id);
  IOBufferMemoryDescriptor *backingLocked(uint32_t id);
  IOReturn setValuesLocked(uint32_t id, const uint8_t *buf, uint32_t len, uint32_t *seedOut);
  IOReturn copyValuesLocked(uint32_t id, uint8_t *out, uint64_t cap, uint32_t *outLen);
  IOReturn removeValueLocked(uint32_t id, const uint8_t *key, uint32_t len, uint32_t *seedOut);
  QcomIOSurfacePortToken *portTokenLocked(uint32_t id);

 private:
  uint32_t serializedValuesLenLocked(int slot);
  IOLock *gate_ = nullptr;
  iosurfacecore::Table table_;
  IOBufferMemoryDescriptor *backing_[iosurfacecore::kMaxSurfaces] = {};
  OSDictionary *values_[iosurfacecore::kMaxSurfaces] = {};
  QcomIOSurfacePortToken *portTokens_[iosurfacecore::kMaxSurfaces] = {};
};

class IOSurfaceRootUserClient : public IOUserClient {
  OSDeclareDefaultStructors(IOSurfaceRootUserClient)
};

class QcomIOSurfaceUserClient : public IOSurfaceRootUserClient {
  OSDeclareDefaultStructors(QcomIOSurfaceUserClient)

 public:
  void setTask(task_t t) { task_ = t; }
  bool start(IOService *provider) override;
  IOReturn clientClose() override;
  void free() override;
  IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                          IOExternalMethodDispatch *dispatch, OSObject *target,
                          void *reference) override;
  IOReturn clientMemoryForType(UInt32 type, IOOptionBits *options,
                               IOMemoryDescriptor **memory) override;

 private:
  struct Ref {
    uint32_t id;
    uint32_t count;
    IOMemoryMap *map;
    uint64_t base;
  };
  IOReturn dispatchLocked(uint32_t sel, IOExternalMethodArguments *a, const uint8_t *in,
                          uint32_t inLen, uint8_t *out, uint64_t outCap, uint32_t *outLen,
                          uint32_t machResolvedId, QcomIOSurfacePortToken **outCreateToken);
  IOReturn importLocked(const iosurfacecore::CreateParams &p, uint64_t address, uint32_t *id);
  bool closed_ = false;  // protected by owner_->gate()
  int refIndex(uint32_t id) const;
  IOReturn adopt(uint32_t id, bool alreadyRetained);
  IOReturn drop(uint32_t id);
  void dropAllLocked();
  IOReturn reply(uint32_t id, uint8_t *out, uint64_t outCap, uint32_t *outLen);

  QcomIOSurfaceRoot *owner_ = nullptr;
  task_t task_ = nullptr;
  Ref refs_[iosurfacecore::kMaxSurfaces] = {};
};

#endif  // QCOMIOSURFACE_NATIVEIOSURFACEROOT_H
