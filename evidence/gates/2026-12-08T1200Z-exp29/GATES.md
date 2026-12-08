# exp-29 gate measurements (2026-12-08T12:10Z)

## CI validation and build closure

- Head commit: `27132c2752fd2b88848d8f9a62ac95e510da03e3`
- Push workflows on `27132c2`:
  - `UniXNU validation` (`47989138661`): `success`
  - `Y35A CI RAM-boot package` (`47989138451`): `success` (`apply --check` on orders `0..34`)
  - `R208 TF validation` (`47989138570`): `success`
- Native build (`unixnu-native-build.yml`, run `47989341267`): `success`
  - `unixnu-kernel-47989341267`: artifact id `16137445168`, digest `sha256:9cd55ada5b2df690e163d46f14bc7904ddc1a70638a3faf31fa5b6a453790ee7`, size `4616529`
  - `kernel/mach.development.t7001.unstripped`: size `12903728`, SHA-256 `b255bce64ed01fefba76933afc9e26fb5d706ccc8086219ae4ab83b87f538b40`
  - `kernel-artifact.json`: SHA-256 `97f2bb408522aad516b9391607f97c44c1255ccae37097fb9b6aa4495f5a3a0c`, `kernel_static_verification.ok=true`
  - `build-provenance.json`: SHA-256 `ed21ea08268dd4ac7a271559d8c97af7173c72895940a954ef571f47f74494a8`, `staging.applied_patches[34]` = `4ee48876d3e24e968edcd318bb725585530e90f9ba3c2218b23cffc6f052a1d9`
- Package build (`y35a-ci-package.yml`, run `48054339527`): `success`
  - `y35a-ramboot-48054339527`: artifact id `16165323626`, digest `sha256:228b9c63f9df7b5948da890c48b5925ad71d80342e062a487dd4a7bff035b811`, size `79546087`

## Linked gate (`linked-gate.txt`, disassembly, symbols, negative controls)

- Exported / resolved symbols via `xcrun nm -g`:
  - `fffffff007611678 S _SHA256_Init`
  - `fffffff00761174c S _SHA256_Update`
  - `fffffff0076117c8 S _SHA256_Final`
  - `fffffff007611978 S _SHA1Init`
  - `fffffff007611aac S _SHA1Update`
  - `fffffff007611c28 S _SHA1Final`
  - `fffffff0072260d4 S _ccsha256_di`
  - `fffffff0070ce4f8 S _ccsha1_eay_di`
  - `fffffff0072249dc S _ccdigest_init`
  - `fffffff007224a20 S _ccdigest_update`
  - `fffffff007224e88 S _ccdigest_final_64be`
  - `fffffff0077b0a50 S _g_crypto_funcs`
  - `fffffff00774d8fc D _armcpu_timer_intid`
- Mach-O segments via `xcrun otool -l`: `__TEXT` `0xfffffff007004000` (`filesize 802816`), `__DATA_CONST` `0xfffffff0070c8000` (`filesize 180224`), `__TEXT_EXEC` `0xfffffff0070f4000` (`filesize 6356992`), `LC_UNIXTHREAD` entry PC `0xfffffff0072560a0`.
- Disassembly verification (`/private/tmp/exp29-27132c2-kernel.disasm`):
  - `_SHA256_Init`: checks `g_crypto_funcs`; on NULL calls `bl _ccsha256_di`, atomically increments `gPanicBase + 0xf5d0` (slot `0xBA`, `#62928`) + `dsb sy`, and branches to `_ccdigest_init`. `_SHA256_Update` falls back to `_ccsha256_di` + `_ccdigest_update`; `_SHA256_Final` falls back to `_ccsha256_di` + `di->final`.
  - `_SHA1Init`, `_SHA1Update`, `_SHA1Final`: check `g_crypto_funcs`; on NULL load `_ccsha1_eay_di` (`0xfffffff0070ce4f8`), atomically increment `gPanicBase + 0xf5d8` (slot `0xBB`, `#62936`) + `dsb sy` in `_SHA1Init`, and call `_ccdigest_init` / `_ccdigest_update` / `di->final`.
  - Retains `exp-28` `ArmCpu::mapGic()` physical/virtual `csel` and `enableCPUTimeBase()` `msr CNTP_CTL_EL0` + `isb`; slots `0xA0..0xBB` appear once each; reserved slots `0xBC..0xBF` appear 0 times.
- Same-format `xcrun objdump` negative controls (`linked-gate.txt`):
  - `negative exp-28 (ac3bd64)`: rejected with the 11 expected order-34 defects (`SHA256_*`/`SHA1*` fallback + `0xBA`/`0xBB`).
  - `negative exp-27 (c77051a)`: rejected with 13 defects (the 11 order-34 defects + 2 order-33 defects).

## Package gate (`/Volumes/Mobile/UniXNU-build/artifacts/48054339527/`)

- `shasum -a 256 -c SHA256SUMS`: `29/29 OK`.
- `boot3.img`: `56137728` bytes, SHA-256 `3f4db4c766af7bd14f1e5e6b2078b99849778eb5e537004b00e7f51a350df5e1`.
- `kernel.macho`: `12903728` bytes, SHA-256 `b255bce64ed01fefba76933afc9e26fb5d706ccc8086219ae4ab83b87f538b40`.
- Embedded kernel prefix at `Y35AXNU1@0xa68+8`: `b255bce64ed01fef` (matches `kernel.macho` SHA-256 prefix).
- `package-manifest.json`: SHA-256 `d3b7e3cbadac8d600df0ea59efc33246af5fc0b53aaf3d19564a5f80a59ab5a4`, `boot_arguments` = `-v serial=3 cpus=1 debug=0x8 rd=md0`, `device_tree.source_type` = `derived-qcdt` (`y35a.qcdt.json`: `source_type="derived"`, `qcdt_sha256` = `25c4a5fb32ae7b6f7d449c593baf15e358adec3258b0e6a102cd50d6c2c942fc`).
- `package-provenance.json`: SHA-256 `447815afa04a79c2df3acb6e2a85067f98954c5e56f35e31d668d825596843cd`.

## Probe gate (`probe-gate.txt`, `exp29_analyze.py`)

- Positive controls passed: `clean-Y35ACIN2`, `real-KNUF-baseline` (actual `exp-28` `candidate-page.bin` accepted as baseline), and `clean-base-knuf-cand` (valid `KNUF` panic page with `Y35ATL06`, `Y35AXNU2`, and prefix `b255bce64ed01fef`).
- Negative controls rejected (`rc=1`): `negative-wrong-prefix-exp28`, `negative-missing-0x100-without-KNUF`, `negative-corrupted-0x10000`, and `negative-bad-size`.
