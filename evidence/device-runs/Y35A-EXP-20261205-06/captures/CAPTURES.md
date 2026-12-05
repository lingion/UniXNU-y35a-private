# Y35A-EXP-20261205-06 captures

Experiment `Y35A-EXP-20261205-06`, serial `efff9d92`, lk2nd-msm8916 0.5.
One RAM-only boot at 2026-12-05T16:12:26Z of `boot3.img`
(56,086,528 B, SHA-256
`8a8eb08ef0f27d76a23608e28778f55ad36102015ed91638986c1528769a7aae`).
No persistent write. `.device.lock` pid 71276, created 16:12:21Z, removed
after capture.

| file | bytes | sha256 |
| --- | --- | --- |
| `baseline-transcript.txt` | 937 | `547b78fbb2eee368031b0c712e01bd09a2fb5b5d27d944fc188ea75680518e48` |
| `boot-transcript.txt` | 1,041 | `a7d8ceaf4d9a27f952dc9964dd5de4fe075a2a2ee50f64e7d94a5c93a4b9666f` |
| `candidate-transcript.txt` | 1,252 | `f324741b88c41022f8f09f2f1f7971b40da28792dea1275fc1afc4fabf3488fc` |
| `exp06-baseline-raw.bin` | 69,632 | `f51231e516ad4da0c9f7c788daf66079a92f04854a1692f58111bf1f65dc7ca6` |
| `exp06-candidate-raw.bin` | 69,632 | `1bd801067d14568b0b2ef67bec67bed1cb44cb764d6e69dbcff9be22e46d5de6` |
| `g0-transcript.txt` | 1,608 | `85ad5b7ace7454dc614e7f3c50ca4473a8734b39e7032668e9852be7a3005fcf` |
| `post-run-identity.txt` | 63 | `7f61b4142afdb020e975ee42807509950fe373e7dc727b35d10dea5ea7cbdbd2` |
| `post-run-oem-log.bin` | 69,632 | `1bd801067d14568b0b2ef67bec67bed1cb44cb764d6e69dbcff9be22e46d5de6` |
| `pre-boot-oem-log.bin` | 69,632 | `f51231e516ad4da0c9f7c788daf66079a92f04854a1692f58111bf1f65dc7ca6` |
| `run-transcript.txt` | 1,401 | `d7bf7ccf21f3dea450a04a9bf06beef06c28d7b4c5722604b430367a06f2cae5` |

## Reading order

1. `g0-transcript.txt` — read-only preflight, ends `G0 RESULT: PASS`.
2. `baseline-transcript.txt` — pre-boot staged read; all 23 tail slots zero.
3. `boot-transcript.txt` — download length, `boot` timestamps.
4. `reenum.txt` — first post-reset answer, 116 s after `boot`.
5. `candidate-transcript.txt` — post-boot staged read with all 23 slots.
6. `run-transcript.txt` — the same capture plus identity and `oem log`.

## What the two raw pages are

`exp06-baseline-raw.bin` is the 69,632 B staged copy of
`0x859e0000..0x859f0fff` taken before the boot. It is byte-identical to
exp-05's candidate page (SHA `f51231e5...c7ca6`), because the panic region
survives a RAM boot; what matters is that slots `0xF000..0xF0B0` are all zero.

`exp06-candidate-raw.bin` is the same window after the boot
(SHA `1bd80106...5de6`). It differs from the baseline in 23 bytes across six
runs: the `Y35ACIN2` constant fix at `0x103`, the new `gPanicBase` KVA at
`0x10a`, the new return address at `0x110`, slot 0 and slot 1 at
`0xF000..0xF008`, slot 2 at `0xF010`, and the exp-06 kernel identity prefix at
`0x10008`.

`post-run-oem-log.bin` is byte-identical to `exp06-candidate-raw.bin`; on this
lk2nd `oem log` and `oem y35a panic` expose the same region, so it adds no
independent evidence.

## Slot map

Slot `v` lives at file offset `0xF000 + 8v` and stores `v`, so a stale record
from another image cannot be mistaken for a fresh one. Values read this run:

    v=0  0x36304c5441353359  "Y35ATL06"
    v=1  0x0000000000000001
    v=2  0x0000000000000002
    v=3..22  0x0000000000000000

Slot 2 is written immediately after `PE_init_printf(FALSE)` returns. Slot 3
would be written after `cpu_machine_idle_init(TRUE)` returns. The absence of
slot 3 and the presence of slot 2 is what confines the stop to
`cpu_machine_idle_init`, whose only non-Apple-hostile defect is the
`MONITOR_SET_ENTRY` `smc`.
