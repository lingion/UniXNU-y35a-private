# RULING-M0-7-ERRATUM — M0-7 阶梯锁转录缺陷与 ronly 预期条款勘误

记录时间:2026-12-15T03:15:00+08:00。体例照 RULING-V2.md:冻结对象不回改,
以本记录为勘误依据。裁决来源=核验方 58622 三问裁决(2026-12-15 02:22 收讫),
主线三层证据独立 fresh 实读全 CONFIRMED 后采纳。本裁决不单独构成设备授权。

## 一 缺陷定性(判读面,非执行面)

exp42 恰一次 RUN(boot OKAY wall=2026-12-14T18:08:26Z,candidate 页 sha256
9a7ce7a3c68a360fa1f125718801094d7bf10bcd2a408e0aa480fed32b91fd93)decode rc=3
两条 failure 中,M0-7 一条系解码器转录缺陷误判,非仪器矛盾:

1. 冻结判据 m0-m6-criteria.md :49 原文:「单页上 0xCC∈{1,2} 而 0xCB<6 =
   仪器矛盾 rc3」——条件是小于 6,不是不等于 6。
2. 修前解码器 decode_y35a_page.py :303(sha256
   b5d6dfaa4e7b41a431f35fa7882182a33de8768ec229fba8f2df7720fe4d20f6/59022 B)
   实现为 `cc in (1, 2) and cb != 6`,偏离冻结文,把 CB==7 且 CC==1 误判死。
3. probe-v2 补丁实物 store 序(patches/xnu/
   native-y35a-mountroot-path-probe-v2.patch):CC=1(:440)存于
   `if (ronly == 0)`(:441)之前;ronly!=0 跳 flush,hfs_free(:446)后
   CB=7(:447)。CB==7 且 CC==1 正是 ronly 路径合法终态。

主线此前「判读表值集缺口」猜想方向对但根因更深:不是表缺值集,是解码器
条件转录写错;M2 交叉表 :72 缺 CB==7 且 CC==1 合法终态行,一并勘正。

## 二 ronly 预期条款勘误(源级复核实锤)

冻结表 m0-m6-criteria.md :70「0xCB==6 且 0xCC==1 → …(root 初次 mount
预期 ronly==0,若出现 CC==1 说明 ronly 非 0,路径假设须复核,归 M6)」——
预期条款本身错。4903.270.47 XNU 源码复核(exp25-scratch/xnu 工作树,
MasterVersion 18.7.0 与 panic 页同代际;tag 级判等受 Mobile 卷脱挂限制,
回挂或 CI 侧补核):

- bsd/vfs/vfs_subr.c :990 `vfs_rootmountalloc_internal`,:1022
  `mp->mnt_flag = MNT_RDONLY | MNT_ROOTFS;`——root 初挂即带只读旗。
- :1078 vfs_mountroot 对每候选 FS 走 rootmountalloc 后调 vfc_mountroot,
  hfs 侧 `ronly = vfs_isrdonly(mp)` 必真;bsd/kern/bsd_init.c :1053 调
  vfs_mountroot。

故 CC==1 是 4903 预期行为,勘正定性=「冻结表预期条款错」,非「路径假设
冲突」。ADJUDICATION(exp42)第二节第 5 条 ramdisk 读写属性单变量核对
方向撤销;exp42 主题=真实 panic(mountroot 成功后 Kernel data abort,
pc=0xfffffff00751d188 far=0x40),M0-2 panic 拦仍真,RESULT 事实层不改写。

## 三 对草案与转录的更正(本批落地)

1. decode_y35a_page.py :303 条件改 `cb < 6` 对齐冻结文 :49;§2 行4
   ronly 注记按本记录改写(分支 token M2-RONLY-SKIP-FLUSH 不变)。
2. gen_probe_pages.py m0_m6_failures 同缺陷同笔勘正;page50
   (50-neg-cc1-cb7)payload 零改动(bin sha 不变,历史页名保留),期望
   rc3→rc0、branch M2-RONLY-SKIP-FLUSH;主阵 57 页不变,rc3 分布
   18→17(67.91 口径勘正),正例/负例 32/12→33/11。
3. 生成器写序 hygiene E1/E2/E3 按 ronly 终态勘正:CC==1 容 CB∈{6,7},
   CC==2 仍须 CB==6;C6==8 须 CB==7 且 CC∈{1,3};C6∈{5,6,7} 须 CB==7
   且 CC∈{1,3}。page27 不可行登记仍由 E8 单独保持,登记集不变。
4. gates test_ladder_consistency_locks 勘正+新增
   test_m07_ladder12_boundary_cb6_cb7_cb5(内存补丁三点边界,不加新
   bin,不动 focused 清单计数 67);p3 rc3 计数锁 18→17。
5. 红绿实证:RED 锚 EXP40_DECODER=修前副本(sha b5d6dfaa 判等)
   2 failed(ladder_consistency+边界 cb=7 误判红,行为红无 ImportError);
   修后同用例 GREEN,两 gates 文件全量 51 passed+246 subtests。
6. exp42 ADJUDICATION 勘正注记随批落 EV42(历史判读不改写,机器判读
   rc=3 原文照录);exp42-decode.txt 历史输出不可变。

## 四 开放项(登记交 58622,本批禁改)

1. M6 :319 `cc < 3 and c6 in (5,6,7)` 锁(冻结文 :101「M5 各形态均蕴含
   0xCC==3」)存在同源 ronly 盲区:ronly 终态 CC==1 且 C6∈{5,6,7} 的
   真实页会被 M6 判矛盾。该条款系冻结文,本批不改;建议 58622 裁决是否
   按 ronly 终态放宽(与 :70 预期条款错同根)。本批新正例 page50 取
   C6=0x120 不触该锁。
2. exp42 panic pc/lr 符号化(CI 侧 kernel UUID
   1995981C-056A-3B6E-A366-34D4AA848BD6 配对)与 irq 上界计数槽复核
   归 exp43,58622 已裁方向;35817.6Hz 实测真,裁非阻断行为面观察项。
3. run-plan :21 解码器引脚行系批时点快照(「本批 fresh 实测」限定),
   照 ec50b84 先例零触碰;现行钉值以四 binding decoder_sha256 为准。

## 五 处置

冻结对象(m0-m6-criteria.md sha ef1db696、exp40-compare-plan.md、
probe-v2 补丁、exp42 历史页与 decode 输出)全部零触碰;勘误以本记录为据。
四 binding decoder_sha256 同笔重钉,hist/note 追加登记;bf40/41/42
BINDING_SHA256_PIN 同笔重钉;exp40-binding probe_gate.test_sha256 随
gates 文件改动重钉,probe_pages.expected_tsv_sha256/generator_sha256
随生成器与期望表改动重钉(SHA256SUMS 文件本身零字节变化,
main_matrix_sha256sums_file_sha256 不动)。