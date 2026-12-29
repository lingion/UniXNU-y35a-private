#!/usr/bin/env python3
"""Experimental, single-CPU Y35A hardware ADT for native 4KiB XNU bring-up.

Measured inputs: efff9d92 PD1502A_A_1.18.0, /proc/iomem and the AArch64
register probe preserved under unixnu-research/evidence/y35a-20261102.
This is neither Apple device identity nor evidence of a booted XNU kernel.
Only an explicitly owned contiguous RAM window is exposed, not secure carveouts.
"""
from contextvars import ContextVar
from pathlib import Path
import argparse,os,struct,sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from unixnu.devicetree import node,empty_nvram_proxy
RAM_RANGES=((0x80000000,0x83000000),(0x84400000,0x86000000),(0x8c300000,0x9ff00000),(0xa0000000,0xfffff000))
# XNU treats a zero SoC base as a missing bus and skips clock discovery.
# Describe the real UART/GIC window with relative child addresses instead.
SOC_BASE=0x07800000


# Opt-in only (--device-profile): overrides the 6 identity fields that
# MobileGestalt/SpringBoard idiom + icon/CC mask lookups key off of.
# Omitted (None) leaves every field at today's vivo/J81 literals -- zero
# byte change in make_tree()'s output. target-type is the Apple board
# code; it must move off J81 whenever model moves off iPad5,4, or the
# idiom/board mismatch AWS-square-icons-and-ipad-cc-rootcause.md
# documents just changes shape instead of resolving. compatible is
# target-sub-type+model+'AppleARM' and target-sub-type is the AP-suffixed
# board code, both cross-checked byte-for-byte against the mkadt.py
# root-node literals in Woolfy025/ios-sailfish and dipa-studio/ios-sweet
# (see AWS-sailfish-sweet-target-type-lines.md); product-name/product-model
# are mirrored from model pending confirmation against a real Apple ADT
# dump (see AWS-iphone72-identity-and-750x1334-plan.md, open questions --
# NOT independently verified this session).
_DEVICE_PROFILES = {
    'ipad54':   (b'iPad5,4\0',   b'J82AP\0iPad5,4\0AppleARM\0',    b'J82\0', b'J82AP\0', b'iPad5,4\0',   b'iPad5,4\0'),
    'iphone72': (b'iPhone7,2\0', b'N61AP\0iPhone7,2\0AppleARM\0', b'N61\0', b'N61AP\0', b'iPhone7,2\0', b'iPhone7,2\0'),
    'iphone81': (b'iPhone8,1\0', b'N71AP\0iPhone8,1\0AppleARM\0', b'N71\0', b'N71AP\0', b'iPhone8,1\0', b'iPhone8,1\0'),
}


def _limit_pshold_adt(build_tree):
    from functools import wraps

    @wraps(build_tree)
    def checked(**kwargs):
        blob = build_tree(**kwargs)
        if (kwargs.get('publish_pshold') or kwargs.get('warm_reset_prepared')) and len(blob) > 16384:
            raise ValueError(f'PS_HOLD ADT is {len(blob)} bytes, maximum is 16384')
        return blob

    return checked


