# W7-2 launchd sandbox / backboardd+SpringBoard IOKit audit (16G102)

Base: Commit B `a15b6ebbcccad5f46ec64644cb355a01f87c46bb`. DMG `048-78033-095.dmg` mounted read-only at `/tmp/w7-2-dmg`.

## 1. libsystem_sandbox return semantics (DSC-extracted)

- `_sandbox_check_by_audit_token` @ `0x180aeb2b8` builds an args struct and tail-calls `_sandbox_check_common`.
- `_sandbox_check_common` @ `0x180aeb084` calls `___mac_syscall("Sandbox", 2, args)` at `0x180aeb210`:
  - `0x180aeb214 cbz w0, 0x180aeb220` -> on syscall **success** returns `cset ne` of the kernel-written result (0 = allow, 1 = deny).
  - on **any** syscall failure (`ENOPOLICY`=103 when no "Sandbox" MAC policy is registered, `ENOSYS`, `EPERM`) -> `0x180aeb218 mov w0, #-1`.
  - bad filter type -> errno `EINVAL` (0x16), returns -1.
- Conclusion: with no Sandbox policy every check returns **-1 (non-zero) = treated as DENY** by all callers.

## 2. launchd call sites (`/sbin/launchd`, 18 calls, stub `0x1000315f4`)

| addr | operation | handling of non-zero |
|---|---|---|
| 0x100019198, 0x10001927c | forbidden-launchd-control (NO_REPORT) | `cbz` skip; else entitlement/privilege probes `0x100009d90(w1=3,4)`; fail -> `0x100019304` w0=1 (deny) |
| 0x1000192fc | forbidden-launchd-control | `0x100019304` w0=1 deny |
| 0x10001948c, 0x100019558, 0x100019598 | forbidden-launchd-control | `cbnz -> 0x1000195b4` w0=1 deny |
| 0x100019210 | job-creation | `cbnz w8 -> 0x100019338` return 0 / deny path |
| 0x100019610 | job-creation | `cset ne` -> deny |
| 0x10001974c, 0x100019780 | job-creation | `cbnz -> 0x1000197d8` w0=1 deny |
| 0x100019324, 0x1000197f8, 0x100019a00 | process-info-pidinfo | `cset ne` -> deny |
| 0x10001e418 | mach-lookup | `cbz` else w0=1 -> lookup denied |
| 0x100023790 | mach-cross-domain-lookup | `cbnz -> 0x100023d78` denied |
| 0x1000237f8 | mach-lookup | `cbz` allow else denied |
| 0x1000240ac, 0x10002423c | mach-register | denied |

- `_abort_with_reason` has a single wrapper `0x100028f68` (reason ns 7, code 1); its callers are all in `0x100003c48..0x100007458` (early init / plist-parse asserts), **not** reachable from any sandbox call site. Non-zero sandbox returns never abort launchd.
- Effect: `forbidden-launchd-control` is a *blacklist* — -1 means "forbidden" and launchctl/XPC control from non-entitled daemons is refused. `mach-lookup`/`mach-register` -1 denies bootstrap lookups for callers that request the sandbox check (the check is guarded on a non-null x3 / caller-is-sandboxed path), so unsandboxed root daemons (backboardd, SpringBoard as mobile with no profile) mostly bypass it, but any process with a sandbox flag hangs on XPC lookups.
- Classification: **MISSING-P1-HANG** (XPC lookup/registration denials -> clients block on `bootstrap_look_up` retries). Not P0.

## 3. IOKit / sysctl dependency table

Tree coverage: drivers `HidShim4903, QcomQupI2c, QcomSdcard, QcomSdcc, QcomTouch`; classes `ArmCpu, ArmDTPlatform, NativeHidDigitizer, NativeUfs, ...`. No QcomDisplay driver in tree (only probe in `offline-component-load-probes.patch`).

