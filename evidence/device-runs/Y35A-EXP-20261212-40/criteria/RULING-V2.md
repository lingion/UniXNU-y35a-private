# exp40 V2 偏差裁决记录(主线 ADJUDICATION)

日期:2026-12-12 20:52 CST
裁决对象:G7 run-plan 草案偏差 V2(ramdisk 字节非全等,对 exp-31 基线)
裁决人:主线(exp40 执行会话)
状态:ACCEPTED-SEMANTIC-FREEZE(语义冻结接受);P10 退役以本记录为据,随 G7 落库批入仓

## 裁决

exp40 ramdisk-hfs.raw 与 exp-31 基线的全部字节差异均为文件系统与打包
重建噪声,不含任何 payload 变量。接受语义冻结口径:payload 语义同一,
字节级非确定性来自构建环境,不构成候选差异。journal-free 结论维持。

## 实测证据(全部本轮 fresh 复算,measured-facts.json / cpio-facts.json 同目录)

对象:
- exp40:/Volumes/Mobile/UniXNU-build/artifacts/48968635211/ramboot-unpacked/
  ramdisk-hfs.raw 42991616 B sha256 9e82cdcc1cbcb3560ec6c79d619426b558febfc2a852f607e05cf5e2294d30e2
- exp31:/Volumes/Mobile/UniXNU-build/artifacts/48383605424/ramboot-unpacked/
  ramdisk-hfs.raw 42991616 B sha256 736bb2a191892db81319b0a96d33ee40eacd1c1726d494eae6f5491e2c238dd5
- ramdisk-second.bin 与 ramdisk-hfs.raw 同 sha(HFS 容器同一对象)。

差异总量:15 个 4KiB 块 / 4050 字节,与 G7 报数判等。
差块偏移:0x0,0x3db000..0x3e5000(9 块),0x760000,0x23c5000,0x23c6000,0x28ff000。

差异归因(三源,逐块归位):
1. HFS 卷头与目录时间戳:卷头 create date(0x400+20)exp40=3879920010,
   exp31=3879688889;目录叶块 0x3db000..0x3e5000 时间戳字段共 1748 字节。
2. 卷标识:0x760000 卷 UUID(ASCII 形态)exp40=63DD757F-18D5-41FE-…,
   exp31=80438FE7-F15E-4F76-…。G7 三重实证未列此项,本裁决补记。
3. root-tree 打包重建:78 文件全树 sha 比对仅 3 件差——CLOSURE.json
   (origin runner 临时路径 y35a-package-f1iulpp4 vs th4ofcvw)、
   rootfs.cpio.gz 与 rootfs.gz(两者字节相同,同一 gzip 对象)。
   rootfs.cpio.gz 解压后双方均 29630976 B,恰 110 处单字节差;
   cpio newc 13 字段全量比对:唯一差异字段为 devminor(110 条目全部
   A=7 vs B=4,合成设备号=构建机 ramdisk 挂载号);110 条目
   name/mode/size/mtime/ino/content-sha 六元组零差异。

## 对 G7 草案的两处更正(冻结对象不回改,以本记录为勘误依据)

1. G7 报「cpio mtime 字段差」不准确:实测 mtime 双方均 0,唯一差异
   字段是 devminor(7 vs 4)。G7 落库批引用本记录更正措辞。
2. G7 报 boot-args C 串起点 0x6b:实测 C 串起点 0x6c(0x6b 是前置
   NUL,byte 0x2d='-' 起算的字符串实体自 0x6c)。binding 已按 0x6c
   落库(53899a0),G7 落库批同步更正。

## V1/V3/V4 处置(同批登记,不阻 P10)

- V1(boot-args 整页差 2 字节,0x21/0x61 指针高字节):内核加载地址
  +0x4000 的确定性派生,登记为已知派生差异,非 payload 变量。
- V3(打包器代际差,workflow diff 46 行+runner macOS 15.7.9→15.8.3):
  登记为工具链代际噪声;正式包 identity 由 G3 21 键钉死,不受影响。
- V4(static_verification b1d39933→05aad6ca 代际):登记为门禁脚本
  代际演进,以当前 HEAD 门禁为准。

## 后果

- P10(V2 阻 BOUND)自本记录起满足退役条件;G7 落库批将 run-plan
  P10 状态改为 RULED-ACCEPTED 并引用本记录 sha。
- BOUND 翻转仍需 G6 三方 READY+binding 复演全 MATCH+负控制恰 1 FAIL
  后按恰三键 diff 执行,本裁决不单独构成设备授权。
- device_run_allowed=false 维持,直至 G6/G7 完整闭环。