# UniXNU 实时目标

更新时间：2026-12-08T20:11:00+08:00。唯一目标仍是让 iOS 12.4.1 在 vivo
Y35A 真机启动并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-29 完成全部离线构建与四层门禁，运行计划已 BOUND

`exp-29`（`27132c2`）已完成 CI 构建、打包、链接门禁、包门禁与探针门禁闭环：
- push 验证（`47989138661`、`47989138451`、`47989138570`）全绿。
- `unixnu-native-build`（`47989341267`，产物 `unixnu-kernel-47989341267` id
  `16137445168`）成功，产出 `kernel/mach.development.t7001.unstripped`
  （`12,903,728` B，SHA-256 `b255bce64ed01fefba76933afc9e26fb5d706ccc8086219ae4ab83b87f538b40`）。
- `LINKED-GATE`（`evidence/gates/2026-12-08T1200Z-exp29/linked-gate.txt`）确认
  `_SHA256_Init`/`_SHA256_Update`/`_SHA256_Final` 回退 `_ccsha256_di` +
  `_ccdigest_*` 与槽 `0xBA`（`#62928`），`_SHA1Init`/`_SHA1Update`/`_SHA1Final`
  回退 `_ccsha1_eay_di` + `_ccdigest_*` 与槽 `0xBB`（`#62936`），`0xBC..0xBF`
  为 `0`，同格式 `xcrun objdump` 负对照拒绝 `ac3bd64`（11 项）与 `c77051a`（13 项）。
- `y35a-ci-package`（`48054339527`，产物 `y35a-ramboot-48054339527` id
  `16165323626`）成功，本机 `SHA256SUMS` 29/29 通过，`boot3.img`（`56,137,728` B，
  SHA-256 `3f4db4c766af7bd14f1e5e6b2078b99849778eb5e537004b00e7f51a350df5e1`）内嵌
  前缀 `b255bce64ed01fef` 已校验。
- `PROBE-GATE`（`evidence/gates/2026-12-08T1200Z-exp29/probe-gate.txt`）证实
  `exp29_analyze.py` 接受合法 `Y35ACIN2` 与真实 `KNUF` panic 页并拒绝所有错误
  前缀、篡改魔数及尺寸异常页面。

已绑定 `evidence/run-plans/Y35A-EXP-20261208-29-run-plan.md`（`Status: BOUND`，
`device_run_allowed=true` 仅授权一次 RAM-only 启动），正在提交推送后执行一次
`exp29_boot.py`、`exp29_capture.py` 与 `exp29_analyze.py` 并进行独立裁决。

## 前序实验摘要（exp-24 .. exp-27）

- `exp-24`（`bd535d06`）：`T0`，整机启动期间 `0x86=0`。
- `exp-25`（`d4460983`）：`ROUTE_NOT_REACHED`，`0x90..0x95` 全 0。
- `exp-26`（`094b1c50`）：`GIC_INIT_OK_NO_IRQ_DISPATCH`（`PASS-WITH-CAVEATS`）。
- `exp-27`（`ac070b22`）：`CONFIRMED_PPI19_MASKED`（`PASS-WITH-CAVEATS`），证实
  `CNTP` PPI 19 已挂起在 `GICD_ISPENDR0=0x80000` 并被 `GICD_ISENABLER0` 位 19
  屏蔽且保持边沿触发。
