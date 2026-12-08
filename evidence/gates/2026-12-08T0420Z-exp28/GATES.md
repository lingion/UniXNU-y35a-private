# exp-28 gate measurements (2026-12-08T04:20Z)

## CI validation and build closure

- Head commit: `ac3bd64d0d3d76ac253f72572832c3f0fa9785b4`
- Push workflows on `ac3bd64`:
  - `UniXNU validation` (`47981426025`): `success` (`Check tracked text`, `Audit current fallback-v3 source pin values`)
  - `Y35A CI RAM-boot package` (`47981426031`): `success` (`apply --check` on orders 0..33, package unit tests)
  - `R208 TF validation` (`47981426268`): `success`
- Native build (`unixnu-native-build.yml`, run `47981698450`): `success`
  - `unixnu-kernel-47981698450`: artifact id `16132762462`, digest `sha256:3f4f502b78d893a1677999d6475339293e5b6b14a420992e49c2a31f8f73725c`, size `4616019`
  - `kernel/mach.development.t7001.unstripped`: size `12903728`, SHA-256 `4a36da46c57d80601d16f6db4fba6d83e7386f2ec83a090979b633a73166a35e`
  - `kernel-artifact.json`: SHA-256 `cf02b51bd1c7a465eb7c6cf494efbc4a5c8c34c2f8f367088be58240c1ce6e02`, `kernel_static_verification.ok=true`
  - `build-provenance.json`: SHA-256 `3494da88459ee2e6f68c20cfb6f3604ffa446a4a9327cf24ff032c98394d5fb8`, `staging.applied_patches[33]` = `823d39cbea6735a3901b78d48566e6c0a22b058325f9681da8be8c1e91f20a43`
- Package build (`y35a-ci-package.yml`, run `47982949362`): `success`
  - `y35a-ramboot-47982949362`: artifact id `16134240080`, digest `sha256:1b29fd935231c9a54c184e2c12276e5d939e6ed382590e24ad39950cc16858f0`, size `79545735`

## Linked gate (disassembly, symbols, segments, and negative controls)

- Exported / resolved symbols via `llvm-nm -g`:
  - `fffffff00774d8fc D _armcpu_timer_intid`
  - `fffffff00765786c S __ZN6ArmCpu6mapGicEv`
  - `fffffff007658aec S __ZN6ArmCpu10prepareGicEv`
  - `fffffff007658e30 S __ZN6ArmCpu9enableGicEv`
  - `fffffff0076597c8 S __ZN6ArmCpu9interruptEv`
  - `fffffff00765a208 S __ZN6ArmCpu17enableCPUTimeBaseEb`
  - `fffffff007138754 S _lck_mtx_sleep_deadline`
- Mach-O `LC_SEGMENT_64` via `otool -l`: `__TEXT_EXEC` spans `0xfffffff0070f4000` (`filesize 6356992`), `__DATA` spans `0xfffffff00770c000` (`vmsize 0x000d8000`), `LC_UNIXTHREAD` entry PC `0xfffffff0072560a0`.
- Disassembly verification (`/private/tmp/exp28-ac3bd64-kernel.disasm`):
  - `__ZN6ArmCpu6mapGicEv`: parses triple 1 (`ldp w9, w8, [x0, #12]`, `ldr w11, [x0, #20]`, `orr w26, w8, #0x10`) and triple 2 (`ldp w10, w9, [x0, #24]`, `orr w25, w9, #0x10`), then selects `csel w8, w26, w25, ne` on `gGicV2 != 0` and stores to `_armcpu_timer_intid`.
  - `__ZN6ArmCpu17enableCPUTimeBaseEb`: emits `msr CNTP_CTL_EL0, x8` (`0xfffffff00765a214`), standalone `isb` (`0xfffffff00765a218`), `ret`.
  - `__ZN6ArmCpu10prepareGicEv` and `__ZN6ArmCpu9enableGicEv`: retain GICv2 barriers (`dsb sy` + `isb`).
  - Slots `0xA0..0xB9` each appear once in expected owner functions; reserved slots `0xBA..0xBF` appear 0 times; `_lck_mtx_sleep_deadline` retains independent `mrs DAIF`, `mrs CNTP_CVAL_EL0`, `isb`, `mrs CNTPCT_EL0`.
- Negative controls executed and verified:
  - `exp-27` (`c77051a`) rejected: `['enableCPUTimeBase missing CNTP_CTL_EL0 or isb', 'prepareGic missing GicV2 barrier dsb sy + isb', 'enableGic missing GicV2 barrier dsb sy + isb']`.
  - `2fb7f26` rejected with same missing barriers/instructions plus missing `mrs CNTPCT_EL0`.

## Package gate (`/Volumes/Mobile/UniXNU-build/artifacts/47982949362/`)

- `shasum -a 256 -c SHA256SUMS`: `29/29 OK` (downloaded via verified ZIP digest `1b29fd935231c9a54c184e2c12276e5d939e6ed382590e24ad39950cc16858f0`).
- `boot3.img`: `56137728` bytes, SHA-256 `ffecba60122c337e937ffd2c1648dab644bfe5708b7d312462b9e2808977758f`.
- `kernel.macho`: `12903728` bytes, SHA-256 `4a36da46c57d80601d16f6db4fba6d83e7386f2ec83a090979b633a73166a35e`.
- Embedded kernel prefix at `Y35AXNU1@0xa68 + 8`: `4a36da46c57d8060` (matches `kernel.macho` SHA-256 prefix).
- `package-manifest.json`: SHA-256 `8fccdd166abfd4959b7a612f02e600a62dc717487e71ab4afdd2c2f8a76ad4fc`, `boot_arguments` = `-v serial=3 cpus=1 debug=0x8 rd=md0`, `device_tree.source_type` = `derived-qcdt` (`y35a.qcdt.json`: `source_type="derived"`).
- `package-provenance.json`: SHA-256 `6b77e16d74bbba72368e80769f4d3f639102d5bb93ac158f21a0c797e08fc901`.
