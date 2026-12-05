# Y35A-EXP-20261205-07 captures

Experiment `Y35A-EXP-20261205-07`, serial `efff9d92`, lk2nd-msm8916 0.5.
One RAM-only boot at 2026-12-05T17:21:53Z of `boot3.img`
(56,086,528 B, SHA-256
`b4d96b73ebed3374c851c66b8662990eb8a16492760e8bbeb14bd66b36ba51dc`).
No persistent write. `.device.lock` created 2026-12-05T17:21:16Z, removed
after capture.

| file | bytes | sha256 |
| --- | --- | --- |
| `boot-transcript.txt` | 396 | `3e14aed1c46b49342a1feb42c1cea37155fbed8b81dafd080d051f316cdfd9b3` |
| `exp07-baseline-raw.bin` | 69,632 | `1bd801067d14568b0b2ef67bec67bed1cb44cb764d6e69dbcff9be22e46d5de6` |
| `exp07-candidate-raw.bin` | 69,632 | `53ea2e126e3c83e05413ffd39848f0022c5b5a2a2036901586a65736e6097154` |
| `g0-transcript.txt` | 529 | `293cd4db20cb84b47493daca18f7160ee4f46228f2be98980ab2385ae1ef4692` |
| `post-run-oem-log.bin` | 69,632 | `53ea2e126e3c83e05413ffd39848f0022c5b5a2a2036901586a65736e6097154` |
| `reenum.txt` | 97 | `6acbbeacb8cd17bdc5c6f28ce13dda2112a6bb6dafd75b2d67b58cfab56952dd` |

## Reading order

1. `g0-transcript.txt` — read-only preflight, ends `G0 RESULT: PASS`.
2. `exp07-baseline-raw.bin` — pre-boot staged read of
   `0x859e0000..0x859f0fff`. It is byte-identical to the exp-06 candidate
   page: the panic region survives a RAM boot, so exp-06's records were still
   present. What matters is that the baseline identity is recorded byte for
   byte before the download.
3. `boot-transcript.txt` — download length, download and boot acknowledgements.
4. `reenum.txt` — first post-reset answer, 15.6 s after the reset was armed,
   about 37 s after `boot`.
5. `exp07-candidate-raw.bin` — the same window after the boot.
6. `post-run-oem-log.bin` — byte-identical to the candidate page; on this
   lk2nd `oem log` and `oem y35a panic` serve the same region, so it adds no
   independent evidence.

## What the two raw pages are

`exp07-baseline-raw.bin` (SHA `1bd80106...5de6`) carries exp-06's slot
records: slot 0 = `Y35ATL06`, slot 1 = `1`, slot 2 = `2`, slots 3..22 zero.

`exp07-candidate-raw.bin` (SHA `53ea2e12...7154`) differs from the baseline in
eleven bytes across three groups: the `gPanicBase` record at `0x108` moved, the
return address at `0x110` moved from `arm_init+0x20` to `arm_init` itself, and
the exp-07 kernel identity prefix landed at `0x10008`. Slots 3..22 are still
zero, which is the finding: the stop moved but did not clear.

## Slot map

Slot `v` lives at file offset `0xF000 + 8v` and stores `v`.

    v=0  0x36304c5441353359  "Y35ATL06"   (carried over from exp-06)
    v=1  0x0000000000000001               (carried over from exp-06)
    v=2  0x0000000000000002               (carried over from exp-06)
    v=3..22  0x0000000000000000

Slot 3 is written only after `cpu_machine_idle_init(TRUE)` returns. Its
absence, together with the candidate return address `0xfffffff00723ff10`
equal to `_arm_init`, is what places the stop inside
`_cpu_machine_idle_init` at the `#if WITH_CLASSIC_S2R` `_panic` branch.
