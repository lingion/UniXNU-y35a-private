# VERDICT Y35A-EXP-20261207-15

Adjudicator: an independent re-check of the run plan, RESULT.md, the captures and
the local artifacts. The adjudicator did not produce the image, the captures or
the run. Read-only: no device command, no build, no commit. Helper scripts were
kept in /tmp, outside the worktree.

Worktree: /Users/lingion_k/unixnu-ci-package-worktree, branch
codex/unixnu-ci-package-v2, HEAD 07deece.
Run plan: evidence/run-plans/Y35A-EXP-20261207-15-run-plan.md
Result under review: evidence/device-runs/Y35A-EXP-20261207-15/RESULT.md

## Overall verdict

PASS-WITH-CAVEATS

H1 is supported by fresh evidence: this boot wrote slots 0x43 through 0x4C,
0x50 and 0x51 and changed the 0x10008 marker. The boot then went past the
commpage and failed later, in pthread_init(). Five caveats apply. Two of them
matter for the wording: 0x41 and 0x42 are inherited from exp-14, not fresh, and
the capture that produced candidate-page.bin is not recorded in the transcript.
The result does not show that the boot is stable.

## 1. Criteria table

Verdict key: PASS means checked and met. UNPROVEN means the artifacts do not
establish it. FAIL means checked and contradicted.

