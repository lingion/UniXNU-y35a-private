# UniXNU 实时目标

更新时间：2026-12-01T09:00:44Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动并可交互。当前没有 Y35A launchd PID 1、SpringBoard 或触摸响应证据；D1、D2、D3 均未达成。

## 最终验收

- D1：同一组镜像连续三次进入 launchd PID 1，每次稳定十分钟且无 panic 或看门狗复位。
- D2：显示 SpringBoard 主屏幕，触摸和实体按键产生可观察响应。
- D3：P0、P1 驱动逐项取得功能性确认；P2 通过升级阶梯或形成有证据的暂不可行结论。

## 当前阶段：消费当前 SHA 的 native kernel，闭合 stock-QCDT TF/APFS 与 prelink boot-package 输入

- 仓库 `lingion/UniXNU-y35a-private` 按用户要求保持 PUBLIC。所有 UniXNU 构建、测试、静态门禁、打包和哈希闭包只在 GitHub Actions。本轮没有操作设备、TF 卡、USB、fastboot、adb、串口或持久分区；`device_run_allowed=false`。
- 当前 topic SHA `f53d41cbf93955ad970ae666a9de28fc8d0c2663` 的 native execute run `46603701828` completed/success。fallback-v3 manifest 与 unified `libQcomStorage.a` 绑定成功，构建及 kernel artifact contract 步骤均通过。Kernel artifact `15464364826` (`unixnu-kernel-46603701828`) API digest `sha256:843daac4470cc29e54f938c44521e933d4e3e28d38d888398e30a98f3a532127`，4,595,095 bytes；候选诊断 artifact `15466200157` 和 link diagnostics `15465940623` 亦成功上传。
- 同 SHA package run `46605676518` completed/success，实际 package job 成功消费上述 native run。Artifacts：RAM diagnostic package `15465259018` / `sha256:23dc2822593c42b028e12c65b622e7ec075edd4d4f628c2a39c10e0b2a2a1181` / 79,467,391 bytes；root-tree `15466365848` / `sha256:e44314ed91b8bfbd6cbcd485dd5e05d95650e9519b187efafdbbf510f4a03056` / 37,692,613 bytes；System source `15464834813` / `sha256:8e2e653736f0de1da974c9e7136db7389ae777fe77175910c28dabcefc9cac29` / 2,826,122,994 bytes；独立 `root-tree.tar` artifact `15466350982` / `sha256:dacefc33ea38a12101a021bd4825c493ebb0b251228abb45c2ee5ba5866c7c58` / 37,276,672 bytes。RAM package 仍为 launchd diagnostic scope。

