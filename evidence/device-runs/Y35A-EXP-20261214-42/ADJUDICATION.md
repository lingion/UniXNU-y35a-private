# Y35A-EXP-20261214-42 判读与裁决(ADJUDICATION)

记录时间:2026-12-15T02:20:00+08:00。事实真源=RESULT.md+exp42-decode.txt
(sha256 4df4447099fcee14c05b837b9138b20b10016864cf06719ac80d8e108239fd3a/17336 B,
DECODE_RC=3)+captures/candidate-page.bin(sha256 9a7ce7a3c68a360fa1f125718801094d7bf10bcd2a408e0aa480fed32b91fd93)。
本件区分三层:机器判读(不改写)/主线事实判读(本件)/核验方裁决(58622,待回)。

## 一 机器判读(冻结,不改写)

decode rc=3,defect-branch INCONCLUSIVE-INSTRUMENT,两条 failure:
1. M0-2: panic 页,仪器现场不可判读(KNUF-paniclog header)。
2. M0-7: 0xCC=1 而 0xCB=7!=6:阶梯一致性矛盾(预注册值集:CB==7 蕴含
   CC∈{2,3},窄窗 CB==6 容许 CC==3;CC==1 不在 CB==7 的合法组合内)。

exp41 adjudication 段同时输出「SR 行8: 注册全过,exp40 症状未复现;
按 exp40 M1 表 0xC5=4 行处理,禁归因观测本身(R6)」。

## 二 主线事实判读(fresh 实物提取,非现场发明)

1. exp42 单变量(值集勘正+audit 补枚举+register 幂等化)在注册面实证生效:
   0xC5=4(注册段全过)+0xCE=0x8000000000000009(RET|9,walk 九成员
   全访问全返回,exp41 勘正后 9-oid 值集内合法)+0xD0=5。
   exp41 的 SR-INSERT-SPIN 形态(0xC5=3 停 register 调用内)未复现。
   此为主流进展事实:候选链首次通过 hfs_sysctl_register 全程。
2. 挂载面全程通过:0xC6=8(vfs_mountroot 成功返回)+0x67=0x67(vfs_mount_ok
   里程碑真)+0x68=0(零错误码)+0xCB=7(hfs_mountfs 七阶段全过)+
   0xCD=2(vnode_label post,err=0)+S3 等待 21 次全部已醒(0xC8 bit0=1)+
   S5 sub=9 done=9 零停滞。exp40 的 H1 停滞/M1 注册挂/exp31 ENODEV
   均未复现。
3. 真实 kernel panic 在 mountroot 成功之后:Kernel data abort,
   pc=0xfffffff00751d188,far=0x40(NULL 结构体+0x40 字段解引用),
   esr=0x96000005,kernel_task 30 threads,OS version Not set yet
   (bsd_init 后段/launchd 前)。这不是仪器缺陷页,是内核真实崩溃现场;
   panic 位置符号化需 CI 侧 exp42 kernel.macho(UUID
   1995981C-056A-3B6E-A366-34D4AA848BD6)配对,本机不做正式反汇编
   (GOAL:正式构建/链接/probe 只在 GitHub Actions)。
4. 0xCC=1 语义(exp40 冻结槽标注):成功尾梯停 1=root 只读挂载路径,
   flush(HFS_FVH_WAIT)未执行。按 exp40 M1 表 §2 行4,CC==1 落
   M2-RONLY-SKIP-FLUSH 分支(挂载 flags 来源复核路由,非 rc3)。
   与 0xCB=7 组合构成 M0-7 阶梯矛盾:预注册值集未覆盖「mountfs 全过
   而只读路径跳 flush」形态。主线观点:此为判读表值集缺口(ronly 形态
   未预注册),非仪器写入缺陷——0xCC 槽如实记录了 ronly 路径;是否
   勘正值集归 58622 裁决,本件不改判读表。
5. ronly 路径与 md0 ramdisk 预期冲突:exp40 路径假设 root 初次 mount
   ronly==0(ramdisk 可写)。CC==1 说明实际走了 ronly!=0 路径,单变量
   核对方向=ramdisk 读写属性/boot-args rd=md0 挂载 flags 来源。
   panic far=0x40 是否与 ronly 路径下游 NULL 解引用相关,待符号化+
   源级核对,本件不预断因果。
6. 时基口径:19.2MHz TIMER_FREQ_HZ 下 elapsed_ticks=19200188 对
   wait_span≈1s 判等,口径自洽;rtclock 35.8kHz 系真实中断速率
   (仪器如实报告 irq_storm=True)。与期望 tick 率(exp41 场景 1409.5Hz)
   的差异属场景差异(挂死早期 vs 活到 mount 后),是否另有 timer
   配置面问题归 58622 裁决;主线撤回「疑时基口径错」初判(02:12 通报
   已在 02:13 补函勘正)。

## 三 结论与下一步(核验方裁决位)

- 恰一次合同已消费(boot_sent=true,result=OKAY),禁同候选重试;
  历史证据不改写。
- 主线定性草案:REGISTER-PASS+MOUNTROOT-PASS+POST-MOUNT-DATA-ABORT
  (真实内核缺陷,非 exp41 型仪器缺陷);机器判读 INCONCLUSIVE-INSTRUMENT
  照录不改写,两者并列留档。最终定性归 58622 裁决(02:12/02:13 两函已发)。
- 待裁三问:①M0-7 值集是否勘正纳入 ronly 形态;②35.8kHz tick 是否
  配置面问题;③下一候选(exp43)方向:panic 符号化(CI 侧 UUID 配对
  disasm)+ronly 挂载 flags 溯源,是否并行 allocated 源级语句定位
  (exp41 遗留未解子项,不阻塞)。
- 未解子项如实携带:allocated 静态基座源级初始化语句未定位(EV41
  ADJUDICATION 第五节原文,58622 已同意不阻塞);exp42 panic pc/lr
  符号化未做(须 CI);ronly 路径成因未定位。