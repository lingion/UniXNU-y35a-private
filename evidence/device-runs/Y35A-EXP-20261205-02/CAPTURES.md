# Raw capture index — Y35A-EXP-20261205-02

`/evidence/**/*.bin` is gitignored by repo policy (`.gitignore:66`), so the raw
files stay on the operator machine and only their hashes are tracked.

| file | bytes | sha256 | what it is |
| --- | --- | --- | --- |
| `exp02-baseline-raw.bin` | 69632 | `33e453b7c8ab56ad729fe54b0a4131bfb3953af8680ab827168fbec69ef316ab` | pre-boot `oem y35a panic` + `get_staged`; the exp-01 probe-era page, no XNU magic |
| `exp02-candidate-raw.bin` | 69632 | `15824538fa7515c1b74aec45ee569a993f997fe6754e1dab5c0896a6bd560317` | post-boot capture; carries `Y35AXNU2` and the R260 witnesses |
| `exp02-boot-transcript.txt` | 175 | `b0f701e1949a64f14361a1eba1d92d4f74a6a2385ca4bc94e74cbd4805e54ec7` | image path, size, sha256 and the `boot` OKAY timestamp |

Report page is the last 4096 bytes of each 69632-byte capture (body offset
`0x10000`, physical `0x859f0000`).

## Post-run read-only captures (2026-12-05, after the watchdog reset)

| file | bytes | sha256 | what it is |
| --- | --- | --- | --- |
| `post-run-readonly-20261205/lk-console-log.bin` | 1323 | `1f18c38a2f58f771d1f7c1ff915552613c3eaeb498c4cdfe089b56cc5ed699b4` | `oem log`; records `lk2nd bootreason=65 warmreset=0` |
| `post-run-readonly-20261205/ramoops-raw.bin` | 524288 | `26123529c465c6e94a31db89c41dc0db40d25800df632cccbe6999054dea6f60` | `oem ramoops raw`; contains no `KNUF`, `panic`, `XNU` or `Y35A` string |

These two prove the reset path left no XNU panic record, and they exist to keep
the negative evidence reviewable. Neither is device-run evidence of XNU
execution.
