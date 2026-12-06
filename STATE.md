# UniXNU Y35A state

Updated: 2026-12-06T11:00:00Z. `device_run_allowed=false`; D1/D2/D3 `NOT_MET`.
Eleven RAM-only device runs, zero persistent writes, no `.device.lock`.

## Toolchain and disk

Only Xcode is `/Applications/Xcode.app`: 13 GB, device `16777220` (same as `/`,
so it is on the internal volume), 14.3.1, IPv6 `xcode-select` local, no
`DEVELOPER_DIR`. No `Xcode*.app` exists under `/Volumes/Mobile` (depth 4).
Every build runs in GitHub Actions, not locally; artifacts move to
`/Volumes/Mobile/UniXNU-build/` immediately.

`df` reads 276 GiB available on `/System/Volumes/Data`. The 107.4 GB is not
files: `diskutil list disk0` shows unallocated free space between `disk0s1 EFI`
and `disk0s2 APFS`. It is a GPT hole left by three failed `diskutil
addPartition` calls in `~/.zsh_history:773-775`. Reclaiming it requires
rewriting the GPT, which is destructive and not attempted.

## Where the boot stands

`Y35A-EXP-20261206-11` ran `boot3.img` (SHA `f48c94cc`, kernel `ae8a1242`)
once on `efff9d92`. Six of six criteria passed: the PRNG fallback was taken
(`0xF118`=`0x23`, `0xF120`=`0x24`), `ArmDTPlatform::configure()` ran
(`0xF0B8`=`0x17`), all four required nodes were present (`0xF0C8`=`0x19`),
the NVRAM proxy was found (`0xF0D8`=`0x1B`), base `configure()` returned true
(`0xF0E8`=`0x1D`), nubs were created (`0xF100`=`0x20`), and
`registerService()` returned (`0xF108`=`0x21`, `0xF110`=`0x22`).
`0x10008` reads `ae8a124248924ec8`. `0x74` onwards has no
`Unable to find driver for this platform`.

The page has no `KNUF` EPH. No panic happened; the guest went quiet and the
APCS watchdog reset the phone to fastboot after about 35 s. Last landmark is
`PE_init_iokit` plus the platform service; nothing after `0x16` is instrumented,
so the hang position is not yet measured.

## HACK in force

`read_random()` falls back to `read_frandom()` whenever `prng_fns` or
`prng.lock.mutex` is NULL. It is a NIST HMAC-DRBG, so not weak, but it bypasses
the CCKPRNG provider for every strong consumer. Replacement is exp-12:
`register_and_init_prng` with the historical single-CPU adapter at the head of
`kernel_bootstrap_thread`, fallback narrowed to a `prng_ready` flag.

## Next and not claimed

exp-12 carries three things: the provider registration (single functional
variable), observation-only slots after `0x16`, and watchdog handling so D1's
ten-minute window is physically possible. No launchd, SpringBoard, touch or
driver progress is claimed.
