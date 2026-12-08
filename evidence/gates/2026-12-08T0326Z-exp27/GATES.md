# exp-27 gate measurements (2026-12-08T03:26Z)

## CI validation and build closure

- Head commit: `c77051a3453f05b0cb532c2c0e90ba672f98911b`
- Push workflows on `c77051a`:
  - `UniXNU validation` (`47975664562`): `success` (`Check tracked text`, `audit_native_source_pins`)
  - `Y35A CI RAM-boot package` (`47975664500`): `success` (`apply --check`, package unit tests)
  - `R208 TF validation` (`47975664468`): `success`
- Native build (`unixnu-native-build.yml`, run `47975703174`): `success`
  - `unixnu-kernel-47975703174`: artifact id `16130097738`, digest `sha256:4c7cf5a05fe5ee4c4f16f8d5e5c0eba18c082dc41ecf7f2d8e7c5ac641efd121`, size `4615757`
  - `kernel/mach.development.t7001.unstripped`: size `12903728`, SHA-256 `ac070b22c2df2616883103fcbe52c5dcaa7ea89cc7174148ab8536d968a08b9e`
  - `kernel-artifact.json`: SHA-256 `8090e4669a2f77204c1e0d297abc907296cb62bcd94c8e3a04e8c9b327ca2f30`, `kernel_static_verification.ok=true`
  - `build-provenance.json`: SHA-256 `21520b0909a063c111fbc658c613243e82917a5a5d6f518bcf320c12edf33aac`, `staging.applied_patches[32]` = `01d94f6e4fb05bd710bb127de17510bd4e2e1f56ba0b7e95494671f716f33e7a`
- Package build (`y35a-ci-package.yml`, run `47977353978`): `success`
  - `y35a-ramboot-47977353978`: artifact id `16131306312`, digest `sha256:5ea43fbc0c640a3f0f8e7dce5e8c1881b83d147f32c5cf400ba85b0a0f09c1d5`, size `79545386`

## Linked gate (disassembly, symbols, segments, and negative controls)

- Exported / resolved symbols via `llvm-nm -g`:
  - `fffffff007657318 S _armcpu_y35a_read_gicd`
  - `fffffff007657370 S _armcpu_y35a_read_gicc`
  - `fffffff007658a20 S __ZN6ArmCpu10prepareGicEv`
  - `fffffff007658d60 S __ZN6ArmCpu9enableGicEv`
  - `fffffff007659574 S __ZN6ArmCpu8dispatchEPvS0_S0_i`
  - `fffffff007138754 S _lck_mtx_sleep_deadline`
- Mach-O `LC_SEGMENT_64` via `otool -l`: `__TEXT_EXEC` spans `0xfffffff0070f4000` (`filesize 6356992`), `__DATA` spans `0xfffffff00770c000` (`vmsize 0x000d8000`), `LC_UNIXTHREAD` entry PC `0xfffffff0072560a0`.
- Disassembly scan of `__text` (`/private/tmp/exp27-c77051a-kernel.disasm`):
  - Slots `0xA0..0xB9` (`#62720..#62920`) appear exactly `1` time each in their expected owner functions (`enableGic`, `prepareGic`, `ArmCpu::dispatch`, `_lck_mtx_sleep_deadline`).
  - Reserved slots `0xBA..0xBF` (`#62928..#62968`) appear `0` times across `__text`.
  - `_lck_mtx_sleep_deadline` explicitly emits `mrs x10, DAIF` (`0xB3`), `mrs x9, CNTP_CVAL_EL0` (`0xB4`), `isb` + `mrs x8, CNTPCT_EL0` (`0xB5`), and `bl _armcpu_y35a_read_gicd` / `bl _armcpu_y35a_read_gicc` (`0xB6..0xB9`) in monotonic order.
- Negative controls executed and verified:
  - Superseded build `2fb7f26` (`/private/tmp/exp27-kernel.disasm`) rejected: `['_lck_mtx_sleep_deadline missing mrs CNTPCT_EL0']`.
  - Out-of-order slot check `(0xB4, 0xB3, ...)` rejected: `['_lck_mtx_sleep_deadline slot store order mismatch']`.

## Package gate (`/Volumes/Mobile/UniXNU-build/artifacts/47977353978/`)

- `shasum -a 256 -c SHA256SUMS`: `29/29 OK`.
- `boot3.img`: `56137728` bytes, SHA-256 `259d915e3e6e777a2799d8fb0ea5e0ca6a067449de6a85d127c4484e6da3cd1d`.
- `kernel.macho`: `12903728` bytes, SHA-256 `ac070b22c2df2616883103fcbe52c5dcaa7ea89cc7174148ab8536d968a08b9e`.
- Embedded kernel prefix at `Y35AXNU1@0xa68 + 8`: `ac070b22c2df2616` (matches `kernel.macho` SHA-256 prefix).
- `package-manifest.json`: SHA-256 `e6762e5209a52427424bd24558c7666e20d430d4f854ab862f774fb2f836167d`, `boot_arguments` = `-v serial=3 cpus=1 debug=0x8 rd=md0`, `device_tree.source_type` = `derived-qcdt` (`y35a.qcdt.json`: `source_type="derived"`, `qcdt_sha256="25c4a5fb32ae7b6f7d449c593baf15e358adec3258b0e6a102cd50d6c2c942fc"`).
- `package-provenance.json`: SHA-256 `ebaba0a19d8c0680175c53e02401892ec4912923baaf2192d09f3ae092c9bd76`.
