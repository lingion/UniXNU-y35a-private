# Independent adjudication — Y35A-EXP-20261205-04

Adjudicator: `/root/adjudicate_exp04`. I produced none of the plan, image,
captures or gate script. This audit is offline and read-only: no device, no
build, no git, no writes to the repository. Every number below was recomputed
from raw bytes with `python3`, `shasum` and `capstone`.

Date: 2026-12-05 (Asia/Taipei). Device/os: lk2nd-msm8916 0.5, serial `efff9d92`.

## Verdict summary

| # | claim | verdict |
| --- | --- | --- |
| 1 | the `boot` executed the exp-04 image, not stale/exp-03 content | CONFIRMED |
| 2 | marks `0x105..0x108` at `0x859f0400/08/10/18`, baseline 0 except `0x10438`/`0x10520` | CONFIRMED |
| 3 | after `SCTLR_EL1.M=1` execution reached the last pre-`ret` mark `0x108` | CONFIRMED |
| 4 | the five snapshots are genuine runtime register values, not constants/residue | CONFIRMED |
| 5 | recorder magic `Y35AFLT1` absent, so no synchronous exception observed | CONFIRMED-narrow |
| 6 | captured bytes are bound to `/tmp/exp04pkg` `boot3.img` kernel (SHA prefix at `0x10008`) | CONFIRMED |

Additional producer-side findings, spelled out in later sections:

- The `TCR_EL1` bit-field *interpretation* in the result is wrong in two fields
  (`TG1`, `IPS`); the raw value itself is faithful.  **CONTRADICTED (decode only).**
- The run plan was edited **after** the run to replace the pre-registered
  expected `TCR` with the observed value. That is a self-serving post-hoc edit.
- "fetches the `ret`" (result §One-line finding) is **not supported**; only the
  mark immediately before `ret` is witnessed.

## Inputs and hashes (recomputed)

| file | bytes | sha256 |
| --- | --- | --- |
| `captures/exp04-baseline-raw.bin` | 69632 | `81a8f673f62f806f5a835a525ef6ee2814850c1be661ed620bdeb5f1946efe8b` |
| `captures/exp04-candidate-raw.bin` | 69632 | `ace5550dc85e993778a126fe71ab81d47feac3ae2db00c59191125a5ae0206cc` |
| `captures/boot-transcript.txt` | 66 | `3d2aad6e...` |
| `captures/reenum.txt` | 34 | `3e8ba119...` |
| `captures/post-run-identity.txt` | 134 | `bab88fa3...` |
| `captures/device.lock-record.txt` | 71 | `6ec0dbaa...` |
| `captures/pre-boot-oem-log.bin` | 0 | `e3b0c442...` (empty) |
| `captures/post-run-oem-log.bin` | 0 | `e3b0c442...` (empty) |
| `/tmp/exp04pkg/boot3.img` | 56086528 | `25bbe12ac772ba5893f5b2a7ee0fe4ebfda171fc968029116bbfd3181ed846a2` |
| `/tmp/exp04pkg/entry.bin` | 12908544 | `bcaba867c1633a5da08fb0d5aeb5d55c3dd19af8157724cfde98e4cbe485aeba` |
| `/tmp/exp04pkg/kernel-packed.macho` | 12852640 | `205eaed1f45a3f76e2f9b21b3f5695653bf2ea05ce4a3580aac655643c73ee84` |

Package checks: `SHA256SUMS` verifies (all OK); `package-manifest.json`
`boot_image_sha256` and `kernel_sha256` equal the two files above;
`native-kernel-artifact.json.head_sha` = `fd7c69c1...`.

Reference/adversarial inputs recomputed:
- exp-03 baseline `15824538fa7515c1b74aec45ee569a993f997fe6754e1dab5c0896a6bd560317`
- exp-03 candidate `81a8f673f62f806f5a835a525ef6ee2814850c1be661ed620bdeb5f1946efe8b`
- exp-03 kernel (`/tmp/exp03pkg`) `c4fe35f1b7cca6fd05a29e4902f32b53a670d313547d35008ea1b7eff55ba7d6`

Capacity integrity: `captures/SHA256SUMS` verifies; `g0-transcript.txt`,
`boot-transcript.txt`, `reenum.txt`, `post-run-identity.txt` all present and
consistent. No `g0-transcript.txt` hash is missing.

## Byte-level baseline vs candidate diff

