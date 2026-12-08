# RESULT Y35A-EXP-20261208-28 — GICv2 NS 物理定时器 PPI 19 验证与新崩溃点定位

- experiment_id: `Y35A-EXP-20261208-28`
- status: `PASS-WITH-CAVEATS` (`device_run_allowed=false`, adjudicated by `47d9f505`)
- candidate commit: `ac3bd64d0d3d76ac253f72572832c3f0fa9785b4` (`order 33`)
- bound run-plan commit: `d02a157a8c786260e46b749bbef7ea9f6472961e`
- recorded: `2026-12-08T04:28Z` (`2026-12-08T12:28+08:00`)

## 1. Bound inputs and device run record

- native run `47981698450`: `unixnu-kernel-47981698450` (id `16132762462`),
  `kernel.macho` `12,903,728` B, SHA-256
  `4a36da46c57d80601d16f6db4fba6d83e7386f2ec83a090979b633a73166a35e`.
- package run `47982949362`: `y35a-ramboot-47982949362` (id `16134240080`),
  `boot3.img` `56,137,728` B, SHA-256
  `ffecba60122c337e937ffd2c1648dab644bfe5708b7d312462b9e2808977758f`,
  `KERNEL_PREFIX` `4a36da46c57d8060` at `Y35AXNU1@0xa68+8`.
- G0 & baseline (`exp28-run-transcript.txt`): verified `lk2nd-msm8916` `0.5`,
  `unlocked=yes`, `secure=no`, `serialno=efff9d92`,
  `max-download-size=0x10000000`, `baseline-page.bin` `69,632` B SHA-256
  `1584628b681a3e75739761acc1bce0ab3b95e96f196de2e9c63f119c4a59e910` (`exp-27`
  candidate page in `baseline_allowed`). Zero persistent writes.
- Single RAM boot & capture: `boot -> OKAY` at `2026-12-08T04:24:36Z`, USB
  disconnect at `1.9s` -> fastboot re-enumeration at `35.6s` (`usb-watch.log`,
  `33.7s` boot duration), `exp28_capture.py` attempt 1 fetched `69,632` B
  `captures/candidate-page.bin` (SHA-256
  `14f10bf089a22a041ea090cba63fe7b507543049656a2cc62362284c028e9fcf`,
  `0x10008` prefix `4a36da46c57d8060`) and released `.device.lock` at
  `2026-12-08T04:25:10Z`.

## 2. Decoder caveat (honest automated-check disclosure)

Running the frozen pre-boot script `exp28_analyze.py` exited with code `1` and
`candidate-page.bin magic mismatch` on `stderr` (stdout-only `| tee` initially
left `exp28-analyze.txt` at `0` bytes; re-running read-only with `2>&1` recorded
the error and `exit_code=1` in `exp28-analyze.txt` without altering any raw
capture or script). Inspection of `captures/candidate-page.bin`
(`exp28-raw-decode.txt`) proves why: `exp-28` reached `panic()` for the first
time since `exp-17`, and XNU wrote its native `KNUF` paniclog (`0x0000..0x3fff`)
directly over `gPanicBase + 0x100..0x108` (`Y35ACIN2` was overwritten by
`"000  x2:"`), while leaving:

- `0x0F000..0x0F008`: `Y35ATL06` intact
- `0x10000..0x10008`: `Y35AXNU2` intact
- `0x10008..0x10010`: `4a36da46c57d8060` (matching `exp-28` `kernel.macho`
  SHA-256 prefix) intact
- All reserved slots (`0x83, 0x84, 0x85, 0x87, 0xBA..0xBF`): strictly `0`.

## 3. Telemetry comparison (`exp-27` vs `exp-28`)

| slot | signal | `exp-27` (`ac070b22`) | `exp-28` (`4a36da46`) | observation |
| --- | --- | --- | --- | --- |
| `0xA0` | build mark | `0x27000002` | `0x27000002` | `enableGic` reached |
| `0xA1` | `armcpu_timer_intid` | `20` | `19` | switched to NS physical timer `CNTP` |
| `0xA2` | `gGicV2` | `1` | `1` | GICv2 path active |
| `0xA7` | `GICD_ISENABLER0` | `0x100001` | `0x80001` | PPI 19 enabled, PPI 20 masked |
| `0xAD` | `GICD_ICFGR1` | `0xfffffdff` | `0xffffff7f` | PPI 19 bit 7 cleared (`0b01` level); PPI 20 `0b11` |
| `0xB4` | `wait CNTP_CVAL_EL0` | `213570221158` | `62454632109` (`0xe8a960ead`) | deadline programmed ahead |
| `0xB5` | `wait CNTPCT_EL0` | `213570498799` | `62454485352` (`0xe8a93d168`) | `CVAL - CNTPCT = +146757` ticks (non-wrapped) |
| `0x8D` | `CNTP_TVAL_EL0` | `0xfffbc381` (`-277631`) | `0x23d4f` (`+146767`) | positive countdown at `assert_wait` return |
| `0xB6` | `wait GICD_ISPENDR0` | `0x80000` (PPI 19 pend) | `0x20000000` (`ppi19_pending=0`) | not prematurely asserted |
| `0xAB` | `ArmCpu::dispatch` | `0` | `43` | 43 IRQ dispatches executed |
| `0x90` | `ArmCpu::interrupt` | `0` | `43` | 43 `ArmCpu::interrupt()` entries |
| `0x92` | timer INTID hits | `0` | `43` | 43 matches on `armcpu_timer_intid == 19` |
| `0x86` | `rtclock_intr` count | `0` | `43` | `rtclock_intr()` executed 43 times |
| `0x8E` | latest `rtclock` ts | `0` | `62454546454` (`0xe8a94c016`) | ticks continued advancing post-wait |