@_limit_pshold_adt
def make_tree(*,random_seed,physical_base=0xa0000000,memory_size=0x10000000,warm_reset_prepared=False,publish_pshold=False,memory_map=None,display=None,debug_enabled=False,chip_id=None,maxvnodes=None,device_profile=None,product_id=None,soc_generation=None,region_info=None,software_behavior=None,artwork_display_gamut=None,artwork_scale_factor=None):
    if len(random_seed)!=64:raise ValueError('XNU random-seed must contain 64 supplied entropy bytes')
    if (physical_base%4096 or memory_size<0x10000000 or memory_size%0x200000 or
        not any(start<=physical_base and physical_base+memory_size<=end for start,end in RAM_RANGES)):
        raise ValueError('Owned RAM window crosses an unverified or reserved physical range')
    mappings=[]
    for name,(address,size) in (memory_map or {}).items():
        if (name not in ('RAMDisk','TrustCache') or address%4096 or size<=0 or
            not physical_base<=address<address+size<=physical_base+memory_size):
            raise ValueError('Memory sidecar is outside owned RAM or has an invalid extent')
        mappings.append((name,struct.pack('<QQ',address,size)))
    arm_extra, root_extra = _EXTRA_NODES.get()
    if device_profile is not None and device_profile not in _DEVICE_PROFILES:
        raise ValueError(f'unknown device_profile {device_profile!r}')
    root_model,root_compatible,root_target_type,root_target_sub_type,product_name,product_model = (
        _DEVICE_PROFILES[device_profile] if device_profile is not None else
        (b'vivo Y35A experimental\0',b'vivo,pd1502a\0',b'J81\0',None,
         b'vivo Y35A experimental\0',b'vivo,pd1502a\0'))
    return node('device-tree',[
        ('model',root_model),('compatible',root_compatible),('target-type',root_target_type),
        *((('target-sub-type',root_target_sub_type),) if root_target_sub_type is not None else ()),
        ('#address-cells',struct.pack('<I',2)),('#size-cells',struct.pack('<I',2)),
        # Opt-in only (--region-info): /region-info as ASCII NUL-padded to 32
        # bytes. Omitted by default -- zero byte change. Real N61AP region-info
        # is a syscfg/Regn placeholder reference in this restore image, not an
        # independently verified literal (see AWS-goal1-n61-swbehavior-region-exact.md).
        *((('region-info',region_info),) if region_info is not None else ()),
    ],[
        node('chosen',[
            ('random-seed',random_seed),('dram-base',struct.pack('<Q',physical_base)),
            ('crypto-hash-method',b'sha2-384\0'),
            ('amfi-only-platform-code',struct.pack('<I',1)),
            ('embedded-panic-log-size',struct.pack('<I',0x10000)),
            ('dram-size',struct.pack('<Q',memory_size)),('darwinboot-memory-size',struct.pack('<Q',memory_size)),
            ('osenvironment',b'ramdisk\0'),*empty_nvram_proxy(),
            # Opt-in only: PE_i_can_has_debugger() reads /chosen/debug-enabled.
            *((('debug-enabled',struct.pack('<I',1)),) if debug_enabled else ()),
            # Opt-in only: /chosen/chip-id (4-byte LE uint32). Omitted when chip_id is None.
            *((('chip-id',struct.pack('<I',int(chip_id))),) if chip_id is not None else ()),
            # Opt-in only (--software-behavior-hex): /chosen/software-behavior,
            # exactly 16 bytes supplied as hex. Omitted by default -- zero byte
            # change. Real N61AP software-behavior is a syscfg/SwBh placeholder
            # reference in this restore image, not an independently verified
            # literal (see AWS-goal1-n61-swbehavior-region-exact.md).
            *((('software-behavior',software_behavior),) if software_behavior is not None else ()),
            # MobileGestalt MGIOMFBSupport.c reads /chosen/display-scale (4-byte LE,
            # default 0 -> BKDisplay.m:95 crash) and /chosen/display-rotation (default -1).
            *((('display-scale',struct.pack('<I',int(display.get('scale',2)))),
               ('display-rotation',struct.pack('<I',int(display.get('rotation',0))))) if display else ()),
        ],[node('memory-map',mappings),node('manifest-properties')]),
        node('cpus',children=[node('cpu0',[
            ('state',b'running\0'),('device_type',b'cpu\0'),('compatible',b'arm,cortex-a53\0'),
            ('reg',struct.pack('<I',0)),('timebase-frequency',struct.pack('<Q',19200000)),
        ])]),
        # Original PD1502A DTB and upstream msm8916.dtsi agree: virtual PPI 4,
        # INTID 20. The frequently used QEMU virtual timer is INTID 27 instead.
        node('timer',[('compatible',b'arm,armv8-timer\0'),
            ('interrupt-parent',struct.pack('<I',1)),
            ('interrupts',struct.pack('<12I',1,2,0xf08,1,3,0xf08,1,4,0xf08,1,1,0xf08))]),
        node('defaults',[
            ('sleep-disabled',struct.pack('<I',1)),
            *((('kern.maxvnodes',struct.pack('<I',int(maxvnodes))),) if maxvnodes is not None else ()),
        ]),
        node('options'),
        node('pram',[('reg',struct.pack('<QQ',0x859e0000,0x10000))]),
        *([node('pshold',[('compatible',b'qcom,pshold\0'),
            ('reg',struct.pack('<QQ',0x004ab000,4)),
            *([('unixnu,warm-reset-prepared',struct.pack('<I',1))] if warm_reset_prepared else []),
        ])] if publish_pshold or warm_reset_prepared else []),
        *([node('display',[('compatible',b'unixnu,retained-simplefb\0'),
            ('reg',struct.pack('<QQ',display['base'],display['stride']*display['height'])),
            ('width',struct.pack('<I',display['width'])),('height',struct.pack('<I',display['height'])),
            ('stride',struct.pack('<I',display['stride'])),('format',b'r8g8b8\0'),
            ('unixnu,source',b'lk2nd-continuous-splash\0')])] if display else []),
        node('product',[
            ('product-name',product_name),('model',product_model),
            # Opt-in only (MobileGestalt device_map.c keys its product table on
            # /product/product-id, see device_map.c:55 "invalid product id").
            # Omitted by default -- zero byte change. This session could not
            # independently verify the real N61AP product-id byte payload
            # (see AWS-goal1-appiconmask-and-mg-rootcause.md); caller supplies
            # verified bytes, none are hardcoded here.
            *((('product-id',bytes(product_id)),) if product_id is not None else ()),
            # Opt-in only (--artwork-display-gamut / --artwork-scale-factor):
            # /product/artwork-display-gamut (ASCII+NUL) and
            # /product/artwork-scale-factor (4-byte LE uint32). Both omitted by
            # default -- zero byte change. Real N61AP values are not
            # independently verified this session (see
            # AWS-goal1-n61-swbehavior-region-exact.md); caller supplies bytes.
            *((('artwork-display-gamut',artwork_display_gamut),) if artwork_display_gamut is not None else ()),
            *((('artwork-scale-factor',artwork_scale_factor),) if artwork_scale_factor is not None else ()),
        ]),
        node('arm-io',[
            ('device_type',b'qcom-msm8916\0'),('#address-cells',struct.pack('<I',2)),
            ('#size-cells',struct.pack('<I',2)),('ranges',struct.pack('<QQQ',0,SOC_BASE,0x10000000-SOC_BASE)),
            # Opt-in only (MobileGestalt utility.c reads /arm-io soc-generation,
            # see utility.c:605 copyDeviceTreeProperty failure). Omitted by
            # default -- zero byte change. Exact string for iPhone7,2/A8 not
            # independently confirmed this session (real dumps checked were
            # H13-era chips only); caller supplies verified bytes.
            *((('soc-generation',bytes(soc_generation)),) if soc_generation is not None else ()),
        ],[
            node('intc',[('compatible',b'qcom,msm-qgic2\0arm,gic-400\0'),
                ('AAPL,phandle',struct.pack('<I',1)),('interrupt-controller',b''),
                ('#interrupt-cells',struct.pack('<I',3)),('#address-cells',struct.pack('<I',0)),
                ('reg',struct.pack('<4Q',0x0b000000-SOC_BASE,0x1000,0x0b002000-SOC_BASE,0x2000))]),
            node('uart0',[('compatible',b'qcom,msm-uartdm-v1.4\0'),
                ('reg',struct.pack('<2Q',0x078b0000-SOC_BASE,0x200))]),
            # Measured PD1502A DTB sdhc1 facts (SPEC 2/3.4): hc window maps at
            # index 0, core window at index 1 — NativeSdcc depends on this
            # order; regulators are board-strapped always-on and lk2nd leaves
            # them configured, hence the presence flags only.
            node('sdhc1',[('compatible',b'qcom,sdhci-msm\0'),
                ('reg',struct.pack('<4Q',0x07824900-SOC_BASE,0x11c,0x07824000-SOC_BASE,0x800)),
                ('reg-names',b'hc_mem\0core_mem\0'),
                ('interrupt-parent',struct.pack('<I',1)),
                ('interrupts',struct.pack('<6I',0,123,4,0,138,4)),
                ('qcom,bus-width',struct.pack('<I',8)),
                ('qcom,clk-rates',struct.pack('<5I',400000,25000000,50000000,100000000,192000000)),
                ('qcom,bus-speed-mode',b'HS200_1p8v\0DDR_1p8v\0'),
                ('vdd-always-on',struct.pack('<I',1)),
                ('vdd-io-always-on',struct.pack('<I',1)),
                ('unixnu,slot',struct.pack('<I',1)),
                ('unixnu,handoff',struct.pack('<I',1))]),
            # Stock PD1502A exposes the removable TF controller as sdhc2:
            # 4-bit bus and active-low card detect on TLMM GPIO38. The first
            # SD adapter is polling-only; card detect is retained as board
            # metadata until a TLMM consumer is linked into XNU.
            node('sdhc2',[('compatible',b'qcom,sdhci-msm\0'),
                ('reg',struct.pack('<4Q',0x07864900-SOC_BASE,0x11c,0x07864000-SOC_BASE,0x800)),
                ('reg-names',b'hc_mem\0core_mem\0'),
                ('qcom,bus-width',struct.pack('<I',4)),
                ('qcom,clk-rates',struct.pack('<4I',400000,25000000,50000000,100000000)),
                ('qcom,card-detect-gpio',struct.pack('<I',38)),
                ('qcom,card-detect-active-low',struct.pack('<I',1)),
                ('unixnu,slot',struct.pack('<I',2)),
                ('unixnu,poll-only',struct.pack('<I',1)),
                ('vdd-always-on',struct.pack('<I',1)),
                ('vdd-io-always-on',struct.pack('<I',1)),
                ('unixnu,handoff',struct.pack('<I',1))]),
            # Measured PD1502A DTB touch facts (y35a-facts 49-60): BLSP1 QUP5
            # SE + BAM windows, qup_irq SPI 99, bam_irq SPI 238, 400 kHz out.
            # pinctrl/PIC_3B/PMIC supplies are DT phandles with no XNU-side
            # consumer yet; lk2nd leaves the bus powered, hence always-on
            # presence flags only (same convention as sdhc1).
            node('qup_i2c5',[('compatible',b'qcom,i2c-msm-v2\0'),
                ('reg',struct.pack('<4Q',0x078b9000-SOC_BASE,0x600,0x07884000-SOC_BASE,0x23000)),
                ('reg-names',b'qup_mem\0bam_mem\0'),
                ('interrupt-parent',struct.pack('<I',1)),
                ('interrupts',struct.pack('<6I',0,99,4,0,238,4)),
                ('clock-frequency',struct.pack('<I',400000)),
                ('#address-cells',struct.pack('<I',1)),('#size-cells',struct.pack('<I',1)),
                ('vdd_ana-always-on',struct.pack('<I',1)),
                ('vcc_i2c-always-on',struct.pack('<I',1)),
                ('unixnu,handoff',struct.pack('<I',1))],
                # rmi_i2c@20 identity facts (facts 53-60); NativeHidDigitizer
                # reads reg/attn_polarity/gpios/dimensions.
                [node('rmi4',[('reg',struct.pack('<I',0x20)),
                    # IONameMatch in the personality patch consults the
                    # standard compatible property (IODTCompareNubName), so
                    # the dtb10.dts IC identity lives here, not only in the
                    # vendor key below.
                    ('compatible',b'synaptics_3202\0'),
                    ('vivo,use-ic-list',b'synaptics_3202\0'),
                    ('reset-gpio',struct.pack('<I',12)),
                    ('irq-gpio',struct.pack('<I',13)),
                    ('attn_polarity',struct.pack('<I',0)),
                    ('ts-dimension',struct.pack('<2I',1266,2220)),
                    ('lcd-dimension',struct.pack('<2I',720,1280))])]),
            *arm_extra,
        ]),
        *root_extra,
    ])


