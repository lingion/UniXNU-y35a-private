# RULING-M6-RONLY-ERRATUM — M6 m5-implies 锁 ronly 盲区勘正记录

记录时间:2026-12-15T04:16:00+08:00。裁决来源=58622 函(03:25-03:39 时窗,
M6 盲区裁决),消费 RULING-M0-7-ERRATUM.md 第四节开放项第 1 条。
机制照 M0-7 先例:冻结原文零回改,勘正+修码+红绿契约后继批,本记录为勘误依据。

## 一 冻结条款与缺陷

冻结文 m0-m6-criteria.md(sha256
ef1db696ee6015ae3039e344e2aeefb0e83864eb02ffa3017c73f2deca3af423)
:101 原文:「M5 各形态均蕴含 0xCC==3(能进尾段则 mountfs 成功尾 flush
已完成);0xCC<3 而 0xC6∈{5,6,7} = 仪器矛盾归 M6」。

解码器 scripts/y35a/decode_y35a_page.py :322(修前 sha256
f0155f3ab165b5f9eee639b62115105f4fb3946eb709992cdc3539688611fc96)转录:
`if cc < 3 and c6 in (5, 6, 7):` fails M6 m5-implies;
生成器 tests/fixtures/exp40-probe-pages/gen_probe_pages.py :349 同型转录
`if cc < 3 and c6 in (5, 6, 7): f.append("M6 m5-implies")`。

缺陷:该蕴含前提对 ronly 路径错,与冻结表 :70「root 初次 mount 预期
ronly==0」条款错同根(M0-7 勘正已实锤 4903 vfs_rootmountalloc_internal
初挂 root 即置 MNT_RDONLY|MNT_ROOTFS,vfs_subr.c :1022)。

## 二 裁决论证(58622 九组合复现+probe-v2 写序,主线独立核对采纳)

1. 九组合复现:CC∈{0,1,2}×C6∈{5,6,7} 全触发 M6 m5-implies 且先于
   M2-RONLY 分支(fails 先返 rc3,§2 行4 不可达)。
2. probe-v2 补丁 C6 写序 5/6/7/8 全在 vfs_mountroot 成功路径,与 hfs
   flush 无关:C6 记录的是 mountroot 外层进度,不是「已进 mountfs 成功
   尾」的证据;CC=1 存于 ronly 判断前(:440),hfs_free 后 CB=7(:447)。
   故 CC==1 且 CB==7 配 C6∈{5,6,7} 是合法真实页(ronly 终态在
   mountroot 任一成功阶段被快照均可能)。
3. CC==0(未达成功尾)或 CC==2(flush 已调用未返回)配 C6∈{5,6,7}
   仍与写序矛盾,保持拦截;CC==1 且 CB<6 仍由修后 M0-7(cb<6)捕获;
   CC==3 不受本锁影响(cc<3 不含 3)。

## 三 修码(本批,与契约同笔)

- decoder :322 锁豁免 cc==1 且 cb==7:
  `if cc < 3 and c6 in (5, 6, 7) and not (cc == 1 and cb == 7):`
  失败消息同步注明豁免口径;分支 token 零变化。
- gen :349 m0_m6_failures 同缺陷同修(双口径一致)。
- 红绿契约(tests/test_y35a_exp40_gates.py M6ContradictionLocks
  ::test_m6_ronly_exemption_cc1cb7_c6_5_6_7,内存补丁零新 bin):
  cc1cb7×c6∈{5,6,7} 三绿达 M2-RONLY-SKIP-FLUSH;
  cc0c6=5 红/cc2c6=6 红(M6);cc3c6=5 绿达 M5-IO-ATTRIBUTES。
  RED 实证(修前解码器):三绿组合全被 M6 误拦,恰 3 failed
  (SUBFAILED case=cc1cb7-green c6=5/6/7),负例与 cc3 面 1 passed
  +3 subtests;GREEN 实证修后全绿(本批 verify 行实录)。
- 57 页主阵依赖面审计(程序实数):旧锁触发页恰一 page55-neg-cc0-c6-5
  (cc=0 不在豁免面,期望 rc3 不变);豁免翻转页零;expected.tsv/
  probe-matrix.json/probe-matrix.tsv/57 bin/SHA256SUMS(主阵)全部
  零字节变化;rc 分布 33 正/17 rc3/5 rc1/2 rc2 不变,
  p3 计数锁 rc3==17 零改动。

## 四 连锁重钉(本批)

四 binding decoder_sha256 同笔重钉+hist/note 追加登记;bf40/41/42
BINDING_SHA256_PIN 同笔重钉;exp40-binding probe_gate.test_sha256 随
gates 文件改动重钉(exp40_gates 新契约),probe_pages.generator_sha256
随生成器改动重钉;expected_tsv_sha256 不动(expected.tsv 零字节变化);
bf40 gates 整文件 sha 钉随 exp40_gates 改动重钉;EV40 SUMS 增本记录行
+binding 行重钉,EV30B/EV41/EV42 SUMS binding 行重钉(各自行数保持);
run-plan 解码器引脚行系批时点快照照 ec50b84 先例零触碰。

## 五 处置

冻结对象(m0-m6-criteria.md sha ef1db696、exp40-compare-plan.md、
probe-v2 补丁、exp40/41/42 历史页与 decode 输出)全部零触碰;
勘误以本记录为据。exp43 DESIGN 判读表行 7「0xCC==1+0xCB==7 按勘正后
判读表为合法终态」自本批起对 C6∈{5,6,7} 全域成立(设计稿原文零回改,
以本记录补全口径)。

## 六 开放项闭合登记(append-only,2026-12-15 04:35 CST)

RULING-M0-7-ERRATUM.md 第四节开放项第 1 条(M6 :319 ronly 盲区,登记交
58622)以 M6 修码批 commit 763dc1045c2bd1f4edffb84ecb8ab8798bbbc954
(单父 e82c545ac71ed4efb02f60cc99ec66222bcb4094)为闭合凭证:58622 裁决
照单落地,decoder/gen 同笔豁免 cc==1 且 cb==7,红绿契约与 57 页依赖面
审计见本记录第三节。CI 收讫:validation 编 1153 run 49384541858 success
实算 117 秒(审计线第一百六十五笔判真回执),package 编 654 run
49384541562 success 实算 40 秒,linked gate exp42 编 5 run 49384541584
head 同为 763dc104 在跑(终态候补录,本注记不预断)。冻结 M0-7 勘正书
原文(sha 89d9e44a)零回改,闭合以本节为据。