| No. | Criterion | Verdict | Basis |
| --- | --- | --- | --- |
| C1 | Baseline page is one of the two permitted values | PASS | SHA-256 c2d871356192b10727ff69b589bbc7a90b581661817f41da8e0427ba7a378ecb is the first permitted value. The same hash is the exp-14 candidate-page.bin in Y35A-EXP-20261207-14/captures/SHA256SUMS. The baseline is not all-zero. |
| C2a | 0x16, 0x17, 0x23, 0x24, 0x27, 0x28, 0x29 equal their own index | PASS (value only) | All seven hold in the candidate. All seven are identical in the baseline, so they are inherited from exp-14. They show the page layout, not this boot. |
| C2b | 0x41 and 0x42 equal their own index | PASS (value), freshness UNPROVEN | Both hold, but both are already 0x41 and 0x42 in the baseline. This boot's write cannot be told apart from exp-14's. The fresh slots 0x43 and 0x4A sit after them in the same function, so control flow implies they ran in this boot. See caveat K1. |
| C3 | 0x43..0x4C, 0x50 and 0x51 land and equal their own index | PASS | Every one of 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x50, 0x51 is 0 in the baseline and its own index in the candidate. All are fresh. |
| C4 | 0x10008 reads bcc27c264dc37ea6 | PASS | Candidate: bcc27c264dc37ea6. Baseline: 2c7fa8500555c46e, which is exp-14's prefix. The value changed, so this boot wrote it. |
| C5 | Every non-zero slot from 0x41 to 0x4C equals its own index | PASS | Checked. Each landed slot equals its index. |
| C6 | Landed slots form a prefix in the defined ladder | PASS with caveat | In the defined order 0x41..0x4C, 0x50, 0x51 there are no gaps. The candidate also has landed slots that the plan does not define: 0x2a..0x2f, 0x31..0x36, and 0x40. See K5. |
| C7 | H1 falsification conditions not triggered | PASS | 0x51 landed, so it is not empty. 0x4B landed after 0x51, so the block is not before commpage_cpus returned. No landed value differs from its index. |
| C8 | Pass on H1 requires 0x50, 0x51, 0x41, 0x42, 0x43 | PASS for 0x50, 0x51, 0x43. 0x41 and 0x42 UNPROVEN as fresh | See C2b and K1. |
| C9 | Panic string is "pthread kernel extension not loaded (function table is NULL)." | PASS | Found exactly in candidate-page.bin at offset 0x9d and in the kernel's strings table. It is absent from the baseline. |
| C10 | Panic Kernel UUID matches the kernel's LC_UUID | PASS | Panic record: C97C2647-6579-38CD-864F-3E91D608A29C. kernel.macho LC_UUID: C97C2647-6579-38CD-864F-3E91D608A29C. |
| C11 | Backtrace symbols resolve as the RESULT says | PASS | See section 3. 0xfffffff00750cbac is _pthread_init+0x24. 0xfffffff0075134f8 is _bsd_init+0xb78. 0xfffffff00714e740 is _kernel_bootstrap_thread+0x4f4. |
| C12 | SHA-256 and size of boot3.img and kernel.macho match the Production binding | PASS | Section 2. |
| C13 | 0x10008 prefix equals the first 8 bytes of kernel.macho's SHA-256 | PASS | Both are bcc27c26 4dc37ea6. |
| C14 | Publish point sits after spllo and before vm_shared_region_init | PASS by disassembly | At 0xfffffff00714e500, bl _ml_set_interrupts_enabled(1) comes before the 0x50 store. The 0x51 store comes before bl _vm_shared_region_init at 0xfffffff00714e55c. The guard is cbz at 0xfffffff00714e538 and skips the call when the count is 0. |
| C15 | Store form matches the plan | PASS with note | The plan writes str x10,[x8,#62080]. The real encoding is str x10,[x8,x9] with x9 = 62080 (0xF280), and x9 = 62088 (0xF288) for 0x51. The offsets are right; the plan's notation is wrong. See K6. |
| C16 | G0 runs before download | PASS | getvar and oem commands at 0.94 s to 1.01 s. download at 2.79 s. |
| C17 | Exactly one download | PASS | One download line in transcript.txt. |
| C18 | Exactly one boot | PASS | One boot line in transcript.txt. |
| C19 | No flash, erase, GPT, RPMB, eFuse or relock | PASS | None appears in transcript.txt or candidate-read.txt. |
| C20 | Baseline read before download | PASS | Baseline get_staged at 1.02 s, download at 2.79 s. |
| C21 | At most three get_staged calls | PASS | Two get_staged were made: one baseline and one candidate. The first candidate attempt in exp15_run.py failed before its get_staged; see K2. |
| C22 | Device lock existed during use and was removed afterwards | PARTIAL | device-lock.txt records the end (19:51:56Z) only. The creation time 19:50:31Z appears only in RESULT.md. See K3. |
| C23 | Re-enumeration followed the plan's protocol | UNPROVEN | The transcript logs "device re-enumerated" at 2.83 s, 0.00 s after boot returned OKAY. No poll count or fresh handle is recorded. The first candidate write then failed with USB access denied. See K2. |
| C24 | Candidate capture fell inside the watchdog window | UNPROVEN | No wall-clock boot time is recorded. The candidate read is at 03:51:31 CST, which is 19:51:31Z. See K4. |
| C25 | Native run 47691828008 and package run 47692874752 match the Production binding | UNPROVEN | Not checked. No network or CI query was made. |
| C26 | Device was still in fastboot after the panic | PASS with caveat | candidate-read.txt shows oem y35a panic and get_staged succeeding after the panic record was written. Timing is not recorded. |

## 2. Independently recomputed hashes

| File | Recomputed SHA-256 | Size (B) | Check |
| --- | --- | --- | --- |
| captures/baseline-page.bin | c2d871356192b10727ff69b589bbc7a90b581661817f41da8e0427ba7a378ecb | 69,632 | Matches SHA256SUMS and C1. |
| captures/candidate-page.bin | a6bf16998b3429ea9c6323f7d3f1d1a3f805c7fe395e5538996bb152958807cb | 69,632 | Matches SHA256SUMS and RESULT.md. |
| captures/candidate-read.txt | 76788aa26f16929163bfaa63e81c0efe1684f1b96d2ac230ad7c391f5a60187d | | Matches SHA256SUMS. |
| captures/device-lock.txt | 82edf8c27b47509bc470f96e8433d48be60a6546dd88064adf7a08a2834f4455 | | Matches SHA256SUMS. |
| captures/transcript.txt | 1dd5a21cce46e332c8cc47205e1379c1f4e0703a7dcd195018fea7ebef133fce | | Matches SHA256SUMS. |
| boot3.img (artifacts/47692874752/ramboot) | 4deaeb0ca74d3c9885c7932ddd93966b9e89adff16be7e2efb21b17834572661 | 56,094,720 | Matches the run plan and the artifact's own SHA256SUMS. |
| kernel.macho (same directory) | bcc27c264dc37ea6e74489d0186c8473d19c6b552007c6ee3bb6834595972285 | 12,859,592 | Matches the run plan and the artifact's own SHA256SUMS. |
| patches/xnu/native-y35a-commpage-max-cpus-v2.patch | 68915f957c26da3368652c39d59ecdb99a0d4b2579e5fc1e7230a53cc24bb639 | | Matches the run plan. |

The exp-14 candidate-page.bin, which the baseline reproduces, has SHA-256
c2d871356192b10727ff69b589bbc7a90b581661817f41da8e0427ba7a378ecb, as listed in
Y35A-EXP-20261207-14/captures/SHA256SUMS.

## 3. Panic re-check

- The candidate page contains this text, read from the page itself:
  panic(cpu 0 caller 0xfffffff00750cbac): "pthread kernel extension not loaded (function table is NULL)."
- Symbols resolved against kernel.macho's symbol table:

| Address | Symbol + offset |
| --- | --- |
| 0xfffffff007129858 | _handle_debugger_trap + 0x450 |
| 0xfffffff00725d628 | _kdp_trap + 0x20 |
| 0xfffffff007251094 | _sleh_synchronous + 0xeec |
| 0xfffffff00724d5e4 | fleh_synchronous + 0x28 |
| 0xfffffff007129048 | _DebuggerTrapWithState + 0x64 |
| 0xfffffff007129d4c | _panic_trap_to_debugger + 0x1d8 |
| 0xfffffff007129210 | _panic + 0x30 |
| 0xfffffff00750cbac | _pthread_init + 0x24 (panic caller) |
| 0xfffffff0075134f8 | _bsd_init + 0xb78 |
| 0xfffffff00714e740 | _kernel_bootstrap_thread + 0x4f4 |
| 0xfffffff007254674 | _Call_continuation + 0x34 |

- Reading: the bootstrap thread went past vm_shared_region_init and called
  bsd_init. bsd_init called pthread_init, and pthread_init panicked. The
  commpage is not where the boot stopped.
- Corroboration from the markers: slot 0x33, set before the bsd_init call, is
  fresh. Slots 0x3a to 0x3f, set after bsd_init returns, are empty. So
  bsd_init never returned.
- The RESULT.md note that the kernel is built without the pthread kext is a
  hypothesis. This verification did not establish it.

## 4. H1 conclusion

H1 is supported.

- Fresh evidence: 0x43 (commpage_init_cpu_capabilities returned) and 0x4A
  (commpage_populate returned) were written this boot. So were 0x44 through
  0x49, 0x4B, 0x4C, 0x50 and 0x51. Each was zero in the baseline.
- Publish point: 0x50 and 0x51 both landed. The disassembly places the
  ml_init_max_cpus call between them, with the cbz guard, and the 0x51 store
  is before vm_shared_region_init.
- Past commpage_populate: 0x4A landed, and the plan defines it as commpage_populate
  returning. The position of each 0x44..0x4C store inside the function was not
  re-disassembled here. That mapping rests on the plan's table.
- Not established: that the boot is stable, that it reaches launchd, or that
  it passes the pthread_init block. The blocker moved to pthread_init + 0x24.

RESULT.md says "H1 is confirmed". That is stronger than the evidence, because
0x41 and 0x42 are inherited. Use "H1 supported" instead.

## 5. Comparison with the exp-14 UNSAFE pattern

- Inherited values treated as new evidence: this is the main risk. The baseline
  already holds 0x16 to 0x29, 0x40, 0x41 and 0x42 from exp-14. RESULT.md lists
  them as "unchanged" and counts 0x41 and 0x42 as landed. Those two are not
  fresh evidence on their own. Mitigation: 0x43 and 0x4A are fresh and come
  later in the same flow, so 0x41 and 0x42 must have run in this boot.
- Stale value guard: 0x10008 changed from exp-14's prefix to bcc27c26. That is
  the guard working. The new fresh slots are also zero in the baseline.
- Unexecuted treated as executed: no instance found. Each claim in the RESULT
  table is tied to a landed slot. Hangs past that point are not claimed.
- Lock and capture provenance: the same kind of gap that the adjudication of
  exp-14 covered. Here the candidate capture ran in a separate process whose
  script is not in the transcript (K2).

## 6. Caveats and gaps

- K1. 0x41 and 0x42 (C2b). The plan's H1 pass criterion counts them as landed
  evidence, but they are identical to exp-14. Freshness is inferred from control
  flow, not observed. Narrow the wording or add a fresh marker for
  commpage_populate entry (for example, a value not present in the baseline).
- K2. Capture provenance. transcript.txt shows exp15_run.py. After download and
  boot it logged "device re-enumerated" at 2.83 s, then failed at the candidate
  capture with USB access denied (the pre-boot handle). candidate-read.txt is
  a separate run at 03:51:31 CST. It shows panic OKAY, get_staged size 69632 and
  the hash, then a traceback in dispose_resources after the hash was printed.
  The script that produced candidate-read.txt is not in the captures. Record it.
- K3. Lock creation. device-lock.txt records only "ended". The creation time
  appears only in RESULT.md. Keep the creation record in the captures.
- K4. Timing. No wall-clock boot time is recorded, so the candidate read cannot
  be placed inside the 20 to 35 second watchdog window. The fresh values prove
  this boot wrote them, so the data is trustworthy either way. The timing
  question is about the window, not about freshness.
- K5. Undocumented slots. Slots 0x2a to 0x2f, 0x31 to 0x36 and 0x40 are landed in
  the candidate and absent from the plan's slot table. Slot 0x33 is the bsd_init
  marker. Document them. The panic location is taken from the backtrace, not
  from these slots.
- K6. Plan notation. The plan writes the store as str x10,[x8,#62080]. The real
  instruction is a register-offset store, str x10,[x8,x9]. Offsets are correct.
  Also, the plan's text omits the guard if (ml_get_cpu_count() != 0), which the
  binary and the patch both contain. Correct the description.
- K7. Unverified external claims: native run 47691828008 and package run
  47692874752 (C25), and the hypothesis about the missing pthread kext.
- K8. The single boot cannot show repeatability. This is a one-boot result.

## 7. Not done

- No device command, no download, no boot, no adb, no fastboot.
- No file changed except this VERDICT.md. No commit, no push.
- No GitHub or CI query.
