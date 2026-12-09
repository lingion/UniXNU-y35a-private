/*
 * Y35A AppleKeyStore type stub for the vendored hfs-407.30.1 build.
 *
 * core/hfs_iokit.h includes <AppleKeyStore/AppleKeyStoreFSServices.h>,
 * a private header of the closed AppleKeyStore kext that is absent from
 * the xnu-4903.270.47 public drop. The vendored hfs_iokit.h swaps that
 * one include line for this header (the single recorded source edit;
 * every other vendored byte is pin-exact).
 *
 * Only the three opaque handle typedefs are needed: hfs_iokit.h uses
 * them in prototypes, and hfs_cprotect.c passes &struct aks_*_s values,
 * so the Kext ABI is pointer-to-struct. With CONFIG_PROTECT=0 (per-file
 * compile flags in bsd/conf/Makefile.template) hfs_cprotect.c compiles
 * empty and none of these prototypes is ever called or defined; the
 * typedefs exist solely so the declarations parse.
 */
#ifndef Y35A_AKS_STUB_H_
#define Y35A_AKS_STUB_H_

#include <sys/cprotect.h>	/* cp_key_class_t (KERNEL_PRIVATE, always visible) */

struct aks_cred_s;
struct aks_wrapped_key_s;
struct aks_raw_key_s;

typedef struct aks_cred_s *aks_cred_t;
typedef struct aks_wrapped_key_s *aks_wrapped_key_t;
typedef struct aks_raw_key_s *aks_raw_key_t;

#endif /* Y35A_AKS_STUB_H_ */
