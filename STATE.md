# UniXNU Y35A state

Updated: 2026-12-01T09:00:44Z
Goal: iOS 12.4.1 on vivo Y35A to launchd, interactive SpringBoard and driver matrix. D1/D2/D3: NOT_MET.
Branch: `codex/unixnu-ci-package-v2`; remote SHA `f53d41cbf93955ad970ae666a9de28fc8d0c2663`; status/document edits remain local.
Repository: PUBLIC by user instruction; keep it PUBLIC.
Device: not queried or operated; `device_run_allowed=false`; persistent writes: none.
Execution: all UniXNU build, test, gate, package and hash validation runs in GitHub Actions only.
Mobile asset: exact known stock-boot path is reusable read-only; no recursive scans or writes.

## Current evidence

- Stock boot `/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img`: 67,108,864 bytes; SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`. Git copy matches. Run `46323458287` extracted stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`.
- Native execute `46603701828` succeeded on this exact SHA with fallback-v3 + unified TF/eMMC storage bundle. Kernel artifact `15464364826`, digest `sha256:843daac4470cc29e54f938c44521e933d4e3e28d38d888398e30a98f3a532127`, 4,595,095 bytes; native build/static verifier/artifact contract passed.
- Package run `46605676518` succeeded. RAM diagnostic artifact `15465259018` / `sha256:23dc2822593c42b028e12c65b622e7ec075edd4d4f628c2a39c10e0b2a2a1181`; root-tree `15466365848` / `sha256:e44314ed91b8bfbd6cbcd485dd5e05d95650e9519b187efafdbbf510f4a03056`; System source `15464834813` / `sha256:8e2e653736f0de1da974c9e7136db7389ae777fe77175910c28dabcefc9cac29`; root-tree tar `15466350982` / `sha256:dacefc33ea38a12101a021bd4825c493ebb0b251228abb45c2ee5ba5866c7c58`. RAM package remains launchd diagnostic scope.
- Combined System/Data run `46598251615` succeeded; artifact `15466051619` / `sha256:4707321949cb8fce716a8f4bb887c76dfa552648ecdbb4e5ab75fda8ba442633`, 9,663,686,513 bytes; internal image SHA `d490f8a1deba7c0f8c27dc96271e16c51fc198baf40ce51a3969fc6e1e97ffef`. GPT/APFS one-store relation passed. System/Data UUIDs `AB4E7307-5742-4342-AFB7-32DCB0DCFBBB` / `93CE0862-F590-4D0D-B1DE-7C0F6EEE58D4`. This is j96ap-derived offline control, not Y35A-boot-qualified.
- TF intermediate `46606585569` succeeded; artifact `15467395445` / `sha256:9f57165770bcd61ac9905c4e929014f9c841c600d39c2430793eeec43235f319`, 34,318,314 bytes; internal image SHA `d1934f611e37f70d0e2e34d9a312e15cc0419bd879370b80ca4a0cfeec32c0f1`, APFS UUID `098D96B1-EBBE-4FDC-8EC5-FB00A49B6529`. Stock QCDT provenance matched exact stock boot. `bootable=false`; card binding pending.
- Prelink run `46607275403` succeeded on exact native artifact; candidate SHA `8a6a6c52cb49f838a38a9032db67d3150f738ad895474dd842ab8870376fbcf2`, 34,283,520 bytes; artifact `15467186203` / `sha256:17e24bf6302ef615ff6fa7dc5be844f0564642b51d4d7f99ec30346299ac5056`. Layout gate passed with slide `-0x1c9c000`; candidate remains `loadable=false`, `runtime_qualified=false`, root selection unverified.
- Final same-SHA external-root diagnostic consumer `46609058852` completed success; package job ran and uploaded 21 files. Artifact `15467358503`, `y35a-tf-root-diagnostic-46609058852`, API digest `sha256:1dc26bec8ea1f24a507e7b5c4984d6b93c341ab4a4c6a0594a9f13bb7243ba2b`, size 33,063,502 bytes, unexpired to `2026-12-31T08:47:36Z`. It binds native `46603701828`/kernel SHA `85245ffa1070e24b4954bee0e739aa6e7e6a8c1fb5dab182907a6d5eff12c9d8`, TF artifact `15467395445`/image SHA `d1934f611e37f70d0e2e34d9a312e15cc0419bd879370b80ca4a0cfeec32c0f1`/UUID `098D96B1-EBBE-4FDC-8EC5-FB00A49B6529`, prelink `46607275403`/candidate SHA `8a6a6c52cb49f838a38a9032db67d3150f738ad895474dd842ab8870376fbcf2`; boot3 and SHA256SUMS passed. Qualification is still `bootable=false`, `device_run_allowed=false`, and eMMC fallback unavailable because no authentic eMMC APFS root UUID is bound.

## Next

1. Correct the APFS pre-root provider contract so load/registration/root-capability failure cannot continue into root selection silently; add a linked-kernel gate for the failure path and validate on Actions.
2. Bind a real eMMC APFS root UUID from existing trusted image/readback evidence or an authorized CI-generated target image; do not fabricate one. Rebuild native/package on one exact SHA after source changes.
3. Close `/private/var` mount, physical TF-card binding, and only then device G0/plan and D1/D2/D3 evidence. Current bundle remains diagnostic and nonbootable.

No local UniXNU validation/build or device/TF/USB/fastboot/adb/serial/persistent-write operation. PUBLIC and CI-only constraints remain. `device_run_allowed=false`; D1/D2/D3 NOT_MET.
