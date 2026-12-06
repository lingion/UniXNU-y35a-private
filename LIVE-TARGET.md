# UniXNU 实时目标

更新时间：2026-12-07T03:40:00Z。唯一目标仍是让 iOS 12.4.1 在 vivo Y35A 真机启动
并可交互。D1、D2、D3 均 NOT_MET。

## 当前阶段：exp-15 把 max_cpus 发布点移到线程已存在的 startup

exp-14 的 v1 调用点在 `arm_init()`；`0x661` 被编译成对 `0x859F0661` 的非对齐
8 字节 Device 写，且会被 `0x660` 覆盖。候选页只有 `0x10008` 的内核前缀变化，
没有任何新 T 标记。独立裁决 INCONCLUSIVE，v1 作废。

exp-15 的 order 20 改为 v2：在 `osfmk/kern/startup.c` 的
`kernel_bootstrap_thread()` 中，`spllo()` 之后、`vm_shared_region_init()` 之前：

```
Y35A_TMARK(0x50);
if (ml_get_cpu_count() != 0) {
    ml_init_max_cpus(ml_get_cpu_count());
}
Y35A_TMARK(0x51);
```

保留 `commpage.c` 的 `0x4B`（`commpage_cpus()` 返回）与 `0x4C`
（capabilities 尾部）。该点 `current_thread()` 有效，`0x28` 已落值，
槽 `0x50`/`0x51` 历史从未写过。

- patch: `patches/xnu/native-y35a-commpage-max-cpus-v2.patch`
- sha256: `68915f957c26da3368652c39d59ecdb99a0d4b2579e5fc1e7230a53cc24bb639`
- native run: `47691828008`，headSha `34bf9ae`
- source_ref: `494ffe1c29d37ca720c37328feb83069c9641b67`
- build flags: `--y35a-a53 --phase-a-amfi --y35a-storage-fallback`
- 其它补丁 0..19 保持 exp-13/14。

## 判据

- 基线页为 exp-14 候选页 `c2d87135...`，或 `0xF000..0x10010` 全零。
- `0x16`/`0x17`/`0x23`/`0x24`/`0x27`/`0x28`/`0x29` 各自等于自身索引。
- `0x41`/`0x42` 保持自身索引。
- `0x50`、`0x51` 落值；`0x4B`、`0x4C` 落值。
- `0x10008` 等于新内核 SHA-256 前 8 字节。
- `0x51` 落且 `0x4B` 落、`0x43` 落：H1 确认，越过 `0x43`。
- `0x50` 落而 `0x51` 空：线程已存在仍崩在 `ml_init_max_cpus`。
- `0x51` 落而 `0x4B` 空：卡在 `ml_cpu_get_info()` 或 `commpage_cpus()` 之前。

## 禁止事项

- 工具链固定 `/Applications/Xcode.app`（内置盘，`dev=16777220`）。禁迁移、禁软链
  到外盘、禁 `DEVELOPER_DIR=/Volumes/*`。
- 编译在本机或 runner 内置盘；产物一 link 完立刻搬到
  `/Volumes/Mobile/UniXNU-build/`，不在内盘留产物。
- 107.4 GB 是 GPT 空洞，不是垃圾文件；重写 GPT 属破坏性操作，未授权前禁止尝试。
- 设备操作只在主线程，锁 + 已提交 RUN-PLAN + G0，零持久写。
- 禁 flash / erase / GPT / RPMB / eFuse / relock；禁 `oem debug readq >= 0xa0000000`。
- 不搬、不删用户自己的 `/tmp` 目录；只清理本轮自己产生的临时文件。

## 验收判据（可直接从现有通道读出）

- 基线页允许值 `c2d87135...` 或全零。
- `0x50`/`0x51` 落值，`0x4B`/`0x4C` 落值，`0x10008` 为新内核前缀。