Whole 69,632-byte page compared. **33 differing bytes in 11 runs, nothing
else.** Every run is accounted for; there are **no unexplained writes**.

| run | bytes | baseline | candidate | physical | explanation |
| --- | --- | --- | --- | --- | --- |
| `0x10008..0x1000f` | 8 | `c4fe35f1b7cca6fd` | `205eaed1f45a3f76` | `0x859f0008` | shim writes exp-04 kernel SHA-256 prefix |
| `0x10400..0x10401` | 2 | `0000` | `0501` | `0x859f0400` | mark `0x0105` |
| `0x10408..0x10409` | 2 | `0000` | `0601` | `0x859f0408` | mark `0x0106` |
| `0x10410..0x10411` | 2 | `0000` | `0701` | `0x859f0410` | mark `0x0107` |
| `0x10418..0x10419` | 2 | `0000` | `0801` | `0x859f0418` | mark `0x0108` |
| `0x10420..0x10423` | 4 | `00000000` | `3d59d434` | `0x859f0420` | SCTLR_EL1 low half |
| `0x10429..0x1042b` | 3 | `000000` | `c05ea3` | `0x859f0428` | TTBR0_EL1 BADDR bits 8..31 |
| `0x1042e` | 1 | `00` | `01` | `0x859f0428` | TTBR0_EL1 ASID bit 0 |
| `0x10431..0x10433` | 3 | `000000` | `d05ea3` | `0x859f0430` | TTBR1_EL1 BADDR bits 8..31 |
| `0x10438..0x1043c` | 5 | `0000000024` | `1a251aa522` | `0x859f0438` | TCR_EL1 overwrites the 0x24 residue byte |
| `0x10442` | 1 | `00` | `30` | `0x859f0440` | CPACR_EL1 FPEN byte |

All 11 runs fall inside the witness map written by the 9 `Y35A_MMUOFF_WRITE`
bodies plus the shim's hash store. The rest of the 0x11000-byte window (including
`Y35AXNU2` at `0x10000`, entry `0xa02520a0` at `0x10018`, the `R260CPY0`
copy witness at `0x10080`, the pre-MMU stage `0x104` at `0x10280`) is byte
identical between baseline and candidate, which is expected because the exp-04
shim rewrites those addresses with the same values the exp-03 shim already
left there; only the kernel SHA changed.

## Claim 1 — the boot executed the exp-04 image

**CONFIRMED.**

- Candidate `0x10008` = `0x763f5af4d1ae5e20` = little-endian u64 of the first
  eight bytes of `SHA-256(kernel-packed.macho)` = `205eaed1f45a3f76`. Baseline
  `0x10008` = `0xfda6ccb7f135fec4` = LE of `c4fe35f1b7cca6fd` = the **exp-03**
  kernel prefix. The fingerprint changed from exp-03 to exp-04.
- Marks `0x0105..0x0108` at `0x859f0400..0x859f0418` exist in the candidate and
  were `0` at baseline. I independently disassembled the exp-03 linked kernel
  and ran the gate script against it: the exp-03 kernel stores **only** to
  `0x859f0280` and never touches `0x400..0x440` (gate output: `MMU-off offsets:
  ['0x280']`, `no fault-recorder stores`, `16 bare b . slots`). Therefore the
  four marks could only have been produced by exp-04 code.
- One boot only: `boot-transcript.txt` shows a single `boot b'OKAY'`; one lock
  record (`2026-12-05T05:33:09Z`); no prior exp-04 capture exists.

Caveat (process, not result): `exp04-baseline-raw.bin` is **byte-identical** to
`exp03-candidate-raw.bin`. This is exactly the signature of a RAM window that
survives the watchdog reset (lk2nd does not clear `0x859e0000..`), so it is
consistent with a genuine fresh pre-boot read. It cannot be cryptographically
distinguished from a copied file, but the conclusion does not depend on that:
freshness for the witness offsets holds because `0x400..0x440` were `0` in that
baseline, and only exp-04 code writes them.

## Claim 2 — marks and the clean baseline

**CONFIRMED.**

- Candidate u64s: `0x10400=0x0105`, `0x10408=0x0106`, `0x10410=0x0107`,
  `0x10418=0x0108`.
- Baseline u64s at those four offsets: `0,0,0,0`.
- Baseline `0x10438 = 0x2400000000` and `0x10520 = 0x11000000`; **both are also
  present identically in the exp-03 baseline and exp-03 candidate**, so they are
  pre-existing content, not exp-04 residue. `0x10438` in particular is
  overwritten by the candidate's `TCR` (`0x22a51a251a`), confirming it is not a
  snapshot value.
