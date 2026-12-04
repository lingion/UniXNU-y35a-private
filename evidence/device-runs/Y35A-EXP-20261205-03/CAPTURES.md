# Raw capture index — Y35A-EXP-20261205-03

`/evidence/**/*.bin` is gitignored by repo policy (`.gitignore:66`), so the raw
files stay on the operator machine and only their hashes are tracked. The raw
copies also remain at `/tmp/y35a-exp03/run/` on the operator machine.

All captures are `oem y35a panic` + `upload`, i.e. lk2nd stages 0x11000 bytes
from physical `0x859e0000` to `0x859f1000`. File offset therefore equals
`physical - 0x859e0000`, and the 4096-byte report page that the entry shim
writes starts at body offset `0x10000` (physical `0x859f0000`).

| file | bytes | sha256 | what it is |
| --- | ---: | --- | --- |
| `exp03-baseline-raw.bin` | 69632 | `15824538fa7515c1b74aec45ee569a993f997fe6754e1dab5c0896a6bd560317` | pre-boot capture; byte-identical to exp-02's post-boot page, `u64@0x10280 == 0` |
| `exp03-candidate-raw.bin` | 69632 | `81a8f673f62f806f5a835a525ef6ee2814850c1be661ed620bdeb5f1946efe8b` | post-boot capture; carries `Y35AXNU2`, the exp-03 kernel fingerprint and stage word `0x104` |
| `exp03-boot-transcript.txt` | 224 | `a76de05b57c3772ac891dbb80bcefa73787c6a2bf76a33ff70a5dbd87475c6ad` | image path, size, sha256, `download`/`boot` OKAY and timings |
| `g0-transcript.txt` | 1025 | `2f64a5c603bc68bfae3904efbf999b4b7c5dfed489988a05f175cf138cc6b89a` | every G0 command and raw reply, including `oem y35a layout` |
| `baseline.txt` | 336 | `4c7a36c01fd74f7c890753e079e30bcb87f175643bef42011977a83217225e60` | baseline read-back words and timestamp |
| `candidate.txt` | 775 | `6f7061eecc7c5a2026c9ef5a937580db8bb14168ffbecae1e5d7fa5723318eca` | candidate read-back words, post-run identity, `oem log` result |
| `reenum.txt` | 64 | `a15bbd35085b209090102ae866e2c3c60f723a5ead27eb295dea1e68412849a2` | re-enumeration delay and timestamp |
| `device.lock-record.txt` | 72 | `3d5f36d015c4ebb497fa9114401da54656a424348c419cdbd2560b321a4763f9` | the lock created for this run: pid and start time |
| `post-run-oem-log.bin` | 0 | `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855` | `oem log` returned zero bytes (exp-02 returned 1323 B); anomaly, no evidence drawn |
| `verify_exp03_stage_path.py` | 5776 | `eb675409ed1be83fc1b5cc2ee2af034f1449d88378a8139e186f94cd5fdc34de` | reproduces the stage-ladder control-flow analysis; exits non-zero if any assertion fails |

## Decisive offsets in `exp03-candidate-raw.bin`

| body offset | physical | value | reading |
| --- | --- | --- | --- |
| `0x10000` | `0x859f0000` | `0x32554e5841353359` (`Y35AXNU2`) | shim finished all copies and branched |
| `0x10008` | `0x859f0008` | `0xfda6ccb7f135fec4` | little-endian u64 of the first eight SHA-256 bytes of `c4fe35f1b7cca6fd...` |
| `0x10010` | `0x859f0010` | `0x4` | `CurrentEL` = EL1 |
| `0x10018` | `0x859f0018` | `0xa02520a0` | kernel entry |
| `0x10080` | `0x859f0080` | `0x3059504330363252` (`R260CPY0`) | copy witness |
| `0x10090` | `0x859f0090` | `0xd503201f140007ee` | first instruction word read from the copied kernel |
| **`0x10280`** | **`0x859f0280`** | **`0x0000000000000104`** | **last XNU stage executed before the MMU enable** |

Baseline at `0x10280` is `0`; baseline at `0x10008` is
`0x03c8a6a672fcfc81`, i.e. the exp-02 kernel fingerprint.

## What these captures cannot show

lk2nd reads only `0x859e0000..0x9fffffff`, and every probe at `0xa0000000` or
above aborts the USB transfer. Anything XNU writes after the MMU enable is
therefore invisible here. No fault register was captured; `ESR_EL1`,
`FAR_EL1`, `ELR_EL1` and `SPSR_EL1` are lost after the watchdog reset.
