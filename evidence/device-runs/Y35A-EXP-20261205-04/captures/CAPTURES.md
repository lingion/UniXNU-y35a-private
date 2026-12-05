# Y35A-EXP-20261205-04 captures

Device serial `efff9d92`, lk2nd-msm8916 0.5, RAM-only, zero persistent writes.
One `boot` of `boot3.img` (56,086,528 B, SHA-256 `25bbe12a...`). Boot issued
2026-12-05T05:35:05Z; re-enumerated at +29.6 s after the watchdog reset.

| file | bytes | sha256 | note |
| --- | --- | --- | --- |
| `exp04-baseline-raw.bin` | 69632 | `81a8f673f62f806f5a835a525ef6ee2814850c1be661ed620bdeb5f1946efe8b` | pre-boot `oem y35a panic` + `get_staged` |
| `exp04-candidate-raw.bin` | 69632 | `ace5550dc85e993778a126fe71ab81d47feac3ae2db00c59191125a5ae0206cc` | post-run same read |
| `pre-boot-oem-log.bin` | 0 | `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855` | empty console buffer |
| `post-run-oem-log.bin` | 0 | `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855` | empty console buffer |
| `boot-transcript.txt` | 66 | `3d2aad6eae13e5391781028c23c8eff265842af5170563348bba19a559848277` | download/boot OKAY + timings |
| `reenum.txt` | 34 | `3e8ba1193e232311178d0e43fc95686bfea8aaf17f0e31782b1885e69350bec7` | 29.6 s to re-enumerate |
| `g0-transcript.txt` | 475 | `2ccfd8873adc2de3601041def4cf30f5afff2c5eed3039f08ab81e4d4ef9b116` | read-only identity |
| `post-run-identity.txt` | 134 | `bab88fa343555d3207840df75d571e4e4b585f984bbb1fee60a770c5d7caf824` | identity unchanged |
| `device.lock-record.txt` | 71 | `6ec0dbaa61469f0c3091ef4752fd242216844fcc40a52636e603e511245b7821` | lock for this run only |

Witness values (file offset = physical - `0x859e0000`):

| offset | physical | baseline | candidate |
| --- | --- | --- | --- |
| `0x10000` | `0x859f0000` | `Y35AXNU2` | `Y35AXNU2` |
| `0x10280` | `0x859f0280` | `0x0104` | `0x0104` |
| `0x10400` | `0x859f0400` | `0` | `0x0105` |
| `0x10408` | `0x859f0408` | `0` | `0x0106` |
| `0x10410` | `0x859f0410` | `0` | `0x0107` |
| `0x10418` | `0x859f0418` | `0` | `0x0108` |
| `0x10420` | `0x859f0420` | `0` | `0x0000000034d4593d` SCTLR |
| `0x10428` | `0x859f0428` | `0` | `0x00010000a35ec000` TTBR0 |
| `0x10430` | `0x859f0430` | `0` | `0x00000000a35ed000` TTBR1 |
| `0x10438` | `0x859f0438` | `0x2400000000` (lk2nd residue) | `0x00000022a51a251a` TCR |
| `0x10440` | `0x859f0440` | `0` | `0x0000000000300000` CPACR |
| `0x10500` | `0x859f0500` | `0` | `0` (no `Y35AFLT1`) |

`0x10438` and `0x10520` are the only non-zero baseline words above `0x10400`;
both are identical in exp-03's baseline and candidate, so they are lk2nd
structural content, not candidate residue.
