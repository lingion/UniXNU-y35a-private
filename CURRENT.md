# CURRENT — UniXNU Y35A

派生摘要。权威来源是 `LIVE-TARGET.md`、`STATE.md` 和
`docs/coordination/claude-codex-sync/LOG.md`。更新时间：
2026-12-13T14:55:00+08:00。

## 任务状态

D1、D2、D3 均 `NOT_MET`。已上机三十三次（第三十三次 exp40 首跑
2026-12-13 05:20:26Z boot OKAY 收口，判读 M1-REGISTER-HANG，挂在
hfs_sysctl_register 调用内；第三十二次 30B 首跑 2026-12-12
08:44:59Z（14:55 勘误：原「16:44:59Z」系东八区墙钟误缀 Z，
原件 RESULT.md:44/transcript:20 均 08:44:59Z），第三十一次 exp-31 归协作会话），全部 RAM-only，零持久写，
`device_run_allowed=false`（双锁 absent，30B 残锁 KEEP；authorization=
G8 日窗口凭证链保留非 null，bound=true/blockers=[]）。exp40 恰一次
合同已消费，禁同候选重试；下一候选=exp41 hfs_sysctl_register 细粒度
游标探针（DESIGN 批 697a31c 已落库 CI 双绿 49077455158/49077455222，
新候选+新计划+G0），新鲜性基线=设备现留页
76649042。远端三笔（93a376e 白名单勘误/dad13cd boot 收口/b022d0e
usb-watch 入库）已收讫实核；package 三连红根因=postboot 回写残留
两处字符串全称字面致门禁文本扫描命中，STATUS-ERRATUM 措辞勘误批
（本批）修复：binding f5978aa6/backfill d5c2aab9/SUMS 19 件重钉，
门禁零放松，六文件 600P+1S+380sub 绿+复演 63/63+负控恰 1 FAIL。
本地被超越两笔备份 backup/exp40-baseline-erratum-superseded-20261213。
历史现态段落（11:08 原文）：exp40 现态：G6 恰四叶键 BOUND
翻转批已落库（0baf10b，双 workflow 绿，编排三预告核验 PASS 收讫）；
P8 行号锚勘误显式后继对象已落库（e2272e6，:299 母本坐标误冠派生
名下三方确证，恰一行+一叶+三钉，validation 49059436436+package
49059436443 双 success，LOG 收口 d6d9709）。当前冻结三元组
run-plan f7db7b8e/binding a3044ab1/backfill 0c714d85。bound=true/
bound_blockers=[]，dra=false/authorization=null，入口 verify_bound
按设计 REFUSE；四方复核落库函 11:02-11:03 齐发（均对勘误后新终值：
编排终验+17415 七项判据+58622 67.140 两对象分栏另签+审计助手四
锚点复算），G8 注册批前零设备操作。`exp-29`（`27132c2`，内核 `b255bce6...`）已裁决
为 `PASS-WITH-CAVEATS`：内置 `SHA256_Init` 回退 `0xBA=1` 生效，`IOFindBSDRoot` 找到
`md0`（`0x6E`/`0x6F`），`setconf()` 返回（`0x66`/`0x38`），`vfs_mountroot()` 因
`kernel.macho` `__PRELINK_*` 为空、`_vfstbllist` 仅有 `nfs`/`devfs`/`routefs` 而对
HFSX `ramdisk-hfs.raw` 返回 `ENODEV (19)`（`0x68=0xef000013`）。

2026-12-09 已完成官方 `UniXNU` 上游全量同步（主仓 `0ae5817`、20 个子模块与 10 个
独立仓库）、外部高匹配参考仓（`UniXNU-kenzo` `cefdb82b`、`hakios-xnu-kernel`
`e72c3edd`）本地镜像、全仓重复造轮子与严谨性审计（发现 14 处未修内联汇编分号、
`50 kHz` 定时器中断风暴、`MD5Init` 缺失与 CI 漏测等），并已交付统一解码器
`scripts/y35a/decode_y35a_page.py`、修正 `REFERENCES.md` 与
`scripts/ci/run_y35a_prelink.py`，完成 `exp-30` 参考检索与实验设计。

2026-12-09 夜间已完成：exp-30 单变量拆分修订定稿（`ece4934`，唯一变量 15 处
汇编分号修复，H-EXP30-ASM 对 H-A1/H-A2，7 新仪器槽，minicrypto+HFS 移入
exp-31）；解码器 exp-30 契约 TDD 入 CI（`02c9d52`）；validation pytest 绑定
7 扩至 29 文件（`1362654`）并配套孤儿契约守卫（`71e6e89`）、arm driver 存在性
守卫（`6cfd648`）、combined_root_control 守卫修复（`9e86123`）；审计第四节补记
整改终态与 TF 三缺口实物复核（`6c0da75`：card-detect 恒真、gpt_ok 名实不符、
TF UUID 与 eMMC 回退未绑定）。全套本机 4 failed 643 passed 75 skipped，
4 失败均本地环境性，CI 预期绿。

