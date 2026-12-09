/*
 * Y35A HFS root glue for XNU 4903 (Darwin 18), exp-31 slice 2.
 *
 * Replaces hfs-407.30.1 core/hfs_iokit.cpp (APSL-2.0, commit
 * 8739f992afd296878117b2ba93490e72c26d4b47): the IOService subclass and
 * IOCatalogue matching are dropped; registration is an explicit
 * y35a_hfs_register() call from bsd_init() after setconf() and before
 * vfs_mountroot(). The vfs_fsentry construction below copies
 * hfs_iokit.cpp start() (op_descs table + vfe designated initializer +
 * vfs_fsadd -> hfs_init_zones -> hfs_sysctl_register order).
 *
 * Adaptations recorded per docs/board/exp30-integration-plan.md 2.2:
 *   - CONFIG_HFS_STD=0: hfs_std_vnodeop_opv_desc does not exist, so the
 *     op_descs table carries the three remaining descriptors.
 *   - VFS_TBLVNOP_SECLUDE_RENAME exists in 4903 bsd/sys/mount.h:535
 *     (0x10000); the #ifndef fallback from hfs_iokit.cpp is kept verbatim
 *     for source parity even though it never fires here.
 *   - panic_on_assert: hfs_iokit.cpp defines it for the kext; the static
 *     build defines it here with the same PE_i_can_has_kernel_configuration
 *     initializer.
 *   - The three platform queries hfs_iokit.cpp answers via IOService
 *     (ejectable / external-journal media iteration / platform serial)
 *     get fail-closed C stubs: no IOMedia registry exists on this boot,
 *     the SD root is non-ejectable, and the CI ramdisk is journal-free.
 *   - The AppleKeyStore key-service calls are unreachable: the whole
 *     translation unit compiles with CONFIG_PROTECT=0 (per-file flags in
 *     bsd/conf/Makefile.template) and hfs_cprotect.c is guarded by it.
 */
#if defined(XNU_NATIVE_HFS) && XNU_NATIVE_HFS

#include <sys/param.h>
#include <sys/mount.h>
#include <sys/vnode.h>
#include <libkern/libkern.h>
#include <mach/kern_return.h>
#include <pexpert/pexpert.h>
#include <stdbool.h>

#include "hfs.h"
#include "hfs_dbg.h"

/* hfs_dbg.h declares this extern when !DEBUG (the kext defines it in
 * hfs_iokit.cpp; the static build defines it here). */
bool panic_on_assert;

extern struct vnodeopv_desc hfs_vnodeop_opv_desc;
extern struct vnodeopv_desc hfs_specop_opv_desc;
#if FIFO
extern struct vnodeopv_desc hfs_fifoop_opv_desc;
#endif
extern struct vfsops hfs_vfsops;

#ifndef VFS_TBLVNOP_SECLUDE_RENAME
#define VFS_TBLVNOP_SECLUDE_RENAME 0
#endif

static vfstable_t y35a_hfs_vfs_handle;

void
y35a_hfs_register(void)
{
	panic_on_assert = PE_i_can_has_kernel_configuration() & kPEICanHasAssertions;

	struct vnodeopv_desc *op_descs[] = {
		&hfs_vnodeop_opv_desc,
		&hfs_specop_opv_desc,
#if FIFO
		&hfs_fifoop_opv_desc,
#endif
	};

#define lengthof(x) (sizeof(x)/sizeof(*x))

	struct vfs_fsentry vfe = {
		.vfe_vfsops = &hfs_vfsops,
		.vfe_vopcnt = lengthof(op_descs),
		.vfe_opvdescs = op_descs,
		.vfe_fsname = "hfs",
		.vfe_flags = (VFS_TBLNOTYPENUM | VFS_TBLLOCALVOL | VFS_TBLREADDIR_EXTENDED
					  | VFS_TBL64BITREADY | VFS_TBLVNOP_PAGEOUTV2 | VFS_TBLVNOP_PAGEINV2
					  | VFS_TBLTHREADSAFE | VFS_TBLCANMOUNTROOT | VFS_TBLVNOP_SECLUDE_RENAME
					  | VFS_TBLNATIVEXATTR)
	};

	int ret = vfs_fsadd(&vfe, &y35a_hfs_vfs_handle);
	if (ret) {
		printf("hfs: vfs_fsadd failed: %d!\n", ret);
		y35a_hfs_vfs_handle = NULL;
		return;
	}

	hfs_init_zones();

	hfs_sysctl_register();

	printf("hfs: registered statically (HFSX root, CONFIG_PROTECT=0, CONFIG_HFS_STD=0)\n");
}

/* Platform queries: fail-closed equivalents of the IOService lookups in
 * hfs_iokit.cpp. No IOMedia registry on this boot; the SD root device is
 * non-ejectable; the CI HFSX ramdisk carries no external journal. */

int
hfs_is_ejectable(const char *cdev_name __unused)
{
	return 0;
}

void
hfs_iterate_media_with_content(const char *content_uuid_cstring __unused,
    int (*func)(const char *bsd_name, const char *uuid_str, void *arg) __unused,
    void *arg __unused)
{
}

kern_return_t
hfs_get_platform_serial_number(char *serial_number_str, uint32_t len)
{
	if (len >= 1) {
		serial_number_str[0] = '\0';
	}
	return KERN_NOT_SUPPORTED;
}

#else
typedef int y35a_hfs_disabled_t;
#endif /* XNU_NATIVE_HFS */
