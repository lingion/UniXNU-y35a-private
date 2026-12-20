# M7 Slot Contract Provenance

## Purpose

Until this change the eleven M7 iOS 12 bringup kernels
(`ci/native-build-manifest.r208-ios12-bringup-v35` .. `-v45`) had no entry in
`PAGE_CONTRACTS`, so `scripts/y35a/decode_y35a_page.py` refused every one of
them with `prefix ... not in PAGE_CONTRACTS: refusing to adjudicate` and
returned rc 1. All 21 measured M7 pages in `unixnu-offline-scratch/m7-v35-runs`
.. `m7-v45-runs` hit that branch. Nothing about those boots was ever judged,
including whether the root filesystem mounted.

This document records where every slot in the new row comes from, so the row
can be audited without re-reading 96 patches.

## The measured set

`M7_INSTRUMENTATION_SLOTS` is 193 slots, taken from the pages themselves, not
derived from an exp row:

- All 21 candidate pages carry byte-identical slot sets (pairwise diff 0 added,
  0 removed), so the row is one set, not one per build.
- The set is **not** `EXP43 + a delta`. Four exp slots are absent because the
  M7 chain never stores them: `0x61` and `0x63` belong to the exp30 row (the
  GICv3-only counter/EOI pair; `0x61` is unreachable on the GICv2 branch, which
  is the branch this board boots, proven by `0xA2 == 1`), and `0xC2`/`0xC9` are
  the exp43 pthread hash-guard markers. A row that inherited them would gate on
  slots a healthy M7 boot never writes, and the exp43 row in particular would
  misfire its row-1 guard because `0x52` stays zero here (order 47 registers
  `pthread_functions` before `pthread_init` runs).
- Overlap with the union of all exp rows is 39 slots; 154 slots appear in no
  exp row at all.

Completeness is exact rather than a floor: each of the 193 declared slots was
checked against all 21 pages and is non-zero on **all** of them (0 of 193 are
ever zero). That is what makes the completeness gate in `adjudicate_m7`
meaningful: a zero declared slot means a store did not run.

## The measured prefixes

One key per generation, each the 16-hex prefix read from that generation's own
`decode.txt` identity line. Never copied between generations, never a
wildcard: the lookup is an exact dict get.

| prefix | manifest |
| --- | --- |
| `5baba052769c1a65` | `r208-ios12-bringup-v35` |
| `212fb5d8ca455fd4` | `r208-ios12-bringup-v36` |
| `e1c39fe09e6810b1` | `r208-ios12-bringup-v37` |
| `5d32b75bde69495a` | `r208-ios12-bringup-v38` |
| `73cbf68630b1c980` | `r208-ios12-bringup-v39` |
| `7da6883ae96c8f33` | `r208-ios12-bringup-v40` |
| `98df87eba7179174` | `r208-ios12-bringup-v41` |
| `91faf2c16fcc5d83` | `r208-ios12-bringup-v42` |
| `d5b28be72af4d225` | `r208-ios12-bringup-v43` |
| `323c15bf2f721432` | `r208-ios12-bringup-v44` |
| `58b33c19fb1b4bb0` | `r208-ios12-bringup-v45` |

## Why the row needs a branch, not just a key

A key alone is fail-OPEN. If `PAGE_CONTRACTS[prefix]` is not `None`, the
refusal at the end of `main()` is skipped; with no exp mode flag matching, the
page then falls through to the legacy exp-30 tail and returns rc 0 **with no
adjudication at all**. That is strictly worse than the refusal it replaces,
because it reports success. So `m7_mode` and `adjudicate_m7()` are part of the
same change, and `tests/test_y35a_m7_decoder_key.py` asserts both halves,
including a planted undeclared slot that must be rc 3.

## Result on the measured pages

All 21 pages now return `status: M7-REACHED-USERSPACE` (rc 0) with:

- `0x66` setconf returned, `0x67` vfs_mountroot ok, `0x68` zero
- `0x5E` load_init_program reached
- `0xC6 = 8` (vfs_mountroot cursor), `0xCB = 7` (hfs_mountfs stage cursor at
  its last value), `0xCC = 3` (success tail), `0xCD = 2` (vnode_label post)

In other words every M7 build from v35 to v45 mounted its root filesystem and
reached userspace. Everything after that point is userspace and display
behaviour, which this row records but does not judge.

## Slot table

Every row cites the writing patch with its manifest order, the source location
inside that patch, and the meaning as the patch states it. Slot index is a
compile-time literal at every call site; no slot in this set is reached through
a runtime index.