# Keep v116's literal make_tree and PS_HOLD anchors. Scope additions to one call.
_EXTRA_NODES = ContextVar('adt_extra_nodes', default=((), ()))
_LOW = 0x01800000
# Selected w56 windows only, in vendor reg order within each device.
_LOW_REGS = (
    ('gcc', (('cc_base', 0x01800000, 0x80000),)),
    ('gpu', (('kgsl_3d0_reg_memory', 0x01c00000, 0x10000),
             ('kgsl_3d0_shader_memory', 0x01c10000, 0x10000))),
    ('mss', (('qdsp6_base', 0x04080000, 0x100), ('rmb_base', 0x04020000, 0x40))),
)
_RESERVED = (
    ('smem', 0x86300000, 0x86400000),
    ('modem_adsp', 0x86800000, 0x8bd00000),
    ('peripheral_mem', 0x8bd00000, 0x8c300000),
)
_PRONTO = (0x0a21b000, 0x3000)  # Single unnamed PIL window in w56.
_QUP6_SE = (0x078ba000, 0x1000)
_QUP6_BAM = (0x07884000, 0x23000)  # Shared with QUP5. Metadata only.
_CELLS = (('#address-cells', struct.pack('<I', 2)), ('#size-cells', struct.pack('<I', 2)))
_METADATA = (('status', b'disabled\0'), ('unixnu,metadata-only', b''))


