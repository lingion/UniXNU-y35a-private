// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- OSNumber subset (libkern/c++/OSNumber.h, xnu-4903).
// The real OSNumber::withNumber overloads take unsigned long long and
// unsigned long; this mock uses unsigned long long / unsigned int.

#ifndef MOCK_LIBKERN_OSNUMBER_H
#define MOCK_LIBKERN_OSNUMBER_H

#include <libkern/c++/OSObject.h>

class OSNumber : public OSObject {
  OSDeclareDefaultStructors(OSNumber)

 public:
  static OSNumber *withNumber(unsigned long long value, unsigned int size);
  static OSNumber *withNumber(unsigned int value, unsigned int size);
  void free() override;
  bool isEqualTo(const OSObject *anObject) const override;

  unsigned long long unsigned64BitValue() const { return _value; }
  unsigned int unsigned32BitValue() const { return static_cast<unsigned int>(_value); }
  unsigned int unsignedValue() const { return static_cast<unsigned int>(_value); }
  unsigned int numberOfBits() const { return _bits; }

 private:
  unsigned long long _value;
  unsigned int _bits;
};

#endif  // MOCK_LIBKERN_OSNUMBER_H