| slot | name | writing patch (order) | location | meaning |
| --- | --- | --- | --- | --- |
| 0x01 | Y35A_TAIL_REC(1) = 0x01 (in the Y35A_TMARK header block) | patches/xnu/native-y35a-console-tail-v1.patch (12) +L32 | osfmk/arm/arm_init.c:500 | tail-record header word 1; word 0 is `Y35A_TAIL_MAGIC` "Y35ATL06" (arm_init.c:499, `y35a_diag.h:23`). Reserved header, not a ladder step — see note N1. (A separate `Y35A_VAR_MD_SLOT(0x01)` at order 60 is a **value**; its target is 0xF7, not 0x01.) |
| 0x02 | Y35A_TMARK(0x02) | patches/xnu/native-y35a-console-tail-v1.patch (12) +L39 | osfmk/arm/arm_init.c:507 | after `PE_init_printf(FALSE);` (arm_init.c:506) |
| 0x03 | Y35A_TMARK(0x03) | console-tail-v1 (12) +L47 | osfmk/arm/arm_init.c:516 | after `cpu_machine_idle_init(TRUE);` (arm_init.c:515) |
| 0x04 | Y35A_TMARK(0x04) | console-tail-v1 (12) +L55 | osfmk/arm/arm_init.c:525 | after `PE_init_platform(TRUE, &BootCpuData);` (arm_init.c:524) |
| 0x05 | Y35A_TMARK(0x05) | console-tail-v1 (12) +L57 | osfmk/arm/arm_init.c:527 | after `cpu_timebase_init(TRUE);` (arm_init.c:526) |
| 0x06 | Y35A_TMARK(0x06) | console-tail-v1 (12) +L59 | osfmk/arm/arm_init.c:529 | after `fiq_context_bootstrap(TRUE);` (arm_init.c:528) |
| 0x07 | Y35A_TMARK(0x07) | console-tail-v1 (12) +L67 | osfmk/arm/arm_init.c:544 | after `__stack_chk_guard &= ~(0xFFULL << 8);` (arm_init.c:543), before `machine_startup(args)` |
| 0x08 | Y35A_TMARK(0x08) | console-tail-v1 (12) +L91 | osfmk/kern/startup.c:286 | after `printf("%s\n", version);` (startup.c:285) |
| 0x09 | Y35A_TMARK(0x09) | console-tail-v1 (12) +L99 | osfmk/kern/startup.c:308 | after `vm_mem_init();` (startup.c:307) |
| 0x0A | Y35A_TMARK(0x0A) | console-tail-v1 (12) +L107 | osfmk/kern/startup.c:344 | after `console_init();` (startup.c:343) |
| 0x0B | Y35A_TMARK(0x0B) | console-tail-v1 (12) +L114 | osfmk/kern/startup.c:351 | after `sched_init();` (startup.c:350) |
| 0x0C | Y35A_TMARK(0x0C) | console-tail-v1 (12) +L122 | osfmk/kern/startup.c:376 | after `PMAP_ACTIVATE_KERNEL(master_cpu);` (startup.c:375) |
| 0x0D | Y35A_TMARK(0x0D) | console-tail-v1 (12) +L129 | osfmk/kern/startup.c:383 | after `machine_init();` (startup.c:382) |
| 0x0E | Y35A_TMARK(0x0E) | console-tail-v1 (12) +L137 | osfmk/kern/startup.c:401 | after `task_init();` (startup.c:400) |
| 0x0F | Y35A_TMARK(0x0F) | console-tail-v1 (12) +L141 | osfmk/kern/startup.c:405 | after `thread_init();` (startup.c:404) |
| 0x10 | Y35A_TMARK(0x10) | console-tail-v1 (12) +L149 | osfmk/kern/startup.c:455 | after `kernel_bootstrap_log("load_context - done")`, immediately before `load_context(thread)` (startup.c:454-456) |
| 0x11 | Y35A_TMARK(0x11) | console-tail-v1 (12) +L157 | osfmk/kern/startup.c:483 | after `idle_thread_create(processor);` (startup.c:482) |
| 0x12 | Y35A_TMARK(0x12) | console-tail-v1 (12) +L165 | osfmk/kern/startup.c:493 | after `sched_startup();` (startup.c:492) |
| 0x13 | Y35A_TMARK(0x13) | console-tail-v1 (12) +L173 | osfmk/kern/startup.c:509 | after `thread_call_initialize();` (startup.c:508) |
| 0x14 | Y35A_TMARK(0x14) | console-tail-v1 (12) +L181 | osfmk/kern/startup.c:540 | after `device_service_create();` (startup.c:539) |
| 0x15 | Y35A_TMARK(0x15) | console-tail-v1 (12) +L189 | osfmk/kern/startup.c:608 | after `bsd_early_init();` (startup.c:607) |
| 0x16 | Y35A_TMARK(0x16) | console-tail-v1 (12) +L197 | osfmk/kern/startup.c:618 | after `PE_init_iokit();` (startup.c:617) |
| 0x17 | ARMDT_TMARK (0x17) | patches/xnu/native-y35a-armdt-platform-builtin-v1.patch (16) +L237 | iokit/Kernel/ArmDTPlatform.cpp:231 | first statement of `ArmDTPlatform::configure()` (ArmDTPlatform.cpp:229) |
| 0x19 | ARMDT_TMARK (structure ? 0x19 : 0x18) | armdt-platform-builtin-v1 (16) +L248 | iokit/Kernel/ArmDTPlatform.cpp:242 | true arm: all of `/cpus`, `/arm-io`, `/defaults`, `/options` present (`structure`, ArmDTPlatform.cpp:236-237) |
| 0x1B | ARMDT_TMARK (nvram ? 0x1B : 0x1A) | armdt-platform-builtin-v1 (16) +L254 | iokit/Kernel/ArmDTPlatform.cpp:248 | true arm: `/chosen` supplies a usable CHRP NVRAM proxy (`hasNVRAMProxy`, ArmDTPlatform.cpp:247) |
| 0x1D | ARMDT_TMARK (0x1D) | armdt-platform-builtin-v1 (16) +L272 | iokit/Kernel/ArmDTPlatform.cpp:266 | after `IODTPlatformExpert::configure()` returned true (ArmDTPlatform.cpp:262-265) |
| 0x20 | ARMDT_TMARK (armdt_platform_device_count != 0 ? 0x20 : 0x1F) | armdt-platform-builtin-v1 (16) +L323 | iokit/Kernel/ArmDTPlatform.cpp:317 | true arm: `createDeviceNubs()` published at least one child nub (ArmDTPlatform.cpp:213-228, 313-316) |
| 0x21 | ARMDT_TMARK (0x21) | armdt-platform-builtin-v1 (16) +L335 | iokit/Kernel/ArmDTPlatform.cpp:329 | end of real platform configuration, immediately before `registerService()` (ArmDTPlatform.cpp:330) |
| 0x22 | ARMDT_TMARK (0x22) | armdt-platform-builtin-v1 (16) +L337 | iokit/Kernel/ArmDTPlatform.cpp:331 | after `registerService()` returned (ArmDTPlatform.cpp:330) |
| 0x23 | Y35A_TMARK(0x23) | patches/xnu/native-y35a-prng-fallback-v1.patch (17) +L33 | osfmk/prng/prng_random.c:588 | NULL-PRNG branch of `read_random()` entered (`if (prng_fns == NULL \ |
| 0x24 | Y35A_TMARK(0x24) | prng-fallback-v1 (17) +L35 | osfmk/prng/prng_random.c:590 | after `read_frandom(buffer, numbytes);` in that branch (prng_random.c:589) |
| 0x27 | Y35A_TMARK(0x27) | patches/xnu/native-y35a-post16-trace-v1.patch (18) +L80 | osfmk/kern/startup.c:628 | after `early_boot_complete = TRUE;` (startup.c:627) |
| 0x28 | Y35A_TMARK(0x28) | post16-trace-v1 (18) +L87 | osfmk/kern/startup.c:635 | after `(void) spllo();` (startup.c:634) |
| 0x29 | Y35A_TMARK(0x29) | post16-trace-v1 (18) +L95 | osfmk/kern/startup.c:652 | after `vm_shared_region_init();` (startup.c:651) |
| 0x2A | Y35A_TMARK(0x2A) | post16-trace-v1 (18) +L97 | osfmk/kern/startup.c:654 | after `vm_commpage_init();` (startup.c:653) |
| 0x2B | Y35A_TMARK(0x2B) | post16-trace-v1 (18) +L99 | osfmk/kern/startup.c:656 | after `vm_commpage_text_init();` (startup.c:655) |
| 0x2C | Y35A_TMARK(0x2C) | post16-trace-v1 (18) +L107 | osfmk/kern/startup.c:668 | after the `CONFIG_MACF` block ending in `vnguard_policy_init();` (startup.c:665-667) |
| 0x2D | Y35A_TMARK(0x2D) | post16-trace-v1 (18) +L115 | osfmk/kern/startup.c:683 | after `OSKextRemoveKextBootstrap();` (startup.c:682) |
| 0x2E | Y35A_TMARK(0x2E) | post16-trace-v1 (18) +L119 | osfmk/kern/startup.c:687 | after `machine_lockdown_preflight();` (startup.c:686) |
| 0x2F | Y35A_TMARK(0x2F) | post16-trace-v1 (18) +L125 | osfmk/kern/startup.c:693 | after `arm_vm_prot_finalize(PE_state.bootArgs);` (startup.c:692) |
| 0x31 | Y35A_TMARK(0x31) | post16-trace-v1 (18) +L139 | osfmk/kern/startup.c:719 | after the two `read_random()` salt reads (startup.c:717-718) |
| 0x32 | Y35A_TMARK(0x32) | post16-trace-v1 (18) +L142 | osfmk/kern/startup.c:722 | after `vm_set_restrictions();` (startup.c:721) |
| 0x33 | Y35A_TMARK(0x33) | post16-trace-v1 (18) +L150 | osfmk/kern/startup.c:739 | immediately before `bsd_init();` (startup.c:740) |
| 0x34 | Y35A_TMARK(0x34) | post16-trace-v1 (18) +L31 | bsd/kern/bsd_init.c:517 | after `throttle_init();` (bsd_init.c:516) |
| 0x35 | Y35A_TMARK(0x35) | post16-trace-v1 (18) +L37 | bsd/kern/bsd_init.c:523 | after `kmeminit();` (bsd_init.c:522) |
| 0x36 | Y35A_TMARK(0x36) | post16-trace-v1 (18) +L45 | bsd/kern/bsd_init.c:790 | after `vfsinit();` (bsd_init.c:789) |
| 0x37 | Y35A_TMARK(0x37) | post16-trace-v1 (18) +L53 | bsd/kern/bsd_init.c:929 | after `bsd_autoconf();` (bsd_init.c:928) |
| 0x38 | Y35A_TMARK(0x38) | post16-trace-v1 (18) +L61 | bsd/kern/bsd_init.c:1009 | after `setconf();` in the mountroot retry loop (bsd_init.c:1008) |
| 0x39 | Y35A_TMARK(0x39) | post16-trace-v1 (18) +L68 | bsd/kern/bsd_init.c:1016 | inside `if (0 == (err = vfs_mountroot()))` (bsd_init.c:1015), before `break` |
| 0x3A | Y35A_TMARK(0x3A) | post16-trace-v1 (18) +L152 | osfmk/kern/startup.c:741 | after `bsd_init();` returned (startup.c:740) |
| 0x3B | Y35A_TMARK(0x3B) | post16-trace-v1 (18) +L160 | osfmk/kern/startup.c:749 | after `kdebug_free_early_buf();` (startup.c:748) |
| 0x3C | Y35A_TMARK(0x3C) | post16-trace-v1 (18) +L163 | osfmk/kern/startup.c:752 | after `serial_keyboard_init();` (startup.c:751) |
| 0x3D | Y35A_TMARK(0x3D) | post16-trace-v1 (18) +L166 | osfmk/kern/startup.c:755 | after `vm_page_init_local_q();` (startup.c:754) |
| 0x3E | Y35A_TMARK(0x3E) | post16-trace-v1 (18) +L169 | osfmk/kern/startup.c:758 | after `thread_bind(PROCESSOR_NULL);` (startup.c:757) |
| 0x3F | Y35A_TMARK(0x3F) | post16-trace-v1 (18) +L177 | osfmk/kern/startup.c:766 | after `vm_free_delayed_pages();` (startup.c:765) |
| 0x40 | Y35A_TMARK(0x40) | patches/xnu/native-y35a-s2r-guard-v1.patch (14) +L17 | osfmk/arm64/cpu.c:877 | name only, no comment for the slot: sits between `resume_idle_cpu_paddr = ml_static_vtop(...)` (cpu.c:874) and `#if WITH_CLASSIC_S2R` (cpu.c:878). The hunk header (`@@ -872,8 +874,26 @@`) names no function; the enclosing function is UNKNOWN from this chain. |
| 0x41 | Y35A_TMARK(0x41) | patches/xnu/native-y35a-commpage-trace-v1.patch (19) +L18 | osfmk/arm/commpage/commpage.c:83 | first marker in `commpage_populate()`, before `sharedpage_rw_addr = pmap_create_sharedpage();` (commpage.c:84) |
| 0x42 | Y35A_TMARK(0x42) | commpage-trace-v1 (19) +L20 | osfmk/arm/commpage/commpage.c:85 | after `pmap_create_sharedpage()` (commpage.c:84) |
| 0x43 | Y35A_TMARK(0x43) | commpage-trace-v1 (19) +L26 | osfmk/arm/commpage/commpage.c:91 | after `commpage_init_cpu_capabilities();` (commpage.c:90) |
| 0x44 | Y35A_TMARK(0x44) | commpage-trace-v1 (19) +L28 | osfmk/arm/commpage/commpage.c:93 | after `commpage_set_timestamp(0, 0, 0, 0, 0);` (commpage.c:92) |
| 0x45 | Y35A_TMARK(0x45) | commpage-trace-v1 (19) +L36 | osfmk/arm/commpage/commpage.c:109 | after `commpage_update_active_cpus();` (commpage.c:108) |
| 0x46 | Y35A_TMARK(0x46) | commpage-trace-v1 (19) +L44 | osfmk/arm/commpage/commpage.c:135 | after `commpage_update_timebase();` (commpage.c:134) |
| 0x47 | Y35A_TMARK(0x47) | commpage-trace-v1 (19) +L46 | osfmk/arm/commpage/commpage.c:137 | after `commpage_update_mach_continuous_time(0);` (commpage.c:136) |
| 0x48 | Y35A_TMARK(0x48) | commpage-trace-v1 (19) +L51 | osfmk/arm/commpage/commpage.c:142 | after `clock_get_boottime_microtime(&secs, &microsecs);` (commpage.c:141) |
| 0x49 | Y35A_TMARK(0x49) | commpage-trace-v1 (19) +L53 | osfmk/arm/commpage/commpage.c:144 | after `commpage_update_boottime(secs * USEC_PER_SEC + microsecs);` (commpage.c:143) |
| 0x4A | Y35A_TMARK(0x4A) | commpage-trace-v1 (19) +L61 | osfmk/arm/commpage/commpage.c:165 | last statement of `commpage_populate()`, after `_COMM_PAGE_REMOTETIME_PARAMS = BT_RESET_SENTINEL_TS` (commpage.c:164), before the closing brace |
| 0x4B | Y35A_TMARK(0x4B) | patches/xnu/native-y35a-commpage-max-cpus-v2.patch (20) +L9 | osfmk/arm/commpage/commpage.c:291 | in `commpage_init_cpu_capabilities()`, after `cpus = commpage_cpus();` (commpage.c:290) |
| 0x4C | Y35A_TMARK(0x4C) | commpage-max-cpus-v2 (20) +L17 | osfmk/arm/commpage/commpage.c:341 | after `_cpu_capabilities = bits;` (commpage.c:340), before the store to `_COMM_PAGE_CPU_CAPABILITIES` |
| 0x50 | Y35A_TMARK(0x50) | commpage-max-cpus-v2 (20) +L48 | osfmk/kern/startup.c:660 | after `cpu_userwindow_init(0)` (startup.c:646); comment: "publish the CPU count after the bootstrap thread exists but before vm_commpage_init() asks for it" (startup.c:649-659), before `ml_init_max_cpus()` |
| 0x51 | Y35A_TMARK(0x51) | commpage-max-cpus-v2 (20) +L52 | osfmk/kern/startup.c:664 | after the `if (ml_get_cpu_count() != 0) { ml_init_max_cpus(...); }` block (startup.c:661-663) |
| 0x53 | Y35A_TMARK(0x53) | patches/xnu/native-y35a-pthread-kpi-probe-v1.patch (21) +L44 | bsd/pthread/pthread_shims.c:344 | after `if (!pthread_functions) { ... return; }` in `pthread_init()`, i.e. table present (pthread_shims.c:340-343); 0x52 is the NULL branch (pthread_shims.c:341) |
| 0x54 | Y35A_TMARK(0x54) | pthread-kpi-probe-v1 (21) +L46 | bsd/pthread/pthread_shims.c:346 | after `pthread_functions->pthread_init();` (pthread_shims.c:345) |
| 0x56 | Y35A_TMARK(0x56) | patches/xnu/native-y35a-tfo-crypto-guard-v1.patch (22) +L46 | bsd/netinet/tcp_subr.c:481 | after `if (g_crypto_funcs == NULL) { ... return; }` in `tcp_tfo_init()`, i.e. provider present (tcp_subr.c:477-480); 0x55 is the NULL branch (tcp_subr.c:478) |
| 0x57 | Y35A_TMARK(0x57) | tfo-crypto-guard-v1 (22) +L48 | bsd/netinet/tcp_subr.c:483 | after `aes_encrypt_key128(key, &tfo_ctx);` (tcp_subr.c:482) |
| 0x58 | Y35A_BMARK(0x58) | patches/xnu/native-y35a-bsd-milestone-probe-v1.patch (23) +L33 | bsd/kern/bsd_init.c:534 | after `throttle_init();` (bsd_init.c:533), immediately before `Y35A_TMARK(0x34)` (bsd_init.c:535) |
| 0x59 | Y35A_BMARK(0x59) | bsd-milestone-probe-v1 (23) +L41 | bsd/kern/bsd_init.c:911 | after `domaininit();` (bsd_init.c:910) |
| 0x5A | Y35A_BMARK(0x5A) | bsd-milestone-probe-v1 (23) +L49 | bsd/kern/bsd_init.c:948 | after `bsd_autoconf();` (bsd_init.c:947), immediately before `Y35A_TMARK(0x37)` (bsd_init.c:949) |
| 0x5B | Y35A_BMARK(0x5B) | bsd-milestone-probe-v1 (23) +L57 | bsd/kern/bsd_init.c:1153 | after `init_system_override();` (bsd_init.c:1152) |
| 0x5C | Y35A_BMARK(0x5C) | bsd-milestone-probe-v1 (23) +L66 | bsd/kern/bsd_init.c:1163 | first statement of `bsdinit_task()` after `proc_t p = current_proc();` (bsd_init.c:1161) |
| 0x5D | Y35A_BMARK(0x5D) | bsd-milestone-probe-v1 (23) +L74 | bsd/kern/bsd_init.c:1175 | after `vm_init_before_launchd();` (bsd_init.c:1174) |
| 0x5E | Y35A_BMARK(0x5E) | bsd-milestone-probe-v1 (23) +L118 | bsd/kern/kern_exec.c:5462 | first statement of `load_init_program()` after `uint32_t i;` (kern_exec.c:5460) |
| 0x5F | Y35A_BMARK(0x5F) | bsd-milestone-probe-v1 (23) +L82 | bsd/kern/bsd_init.c:1188 | after `load_init_program(p);` (bsd_init.c:1187) |
| 0x60 | Y35A_BMARK(0x60) | patches/xnu/native-y35a-bsd-milestone-probe-v1.patch (23) +L153 | osfmk/kern/startup.c:776 | after `bsd_init()` returns, between `Y35A_TMARK(0x33)` and `Y35A_TMARK(0x3A)` |
| 0x65 | Y35A_BMARK(0x65) | patches/xnu/native-y35a-root-mount-probe-v1.patch (24) +L31 | bsd/kern/bsd_init.c:1043 | top of the mountroot retry loop, before `setconf()` |
| 0x66 | Y35A_BMARK(0x66) | patches/xnu/native-y35a-root-mount-probe-v1.patch (24) +L34 | bsd/kern/bsd_init.c:1046 | after `setconf()` returns, before `Y35A_TMARK(0x38)` |
| 0x67 | Y35A_BMARK(0x67) | patches/xnu/native-y35a-root-mount-probe-v1.patch (24) +L42 | bsd/kern/bsd_init.c:1054 | `vfs_mountroot()` returned 0, immediately before `break` |
| 0x6C | Y35A_RMARK(0x6C) | patches/xnu/native-y35a-root-mount-probe-v1.patch (24) +L78 | iokit/bsddev/IOKitBSDInit.cpp:587 | first statement of `IOFindBSDRoot()` |
| 0x6D | Y35A_RMARK(0x6D) | patches/xnu/native-y35a-root-mount-probe-v1.patch (24) +L86 | iokit/bsddev/IOKitBSDInit.cpp:624 | after the gIOBSD wait result branch, before `matching->release()` |
| 0x6E | Y35A_RMARK(0x6E) | patches/xnu/native-y35a-root-mount-probe-v1.patch (24) +L94 | iokit/bsddev/IOKitBSDInit.cpp:726 | after the root-candidate selection loop, before the memory-device check |
| 0x71 | Y35A_RMARK(0x71) | patches/xnu/native-y35a-giobsd-wait-bound-v1.patch (25) +L7 | iokit/bsddev/IOKitBSDInit.cpp:618 | after `matching->setObject(gIOResourceMatchedKey, gIOBSDKey)`, before the bounded 1 s wait |
| 0x72 | Y35A_RMARK(0x72) | patches/xnu/native-y35a-giobsd-return-probe-v1.patch (26) +L13 | iokit/bsddev/IOKitBSDInit.cpp:624 | immediately after `waitForMatchingService(matching, 1ULL * kSecondScale)` returns |
| 0x73 | Y35A_RMARK(0x73) | patches/xnu/native-y35a-giobsd-return-probe-v1.patch (26) +L7 | iokit/bsddev/IOKitBSDInit.cpp:619 | immediately before the `waitForMatchingService` call |
| 0x74 | Y35A_WMARK(0x74) | patches/xnu/native-y35a-giobsd-wait-inner-probe-v1.patch (27) +L39 | iokit/Kernel/IOService.cpp:5000 | `waitForMatchingService`, after `LOCKWRITENOTIFY()`, before the `do{}` |
| 0x75 | Y35A_WMARK(0x75) | patches/xnu/native-y35a-giobsd-wait-inner-probe-v1.patch (27) +L43 | iokit/Kernel/IOService.cpp:5004 | after `copyExistingServices(..., kIOServiceMatchedState, kIONotifyOnce)` |
| 0x76 | Y35A_WMARK(0x76) | patches/xnu/native-y35a-giobsd-wait-inner-probe-v1.patch (27) +L50 | iokit/Kernel/IOService.cpp:5011 | after `setNotification(gIOMatchedNotification, ...)` |
| 0x77 | Y35A_WMARK(0x77) | patches/xnu/native-y35a-giobsd-wait-inner-probe-v1.patch (27) +L58 | iokit/Kernel/IOService.cpp:5020 | after `SLEEPNOTIFYTO(&result, deadline)` (timed branch) |
| 0x78 | Y35A_WMARK(0x78) | patches/xnu/native-y35a-giobsd-wait-inner-probe-v1.patch (27) +L65 | iokit/Kernel/IOService.cpp:5027 | after `UNLOCKNOTIFY()`, before `notify->remove()` |
| 0x79 | Y35A_WMARK(0x79) | patches/xnu/native-y35a-giobsd-wait-inner-probe-v1.patch (27) +L73 | iokit/Kernel/IOService.cpp:5310 | `_IOServiceNotifier::remove()`, after `LOCKWRITENOTIFY()` |
| 0x7A | Y35A_WMARK(0x7A) | patches/xnu/native-y35a-giobsd-wait-inner-probe-v1.patch (27) +L81 | iokit/Kernel/IOService.cpp:5324 | `_IOServiceNotifier::remove()`, after `wait()` returns, before `UNLOCKNOTIFY()` |
| 0x7B | Y35A_IOLOCK_MARK(0x7B) | patches/xnu/native-y35a-iolock-sleep-return-probe-v1.patch (28) +L47 | iokit/Kernel/IOLocks.cpp:310 | `IORecursiveLockSleepDeadline`, after `lock->thread = 0`, before `lck_mtx_sleep_deadline` |
| 0x7C | Y35A_IOLOCK_MARK(0x7C) | patches/xnu/native-y35a-iolock-sleep-return-probe-v1.patch (28) +L51 | iokit/Kernel/IOLocks.cpp:314 | immediately after `lck_mtx_sleep_deadline` returns |
| 0x7D | Y35A_IOLOCK_MARK(0x7D) | patches/xnu/native-y35a-iolock-sleep-return-probe-v1.patch (28) +L57 | iokit/Kernel/IOLocks.cpp:320 | after the two `assert(lock->thread/count == 0)` checks |
| 0x7E | Y35A_IOLOCK_MARK(0x7E) | patches/xnu/native-y35a-iolock-sleep-return-probe-v1.patch (28) +L61 | iokit/Kernel/IOLocks.cpp:324 | after `Y35A_IOLOCK_SET_ACTIVE(0)` and the lock/count restore, before `return res` |
| 0x7F | Y35A_MTX_SLEEP_MARK(0x7F) | patches/xnu/native-y35a-iolock-sleep-return-probe-v1.patch (28) +L103 | osfmk/kern/locks.c:982 | `lck_mtx_sleep_deadline`, immediately after `thread_block()` returns |
| 0x80 | Y35A_TIMER_SLOT(0x80, 0x80) | patches/xnu/native-y35a-timer-wait-probe-v1.patch (29) +L42 | osfmk/kern/locks.c:1027 | wait-entry marker before `assert_wait_deadline`; "Marker slots 0x80..0x82 bracket the path inside lck_mtx_sleep_deadline()" (+L10) |
| 0x81 | Y35A_TIMER_SLOT(0x81, 0x81) | patches/xnu/native-y35a-timer-wait-probe-v1.patch (29) +L47 | osfmk/kern/locks.c:1032 | post-`assert_wait_deadline` marker (bracket exit of the assert) |
| 0x82 | Y35A_TIMER_SLOT(0x82, 0x82) | patches/xnu/native-y35a-timer-wait-probe-v1.patch (29) +L59 | osfmk/kern/locks.c:1051 | wait-exit marker after the `thread_block`/unlock block, before the promoted-priority bookkeeping |
| 0x86 | Y35A_RTC_TICK() — index literal 0x86 inside the macro body (+L89), no slot parameter | patches/xnu/native-y35a-timer-wait-probe-v1.patch (29) +L86 (macro), +L105 (call) | osfmk/arm/rtclock.c:316 (call, after `cdp = getCpuDatap()`) | "Slot 0x86 counts entries" of the second-level timer handler, unconditional (+L73-75) |
| 0x88 | Y35A_TIMER_SLOT(0x88, 0) then Y35A_TIMER_SLOT(0x88, y35a_wait_start) | patches/xnu/native-y35a-exp30b-instrumentation-v1.patch (38) +L32, +L35 | osfmk/kern/locks.c:1034, :1037 | "wait-entry publish protocol": invalidate, then publish pre-sampled `y35a_wait_start = mach_absolute_time()` (+L32-35, comment +L8-27). Earlier writer: order 29 +L43 `mach_absolute_time()`, deleted by order 38 +L8 |
| 0x89 | Y35A_TIMER_SLOT(0x89, deadline) | patches/xnu/native-y35a-timer-wait-probe-v1.patch (29) +L44 | osfmk/kern/locks.c:1029 | wait deadline handed to `assert_wait_deadline` (name from the value expression; no per-slot comment) |
| 0x8A | Y35A_TIMER_SLOT(0x8A, (uint64_t)res) | patches/xnu/native-y35a-timer-wait-probe-v1.patch (29) +L48 | osfmk/kern/locks.c:1033 | `assert_wait_deadline` return code (value expression only; "value slots record the clock, the deadline and the bounded-sleep path sentinels", +L11-12) |
| 0x8B | Y35A_TIMER_SLOT(0x8B, y35a_cntp_ctl_el0_8b) | patches/xnu/native-y35a-armcpu-init-probe-v1.patch (31) +L256 | osfmk/kern/locks.c:1039 | `CNTP_CTL_EL0` read after `assert_wait_deadline` (variable name `y35a_cntp_ctl_el0_8b`, +L250). Replaced order 29 +L49 sentinel `0x8B` (deleted at +L245) |
| 0x8D | Y35A_TIMER_SLOT(0x8D, y35a_cntp_tval_el0_8d) | patches/xnu/native-y35a-armcpu-init-probe-v1.patch (31) +L258 | osfmk/kern/locks.c:1041 | `CNTP_TVAL_EL0` read after `assert_wait_deadline` (variable name `y35a_cntp_tval_el0_8d`, +L252). Replaced order 29 +L51 sentinel (deleted at +L247) |
| 0x8E | Y35A_RTC_SLOT(0x8E, mach_absolute_time()) | patches/xnu/native-y35a-timer-wait-probe-v1.patch (29) +L106 | osfmk/arm/rtclock.c:316 | "slot 0x8E stores the mach_absolute_time() of the last entry" (+L74-75), next to the 0x86 tick |
| 0x8F | Y35A_TIMER_SLOT(0x8F, y35a_cntp_ctl_el0_8f) | patches/xnu/native-y35a-armcpu-init-probe-v1.patch (31) +L241 | osfmk/kern/locks.c:1030 | `CNTP_CTL_EL0` read before `assert_wait_deadline` (variable name `y35a_cntp_ctl_el0_8f`, +L237). Replaced order 29 +L45 sentinel (deleted at +L236) |
| 0x90 | y35aGicCount (0x90) | patches/xnu/native-y35a-armcpu-gic-v1.patch (30) +L552 | iokit/Kernel/ArmCpu.cpp:549 | entry count of `ArmCpu::interrupt()`, after the `skipGic` early return (function name only, no per-slot comment) |
| 0x91 | y35aGicMark (0x91, intid) | patches/xnu/native-y35a-armcpu-gic-v1.patch (30) +L561 | iokit/Kernel/ArmCpu.cpp:558 | last acknowledged interrupt id, after `armcpuInterruptId(id, gGicV2)` (symbol only, no comment) |
| 0x92 | y35aGicCount (0x92) | patches/xnu/native-y35a-armcpu-gic-v1.patch (30) +L565 | iokit/Kernel/ArmCpu.cpp:562 | count of interrupts whose `intid == armcpu_timer_intid` (architectural timer branch) |
| 0x96 | y35aGicCount (0x96) | patches/xnu/native-y35a-armcpu-init-probe-v1.patch (31) +L179 | iokit/Kernel/ArmCpu.cpp:491 | first store in `ArmCpu::start()`: "Y35A exp-26 init ladder: slots 0x96..0x9F, observational only" (+L9) |
| 0x98 | y35aGicMark (0x98, 2), y35aGicMark (0x98, 0x100 + (uint64_t)result), y35aGicMark (0x98, 1) | patches/xnu/native-y35a-armcpu-init-probe-v1.patch (31) +L22, +L30, +L37 | iokit/Kernel/ArmCpu.cpp:242, :257, :264 | `validateBootCPU()` outcome: 2 = provider type/reg check failed, `0x100+result` = `ArmCpu4903BootResult` rejection, 1 = accepted. "The value 0x100 marks an entry whose exit has not been recorded; every exit overwrites it" (+L9-10) |
| 0x9E | y35aGicMark (0x9E, started ? 1 : 2) | patches/xnu/native-y35a-armcpu-init-probe-v1.patch (31) +L13 | iokit/Kernel/ArmCpu.cpp:45 | inside `y35aRecordIOCPUStart(bool started)`, wrapping `IOCPU::start(provider)`; 1 = started, 2 = not |
| 0x9F | y35aGicCount (0x9F) | patches/xnu/native-y35a-armcpu-init-probe-v1.patch (31) +L170 | iokit/Kernel/ArmCpu.cpp:435 | first store in `ArmCpu::enableGic()` (exp-26 ladder counter) |
| 0xA0 | y35aGicMark (0xA0, kY35aExp27BuildMark) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 46 | exp-27 probe build marker, value `0x27000002` (patch line 8); ArmCpu::enableGic |
| 0xA1 | y35aGicMark (0xA1, armcpu_timer_intid) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 47 | timer INTID seen by the GIC enable path (name only, no comment) |
| 0xA2 | y35aGicMark (0xA2, gGicV2 ? 1 : 0) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 48 | GIC revision witness, 1 = GICv2 (gGicV2 set by `gicV2().initialize()`, patch line 34); literal slot, not an init-probe writer |
| 0xA5 | y35aGicMark (0xA5, read32 (gCpuIf, 0x04)) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 37 | GICv2 CPU-interface 0x04 readback after `initialize()` (name only) |
| 0xA7 | y35aGicMark (0xA7, armcpu_gic_boot[1]) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 56 | index 1 = ISENABLER0 (`armcpu-gic-v1.patch:56` index legend) |
| 0xA8 | y35aGicMark (0xA8, armcpu_gic_boot[2]) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 57 | index 2 = GICD_CTLR (same legend) |
| 0xA9 | y35aGicMark (0xA9, armcpu_gic_boot[6]) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 58 | index 6 = GICC_CTLR, "not ICC_IGRPEN1" (patch line 54) |
| 0xAA | y35aGicMark (0xAA, armcpu_gic_boot[5]) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 59 | index 5 = ICC_PMR_EL1 (same legend) |
| 0xAB | y35aGicCount (0xAB) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 78 | counter: ArmCpu::dispatch entries (name only) |
| 0xAD | y35aGicMark (0xAD, read32 (gDist, 0xc04)) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 61 | distributor 0xC04 readback (name only) |
| 0xAE | y35aGicMark (0xAE, read32 (gDist, 0x410)) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 62 | distributor 0x410 readback (name only) |
| 0xAF | y35aGicMark (0xAF, read32 (gDist, 0x414)) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 63 | distributor 0x414 readback (name only) |
| 0xB0 | y35aGicMark (0xB0, read32 (gDist, 0x810)) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 64 | distributor 0x810 readback (name only) |
| 0xB1 | y35aGicMark (0xB1, read32 (gDist, 0x814)) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 65 | distributor 0x814 readback (name only) |
| 0xB2 | y35aGicMark (0xB2, daif) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | iokit/Kernel/ArmCpu.cpp, patch line 69 | DAIF register after GIC enable (name only) |
| 0xB3 | Y35A_TIMER_SLOT(0xB3, y35a_daif_b3) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | osfmk/kern/locks.c, patch line 105 | DAIF inside the armed bounded sleep (variable `_b3` = slot) |
| 0xB4 | Y35A_TIMER_SLOT(0xB4, y35a_cntp_cval_el0_b4) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | osfmk/kern/locks.c, patch line 106 | CNTP_CVAL_EL0 inside the armed bounded sleep |
| 0xB5 | Y35A_TIMER_SLOT(0xB5, y35a_cntpct_el0_b5) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | osfmk/kern/locks.c, patch line 107 | CNTPCT_EL0 inside the armed bounded sleep |
| 0xB6 | Y35A_TIMER_SLOT(0xB6, armcpu_y35a_read_gicd(0x200)) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | osfmk/kern/locks.c, patch line 108 | GICD 0x200 readback during the armed wait |
| 0xB7 | Y35A_TIMER_SLOT(0xB7, armcpu_y35a_read_gicc(0x18)) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | osfmk/kern/locks.c, patch line 109 | GICC 0x18 readback during the armed wait |
| 0xB9 | Y35A_TIMER_SLOT(0xB9, armcpu_y35a_read_gicc(0x14)) | patches/xnu/native-y35a-armcpu-exp27-irq-probe-v1.patch (order 32) | osfmk/kern/locks.c, patch line 111 | GICC 0x14 readback during the armed wait |
| 0xDE | Y35A_TMARK(0xDE) | patches/xnu/native-y35a-libpthread-static-register-v1.patch (order 47) | bsd/kern/bsd_init.c, patch line 38 | "about to call pthread_start" (patch line 24), before `pthread_init()` |
| 0xDF | Y35A_TMARK(0xDF) | patches/xnu/native-y35a-libpthread-static-register-v1.patch (order 47) | bsd/kern/bsd_init.c, patch line 43 | "registration observed" (patch line 24), after `pthread_functions != NULL` check |
| 0xE2 | Y35A_TMARK(0xE2) | patches/xnu/native-y35a-retained-simplefb-console-v1.patch (order 48) | pexpert/arm/pe_init.c, patch line 141 | "booter handed a non-zero Boot_Video (retained lk2nd splash)" (patch line 138) |
| 0xE3 | Y35A_FB_MARK(0xE3) | patches/xnu/native-y35a-retained-simplefb-console-v1.patch (order 48) | osfmk/console/video_console.c, patch line 103 | "retained splash io-mapped" (inline comment, patch line 103) |
| 0xE4 | Y35A_FB_MARK(0xE4) | patches/xnu/native-y35a-retained-simplefb-console-v1.patch (order 48) | osfmk/console/video_console.c, patch line 56 | first 32bpp paint done (`if (first_paint) { first_paint = FALSE; ... }`, patch lines 53-57); name only, no comment |
| 0xEB | Y35A_SBX_TMARK(0xEB) | patches/xnu/native-y35a-sandbox-allow-stub-v1.patch (order 50) | bsd/kern/kern_y35a_sandbox_stub.c (new file, patch line 17), patch line 167 | Sandbox allow-stub `mac_policy_register` succeeded (patch lines 160-166) |
| 0xEC | Y35A_SBX_TMARK(0xEC) | patches/xnu/native-y35a-sandbox-allow-stub-v1.patch (order 50) | bsd/kern/kern_y35a_sandbox_stub.c, patch line 78 | first allow observed (`OSCompareAndSwap(0,1,&y35a_sbx_first_allow)`, patch lines 75-77) |
| 0xF4 | Y35A_STX_TMARK(0xF4) via __atomic_fetch_add | patches/xnu/native-y35a-a53-crypto-emul-v1.patch (order 54) | osfmk/arm64/sleh.c, patch line 94 | "TMARK 0xF4 counts emulations" (patch line 56) of EL0 crypto instructions |
| 0xF5 | Y35A_WDT_TMARK_SLOT  0xF5U → Y35A_WDT_TMARK_OFF (0xF000U + 8U*0xF5) | patches/xnu/native-y35a-kpss-wdt-pet-v1.patch (order 56) | osfmk/arm/y35a_wdt_pet.h:124-125; store osfmk/arm/rtclock.c patch lines 57-60 (`*pets = *pets + 1;`) | KPSS WDT pet counter at 0xF7A8; written by `y35a_wdt_tick()` only, and only with boot-arg `y35a_wdt_pet` != 0 |
| 0xF6 | NO LITERAL SLOT in patches/xnu/; literal 0xF6 in drivers/QcomSdcc/NativeSdcc.cpp:53 (sdccStage()) | none — driver artifact, manifest line 461 `"native_sdcc_stage": "0xF6"`; order field absent | drivers/QcomSdcc/NativeSdcc.cpp:31,47,53 | "Stage cursor, mirrored to TMARK slot 0xF6 on XNU_NATIVE_SDCC (4K-page) builds", bits 0..5 + [15:8] SdciCore error (lines 31-33) |
| 0xF7 | 8ULL * 0xF7ULL inside Y35A_VAR_MD_SLOT(value) | patches/xnu/native-y35a-var-md0-mount-v1.patch (order 60) | bsd/kern/bsd_init.c, patch line 60; values: 0x01 at line 75, 0xE0 | err at line 142, 0x02 at line 144 |

## Known weak rows

Four rows are named but carry weaker evidence than the rest and are recorded
here rather than quietly dropped:

- `0x01` is the tail-record header `Y35A_TAIL_REC(1)`, written on every boot
  including one that never reaches `0x02`. It is not a ladder step.
- `0x19`, `0x1B` and `0x20` are the taken arms of three ternaries
  (`ARMDT_TMARK(structure ? 0x19 : 0x18)` and siblings); a zero here means the
  other arm was written.
- `0x40` sits in a function whose hunk header is unnamed, so its meaning is
  positional only.

`0xF6` is not written by any `patches/xnu/` file. It is the QcomSdcc storage
driver stage cursor (`drivers/QcomSdcc/NativeSdcc.cpp`), reached through the
manifest driver artifact, and has no manifest order.

`0xF5` is written only by `y35a_wdt_tick()`, which is not reached unless the
`y35a_wdt_pet` boot argument is set; a zero `0xF5` means WDT petting is
disabled, not a decode gap. The armed-wait slots `0xB3`..`0xB7` and `0xB9` are
likewise gated by the IOLock probe. All of these are non-zero on the 21
measured pages because those runs did pass the relevant boot arguments, which
is why the completeness gate is exact for this set.
