# RESULT Y35A-EXP-20261208-29 — 内置 SHA-256/SHA-1 回退验证与 vfs_mountroot() ENODEV (19) 定位

- experiment_id: `Y35A-EXP-20261208-29`
- status: `PASS-WITH-CAVEATS` (`device_run_allowed=false`, adjudicated by `ba9e1152`, `ROOT_OR_SETCONF_PROGRESS`)
- candidate commit: `27132c2752fd2b88848d8f9a62ac95e510da03e3` (`order 34`)
- bound run-plan commit: `6d25e3d77fad0a2f9c5f694fc972ae75767553ac`
- recorded: `2026-12-08T12:30Z` (`2026-12-08T20:30+08:00`)

## 1. Bound inputs and device run record

- native run `47989341267`: `unixnu-kernel-47989341267` (id `16137445168`,
  digest `sha256:9cd55ada5b2df690e163d46f14bc7904ddc1a70638a3faf31fa5b6a453790ee7`),
  `kernel/mach.development.t7001.unstripped` (`12,903,728` B, SHA-256
  `b255bce64ed01fefba76933afc9e26fb5d706ccc8086219ae4ab83b87f538b40`),
  `kernel-artifact.json` (`97f2bb408522aad516b9391607f97c44c1255ccae37097fb9b6aa4495f5a3a0c`,
  `kernel_static_verification.ok=true`), `build-provenance.json`
  (`ed21ea08268dd4ac7a271559d8c97af7173c72895940a954ef571f47f74494a8`,
  `applied_patches[34]` = `4ee48876d3e24e968edcd318bb725585530e90f9ba3c2218b23cffc6f052a1d9`).
- package run `48054339527`: `y35a-ramboot-48054339527` (id `16165323626`,
  digest `sha256:228b9c63f9df7b5948da890c48b5925ad71d80342e062a487dd4a7bff035b811`),
  `/Volumes/Mobile/UniXNU-build/artifacts/48054339527/` `SHA256SUMS` `29/29 OK`,
  `boot3.img` `56,137,728` B, SHA-256
  `3f4db4c766af7bd14f1e5e6b2078b99849778eb5e537004b00e7f51a350df5e1`,
  `KERNEL_PREFIX` `b255bce64ed01fef` at `Y35AXNU1@0xa68+8`.
- G0 & baseline (`exp29-run-transcript.txt`): verified `lk2nd-msm8916` `0.5`,
  `unlocked=yes`, `secure=no`, `serialno=efff9d92`,
  `max-download-size=0x10000000`, `baseline-page.bin` `69,632` B SHA-256
  `14f10bf089a22a041ea090cba63fe7b507543049656a2cc62362284c028e9fcf` (`exp-28`
  candidate page in `baseline_allowed`). Zero persistent writes.
- Single RAM boot & capture: `boot -> OKAY` at `2026-12-08T12:13:16Z` (run start
  `2026-12-08T12:13:13Z`), USB disconnect at `1.9s` -> fastboot re-enumeration at
  `35.6s` (`usb-watch.log`, `33.7s` disconnect-to-re-enumeration duration),
  `exp29_capture.py` attempt 1 fetched `69,632` B `captures/candidate-page.bin`
  (SHA-256 `ba90a52316fa3131a98f9ff30e332b032d299668e7d9105e2f9e2b3c3a87c38c`,
  `0x10008` prefix `b255bce64ed01fef`) and removed `.device.lock` at
  `2026-12-08T12:14:14Z`. `device_run_allowed` was reset to `false`.

## 2. Decoder verification and slot-label audit note

`python3 exp29_analyze.py captures/baseline-page.bin captures/candidate-page.bin > exp29-analyze.txt 2>&1`
exited with code `0` and verdict:

- `ROOT_OR_SETCONF_PROGRESS: sha256_fb=1 sha1_fb=0 setconf_ret=0x66 vfs_mount=0x0 vfs_err=0xef000013 rtclock=50014`
- `header=Y35ACIN2-clean`, `panic=False`, `0xF000=Y35ATL06`, `0x10000=Y35AXNU2`,
  `0x10008=b255bce64ed01fef`
- All reserved slots (`0x83, 0x84, 0x85, 0x87, 0xBC..0xBF`): strictly `0`.

Raw-slot nuance noted for audit clarity: direct inspection of `captures/candidate-page.bin`
at `0xF000 + 8 * slot` confirms `0x6F = 111 (0x6f)` (`Y35A_RMARK(0x6F)` inside
the `IOFindBSDRoot` `md0` branch immediately before `goto iofrootx;` in
`patches/xnu/native-y35a-root-mount-probe-v1.patch:103-104`) and `0x70 = 0`
(`+ Y35A_RMARK(0x70);` at `patches/xnu/native-y35a-root-mount-probe-v1.patch:111`,
inside hunk `@@ -835,6 +857,7 @@` for the non-`md0` UUID wait loop, which was
skipped). `exp29_analyze.py:35` omitted `0x6F` (and populated wait slots
`0x71..0x73`, `0x7B..0x7F` present on the raw page) from `MILESTONE_SLOTS` and
mislabeled `0x70` as `"IOFindBSDRoot return"`. That label gap does not alter any
reserved slot or validity check; `exp-30` will add `0x6F` accurately and rename
`0x70` to the UUID wait-loop branch.

## 3. Telemetry comparison (`exp-28` vs `exp-29`)