- No other word in `0x10400..0x10440` was non-zero at baseline.

Small producer imprecision: the plan says "baseline `0x10400..0x10440` must be
`0` except `0x10280`", but `0x10438` is also non-zero at baseline. The plan does
acknowledge `0x10438`/`0x10520` as structural elsewhere, so this is a wording
inconsistency, not a data problem.

## Claim 3 — executed to the last pre-`ret` mark `0x108`

**CONFIRMED**, with a precise boundary.

I disassembled the linked `_start_first_cpu` (VA `0xfffffff007254058`). Order is:

```
0x7254340 msr sctlr_el1,x0 (x0=0x3454593d, M=1,C=1)  0x7254344 isb
0x7254368 str 0x105 -> 0x859f0400                    (mark 105)
... snapshots 0x420,0x428,0x430,0x438 ...
0x7254438 msr vbar_el1, ExceptionVectorsBase         (repoint)
0x7254470 str 0x106 -> 0x859f0408                    (mark 106)
0x725449c str CPACR -> 0x859f0440
0x72544b0 msr tpidr_el1,x0
0x72544d4 str 0x107 -> 0x859f0410                    (mark 107)
0x7254510 str 0x108 -> 0x859f0418                    (mark 108)
0x7254514 dsb sy
0x7254518 msr sctlr_el1,x18   (restore M)
0x725451c isb
0x7254520 ret
```

`0x108` present proves the store at `0x7254510` executed, which is only reached
by straight-line fall-through of every preceding instruction, including the
`VBAR` repoint, the `CPACR` write and `TPIDR` clear, all with translation live.
The claim "reached the last mark before `ret`" is exactly what is proven.

Boundary to state plainly: the store is at `0x7254510`; `ret` is at
`0x7254520`, four instructions later (`dsb`, `msr sctlr`, `isb`). If any of
those faulted, `0x108` would still be present. So the run does **not** prove the
`ret` itself was fetched or executed. The result's "fetches the `ret`" overclaims
this.

Also note the witness stores briefly clear `SCTLR_EL1.M` (that is the whole
mechanism). "Executed with the MMU on" describes the fall-through path, not the
store instruction.

## Claim 4 — snapshots are genuine runtime register values

**CONFIRMED**, with the interpretation caveat carried into the checkpoint
section.

Independent evidence that each value is a real `MRS`, not a planted constant:

- **SCTLR_EL1 = `0x34d4593d`.** The kernel writes `0x3454593d`
  (`mov x0,#0x593d / mov x1,#0x34540000 / orr`). The observed value differs by
  exactly bit 23 (`0x00800000`), which is `SCTLR_EL1.SPAN`, **RES1 on Cortex-A53
  (ARMv8.0)**. Software never sets that bit, so a hardware `MRS` produced it.
  `0x34d4593d` appears **zero** times as a literal in the image.
- **TTBR0_EL1 = `0x00010000a35ec000`.** BADDR `0xa35ec000` = the manifest's
  `top_of_kernel_data`, i.e. a runtime allocation carried in `x25`; ASID `0x0001`
  is produced by the kernel helper at `0xfffffff007257330`
  (`orr x0,x0,#0x1000000000000` before `msr ttbr0_el1`). The full u64 appears
  zero times in the image.
- **TTBR1_EL1 = `0x00000000a35ed000`.** BADDR = TTBR0 BADDR + `0x1000`; the full
  u64 appears zero times in the image.
- **TCR_EL1 = `0x22a51a251a`.** This *is* a literal, at `0xca628`, and is exactly
  what the kernel programs (`movk x18,#0x22,lsl#32 / #0xa51a,lsl#16 / #0x251a`
  / `msr tcr_el1` at `0xfffffff00724c410`). A programmed constant is the correct
  value here.
- **CPACR_EL1 = `0x300000`.** FPEN set by `orr x0,x0,#0x300000`.

Not residue: baseline `0x10420/0x10428/0x10430/0x10440` were `0`; baseline
`0x10438` was `0x2400000000` (different from the snapshot). None of the five is a
copy of its baseline word.

Honest limit: these are software-writable words in a RAM window, so there is no
cryptographic hardware attestation. The RES1 bit on `SCTLR` and the ASID/alloc
derivation on `TTBR0` are strong positive evidence; the "planted literal" route
is excluded for SCTLR/TTBR0/TTBR1.