## 4. Paniclog and symbolized crash frame (`H5 LATER_PANIC`)

While `bsd_init` waited in `IOService::waitForMatchingService` (`0x89` deadline
`0xe8bb8c8ad`, approximately 1.0 s ahead of `0xe8a93d168`), enabled timer ticks
and scheduler progression (`kernel_task`: `2504 pages, 30 threads`, `tid: 131`,
`mach_absolute_time: 0xe8a94ef0e`, `73,126` ticks after `0xB5` (`wait CNTPCT_EL0`) / `73,288` ticks (~3.8 ms) after `0x88` (`wait entry`))
allowed `_IOConfigThread::main` to probe and start `NativeSdcc`:

- Panic message (`0x0074`): `panic(cpu 0 caller 0xfffffff007254130): Kernel data abort. (saved state: 0xfffffff0390fb680)`
- Fault registers: `pc=0xfffffff00761169c`, `lr=0xfffffff0076bf518`,
  `cpsr=0x60000204`, `esr=0x96000005` (`EC=0x25` Data Abort same EL, level 1
  translation fault), `far=0x0000000000000030`, `x8=0x0`,
  `x21=0xfffffff0077b0a50` (`_g_crypto_funcs`).
- Symbolized backtrace via `xcrun nm -n` and `xcrun objdump` against
  `kernel/mach.development.t7001.unstripped`:
  - `0xfffffff00761169c`: `_SHA256_Init + 0x24` (`ldr x8, [x21]; ldr x20, [x8, #48]` dereferencing NULL `_g_crypto_funcs + 0x30`)
  - `0xfffffff0076bf518`: `__ZN10NativeSdcc5startEP9IOService + 0x210` (`drivers/QcomSdcc/NativeSdcc.cpp:197`, immediately after `readSectors(0, 512)` returned `0`)
  - `0xfffffff007626880`: `__ZN9IOService14startCandidateEPS_ + 0x88`
  - `0xfffffff0076263c8`: `__ZN9IOService15probeCandidatesEP12OSOrderedSet + 0x95c`
  - `0xfffffff007620ecc`: `__ZN9IOService14doServiceMatchEj + 0x2bc`
  - `0xfffffff0076271f0`: `__ZN15_IOConfigThread4mainEPvi + 0x1ac`
  - `0xfffffff007258674`: `_Call_continuation + 0x34`

## 5. Independent adjudication (`47d9f505`, `PASS-WITH-CAVEATS`)

Independent read-only subagent `47d9f505-be0d-4732-9879-0168061deff6` audited
provenance, disassembly, transcripts, raw `captures/*.bin`, `exp28-raw-decode.txt`,
and state governance (`UNVERIFIED-NETWORK` for offline `gh` queries, subsequently
verified live from the main session):

- Primary conclusion (`H5` / `LATER_PANIC`, `PASS-WITH-CAVEATS`): `exp-28` closed
  the multi-run GICv2 timer hang (`0xA1=19`, `0x86=43`, `0x92=43`), verified
  `NativeSdcc` initialized and read sector 0 of sdhc1/eMMC, and exposed a
  direct NULL `_g_crypto_funcs` dereference inside `_SHA256_Init` (matching the
  absence of `corecrypto` provider earlier resolved for `tcp_tfo_init` in order
  22 / `native-y35a-tfo-crypto-guard-v1.patch` across `exp-16`/`exp-17`).
- Recorded caveats: (1) frozen `exp28_analyze.py` failed on `0x100` `Y35ACIN2`
  clobbered by XNU's valid `KNUF` paniclog; (2) initial stdout-only redirection
  left `exp28-analyze.txt` empty until re-run with `2>&1`; (3) `PROBE-GATE`
  lacked a standalone analyzer negative-control transcript. All wording
  discrepancies flagged by `47d9f505` have been corrected above and `SHA256SUMS`
  refreshed.