| binary | addr | API | arg | tree | class |
|---|---|---|---|---|---|
| backboardd | 0x100047f98 | IOServiceMatching | AppleTetheredDevice | absent | MISSING-BENIGN (`cbz x0`) |
| backboardd | 0x100048a0c/a18 | Matching+GetMatchingService | AppleH1CLCD | absent | MISSING-BENIGN (falls through) |
| backboardd | 0x100048a2c/a38 | Matching+GetMatchingService | AppleM2CLCD | absent | MISSING-BENIGN (`cbz w0`) |
| backboardd | 0x100048f3c | IOServiceMatching | IOEthernetInterface | absent | MISSING-BENIGN |
| backboardd | 0x1000511f8 | IORegistryEntryFromPath | IOPower:/IOPowerConnection/IOPMrootDomain | PRESENT (IOPMrootDomain) | PRESENT |
| backboardd | 0x100020ac4, 0x10004e2d8 | sysctlbyname | kern.progressoptions | absent | MISSING-BENIGN (`tbnz w21,#31` error skip) |
| backboardd | (string) | IOHIDService / IOHIDEventSystem | HID event services | HidShim4903 + NativeHidDigitizer | PRESENT (shim) |
| SpringBoard | 0x1000460e0 | IOServiceMatching | IOAccessoryManager | absent | MISSING-BENIGN |
| SpringBoard | 0x100218fd4 | IOServiceMatching | IOPMPowerSource | absent | MISSING-BENIGN (battery UI blank) |
| SpringBoard | 0x10030c1f0 | IOServiceMatching | ApplePPM | absent | MISSING-BENIGN |
| SpringBoard | 0x100311710 | IOServiceMatching | AppleT8027DPTXController | absent | MISSING-BENIGN |
| SpringBoard | 0x100677874 | IOServiceMatching | IOReportHub | absent | MISSING-BENIGN |
| SpringBoard | 0x100211884 | sysctlbyname | kern.wakereason | patched (targettype-fallback) | PRESENT |
| SpringBoard | 0x10030bdf0 | sysctlbyname | hw.model | stock XNU | PRESENT |
| lockdownd | 0x100004a20 | IOServiceMatching | AppleBCMWLANCore | absent | MISSING-BENIGN |
| lockdownd | 0x10000b4e4 / 0x10001d73c / 0x10001d7d4 | IOServiceMatching | AppleUSBDeviceAudioDevice / AppleUSBDeviceMux / IOUSBDeviceInterface | absent | MISSING-BENIGN (no usbmux) |
| lockdownd | 0x100026194 | IOServiceMatching | AppleCredentialManager | absent | MISSING-BENIGN |
| lockdownd | 0x1000684e8 | IOServiceMatching | ASPStorage | absent | MISSING-BENIGN |
| lockdownd | 0x100005578, 0x10000aa54 | IORegistryEntryFromPath | IODeviceTree:/options | DT-dependent | PRESENT if DT has /options node |
| lockdownd | 0x100004894 / 0x100022518 | sysctlbyname | kern.wakereason / hw.model | present | PRESENT |

Not referenced directly by backboardd/SpringBoard executables (loaded via frameworks in the DSC, out of scope here): IOMobileFramebuffer, IOSurfaceRoot, AppleKeyStore, AppleMobileFileIntegrity, AppleARMPE. IOMobileFramebuffer/IOSurfaceRoot remain **open P0 candidates** for backboardd via QuartzCore/IOMobileFramebuffer.framework (no QcomDisplay driver in tree).

## 4. Proven blocker & mitigation

Only proven blocker: no `"Sandbox"` MAC policy -> all `sandbox_check*` return -1 -> launchd denies mach-lookup/register for checked callers (P1-HANG).

Mitigation spec (`native-y35a-sandbox-allow-stub-v1.patch`, draft only, not applied):
- Register `mac_policy_conf` with `mpc_name = "Sandbox"`, `mpc_ops.mpo_policy_syscall` handling `call == 2` (check) and `call == 0x15` (check_bulk): `copyin` args, write result word `0` (allow) via the struct's result pointer, return 0; all other calls return `ENOSYS` (callers -> -1, same as today).
- Must not register if a real Sandbox.kext is present (name collision with `zzw*-sandbox-grant` patches: they must be checked first — they grant ops but do not register an `mpc_name="Sandbox"` policy in Commit B).
- Trace: `TMARK(0xEA)` on registration success, `TMARK(0xEB)` on first allowed check. 0xEA/0xEB unused in tree (used: 0xDE, 0xDF, 0xE2, 0xE9).