- stock boot 已有确切路径、Git 跟踪副本和 Actions QCDT 提取证据，无需重做 intake：`/Volumes/Mobile/unixnu-research/evidence/y35a-20261102/stock-boot.img`，67,108,864 bytes，SHA-256 `92611f876a022fb5af1138f0591f5dafe2b359a226b2f0b28d292211f2fec012`；Actions run `46323458287` 已从该输入提取 stock QCDT，SHA-256 `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`。只读精确路径可复用，不做整卷扫描或写入。
- Combined run `46598251615` completed/success，artifact `15466051619` (`y35a-combined-system-data-apfs-46598251615`)，API digest `sha256:4707321949cb8fce716a8f4bb887c76dfa552648ecdbb4e5ab75fda8ba442633`，9,663,686,513 bytes。Actions report 的内部镜像 SHA-256 为 `d490f8a1deba7c0f8c27dc96271e16c51fc198baf40ce51a3969fc6e1e97ffef`，System/Data volume UUID 分别为 `AB4E7307-5742-4342-AFB7-32DCB0DCFBBB` 和 `93CE0862-F590-4D0D-B1DE-7C0F6EEE58D4`，同属 GPT APFS physical store `disk5s2`；System/Data tree SHA 分别为 `b8b9fb2c173f3c29f603e39261de648060406bf3a7bd5bc4623398510d57832e` 和 `6321b6ed4ac98bdd7355c78d8a2e00a6152c9cce8e13355371a92f2604fbe827`。报告明确是 pinned j96ap-derived offline control，`bootable=false`，不证明 Y35A root mount 或 eMMC fallback。
- TF intermediate run `46606585569` completed/success，消费当前 SHA 的 root-tree artifact `15466365848` 和 tracked stock boot。APFS intermediate artifact `15467395445` / `sha256:9f57165770bcd61ac9905c4e929014f9c841c600d39c2430793eeec43235f319` / 34,318,314 bytes；内部镜像 SHA `d1934f611e37f70d0e2e34d9a312e15cc0419bd879370b80ca4a0cfeec32c0f1`，APFS UUID `098D96B1-EBBE-4FDC-8EC5-FB00A49B6529`。它从上述 stock boot 提取 stock QCDT SHA `4e717950b65b1a65a3071d8935f9aa5e47e595ec6df9d80679d306a68342c010`，QCDT 偏移 `11,943,936`、长度 `14,835,712`；资格仍是 `bootable=false`、card binding pending。
- Prelink diagnostic run `46607275403` completed/success，消费 exact native artifact `15464364826`。Candidate SHA `8a6a6c52cb49f838a38a9032db67d3150f738ad895474dd842ab8870376fbcf2`，34,283,520 bytes；artifact `15467186203` / `sha256:17e24bf6302ef615ff6fa7dc5be844f0564642b51d4d7f99ec30346299ac5056` / 5,529,070 bytes。Pinned XnuPrelink 布局 gate passed，slide `-0x1c9c000`；candidate 仍为 `loadable=false`、`runtime_qualified=false`，root selection unverified。
- Exact same-SHA TF external-root diagnostic consumer run `46609058852` completed success，package job 实际运行并上传 21 个文件。Artifact `15467358503` (`y35a-tf-root-diagnostic-46609058852`) digest `sha256:1dc26bec8ea1f24a507e7b5c4984d6b93c341ab4a4c6a0594a9f13bb7243ba2b`，33,063,502 bytes；artifact API confirms unexpired through `2026-12-31T08:47:36Z`. It binds native `46603701828`/kernel SHA `85245ffa1070e24b4954bee0e739aa6e7e6a8c1fb5dab182907a6d5eff12c9d8`, TF artifact `15467395445`/image SHA `d1934f611e37f70d0e2e34d9a312e15cc0419bd879370b80ca4a0cfeec32c0f1`/UUID `098D96B1-EBBE-4FDC-8EC5-FB00A49B6529`, and prelink run `46607275403`/candidate SHA `8a6a6c52cb49f838a38a9032db67d3150f738ad895474dd842ab8870376fbcf2`. The package log confirms boot3 and `SHA256SUMS` verification. Its qualification remains `bootable=false`, `device_run_allowed=false`; `emmc_fallback_status=unavailable-no-eMMC-APFS-root-UUID`.
- stock boot 资产继续复用：移动盘精确路径和 Git-tracked 副本的 size/SHA 一致；run `46323458287` 已从 tracked copy 提取 stock QCDT。不要把目录或资产当缺失，也不做整盘扫描。

## 下一步

1. Audit the exact linked APFS provider path and add a fail-closed linked gate: the current provider patch records load/registration witnesses but does not make failed or missing APFS registration stop root selection. Validate the corrected contract and candidate source in GitHub Actions before a new native execute.
2. Produce an evidence-backed eMMC APFS root UUID only from an existing readback/partition image or a separately authorized CI-generated target image; do not fabricate it. Then close the same-SHA fallback and package bindings.
3. Continue through `/private/var` mount, physical TF-card binding, and D1/D2/D3 evidence. The successful diagnostic bundle is not bootable qualification or device boot evidence.

PUBLIC、CI-only、无设备/TF/持久写入约束保持有效。D1/D2/D3 仍为 NOT_MET。
