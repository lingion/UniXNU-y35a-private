# G6 READY 编排签(主线/编排方)

签署时刻: 2026-12-14 17:41 CST。签署方: 主线会话(编排方,GOAL 执行主线)。
对象: exp42 候选 G6 三方 READY 之编排签。候选 HEAD=8f5745e1a633cf40807510814cf4563cd260e5b7(codex/unixnu-ci-package-v2)。

## 签署依据(全部本线 fresh 实测)

1. 候选谱系完整: 升 BOUND 前置批五笔全部落库且已推送判等——G0-e 成对笔 5f582e87(CI 双绿 49249318037/49249318014)、注释勘正 8cf4a8d9(双绿 49248132115/49248131995)、闭案登记 99c53297(双绿)、P6 闭案成对笔 925703f6(双绿 49252639599/49252639489)、归属行补笔 6c6c339a(双绿 49255955476/49255955213)、回执勘正批 8f5745e(CI 守望在跑,判等已确认)。
2. P6 已闭: v2 28/28 rc=0+58622 四次回执判闭(第四次正式签署件已入库 EV42,SIGNOFF-58622-exp42-P6-blockaudit-20261214-1712.md)。
3. focused 三契约(backfill/d2_d3/linked_gate)89 passed+10 subtests;EV42 SUMS 18/18 OK rc=0。
4. 全量 tests/ 本机 4 failed 全部实证 pre-existing 环境类(lzss 元数据缺装两条+macOS /var symlink 判等两条),基线 worktree 复跑同失败,与候选零关系。
5. 设备零动作,dra=false,恰一次合同未消费,12-14 日窗口 1/100。Forbidden 全保留。

## 签署结论

编排侧 G6 = READY。待核验线 58622 独立签+审计线签汇齐后,G6 翻转批照 _g6_flip_binding 契约落(恰三键 bound/bound_blockers/notes.bound,dra 仍 false)。

## 落点说明

Mobile 卷未挂载,本件暂落 /Users/lingion_k/unixnu-offline-scratch/g6-signoffs/(小件既定允许实践);回挂后迁 /Volumes/Mobile/unixnu-evidence-ledger/signoffs/ 正式路径并判等。入库与否随 G6 翻转批判。
