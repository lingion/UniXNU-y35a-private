// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- OSArray subset (libkern/c++/OSArray.h, xnu-4903).

#ifndef MOCK_LIBKERN_OSARRAY_H
#define MOCK_LIBKERN_OSARRAY_H

#include <libkern/c++/OSObject.h>

class OSArray : public OSObject {
  OSDeclareDefaultStructors(OSArray)

 public:
  static OSArray *withCapacity(unsigned int capacity);
  bool initWithCapacity(unsigned int capacity);
  void free() override;

  unsigned int getCount() const { return _count; }
  unsigned int getCapacity() const { return _capacity; }
  OSObject *getObject(unsigned int index) const;
  bool setObject(unsigned int index, const OSObject *anObject);
  void setObject(const OSObject *anObject);

 private:
  OSObject **_items;
  unsigned int _count;
  unsigned int _capacity;
};

#endif  // MOCK_LIBKERN_OSARRAY_H