## Claim 5 — recorder did not fire

**CONFIRMED-narrow.**

`0x10500..0x10530` in the candidate is all zero, so the `Y35AFLT1` magic was
never stored: the recorder did not fire.

Narrowing:
- The bootstrap recorder is `LowExceptionVectorBase`, installed as `VBAR_EL1`
  before the MMU flip. It is replaced by the real `ExceptionVectorsBase` at
  `0x7254438`, i.e. right after the `0x438` snapshot and **before** marks
  `0x106/0x107/0x108`. After that point a synchronous exception would go to the
  real table, not the recorder.
- The absence of the magic alone therefore only bounds the interval
  `[MMU-on .. VBAR-repoint]`. The fact that marks `0x106`, `0x107`, `0x108` *are*
  written extends the bound by fall-through: any synchronous exception between
  the repoint and `0x108` would have broken the straight-line path, so none was
  taken up to the `0x108` store.
- Nothing is known about exceptions after `0x108` / after `ret`; that region is
  unwitnessed and the recorder is gone.

So: no synchronous exception was observed from MMU-on through the `0x108` mark.
"no synchronous exception in this run" beyond that point is not established.

## Claim 6 — capture bound to the packaged kernel

**CONFIRMED.**

- Capture bytes at `0x10008..0x1000f` = `20 5e ae d1 f4 5a 3f 76` =
  `SHA-256(kernel-packed.macho)[0:8]` in natural byte order, i.e. the u64
  `0x763f5af4d1ae5e20` = `int.from_bytes(sha[:8],"little")`. The shim stores
  this with `ldr x11,=0x763f5af4d1ae5e20; str x11,[x10,#8]` (literal at
  `entry.bin` offset `0x270`).
- Chain verified byte-for-byte: `kernel-packed.macho` is embedded in `entry.bin`
  at offset `0xda60` (identical 12,852,640 B); `entry.bin` equals the
  `boot3.img` kernel section (12,908,544 B); `boot3.img` SHA equals
  `package-manifest.json.boot_image_sha256`.

Two notes:
- The plan repeatedly says `boot4.img`; the actual packaged and downloaded file
  is `boot3.img` (56,086,528 B, matches `download:0357d000`). Name slip only.
- The binding hashes the *embedded* kernel via the shim's self-written prefix.
  It does not hash the executing memory at `0xa02520a0` directly (that address
  is outside the `0x859e0000..` window). Given the shim is itself part of
  `boot3.img`, the binding is genuine but is "the running shim contains the
  packaged kernel", not "the loaded kernel bytes at entry were hashed".

## Focus items — independent checks

### TCR_EL1 = `0x00000022a51a251a`

Decoded from the raw value:

| field | bits | value | meaning |
| --- | --- | --- | --- |
| T0SZ | 5:0 | 26 | VA0 = 38 bits |
| TG0 | 15:14 | `0b00` | **4 KB** (correct for the 4 KB V=P map) |
| T1SZ | 21:16 | 26 | VA1 = 38 bits |
| TG1 | 31:30 | `0b10` | **16 KB**, not 4 KB |
| IPS | 34:32 | `0b010` | **40-bit PA**, not 36-bit |
| TBI0 / TBI1 | 37 / 38 | 1 / 0 | |

Judgement:
- The raw value is faithful: it is exactly what the linked kernel programs
  (`0xfffffff00724c410`). As a hardware read it stands.
- The pre-run plan expected `0x22a51aa51a`, which decodes to **TG0=`0b10`
  (16 KB)**, i.e. wrong for a 4 KB `TTBR0` map. The producer later changed the
  plan to `0x22a51a251a`. On this specific point the device value is the correct
  one and the original plan expectation was a transcription error — but the plan
  was edited **after** the run (see process finding), so the "prediction" was not
  really pre-registered.
- The **result's prose decode is wrong in two fields**: it says `TG1=0b10` is
  "4 KB as XNU encodes the second 4 KB granule" (it is 16 KB) and
  `IPS=0b10` is "36-bit PA" (it is 40-bit). The value is architecturally legal
  (mixed `TTBR0=4 KB` / `TTBR1=16 KB` granules are permitted; `IPS=010` is the
  Cortex-A53 maximum 40-bit PA), so "4 KB + 36-bit" is **not** what was
  programmed. **This part of the producer interpretation is CONTRADICTED by its
  own raw value.**

