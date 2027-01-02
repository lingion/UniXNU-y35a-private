// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- OSDictionary subset (libkern/c++/OSDictionary.h, xnu-4903).
// Host only: a small linear table, fine for test dictionaries.

#ifndef MOCK_LIBKERN_OSDICTIONARY_H
#define MOCK_LIBKERN_OSDICTIONARY_H

#include <libkern/c++/OSObject.h>

class OSSymbol;
class OSString;
class OSArray;

class OSDictionary : public OSObject {
  OSDeclareDefaultStructors(OSDictionary)

 public:
  static OSDictionary *withCapacity(unsigned int capacity);
  bool initWithCapacity(unsigned int capacity);
  void free() override;

  bool setObject(const OSSymbol *aKey, const OSObject *anObject);
  bool setObject(const OSString *aKey, const OSObject *anObject);
  bool setObject(const char *aKey, const OSObject *anObject);
  void removeObject(const char *aKey);

  OSObject *getObject(const OSSymbol *aKey) const;
  OSObject *getObject(const OSString *aKey) const;
  OSObject *getObject(const char *aKey) const;

  unsigned int getCount() const { return _count; }
  unsigned int getCapacity() const { return _capacity; }
  bool isEqualTo(const OSDictionary *other) const;
  bool isEqualTo(const OSObject *anObject) const override;

  /* Host helpers. */
  const char *keyAt(unsigned int index) const;
  OSObject *objectAt(unsigned int index) const;

 private:
  bool ensure(unsigned int need);
  const char *copyKey(const char *key);

  char **_keys;
  OSObject **_values;
  unsigned int _count;
  unsigned int _capacity;
};

#endif  // MOCK_LIBKERN_OSDICTIONARY_H