| slot | signal | `exp-28` (`4a36da46`) | `exp-29` (`b255bce6`) | observation |
| --- | --- | --- | --- | --- |
| `0x0000..0x0BE9` / `0x100` | panic/page magic | `KNUF` clobbered `0x100` | `Y35ACIN2-clean` | zero paniclog written before fastboot re-enumeration (`35.6s`) |
| `0xBA` | `SHA256_Init` fallback | not present (`0`) | `1` | built-in `ccsha256_di()` + `ccdigest_*` resolved `NativeSdcc` digest abort |
| `0xBB` | `SHA1Init` fallback | not present (`0`) | `0` | `SHA1Init` fallback path verified statically only; not invoked before `vfs_mountroot()` stop |
| `0xA1` / `0xA2` | `armcpu_timer_intid` / `gGicV2` | `19` / `1` | `19` / `1` | GICv2 NS physical timer PPI 19 active |
| `0xAB` / `0x90` / `0x92` | dispatch / irq / intid hits | `43` / `43` / `43` | `50015` / `50015` / `50014` | delivered across the `~1.001 s` post-wait window (`~50 kHz`); see timestamp bound below |
| `0x86` / `0x8E` | `rtclock_intr` count / last ts | `43` / `0xe8a94c016` | `50014` / `211907865694` (`0x3156b16c5e`) | at `19.2 MHz` (`0x89-0x88=19,199,990` for `1.0 s`), `0x8E` is `19,219,237` ticks (`1.0010 s` past `0x88`, `1.002 ms` past `0x89`); zero `rtclock_intr` writes after `1.001 s` |
| `0x82` / `0x77..0x7A` | `waitForMatchingService` exit | `0` (aborted mid-wait) | `0x82` / `0x77..0x7A` set | wait returned normally after deadline (`-190223` pre-loop ticks -> deadline reached) |
| `0x6C..0x6F` (raw `0x6F`) | `IOFindBSDRoot` | `0x6C=0x6C`, `0x6D..0x6F=0` | `0x6C`, `0x6D`, `0x6E`, `0x6F` | `md0` memory root device resolved via `mdevlookup` (`0x6F`; `0x70=0`) |
| `0x65` / `0x66` / `0x38` | `setconf()` entry & return | `0x65=0x65`, `0x66=0`, `0x38=0` | `0x65` / `0x66` / `0x38` | `setconf()` returned cleanly to `bsd_init()` |
| `0x67` / `0x39` / `0x68` | `vfs_mountroot()` result | `0` | `0` / `0` / `0xef000013` | `vfs_mountroot()` returned `errno = 19` (`ENODEV`) inside `bsd_init.c` `while (TRUE)` loop |
| `0x5B..0x5F` | `bsdinit_task` / `load_init_program` | `0` | `0` | post-`0x68` path did not advance `0x88` or `0x8E` after `1.001 s` before fastboot return at `35.6s` |

## 4. Root cause finding for `exp-30`

Direct verification on `48054339527` artifacts explains `vfs_mountroot() == ENODEV (19)`:

- `ramdisk-hfs.raw` (`42,991,616` B) carries an HFSX (case-sensitive HFS+) volume header (`b'HX\x00\x05\x80\x00\x01\x0010.0'` at offset `0x400`).
- `xcrun nm -n /Volumes/Mobile/UniXNU-build/artifacts/48054339527/kernel.macho` and direct `_vfstbllist` inspection show only `_nfs_vfsops`, `_devfs_vfsops`, and `_routefs_vfsops` in `_vfstbllist` (plus `_native_apfs_preroot_*` data symbols, all `vfc_mountroot=0`), with empty `__PRELINK_*` segments (`filesize=0`) and no HFS or APFS root filesystem `vfc_mountroot`.

## 5. Independent adjudication (`ba9e1152`, `PASS-WITH-CAVEATS`)

Independent read-only subagent `ba9e1152-745d-4bf4-b810-718bb2dc6713` audited
all local artifacts, Mach-O `_vfstbllist` / disassembly, transcripts, lock
state (`.device.lock` absent, `STATE.md <= 40` lines, `device_run_allowed=false`),
`baseline-page.bin`, and `candidate-page.bin` (`UNVERIFIED-NETWORK` inside the
offline sandbox; the main session separately confirmed live
`gh run view 47989341267` and `48054339527` `status=completed`,
`conclusion=success`, `headSha=27132c2752fd2b88848d8f9a62ac95e510da03e3`),
issuing **`PASS-WITH-CAVEATS`** (`ROOT_OR_SETCONF_PROGRESS`):

- Confirmed closure of order 34 (`SHA256_Init` fallback executed `0xBA=1`,
  eliminating the NULL `_g_crypto_funcs` abort, reaching `md0` `0x6E`/`0x6F`,
  returning from `setconf()` at `0x66`/`0x38`, and exposing `vfs_mountroot()`
  `ENODEV=19` at `0x68=0xef000013`) and advancement to `exp-30`.
- Recorded caveats (wording & baseline table corrections applied in Sections 2–4 above):
  1. `19.2 MHz` timestamp bound proves all `50,014` `rtclock_intr` ticks happened
     before `0x8E = 211907865694` (`1.0010 s` after `0x88`); zero timer ticks or
     additional `0x88`/`0x8E` updates were observed over the remaining ~32 s.
  2. `exp-28` (`captures/baseline-page.bin`) already had `0x65=0x65` and `0x6C=0x6C` set.
  3. `exp29_analyze.py:35` mislabeled `0x70` and omitted raw slots `0x6F`,
     `0x71..0x73`, and `0x7B..0x7F` (to be fixed in `exp-30`).
  4. `0xBB=0` leaves the `SHA1Init` fallback path statically verified only;
     `HACK(Y35A-PHASE-A)-corecrypto-digest-fallback-v1` remains active until
     Phase B `com.apple.kec.corecrypto` registration; `boot3.img` uses `derived`
     QCDT (`D1/D2/D3 = NOT_MET`).