def _check_windows(windows, base, limit):
    previous_end = base
    for start, size in windows:
        end = start + size
        if not base <= start < end <= limit:
            raise ValueError('peripheral window outside parent range')
        if start < previous_end or any(start < high and low < end for low, high in RAM_RANGES):
            raise ValueError('peripheral window overlaps another window or RAM_RANGES')
        previous_end = end


def _soc_low():
    windows = sorted((addr, size) for _, regs in _LOW_REGS for _, addr, size in regs)
    _check_windows(windows, _LOW, SOC_BASE)
    # Sort only ranges. In particular, MSS index 0 (QDSP6) is above index 1 (RMB).
    ranges = b''.join(struct.pack('<QQQ', addr - _LOW, addr, size) for addr, size in windows)
    children = []
    for name, regs in _LOW_REGS:
        reg = b''.join(struct.pack('<QQ', addr - _LOW, size) for _, addr, size in regs)
        names = b''.join(key.encode('ascii') + b'\0' for key, _, _ in regs)
        children.append(node(name, [('reg', reg), ('reg-names', names)]))
    return node('soc-low', [*_METADATA, *_CELLS, ('ranges', ranges)], children)


def _reserved_memory():
    _check_windows([(start, end - start) for _, start, end in _RESERVED], 0x86000000, 0x8c300000)
    return node('reserved-memory', [*_METADATA, *_CELLS, ('ranges', b'')], [
        node(name, [('reg', struct.pack('<QQ', start, end - start))])
        for name, start, end in _RESERVED])