2026-12-10 凌晨完成 exp-30 CI 闭包并升 BOUND：pin head `925773a` 经用户批准
推送，三个真实 Actions run 全部 success（validation `48339915769` 322 passed
69 skipped 228 subtests；native `48345783934` 内核 `eb1c6a3f...`；package
`48355389425` boot3.img `5d6f7b7e...`，包内 SHA256SUMS 29/29 OK）。PROBE-GATE
与 LINKED-GATE（15 修复位全命中、三代基线镜像 15/15 反证、7 仪器槽、SHARED
26846 函数归一化判等）双门禁 rc=0；`exp30-binding.json`（sha256 `b6a0ca66...`）
生成并离线复演 boot 脚本全部校验分支通过，run plan 升 BOUND（`8b284a9`、
`b3a1abf`）。分支头被协作者 exp-31 vendor 工作推进至 `0ab783b`：exp-30 相关
文件自 pin head 至新头 diff 为空，引脚锚定 pin head blob，隔离已登记。
2026-12-10 晨核实：三笔证据提交（`8b284a9`/`b3a1abf`/`0d05a0e`）已随协作侧
exp-31 提交（`09ce0a5`/`a5153b3`）一并落远端，GitHub API 分支头判等本地
HEAD `a5153b3`；新头 validation run `48393509551` success，exp-30 全部输入
文件自 `0d05a0e` 至新头 diff 为空。

2026-12-10 上午完成 exp-30 第三十次上机（永久批准裁决登记后执行）：上机前
哈希闭包 14/14 判等，G0 六项全 OK，pre-boot 页判等 exp-29 baseline，boot
wall=02:02:33Z，capture attempt 1 回读候选页 `0fdeb572...`（prefix 判等内核
`eb1c6a3f...`），锁 finally 删除。统一解码器 rc=3 INCONCLUSIVE：缺仪器槽
0x61/0x63；0x62=50016、0x64=1、0x69=39195、0x6A=50006、0x6B=72618586（非
0xA）；rate=49965.9 Hz irq_storm=True（39195→10811→停在 50016）；进度复现
exp-29。按契约不得重试 boot，`device_run_allowed` 已写回 false。证据提交
`d7f64ee`（RESULT/SHA256SUMS 13 条目判等 ALL OK）。

2026-12-10 上午 ADJUDICATION 终态：三独立裁决报告回收复核（八项证据零
FAIL），exp-30 正式定级 INCONCLUSIVE；0x61/0x63 缺槽定性为仪器可达性
设计缺口（宿主在 gGicV2=1、cpus=1 下结构性不可达），非内核缺陷；
H-EXP30-ASM/H-A1/H-A2 均不可正式裁定。amended 解码 rc=0（`399a0f9`）。
口径修正：0x88 系列覆盖语义、0x69/0x6A 快照跨窗混叠；exp-29/30 统一口径
风暴逐 tick 复现（49963.9 对 49965.9 Hz），方向指向 past-deadline 自重装，
分号截断非根因。三条教训入 LESSONS（`b5a9205`）。exp-31（协作域）已
上机并补快照同源性补遗（`737daf2`），双变量对照边界两侧一致。

## 下一动作

exp40 P8 勘误批已落库（e2272e6，2026-12-13，详见 LIVE-TARGET
当前阶段与 LOG 10:58/11:08 节）：四方复核落库函 11:02-11:03 齐发
（对勘误后新终值），回执分栏现态（11:52 勘误，原「四方复核…收讫」
系 ef1b495 落库时点误述，其时回执未齐）：编排终验 PASS 收讫
（11:12/11:36 两函）+58622 67.148 P8 两对象另签 PASS 收讫（11:14）
+审计助手四锚点复算全中+7cd5ad9 内容身份确认函收讫（10.274 系列）
+17415 当轮冻结复核七项判据回执在途；任一新缺陷即走预注册
ADJUDICATION 回退→17415 回执收讫后 G8 编排另行确认授权+授权函正式出具（九项
实测占位禁预填+两层凭据+同笔三写授权+30B 残锁 KEEP 裁决附录；
手术常数以勘误后新态重算；G0-a..d 物料 13/13 已在账，落库前逐项
重核）→G8 注册批同笔三写（dra=true/authorization 非 null/入口
verify_bound 增 authorization 检查+受影响契约引脚同笔重钉）→
P3/P4 入口 sha 回填→58622 条款③其核→G9 恰一次 boot（RAM-only
全门禁+G0）→立即回写 dra=false（bound 保持 true，authorization
记录保留）→G10 解码判读（--expect-kernel-prefix 6e4dc340cd2e8f48，
基线 exp-31 526471c4/69632 B）。G10 后第二加固批（68e9f52 归属已裁
入内）与 P11 实跑回填（P12 状态行改写已随翻转批同笔执行，
run-plan :302 MEASURED，不再列待办；本句系 11:32 措辞勘误，
原「P12 改写待办」为现态回退残留）。exp-30b 残窗修批史项
（b91fc4d 等）已闭环归档，30B 首跑已收口，此处不再列为待办。
本地提交自主；push 已获用户永久批准（LOG 09:59 裁决登记，门禁不放松）；
每次设备动作仍须 BOUND run plan+G0，失败即 `device_run_allowed=false`。

## 仍然有效的环境规则

- Xcode 固定在 `/Applications/Xcode.app`（13 GiB，内置盘），禁止迁移、软链到
  外盘，也禁止把模拟器、SDK 或任何本地编译依赖搬到外盘。
- 内盘只做本机工作树和临时件；产物一生成就放
  `/Volumes/Mobile/UniXNU-build/artifacts/`。
- 本机编译结果不能替代 GitHub Actions 的正式证据。
