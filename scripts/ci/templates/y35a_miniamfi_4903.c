/* Y35A miniamfi swap: 4903 adaptation of the hakios AMFI stand-in.
 *
 * Derived from hakios-xnu-kernel commit
 * e72c3edd61e1fde30a1588fabdfb6c00b97b861e (APSL-2.0, NOTICE.md security/
 * and kernel/overlay/ entries): the functional body follows the AMFI half
 * of kernel/overlay/bsd/kern/kern_minimac.c, the query-delegation surface
 * follows security/amfi/miniamfi.c. This file is a rewrite for the 4903
 * (Darwin 18) MAC policy API, NOT a copy: the amfi_t function-pointer table
 * has no consumer in 4903, mpo_vnode_check_signature_t takes 9 arguments
 * (no platform parameter), and the STARTUP rank macros do not exist; the
 * order-6 explicit init callsite in osfmk/kern/startup.c is kept verbatim.
 *
 * Replaces the order-6 PID1 diagnostic stub in place (order 39). Every pid
 * receives the dyld allow-all answer 0x1ff, adhoc signatures are granted
 * CS_PLATFORM_BINARY so launchd accepts system daemons, bootarg-state
 * (0x60) answers 0x86 and constraint-match (0x66) answers matched=0.
 * Unknown requests still return ENOPOLICY; registration failure still
 * panics. Entitlement queries delegate to the byte-exact vendored
 * libkern/amfi/miniamfi_entitlements.cpp.
 */
#if defined(XNU_Y35A_PHASE_A_AMFI) && XNU_Y35A_PHASE_A_AMFI
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/proc.h>
#include <sys/errno.h>
#include <sys/ubc_internal.h>
#include <mach/kern_return.h>
#include <libkern/section_keywords.h>
#include <kern/cs_blobs.h>
#include <security/mac_framework.h>
#include <security/mac_policy.h>

/* Delegation surface of the vendored entitlements body (miniamfi.c
 * semantics): the queries answer from the XML entitlements plist embedded
 * in the program's code signature. */
extern kern_return_t miniamfi_entitlement_boolean(struct proc *proc, const char *name);
extern kern_return_t miniamfi_entitlement_string(struct proc *proc, const char *name, const char *value);
extern kern_return_t miniamfi_entitlement_present(struct proc *proc, const char *name);

#define Y35A_MINIAMFI_CHECK_DYLD_POLICY      0x5a
#define Y35A_MINIAMFI_DYLD_OUTPUT_ALLOW_ALL  0x1ffULL
#define Y35A_MINIAMFI_QUERY_BOOTARG_STATE    0x60
#define Y35A_MINIAMFI_BOOTARG_STATE_NOT_ENFORCING 0x86ULL
#define Y35A_MINIAMFI_CONSTRAINT_MATCH       0x66

static int
y35a_phase_a_amfi_vnode_check_signature(__unused struct vnode *vp,
    __unused struct label *label, __unused cpu_type_t cpu_type,
    struct cs_blob *cs_blob, unsigned int *cs_flags,
    __unused unsigned int *signer_type, __unused int flags,
    __unused char **fatal_failure_desc, __unused size_t *fatal_failure_desc_len)
{
	if (cs_blob == NULL) {
		return 0;
	}
	/* Accepting a signature marks the process signed (kern_cs.c queries
	 * CS_SIGNED before handing out the blob); an adhoc signature is taken
	 * for a platform binary so launchd runs the system daemons
	 * (ubc_subr.c sets csb_platform_binary from CS_PLATFORM_BINARY). */
	*cs_flags |= CS_SIGNED;
	if (*cs_flags & CS_ADHOC) {
		*cs_flags |= CS_PLATFORM_BINARY;
	}
	return 0;
}

int
y35a_phase_a_amfi_syscall(__unused struct proc *p, int call, user_addr_t arg)
{
	struct { uint64_t input_flags; user_addr_t output_flags; } args;
	uint64_t output = Y35A_MINIAMFI_DYLD_OUTPUT_ALLOW_ALL;
	uint64_t state = Y35A_MINIAMFI_BOOTARG_STATE_NOT_ENFORCING;
	int error;

	if (call == Y35A_MINIAMFI_QUERY_BOOTARG_STATE) {
		return copyout(&state, arg, sizeof(state));
	}
	if (call == Y35A_MINIAMFI_CONSTRAINT_MATCH) {
		struct {
			uint8_t     token[32];
			user_addr_t constraint;
			uint32_t    constraint_size;
			uint32_t    pad;
			user_addr_t result;
			uint32_t    result_size;
		} match;
		uint32_t matched = 0;

		error = copyin(arg, &match, sizeof(match));
		if (error == 0 && match.result != 0 && match.result_size >= sizeof(matched)) {
			error = copyout(&matched, match.result, sizeof(matched));
		}
		return error;
	}
	if (call != Y35A_MINIAMFI_CHECK_DYLD_POLICY) {
		return ENOPOLICY;
	}
	error = copyin(arg, &args, sizeof(args));
	if (error != 0) {
		return error;
	}
	return copyout(&output, args.output_flags, sizeof(output));
}

static const struct mac_policy_ops y35a_phase_a_amfi_ops = {
	.mpo_vnode_check_signature = y35a_phase_a_amfi_vnode_check_signature,
	.mpo_policy_syscall = y35a_phase_a_amfi_syscall,
};

SECURITY_READ_ONLY_LATE(static struct mac_policy_conf) y35a_phase_a_amfi_conf = {
	.mpc_name = "AMFI",
	.mpc_fullname = "Y35A miniamfi AMFI stand-in (4903 adaptation)",
	.mpc_labelnames = NULL,
	.mpc_labelname_count = 0,
	.mpc_ops = &y35a_phase_a_amfi_ops,
	.mpc_loadtime_flags = 0,
	.mpc_field_off = NULL,
};

SECURITY_READ_ONLY_LATE(static mac_policy_handle_t) y35a_phase_a_amfi_handle;

void
y35a_phase_a_amfi_init(void)
{
	int error = mac_policy_register(&y35a_phase_a_amfi_conf,
	    &y35a_phase_a_amfi_handle, NULL);
	if (error != 0)
		panic("Y35A Phase-A AMFI policy registration failed: %d", error);
}
#endif /* XNU_Y35A_PHASE_A_AMFI */