def _check_single_wlan(tree):
    # Walk serialized properties so arbitrary data (e.g. random-seed) cannot match a node.
    offset = wlan_count = 0
    while offset < len(tree):
        properties, _ = struct.unpack_from('<II', tree, offset)
        offset += 8
        for _ in range(properties):
            key, size = struct.unpack_from('<32sI', tree, offset)
            offset += 36
            if key.rstrip(b'\0') == b'name' and tree[offset:offset + size] == b'wlan\0':
                wlan_count += 1
            offset += (size + 3) & ~3
    if wlan_count != 1:
        raise ValueError(f'expected one wlan node, found {wlan_count}')


def _qup6(with_amp):
    # Check windows in address order, but encode SE first as required by qup6Bus.
    windows = (_QUP6_SE, _QUP6_BAM) if with_amp else (_QUP6_SE,)
    _check_windows(sorted(windows), SOC_BASE, 0x10000000)
    reg = b''.join(struct.pack('<QQ', address - SOC_BASE, size) for address, size in windows)
    props = [('compatible', b'qcom,i2c-msm-v2\0'), ('reg', reg)]
    children = []
    if with_amp:
        props.extend([('#address-cells', struct.pack('<I', 1)), ('#size-cells', struct.pack('<I', 0))])
        children.append(node('spkamp', [
            ('compatible', b'nxp,tfa9897\0'),
            ('reg', struct.pack('<I', 0x34)),
        ]))
    return node('qup_i2c6', props, children)