### SCTLR_EL1 = `0x34d4593d`

`M=1`, `C=1`, also `I=1`, `WXN=0`. Matches the requirement. The hardware-forced
bit 23 (RES1/SPAN) is the positive evidence it came from an `MRS`.

### TTBR0 vs TTBR1

- BADDR difference = `0xa35ed000 - 0xa35ec000` = **`0x1000`** (one page,
  contiguous tables). Matches the bootstrap intent.
- Full 64-bit **words** are *not* one page apart: `TTBR0 - TTBR1` =
  `0x0000fffffffff000`, because `TTBR0` carries `ASID=0x0001` and `TTBR1` carries
  `ASID=0x0000`. The plan's "differ by exactly one page before masking" is
  imprecise; only the masked address field differs by `0x1000`.

### CPACR_EL1 = `0x300000`

`FPEN` = bits 21:20 = `0b11`. Correct (FP/SIMD enabled at EL1).

### Kernel SHA prefix at `0x10008`

`0x763f5af4d1ae5e20` (u64) = LE bytes `20 5e ae d1 f4 5a 3f 76` =
`205eaed1f45a3f76` in natural order, the first eight bytes of
`SHA-256(kernel-packed.macho)`. Matches.

## What this experiment cannot support (explicit)

This run does **not** establish any of the following, and no reader should take
it as such:

- **D1 / D2 / D3** — nothing about launchd, SpringBoard, touch, rootfs or
  drivers. These remain `NOT_MET`.
- **Bootability** — one boot, one data point; the machine reset via watchdog at
  ~29.6 s.
- **`arm_init` ran** — the last witness (`0x108`) is *before* `ret`; `arm_init`
  is entered through `ret`, and nothing inside `arm_init` is instrumented.
- **No fault after `ret`** — the region after `0x7254520` is unwitnessed, the
  recorder is uninstalled, and the `+29.6 s` watchdog reset is consistent with a
  hang somewhere after `ret` (or at `ret`). The `oem log` being empty
  before *and* after is an unexplained anomaly, not evidence of success.
- **Persistent state** — RAM-only; zero `flash`/`erase`/GPT/RPMB/eFuse.

## Producer-side issues (overclaim / self-justification)

1. **Plan edited after the run.** `Y35A-EXP-20261205-04-run-plan.md` mtime is
   `2026-12-05 13:39:49`, the result `13:40:20`, while captures are `13:33-13:35`.
   The plan now contains "originally wrote `0x22a51aa51a` … corrected here after
   the run". Replacing a pre-registered expected value with the observed value
   converts a failed prediction into a pass. The underlying device value is sound,
   but the "prediction" claim is not.
2. **TCR field decode wrong** (TG1, IPS) — see above. This is exactly the
   self-consistent-but-wrong style of decode to watch for.
3. **"fetches the `ret`"** in the result's one-line finding is unsupported by the
   witness (mark is 4 instructions before `ret`).
4. **`0x24` residue explained as "bits 40..47"** is wrong: the `0x24` byte lives
   at byte offset `0x1043c` = u64 bits **32..39**.
5. **Master baseline note** ("except `0x10280`") omits `0x10438`, which is also
   non-zero at baseline (the plan later lists it as structural, so this is
   internal inconsistency rather than a false claim).

None of items 1-5 changes the six verdicts, but items 1 and 2 are the places
where the producer's narrative is stronger than the evidence.

## Anomalies recorded (unresolved)

- `oem log` returned 0 bytes before and after (exp-02 returned 1323 B). Could be
  an empty buffer or a transport quirk; not adjudicated.
- Watchdog reset at `+29.6 s` vs exp-03's `+22.4 s`. Not interpretable from this
  run.
- Baseline captured page is byte-identical to exp-03's candidate page (see
  Claim 1 caveat).

## Bottom line

The device-side facts are solid and reproducible from the bytes: the exp-04
kernel ran at EL1, opened the MMU, reached the last pre-`ret` witness, left a
coherent `SCTLR`/`TTBR0`/`TTBR1`/`TCR`/`CPACR` snapshot, and took no synchronous
exception up to that point. Claims 1, 2, 3, 4, 6 are CONFIRMED; claim 5 is
CONFIRMED-narrow. The producer's `TCR` *interpretation* is CONTRADICTED (TG1 and
IPS), and the run plan was retro-edited to match the device. Nothing here
supports D1/D2/D3, bootability, or `arm_init`.
