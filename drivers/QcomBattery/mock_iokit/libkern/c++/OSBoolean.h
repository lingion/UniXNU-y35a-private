// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- OSBoolean subset (libkern/c++/OSBoolean.h, xnu-4903).
// kOSBooleanTrue / kOSBooleanFalse are immortal singletons there; the mock
// gives them no refcount traffic.

#ifndef MOCK_LIBKERN_OSBOOLEAN_H
#define MOCK_LIBKERN_OSBOOLEAN_H

#include <libkern/c++/OSObject.h>

class OSBoolean : public OSObject {
  OSDeclareDefaultStructors(OSBoolean)

 public:
  bool getValue() const { return _value; }
  bool isTrue() const { return _value; }
  bool isFalse() const { return !_value; }
  void free() override {}
  bool isEqualTo(const OSObject *anObject) const override {
    return anObject == this;
  }

  /* The mock never frees the singletons. */
  explicit OSBoolean(bool value);

 private:
  bool _value;
};

extern OSBoolean *const kOSBooleanTrue;
extern OSBoolean *const kOSBooleanFalse;

#endif  // MOCK_LIBKERN_OSBOOLEAN_H
