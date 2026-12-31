// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- OSObject subset (libkern/c++/OSObject.h, xnu-4903).
// OSDeclareDefaultStructors / OSDefineMetaClassAndStructors follow the
// libkern macros: every class has one meta class instance with its name
// and its superclass meta class. The mock keeps a table so the host test
// can prove the registered class is the subclass and its chain reaches
// IOAudio2Device.

#ifndef MOCK_LIBKERN_OSOBJECT_H
#define MOCK_LIBKERN_OSOBJECT_H

#include <stddef.h>
#include <stdint.h>

typedef unsigned int UInt32;
typedef signed int SInt32;
typedef unsigned long long UInt64;
typedef uint8_t UInt8;

struct OSMetaClass {
  const char *name;
  const OSMetaClass *super;
  bool isAbstract;
};

class OSObject;

extern "C" {
/* Host-test helpers. */
const OSMetaClass *mock_meta_class(const char *name);
bool mock_object_conforms(const OSObject *object, const char *className);
uint32_t mock_new_live_count();
uint32_t mock_new_total_count();
void mock_reset_counters();
}

class OSObject {
 public:
  OSObject();
  virtual ~OSObject();
  static void *operator new(size_t size);
  static void operator delete(void *p);
  virtual void free();
  void retain() const;
  void release() const;
  int getRetainCount() const { return _retain; }

  /* Root of the meta class chain: OSMetaClass::metaClass() on OSObject. */
  static const OSMetaClass *metaClass();

  /* Dynamic cast on the meta class chain (no RTTI). */
  static bool instanceOf(const OSObject *object, const OSMetaClass *meta);
  virtual const OSMetaClass *getMetaClass() const = 0;

 private:
  mutable int _retain;
};

/* Dynamic cast macro matching XNU 4903 libkern/c++/OSMetaClass.h (no RTTI). */
#define OSDynamicCast(type, inst)                                         \
  (((inst) != 0 && type::metaClass() != 0 &&                              \
    OSObject::instanceOf((inst), type::metaClass()))                      \
       ? static_cast<type *>(                                             \
             const_cast<OSObject *>(static_cast<const OSObject *>(inst))) \
       : static_cast<type *>(0))

/* The real libkern macro ends with a member declaration (a semicolon), so
 * call sites write OSDeclareDefaultStructors(C) with no trailing ';'
 * (drivers/QcomSdcard/NativeSdcard.cpp:191 and every other driver). The
 * non-copyable part lives in the Abstract variant, as in OSMetaClass.h. */
#define OSDeclareDefaultStructors(className)                            \
 public:                                                                \
  className();                                                          \
  static const OSMetaClass *metaClass();                                \
  virtual const OSMetaClass *getMetaClass() const override;             \
                                                                        \
 private:                                                               \
  className(const className &);                                         \
  className &operator=(const className &);

#define OSDeclareAbstractStructors(className)                           \
 public:                                                                \
  className();                                                          \
  static const OSMetaClass *metaClass();                                \
  virtual const OSMetaClass *getMetaClass() const override;             \
                                                                        \
 private:                                                               \
  className(const className &);                                         \
  className &operator=(const className &);

#define OSDefineMetaClassAndStructors(className, superClassName)        \
  className::className() {}                                             \
  const OSMetaClass *className::metaClass() {                           \
    static const OSMetaClass mc = {#className,                          \
                                   superClassName::metaClass(), false}; \
    return &mc;                                                         \
  }                                                                     \
  const OSMetaClass *className::getMetaClass() const {                  \
    return className::metaClass();                                      \
  }

#define OSDefineMetaClassAndAbstractStructors(className, superClassName) \
  className::className() {}                                              \
  const OSMetaClass *className::metaClass() {                             \
    static const OSMetaClass mc = {#className,                            \
                                   superClassName::metaClass(), true};    \
    return &mc;                                                           \
  }                                                                       \
  const OSMetaClass *className::getMetaClass() const {                    \
    return className::metaClass();                                        \
  }

#endif  // MOCK_LIBKERN_OSOBJECT_H
