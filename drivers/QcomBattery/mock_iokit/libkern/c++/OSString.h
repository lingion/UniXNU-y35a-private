// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- OSString subset (libkern/c++/OSString.h, xnu-4903).

#ifndef MOCK_LIBKERN_OSSTRING_H
#define MOCK_LIBKERN_OSSTRING_H

#include <libkern/c++/OSObject.h>

class OSString : public OSObject {
  OSDeclareDefaultStructors(OSString)

 public:
  static OSString *withCString(const char *cString);
  static OSString *withCStringLen(const char *cString, unsigned int length);
  static OSString *withCStringNoCopy(const char *cString, unsigned int length,
                                     const void *freeWhenDone);
  void free() override;

  const char *getCStringNoCopy() const { return _string; }
  unsigned int getLength() const { return _length; }
  bool isEqualTo(const OSObject *anObject) const override;
  bool isEqualTo(const OSString *aString) const;
  bool isEqualTo(const char *aString) const;

 private:
  char *_string;
  unsigned int _length;
  bool _owned;
};

#endif  // MOCK_LIBKERN_OSSTRING_H