def make_tree_with_peripherals(*, publish_soc_low=False, publish_reserved_memory=False,
                               publish_pronto=False, add_wlan_mac=False,
                               publish_qup6=False, publish_qup6_amp=False, **kwargs):
    publish_qup6 = publish_qup6 or publish_qup6_amp
    if not (publish_soc_low or publish_reserved_memory or publish_pronto or
            add_wlan_mac or publish_qup6):
        tree = make_tree(**kwargs)
        if len(tree) > 16384:
            raise ValueError('tree exceeds reserved allocation')
        return tree
    arm, root = [], []
    if publish_pronto:
        _check_windows([_PRONTO], SOC_BASE, 0x10000000)
        address, size = _PRONTO
        arm.append(node('pronto', [*_METADATA, ('reg', struct.pack('<QQ', address - SOC_BASE, size))]))
    if publish_qup6:
        arm.append(_qup6(publish_qup6_amp))
    if publish_soc_low:
        root.append(_soc_low())
    if publish_reserved_memory:
        root.append(_reserved_memory())
    if add_wlan_mac:
        root.append(node('wlan', [('local-mac-address', bytes.fromhex('02 59 33 35 41 00'))]))
    token = _EXTRA_NODES.set((arm, root))
    try:
        tree = make_tree(**kwargs)
    finally:
        _EXTRA_NODES.reset(token)
    if len(tree) > 16384:
        raise ValueError('tree exceeds reserved allocation')
    if add_wlan_mac:
        _check_single_wlan(tree)
    return tree


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output',required=True,type=Path)
    p.add_argument('--physical-base',type=lambda x:int(x,0),default=0xa0000000)
    p.add_argument('--memory-size',type=lambda x:int(x,0),default=0x10000000)
    p.add_argument('--chip-id',type=lambda x:int(x,0),default=None,help='Opt-in: publish /chosen/chip-id as a 4-byte LE uint32 (omitted by default)')
    p.add_argument('--maxvnodes',type=lambda x:int(x,0),default=None,help='Opt-in: publish /defaults/kern.maxvnodes as a 4-byte LE uint32 (omitted by default)')
    p.add_argument('--publish-soc-low', action='store_true')
    p.add_argument('--publish-reserved-memory', action='store_true')
    p.add_argument('--publish-pronto', action='store_true')
    p.add_argument('--add-wlan-mac', action='store_true', help='Add /wlan with the Y35A local MAC')
    p.add_argument('--device-profile', choices=sorted(_DEVICE_PROFILES), default=None,
        help='Opt-in: override model/compatible/target-type/product-name/product-model '
             'consistently (omitted by default, zero byte change)')
    p.add_argument('--product-id-hex',type=str,default=None,
        help='Opt-in: publish /product/product-id from hex-encoded bytes (omitted by default, zero byte change)')
    p.add_argument('--soc-generation',type=str,default=None,
        help="Opt-in: publish /arm-io/soc-generation as a NUL-terminated ASCII string (omitted by default, zero byte change)")
    p.add_argument('--region-info',type=str,default=None,
        help='Opt-in: publish /region-info as ASCII NUL-padded to 32 bytes (omitted by default, zero byte change)')
    p.add_argument('--software-behavior-hex',type=str,default=None,
        help='Opt-in: publish /chosen/software-behavior from 16 bytes of hex (omitted by default, zero byte change)')
    p.add_argument('--artwork-display-gamut',type=str,default=None,
        help='Opt-in: publish /product/artwork-display-gamut as a NUL-terminated ASCII string (omitted by default, zero byte change)')
    p.add_argument('--artwork-scale-factor',type=lambda x:int(x,0),default=None,
        help='Opt-in: publish /product/artwork-scale-factor as a 4-byte LE uint32 (omitted by default, zero byte change)')
    p.add_argument('--publish-qup6', action='store_true',
                   help='Publish /arm-io/qup_i2c6 only (requires QUP6 isolation in the input driver)')
    p.add_argument('--publish-qup6-amp', action='store_true',
                   help='Include QUP6 with shared BAM and spkamp metadata (requires verified board data and QUP6 isolation)')
    a=p.parse_args()
    product_id=bytes.fromhex(a.product_id_hex) if a.product_id_hex is not None else None
    soc_generation=a.soc_generation.encode('ascii')+b'\0' if a.soc_generation is not None else None
    region_info=None
    if a.region_info is not None:
        region_info=a.region_info.encode('ascii')
        if len(region_info)>32:raise ValueError('--region-info exceeds the reserved 32-byte region-info field')
        region_info=region_info.ljust(32,b'\0')
    software_behavior=bytes.fromhex(a.software_behavior_hex) if a.software_behavior_hex is not None else None
    if software_behavior is not None and len(software_behavior)!=16:
        raise ValueError('--software-behavior-hex must decode to exactly 16 bytes')
    artwork_display_gamut=a.artwork_display_gamut.encode('ascii')+b'\0' if a.artwork_display_gamut is not None else None
    artwork_scale_factor=struct.pack('<I',a.artwork_scale_factor) if a.artwork_scale_factor is not None else None
    blob=make_tree_with_peripherals(random_seed=os.urandom(64), physical_base=a.physical_base,
        memory_size=a.memory_size, chip_id=a.chip_id, maxvnodes=a.maxvnodes,
        publish_soc_low=a.publish_soc_low, publish_reserved_memory=a.publish_reserved_memory,
        publish_pronto=a.publish_pronto, add_wlan_mac=a.add_wlan_mac, device_profile=a.device_profile,
        publish_qup6=a.publish_qup6, publish_qup6_amp=a.publish_qup6_amp,
        product_id=product_id, soc_generation=soc_generation, region_info=region_info,
        software_behavior=software_behavior, artwork_display_gamut=artwork_display_gamut,
        artwork_scale_factor=artwork_scale_factor)
    a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_bytes(blob)
    print('Experimental Y35A ADT:',len(blob),'bytes; one CPU, GICv2, initialized UARTDM; not hardware-boot validated')
if __name__=='__main__':main()
