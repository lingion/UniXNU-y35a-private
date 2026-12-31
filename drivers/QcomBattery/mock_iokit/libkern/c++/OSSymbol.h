// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- OSSymbol subset (libkern/c++/OSSymbol.h, xnu-4903).
// The real OSSymbol is interned: every call with the same string returns
// the same pointer. The mock interns as well, so a key looked up with
// withCString() is the key set with withCString() and pointer comparison
// of the interning works like the kernel.

#ifndef MOCK_LIBKERN_OSSYMBOL_H
#define MOCK_LIBKERN_OSSYMBOL_H

#include <libkern/c++/OSObject.h>

class OSSymbol : public OSObject {
  OSDeclareDefaultStructors(OSSymbol)

 public:
  static const OSSymbol *withCString(const char *cString);
  static const OSSymbol *withCStringNoCopy(const char *cString);
  void free() override;

  const char *getCStringNoCopy() const { return _string; }
  unsigned int getLength() const { return _length; }
  bool isEqualTo(const OSObject *anObject) const override;
  bool isEqualTo(const char *aString) const;
  bool isEqualTo(const OSSymbol *aSymbol) const;

 public:
  /* Mock construction helper (the real OSSymbol builds its string in a
   * private init path; the mock exposes a setter for the interning table). */
  void setString(char *buf, unsigned int len) {
    _string = buf;
    _length = len;
  }

 private:
  char *_string;
  unsigned int _length;
};

#endif  // MOCK_LIBKERN_OSSYMBOL_H
