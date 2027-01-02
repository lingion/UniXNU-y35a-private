#!/usr/bin/env python3
"""Offline v143 packer v4: exact TC21 and per-source verified var receipts.

v2 raises MAX_CMDLINE to 255 B (256 B CommandLine slot minus NUL) and keeps the
full T3 baseline (enable-hactivation-ma=1, vm_compressor=2) in every profile.

--dry-run-v142 binds the new TC21 to the old v142 kernel and OLD BB ramdisk;
these artifacts are TC21-only test fixtures, never final Phase 2 images.
The isolated --bind-dw-b2-receipts extension explicitly exercises the three
hash-pinned DW new-BB prototypes with v142, still as non-final dry-run images.
The other mode requires a new CI-verified kernel and externally verified
new-BB ramdisks. All writes stay in a fresh --run-dir beside this script.
Schema 2 indexes independent receipts by the exact source var SHA-256 within
each profile. Schema 1 remains exact-match only, without fallback.
"""
from pathlib import Path
import argparse
import hashlib
import json
import struct
import sys
import re

sys.dont_write_bytecode = True
if not __debug__:
    raise RuntimeError('FAIL_CLOSED: optimized Python disables inherited image assertions')

ROOT = Path(__file__).resolve().parent
PREP = ROOT.parent
RUN_ROOT = ROOT / 'run-v4'
OUT = RUN_ROOT / 'images'
REPO = Path('/Users/lingion_k/unixnu-ci-package-worktree')
FX = PREP / 'v141-km-entry-packer-offset-fix'
sys.path.insert(0, str(FX))
sys.path.insert(0, str(REPO / 'scripts/y35a'))
import fix_entry_path as fxp
from boot_layout import parse_macho
from package_native import (SCRATCH, PIN_KERNEL_MAX, kernel_copy_end,
                            validate_native_layout)
from test_board_adt import decode as decode_adt
sys.path.insert(0, str(PREP / 'v142-xc-real-d887b95c-dual-tc21'))
import real_dual_tc21 as dual
import check_packed_cmdline_v2_local as cmdguard
import audit_bound_var as dw_audit

PAGE = 2048
TC_SHA = 'd887b95cea1acf08f57f7da4d87336d7982687d75e6ab31cb0b2a75af1c14203'
DUAL_SHA = '9e907505f5f744972591273897dc8ba765755baa37ee34878546127f9e637b0e'
BOOT_ARGS_PA = 0xa1400000
MIN_HEADROOM = 3 * 1024 * 1024
MAX_CMDLINE = 255
LIVE52_WDT_PET_RECOMMENDED = '100'
LIVE52_WDT_PET_ALLOWED = frozenset((LIVE52_WDT_PET_RECOMMENDED, '120', '240'))
V142_KERNEL_SHA = 'af010f917014b5b2085a3f66c61623f9b01cfb13720c4bdbdc6c49db126f3161'
EARLYLOG_KEYS = ('y35a_con_ring', 'y35a_con_ring_v2', 'y35a_earlylog_export')
SAFE_KEYS = frozenset(('serial', 'cpus', 'rd', 'y35a_m7', 'y35a_wdt_pet', 'y35a_live52_ro',
    'y35a_batt_ro',
    'enable-hactivation-ma', 'y35a_logical_canvas', 'vm_compressor',
    'y35a_hid_edgemask', 'y35a_ctl_inject', 'y35a_g', 'y35a_ms',
    'y35a_phys_buttons', 'y35a_sdcc2_ro', 'y35a_rtc_vib_ro',
    'y35a_periphs_stage2_ro') + EARLYLOG_KEYS)

class PackSafetyError(ValueError):
    pass

def require(condition, message):
    if not condition:
        raise PackSafetyError(message)

def write_path(path):
    path = Path(path)
    require(path.is_absolute(), 'OUTPUT: an absolute path is required')
    require(path != ROOT and ROOT in path.resolve().parents,
            'OUTPUT: writes must remain in the exclusive packer directory')
    require(not path.exists() and not path.is_symlink(), 'OUTPUT: refusing existing path ' + str(path))
    return path

def validate_cmdline(cmdline, *, is_t3=True):
    require(isinstance(cmdline, str), 'CMDLINE: expected text')
    try:
        raw = cmdline.encode('ascii')
    except UnicodeEncodeError as error:
        raise PackSafetyError('CMDLINE: ASCII only') from error
    require(len(raw) <= MAX_CMDLINE, f'CMDLINE: {len(raw)} B exceeds {MAX_CMDLINE} B')
    failures = cmdguard.check(cmdline)
    require(not failures, 'CMDLINE: ' + '; '.join(failures))
    tokens = {}
    seen = set()
    for token in cmdline.split(' '):
        require(re.fullmatch(r'[A-Za-z0-9_.-]+=[A-Za-z0-9_.,:/-]+', token) is not None,
                'CMDLINE: malformed key=value token ' + repr(token))
        key, value = token.split('=', 1)
        require(key.lower() not in seen, 'CMDLINE: duplicate parameter ' + key)
        seen.add(key.lower())
        tokens[key] = value
    if is_t3:
        require(tokens.get('y35a_ctl_inject') == '1',
                'CMDLINE: T3 requires one literal y35a_ctl_inject=1')
    return tokens

def validate_variant(variant):
    tokens = validate_cmdline(variant['cmdline'], is_t3=variant['id'].startswith('T3'))
    require(re.fullmatch(r'v143-[A-Za-z0-9-]+', variant['name']) is not None, 'VARIANT: unsafe name')
    require(set(tokens) <= SAFE_KEYS, 'VARIANT: unknown/write/power parameter rejected')
    require(tokens.get('rd') == 'disk0s33' and tokens.get('y35a_m7') == '0xff0f',
            'VARIANT: frozen root and M7 baseline required')
    require(tokens.get('y35a_logical_canvas') == '2', 'VARIANT: canvas must be 2')
    require(tokens.get('enable-hactivation-ma') == '1' and tokens.get('vm_compressor') == '2',
            'VARIANT: full baseline requires enable-hactivation-ma=1 and vm_compressor=2')
    if 'y35a_live52_ro' in tokens:
        require(tokens['y35a_live52_ro'] == '1', 'LIVE52: y35a_live52_ro must be literal 1')
        require(tokens.get('y35a_wdt_pet') in LIVE52_WDT_PET_ALLOWED,
                'LIVE52: y35a_wdt_pet must be 100, 120 or 240')
    else:
        require(tokens.get('y35a_wdt_pet') == ('100' if variant['id'] == 'T1' else '240'),
                'VARIANT: bounded watchdog required')
    require(tokens.get('y35a_g') in ('177', '1f7'), 'VARIANT: only audited RO gate masks allowed')
    if variant['id'].startswith('T3'):
        require(tokens.get('y35a_hid_edgemask') == '0x0f043800', 'VARIANT: literal edge mask required')
    active_early = [tokens.get(key) for key in EARLYLOG_KEYS]
    require(active_early == (['1'] * 3 if variant.get('earlylog') else [None] * 3),
            'EARLYLOG: all three explicit gates must agree with the variant')
    if variant.get('stage_ro'):
        require(not variant.get('ms_guard') and not variant.get('dual_tc21'),
                'STAGE_RO: frozen ramdisk and parent TC21 required')
        require('y35a_ms' not in tokens, 'STAGE_RO: ms injection forbidden')
        probe = variant.get('probe')
        require(probe in ('camera', 'sdcc2', 'periphs'), 'STAGE_RO: unknown probe')
        require(tokens['y35a_g'] == ('1f7' if probe == 'camera' else '177'),
                'STAGE_RO: incorrect RO gate mask')
        expected = {'camera': {}, 'sdcc2': {'y35a_sdcc2_ro': '1'},
                    'periphs': {'y35a_rtc_vib_ro': '1', 'y35a_periphs_stage2_ro': '1'}}[probe]
        probe_keys = ('y35a_sdcc2_ro', 'y35a_rtc_vib_ro', 'y35a_periphs_stage2_ro')
        require({k: tokens[k] for k in probe_keys if k in tokens} == expected,
                'STAGE_RO: probe gates must be isolated and exact')
    require(not variant.get('ms_guard') or tokens.get('y35a_ms') == '1', 'VARIANT: guard gate missing')
    raw = variant['cmdline'].encode('ascii')
    require(variant.get('cmdline_bytes', len(raw)) == len(raw), 'CMDLINE: stale byte count')
    require(variant.get('cmdline_sha256', sha(raw)) == sha(raw), 'CMDLINE: stale digest')
    return tokens

def validate_handoff(args_pa, kernel_end, *, path_pa=None, format_pa=None):
    require(args_pa == BOOT_ARGS_PA, 'BOOT_ARGS: must equal 0xa1400000')
    require(args_pa - kernel_end >= MIN_HEADROOM,
            f'HEADROOM: {args_pa - kernel_end} B below 3 MiB')
    if path_pa is not None or format_pa is not None:
        require(type(path_pa) is type(format_pa) is int and path_pa == format_pa + 25,
                'ENTRY: path_pa must equal format_pa + 25')

def validate_tc21(image, tc, absolute, kernel_at):
    require(len(tc) == 44032 and len(dual.parse_tc21(tc)) == 2000, 'TC21: size/count mismatch')
    require(image.count(dual.HEADER) == image.count(tc) == 1, 'TC21: must be a single table')
    require(absolute >= PAGE and absolute + len(tc) == PAGE + kernel_at, 'TC21: incorrect placement')

def variants():
    common = 'serial=3 cpus=4 rd=disk0s33 y35a_m7=0xff0f y35a_wdt_pet=240 enable-hactivation-ma=1 y35a_logical_canvas=2 vm_compressor=2 y35a_hid_edgemask=0x0f043800 y35a_ctl_inject=1'
    t1 = 'serial=3 cpus=4 rd=disk0s33 y35a_m7=0xff0f y35a_wdt_pet=100 enable-hactivation-ma=1 y35a_logical_canvas=2 vm_compressor=2 y35a_phys_buttons=1 y35a_g=1f7 y35a_ctl_inject=1'
    # v2: early diagnostics and periphs keep the full T3 baseline (237 B and 222 B).
    # Boot behavior still needs v143 silicon proof.
    early = common
    periphs = common
    items = [
        {'id': 'T3', 'name': 'v143-T3-rv5b-dtserial-edgemask', 'cmdline': common + ' y35a_g=177'},
        {'id': 'T3cam', 'name': 'v143-T3-cam-on-edgemask', 'cmdline': common + ' y35a_g=1f7'},
        {'id': 'T3ms', 'name': 'v143-T3-ms-hdr-dual-tc21', 'cmdline': common + ' y35a_g=177 y35a_ms=1', 'dual_tc21': True, 'ms_guard': True},
        {'id': 'T1', 'name': 'v143-T1-audio-wdt100', 'cmdline': t1},
        {'id': 'T3early', 'name': 'v143-T3-earlylog-ro-probe',
         'cmdline': early + ' y35a_g=177 y35a_con_ring=1 y35a_con_ring_v2=1 y35a_earlylog_export=1',
         'earlylog': True},
        {'id': 'T3stagecam', 'name': 'v143-T3-stage-ro-camera', 'cmdline': common + ' y35a_g=1f7', 'stage_ro': True, 'probe': 'camera'},
        {'id': 'T3stagesdcc2', 'name': 'v143-T3-stage-ro-sdcc2', 'cmdline': common + ' y35a_g=177 y35a_sdcc2_ro=1', 'stage_ro': True, 'probe': 'sdcc2'},
        {'id': 'T3stageperiphs', 'name': 'v143-T3-stage-ro-periphs',
         'cmdline': periphs + ' y35a_g=177 y35a_rtc_vib_ro=1 y35a_periphs_stage2_ro=1',
         'stage_ro': True, 'probe': 'periphs'},
    ]
    for item in items:
        raw = item['cmdline'].encode('ascii')
        item.update(cmdline_bytes=len(raw), cmdline_sha256=sha(raw), device_run_allowed=False)
        validate_variant(item)
    return items

def sha(data):
    return hashlib.sha256(data).hexdigest()

def align(value, unit):
    return (value + unit - 1) // unit * unit

def save(path, value):
    with write_path(path).open('x') as stream:
        json.dump(value, stream, indent=2, ensure_ascii=False)
        print(file=stream)

def layout(image):
    assert image[:8] == b'ANDROID!'
    ks, ka, rs, ra, ss, sa, tags, ps, ds, dtaddr = struct.unpack_from('<10I', image, 8)
    assert ps == PAGE
    ro = PAGE + align(ks, PAGE)
    so = ro + align(rs, PAGE)
    do = so + align(ss, PAGE)
    assert sa == (SCRATCH + so if ss else 0), ('Android second_addr mismatch', hex(sa), hex(SCRATCH + so))
    assert do + ds == len(image)
    parts = [(PAGE, ks), (ro, rs), (so, ss), (do, ds)]
    h = hashlib.sha1()
    for offset, size in parts:
        assert not any(image[offset + size:min(align(offset + size, PAGE), len(image))])
        h.update(image[offset:offset + size])
        h.update(struct.pack('<I', size))
    return {'ks': ks, 'rs': rs, 'ss': ss, 'ds': ds, 'ro': ro, 'so': so, 'do': do, 'second_addr': sa, 'sha1': h.hexdigest()}

def unique(data, needle):
    assert data.count(needle) == 1, ('nonunique input', len(needle), data.count(needle))
    return data.index(needle)

def literal_uses(prefix, slot):
    found = []
    for pc in range(0, min(0x400, len(prefix) - 8), 4):
        word, = struct.unpack_from('<I', prefix, pc)
        if word & 0xff000000 != 0x58000000:
            continue
        immediate = (word >> 5) & 0x7ffff
        if immediate & 0x40000:
            immediate -= 0x80000
        if pc + 4 * immediate == slot:
            found.append((pc, word & 31))
    assert found, ('no literal load uses slot', slot)
    return found

def replace_literal(prefix, old, new, label):
    slot = unique(bytes(prefix), struct.pack('<Q', old))
    uses = literal_uses(prefix, slot)
    struct.pack_into('<Q', prefix, slot, new)
    assert struct.unpack_from('<Q', prefix, slot)[0] == new
    return {'label': label, 'slot': slot, 'old': old, 'new': new, 'loads': uses}

def relocate_memory_layout(prefix, manifest, old_layout, new_layout, new_rows, kernel_pa):
    command_at = unique(bytes(prefix), manifest['cmdline'].encode('ascii') + b'\0')
    args_at = command_at - 0x6c
    assert struct.unpack_from('<HH', prefix, args_at) == (2, 2)
    virtual_base, physical_base, memory_size, old_top = struct.unpack_from('<QQQQ', prefix, args_at + 8)
    old_tree_virtual, tree_size = struct.unpack_from('<QI', prefix, args_at + 0x60)
    old_args = int(manifest['args_physical'], 16)
    old_tree = int(manifest['tree_physical'], 16)
    old_ramdisk = int(manifest['ramdisk_physical'], 16)
    assert old_top == int(manifest['top_of_kernel_data'], 16)
    assert old_tree_virtual == virtual_base + old_tree - physical_base
    old_end = kernel_pa + old_layout['end'] - old_layout['base']
    new_end = kernel_copy_end(new_layout, kernel_pa)
    assert new_end >= max(row[1] + row[2] + row[3] for row in new_rows)
    assert old_end <= old_args
    # The preserved entry encodes args_pa with one MOVZ. A 64 KiB boundary
    # keeps that instruction form and preserves every existing branch offset.
    new_args = BOOT_ARGS_PA
    validate_handoff(new_args, new_end)
    delta = new_args - old_args
    new_tree, new_ramdisk, new_top = old_tree + delta, old_ramdisk + delta, old_top + delta
    assert new_end <= new_args < new_tree
    assert new_tree + tree_size <= new_ramdisk
    assert new_ramdisk + manifest['ramdisk_size'] <= new_top
    assert new_top + 0x4000000 <= physical_base + memory_size
    movs = []
    for pc in range(0x40, 0x2a8, 4):
        word, = struct.unpack_from('<I', prefix, pc)
        if word & 0xff800000 != 0xd2800000:
            continue
        shift = ((word >> 21) & 3) * 16
        value = ((word >> 5) & 0xffff) << shift
        if value != old_args:
            continue
        assert shift == 16 and new_args & 0xffff == 0 and new_args >> 16 <= 0xffff
        updated = (word & ~(0xffff << 5)) | ((new_args >> 16) << 5)
        struct.pack_into('<I', prefix, pc, updated)
        assert ((updated >> 5) & 0xffff) << shift == new_args
        movs.append({'pc': pc, 'register': word & 31, 'old': old_args, 'new': new_args,
                     'old_instruction': hex(word), 'new_instruction': hex(updated)})
    assert {entry['register'] for entry in movs} == {0, 1} and len(movs) == 2
    old_property, = struct.unpack_from('<Q', prefix, 0x320)
    literals = [replace_literal(prefix, align(old_end - physical_base, 16), align(new_end - physical_base, 16), 'initial kernel zero span'),
                replace_literal(prefix, old_args + 0x800, new_args + 0x800, 'early diagnostic record'),
                replace_literal(prefix, old_args + 0xa00, new_args + 0xa00, 'entry diagnostic record'),
                replace_literal(prefix, old_tree, new_tree, 'device tree copy destination'),
                replace_literal(prefix, old_ramdisk, new_ramdisk, 'RAMDisk copy destination'),
                replace_literal(prefix, old_property, old_property + delta, 'RAMDisk ADT property address')]
    struct.pack_into('<Q', prefix, args_at + 0x20, new_top)
    struct.pack_into('<Q', prefix, args_at + 0x60, old_tree_virtual + delta)
    kernel_offset = int(manifest['kernel_data_offset'], 16)
    adt_at = kernel_offset - manifest['trustcache_size'] - align(tree_size, 16)
    old_adt = bytes(prefix[adt_at:adt_at + tree_size])
    assert sha(old_adt) == manifest['adt_sha256']
    property_offset = old_property - old_tree
    source_adt_ramdisk, source_adt_ramdisk_size = struct.unpack_from('<QQ', old_adt, property_offset)
    assert source_adt_ramdisk_size == manifest['ramdisk_size']
    assert physical_base <= source_adt_ramdisk < old_top
    # The frozen v139 ADT carries an older address; its entry intentionally
    # overwrites that property with the RAMDisk copy destination before XNU.
    assert struct.unpack_from('<I', prefix, 0x194)[0] == 0xb9000121
    assert (0x18c, 1) in literals[-2]['loads'] and (0x190, 9) in literals[-1]['loads']
    struct.pack_into('<Q', prefix, adt_at + property_offset, new_ramdisk)
    new_adt = bytes(prefix[adt_at:adt_at + tree_size])
    before, before_end = decode_adt(old_adt)
    after, after_end = decode_adt(new_adt)
    assert before_end == after_end == tree_size
    assert struct.unpack('<QQ', after[1]['chosen'][1]['memory-map'][0]['RAMDisk']) == (new_ramdisk, manifest['ramdisk_size'])
    before[1]['chosen'][1]['memory-map'][0]['RAMDisk'] = struct.pack('<QQ', new_ramdisk, manifest['ramdisk_size'])
    assert before == after
    assert int(manifest['trustcache_physical'], 16) + manifest['trustcache_size'] <= kernel_pa
    policy = validate_native_layout(kernel_pa=kernel_pa, kernel_end=new_end,
        args_pa=new_args, tree_pa=new_tree, tree_size=tree_size, top=new_top,
        physical_base=physical_base, owned_size=memory_size, placements=[
            {'name': 'TrustCache', 'physical': int(manifest['trustcache_physical'], 16),
             'size': manifest['trustcache_size']},
            {'name': 'RAMDisk', 'physical': new_ramdisk, 'size': manifest['ramdisk_size']}])
    return {'kernel_end': new_end, 'old_kernel_end': old_end, 'relocation_delta': delta,
            'policy': policy, 'physical_base': physical_base, 'owned_size': memory_size,
            'kernel_headroom_bytes': new_args - new_end,
            'args_physical': new_args, 'tree_physical': new_tree, 'ramdisk_physical': new_ramdisk,
            'top_of_kernel_data': new_top, 'ramdisk_property_pa': old_property + delta,
            'source_adt_sha256': sha(old_adt), 'adt_sha256': sha(new_adt),
            'source_adt_ramdisk_pa': source_adt_ramdisk, 'source_entry_overrides_adt_ramdisk_pa': True,
            'args_movz': movs, 'literal_relocations': literals, 'adt_only_ramdisk_address_changed': True,
            'kernel_boot_artifact_overlap': False, 'ramdisk_below_top': True}


# DG binding: preserve source/dual validation before swapping the BB entry.
def bind_phase2_tc21(tc, variant):
    tool_path = PREP / 'v143-xc-tc21-cdhash-swap-tool/update_tc21_cdhash.py'
    tool_bytes = tool_path.read_bytes()
    require(sha(tool_bytes) == '905895be17d3da0e39decedb1a061d4e45bb28fed3a1b6e11011b7dbbf1dd466', 'PHASE2: DC tool changed')
    scope = {'__name__': '_phase2_dc', '__file__': str(tool_path)}
    exec(compile(tool_bytes, str(tool_path), 'exec'), scope)
    result, receipt = scope['replace_cdhash'](tc, bytes.fromhex('5fa1ca5e445d01ecb30c6965338a1a3d9a2440cd'), bytes.fromhex('371c9a41657a88109e9549f289ddafdb1045c1bb'))
    profile = 'dual' if variant.get('dual_tc21') else 'single'
    expected = {'single': 'f6f2cf87ad7612c3d762995499bcda442809681a763741696cf2c093f39688d1', 'dual': '7aa66f2e427cdd2dd71f0c752333e280f60387059965dfd5cb89709cb096c0fa'}[profile]
    upstream = PREP / 'v143-xc-tc21-cdhash-swap-tool/verification' / (profile + '-updated.tc21')
    require(sha(result) == expected and result == upstream.read_bytes(), 'PHASE2: regenerated table differs from DC')
    return result

def check_phase2_bb_pair(ramdisk):
    signed = (PREP / 'v143-xc-bb-adhoc-resign-cdhash/bb-adhoc.dylib').read_bytes()
    old = (PREP / 'v143-xc-bb-adhoc-resign-cdhash/bb-orig.dylib').read_bytes()
    require(sha(signed) == 'fd27a25bef137cc5188b3e61bbad05979d8191076bccaf6a2098e0647cde9cf1', 'PHASE2: signed BB changed')
    require(sha(old) == '313ea2fa8809669d012706abe06cc614858bf22ac6cae42eb44d0c08ad8e6ec9', 'PHASE2: original BB reference changed')
    if sha(ramdisk) in dw_audit.PINS.values():
        # DW preserves all existing entries, including the old BB at a named
        # backup. Pin the full image and validate the actual active data fork.
        dw_audit.audit(ramdisk)
        return
    require(ramdisk.count(signed) == 1 and old not in ramdisk, 'PHASE2: final var must contain exact new BB and exclude old BB')
    # Byte identity only. Final owners-on HFS catalog and CV acceptance are separate gates.

PHASE2_TC_SHA256 = {
    'single': 'f6f2cf87ad7612c3d762995499bcda442809681a763741696cf2c093f39688d1',
    'dual': '7aa66f2e427cdd2dd71f0c752333e280f60387059965dfd5cb89709cb096c0fa',
}
OLD_BB_CDHASH = bytes.fromhex('5fa1ca5e445d01ecb30c6965338a1a3d9a2440cd')
NEW_BB_CDHASH = bytes.fromhex('371c9a41657a88109e9549f289ddafdb1045c1bb')
NEW_BB_SHA256 = 'fd27a25bef137cc5188b3e61bbad05979d8191076bccaf6a2098e0647cde9cf1'

def validate_phase2_tc21(tc, variant):
    require(not variant.get('stage_ro'), 'PHASE2: frozen stage_ro profile excluded')
    profile = 'dual' if variant.get('dual_tc21') else 'single'
    require(len(tc) == 44032 and sha(tc) == PHASE2_TC_SHA256[profile],
            'PHASE2: new ' + profile + ' TC21 digest required; old/wrong tables rejected')
    mapping = dict(dual.parse_tc21(tc))
    require(len(mapping) == 2000 and OLD_BB_CDHASH not in mapping
            and mapping.get(NEW_BB_CDHASH) == bytes.fromhex('0200'),
            'PHASE2: exact BB entry delta required')
    prior = dict(mapping)
    prior[OLD_BB_CDHASH] = prior.pop(NEW_BB_CDHASH)
    original = tc[:32] + b''.join(key + prior[key] for key in sorted(prior))
    if variant.get('dual_tc21'):
        require(sha(original) == DUAL_SHA, 'PHASE2: dual inverse delta mismatch')
        parent = (PREP / 'v143-xc-tc21-cdhash-swap-tool/verification/single-input.tc21').read_bytes()
        dual.validate_candidate(parent, original)
    else:
        dual.validate_parent(original)
    return {'profile': profile, 'sha256': sha(tc), 'entries': len(mapping), 'bytes': len(tc)}

def validate_phase2_ramdisk_receipt(receipt, ramdisk, source_sha256, source_size):
    require(isinstance(receipt, dict), 'PHASE2: missing ramdisk receipt')
    require(all(receipt.get(key) is True for key in
                ('ok', 'owners_on', 'readonly_remount_verified', 'cv_verified')),
            'PHASE2: owners-on, read-only remount and CV receipts required')
    require(type(receipt.get('existing_entries_preserved')) is int
            and receipt['existing_entries_preserved'] > 0, 'PHASE2: preservation receipt required')
    require(receipt.get('bb_uid') == 0 and receipt.get('bb_gid') == 0
            and receipt.get('bb_mode') == '0644' and receipt.get('bb_sha256') == NEW_BB_SHA256,
            'PHASE2: BB identity and 0:0/0644 receipt required')
    require(receipt.get('source_var_sha256') == source_sha256, 'PHASE2: wrong source var')
    require(len(ramdisk) == source_size == receipt.get('size'),
            'PHASE2: ramdisk footprint changed; separate layout review required')
    require(sha(ramdisk) == receipt.get('sha256'), 'PHASE2: ramdisk SHA-256 mismatch')
    require(ramdisk[1024:1026] == ramdisk[-1024:-1022]
            and ramdisk[1024:1026] in (b'H+', b'HX'), 'PHASE2: HFS headers mismatch')
    check_phase2_bb_pair(ramdisk)

def phase2_receipt_for_source(bundle, profile, source_sha256):
    require(isinstance(bundle, dict) and type(bundle.get('schema_version')) is int
            and bundle['schema_version'] in (1, 2) and isinstance(bundle.get('profiles'), dict),
            'PHASE2: --phase2-ramdisk-verification required for a new kernel; schema 1 or 2 required')
    require(profile in ('base-var', 'ms-dual')
            and isinstance(source_sha256, str)
            and re.fullmatch(r'[0-9a-f]{64}', source_sha256) is not None,
            'PHASE2: exact source var SHA-256 and known profile required')
    selected = bundle['profiles'].get(profile)
    if bundle['schema_version'] == 2:
        require(isinstance(selected, dict)
                and isinstance(selected.get('by_source_var_sha256'), dict),
                'PHASE2: missing source var receipt map for ' + profile)
        receipt = selected['by_source_var_sha256'].get(source_sha256)
    else:
        receipt = selected
    require(isinstance(receipt, dict)
            and receipt.get('source_var_sha256') == source_sha256,
            'PHASE2: missing or wrong source var receipt for ' + profile + ': ' + source_sha256)
    require(all(receipt.get(key) is True for key in
                ('ok', 'owners_on', 'readonly_remount_verified', 'cv_verified')),
            'PHASE2: owners-on, read-only remount and CV receipts required')
    require(isinstance(receipt.get('path'), str) and Path(receipt['path']).is_absolute(),
            'PHASE2: absolute ramdisk receipt path required')
    return receipt

def select_phase2_ramdisk(ramdisk, variant, verified):
    require(not variant.get('stage_ro'), 'PHASE2: frozen stage_ro profile excluded')
    if verified.get('dry_run') and not verified.get('dw_b2_receipts_bound'):
        require(verified.get('kernel_sha256') == V142_KERNEL_SHA,
                'PHASE2: TC21-only dry-run requires exact v142 kernel')
        require('phase2_ramdisks' not in verified,
                'PHASE2: dry-run preserves OLD BB; omit new-var receipts')
        signed = (PREP / 'v143-xc-bb-adhoc-resign-cdhash/bb-adhoc.dylib').read_bytes()
        old = (PREP / 'v143-xc-bb-adhoc-resign-cdhash/bb-orig.dylib').read_bytes()
        require(sha(signed) == NEW_BB_SHA256
                and sha(old) == '313ea2fa8809669d012706abe06cc614858bf22ac6cae42eb44d0c08ad8e6ec9',
                'PHASE2: BB references changed')
        require(ramdisk.count(old) == 1 and signed not in ramdisk,
                'PHASE2: dry-run must preserve the exact OLD BB; no final image claim')
        return ramdisk, {'artifact_kind': 'tc21-only-v142-dry-run',
                         'new_bb_in_ramdisk': False, 'bb_tc21_pair_verified': False,
                         'ramdisk_metadata_receipt_verified': False, 'phase2_final_ready': False}
    if verified.get('dry_run'):
        require(verified.get('dw_b2_receipts_bound') is True
                and verified.get('kernel_sha256') == V142_KERNEL_SHA,
                'DW_BIND: explicit v142 dry-run binding required')
        bundle = verified.get('phase2_ramdisks', {})
        require(bundle.get('binding_kind') == 'dw-b2-static-receipts-v4'
                and bundle.get('device_run_allowed') is False
                and bundle.get('phase2_final_ready') is False,
                'DW_BIND: pinned non-final DW receipt bundle required')
    else:
        require(verified.get('kernel_sha256') != V142_KERNEL_SHA,
                'KERNEL: v142 requires --dry-run-v142')
    bundle = verified.get('phase2_ramdisks', {})
    profile = 'ms-dual' if variant.get('ms_guard') else 'base-var'
    source_sha256 = sha(ramdisk)
    receipt = phase2_receipt_for_source(bundle, profile, source_sha256)
    replacement = Path(receipt['path']).read_bytes()
    if verified.get('dw_b2_receipts_bound'):
        require(dw_audit.PINS.get(source_sha256) == sha(replacement),
                'DW_BIND: exact DW source/output digest pair required')
    validate_phase2_ramdisk_receipt(receipt, replacement, source_sha256, len(ramdisk))
    return replacement, {'artifact_kind': artifact_kind(verified),
                         'new_bb_in_ramdisk': True, 'bb_tc21_pair_verified': True,
                         'ramdisk_metadata_receipt_verified': True, 'phase2_final_ready': False,
                         'ramdisk_receipt_profile': profile,
                         'ramdisk_receipt_source_var_sha256': source_sha256}

def artifact_kind(verified):
    if verified.get('dry_run'):
        return 'dw-b2-var-v142-dry-run' if verified.get('dw_b2_receipts_bound') else 'tc21-only-v142-dry-run'
    return 'phase2-offline-candidate'

def pack(variant, kernel, verified, reference):
    validate_variant(variant)
    require(not variant.get('stage_ro'), 'PHASE2: frozen stage_ro profile excluded')
    require(sha(kernel) == verified.get('kernel_sha256'), 'KERNEL: pack input SHA-256 mismatch')
    source = PREP / 'm7-v139-ci-pkgs/imgs' / reference
    source_manifest = json.loads((source / 'manifest.json').read_text())
    image = (source / 'boot3.img').read_bytes()
    assert sha(image) == source_manifest['boot3_sha256']
    before = layout(image)
    assert before['sha1'] == image[576:596].hex() == source_manifest['android_sha1']
    entry = image[PAGE:PAGE + before['ks']]
    old_kernel_offset = int(source_manifest['kernel_data_offset'], 16)
    old_kernel = entry[old_kernel_offset:]
    assert sha(old_kernel) == source_manifest['kernel_sha256']
    assert len(old_kernel) == source_manifest['kernel_bytes']
    prefix = bytearray(entry[:old_kernel_offset])
    kernel_pa, _, rows = fxp.kernel_pa_from_entry(prefix, kernel)
    old_layout = parse_macho(old_kernel)
    new_layout = parse_macho(kernel)
    assert len(new_layout['segments']) == len(old_layout['segments']) == len(rows) == 8
    expected_old_rows = [(s['offset'], kernel_pa + s['address'] - old_layout['base'], s['file_size'], align(s['size'] - s['file_size'], 64)) for s in old_layout['segments']]
    assert expected_old_rows == rows
    row_blob = b''.join(struct.pack('<QQQQ', *row) for row in rows)
    table_at = unique(bytes(prefix), row_blob)
    new_rows = [(s['offset'], kernel_pa + s['address'] - new_layout['base'], s['file_size'], align(s['size'] - s['file_size'], 64)) for s in new_layout['segments']]
    for index, row in enumerate(new_rows):
        struct.pack_into('<QQQQ', prefix, table_at + 32 * index, *row)
    memory_layout = relocate_memory_layout(prefix, source_manifest, old_layout, new_layout, new_rows, kernel_pa)
    assert max(r[1] + r[2] + r[3] for r in new_rows) <= memory_layout['args_physical']
    addresses = fxp.derive_backboard_addresses(kernel, kernel_pa)
    pc, path_slot = fxp.find_path_slot(prefix)
    old_path = struct.unpack_from('<Q', prefix, path_slot)[0]
    if old_path != addresses['path_pa']:
        patched, path_info = fxp.patch_entry_prefix(bytes(prefix), kernel)
        prefix = bytearray(patched)
    else:
        fxp.verify_patched(prefix, kernel, kernel_pa)
        path_info = {'entry_literal_pc': pc, 'entry_literal_slot': path_slot, 'old_path_pa': old_path, 'new_path_pa': old_path, 'already_correct': True}
    validate_handoff(memory_layout['args_physical'], memory_layout['kernel_end'],
                     path_pa=addresses['path_pa'], format_pa=addresses['format_pa'])
    simulation = fxp.simulate_copy(kernel, kernel_pa, addresses['path_pa'])
    assert simulation['format_intact'] and simulation['format_after'] == 'DYLD_INSERT_LIBRARIES=%s'
    old_mode = fxp.derive_backboard_addresses(old_kernel, kernel_pa)['mode_pa']
    assert old_mode == int(source_manifest['backboardd']['mode_physical'], 16)
    relocated = [replace_literal(prefix, old_mode, addresses['mode_pa'], 'backboardd mode'),
                 replace_literal(prefix, kernel_pa + old_layout['entry'] - old_layout['base'], kernel_pa + new_layout['entry'] - new_layout['base'], 'kernel entry'),
                 replace_literal(prefix, int.from_bytes(bytes.fromhex(source_manifest['kernel_sha256'][:16]), 'little'), int.from_bytes(bytes.fromhex(verified['kernel_sha256'][:16]), 'little'), 'diagnostic kernel prefix')]
    new_ks = len(prefix) + len(kernel)
    assert new_ks <= PIN_KERNEL_MAX
    new_so = PAGE + align(new_ks, PAGE) + align(before['rs'], PAGE)
    relocated.append(replace_literal(prefix, SCRATCH + before['so'], SCRATCH + new_so, 'RAMDisk scratch source'))
    command = variant['cmdline'].encode('ascii')
    assert len(command) == variant['cmdline_bytes'] <= MAX_CMDLINE
    assert sha(command) == variant['cmdline_sha256']
    old_command = source_manifest['cmdline'].encode('ascii')
    cmd_at = unique(bytes(prefix), old_command + b'\0')
    args_at = cmd_at - 0x6c
    assert struct.unpack_from('<HH', prefix, args_at) == (2, 2)
    old_flags = struct.unpack_from('<Q', prefix, args_at + 0x170)[0]
    prefix[cmd_at:cmd_at + 256] = command + bytes(256 - len(command))
    assert struct.unpack_from('<Q', prefix, args_at + 0x170)[0] == old_flags
    m7_tokens = [t.split('=', 1)[1] for t in variant['cmdline'].split() if t.startswith('y35a_m7=')]
    assert len(m7_tokens) == 1
    m7 = int(m7_tokens[0], 16)
    assert m7 & (1 << 12) and m7 & (1 << 15)
    tc_size = source_manifest['trustcache_size']
    tc_at = unique(bytes(prefix), dual.HEADER)
    assert tc_at == old_kernel_offset - tc_size
    tc = bytes(prefix[tc_at:tc_at + tc_size])
    assert len(tc) == 44032 and sha(tc) == TC_SHA
    dual.validate_parent(tc)
    source_tc_sha = sha(tc)
    if variant.get('dual_tc21'):
        candidate = (PREP / 'v142-xc-real-d887b95c-dual-tc21' / dual.CANDIDATE_NAME).read_bytes()
        assert sha(candidate) == DUAL_SHA
        dual.validate_candidate(tc, candidate)
        prefix[tc_at:tc_at + tc_size] = candidate
        tc = candidate
    assert dict(dual.parse_tc21(tc))[dual.CTL_V17] == b'\x02\x00'
    assert dual.CTL_RECEIPT not in dict(dual.parse_tc21(tc))
    require(not variant.get('stage_ro'), 'PHASE2: frozen stage_ro profile needs a separately reviewed successor')
    tc = bind_phase2_tc21(tc, variant)
    validate_phase2_tc21(tc, variant)
    prefix[tc_at:tc_at + tc_size] = tc
    adt_size = source_manifest['adt_size']
    adt_at = old_kernel_offset - tc_size - align(adt_size, 16)
    adt = bytes(prefix[adt_at:adt_at + adt_size])
    assert sha(adt) == memory_layout['adt_sha256']
    assert struct.unpack_from('<I', prefix, 0x194)[0] == 0xb9000121
    rd_property_pa = struct.unpack_from('<I', prefix, 0x320)[0]
    rd_property = rd_property_pa - memory_layout['tree_physical']
    assert adt[rd_property - 36:rd_property] == b'RAMDisk' + bytes(25) + struct.pack('<I', 16)
    assert struct.unpack_from('<Q', adt, rd_property + 8)[0] == before['ss'] == source_manifest['ramdisk_size']
    assert struct.unpack_from('<Q', adt, rd_property)[0] == memory_layout['ramdisk_physical']
    new_entry = prefix + kernel
    struct.pack_into('<Q', new_entry, 0x10, new_ks)
    small_ramdisk = image[before['ro']:before['ro'] + before['rs']]
    ramdisk = image[before['so']:before['so'] + before['ss']]
    assert sha(ramdisk) == source_manifest['var_ramdisk_sha256']
    source_ramdisk_sha = sha(ramdisk)
    if variant.get('ms_guard'):
        receipt = json.loads((RUN_ROOT / 'ms-ramdisk-verification-v4.json').read_text())
        assert receipt['ok'] and receipt['existing_entries_preserved'] > 0
        assert receipt['source_var_sha256'] == source_ramdisk_sha
        ramdisk = Path(receipt['path']).read_bytes()
        assert sha(ramdisk) == receipt['sha256'] and len(ramdisk) == before['ss']
    ramdisk, phase2 = select_phase2_ramdisk(ramdisk, variant, verified)
    dt = image[before['do']:before['do'] + before['ds']]
    out_image = bytearray(image[:PAGE])
    struct.pack_into('<I', out_image, 8, new_ks)
    struct.pack_into('<I', out_image, 28, SCRATCH + new_so if before['ss'] else 0)
    for part in [new_entry, small_ramdisk, ramdisk]:
        out_image += part
        out_image += bytes(align(len(out_image), PAGE) - len(out_image))
    out_image += dt
    after = layout(out_image)
    out_image[576:596] = bytes.fromhex(after['sha1'])
    assert after['so'] == new_so
    assert out_image.count(tc) == 1
    assert out_image[PAGE + old_kernel_offset:PAGE + after['ks']] == kernel
    assert sha(out_image[after['so']:after['so'] + after['ss']]) == sha(ramdisk)
    assert ramdisk[1024:1026] == ramdisk[-1024:-1022] and ramdisk[1024:1026] in (b'H+', b'HX')
    assert out_image[after['do']:after['do'] + after['ds']] == dt
    rederived = fxp.verify_patched(new_entry, kernel, kernel_pa)
    assert rederived['value'] == addresses['format_pa'] + 25
    validate_handoff(memory_layout['args_physical'], memory_layout['kernel_end'],
                     path_pa=rederived['path_pa'], format_pa=rederived['format_pa'])
    validate_tc21(out_image, tc, PAGE + tc_at, old_kernel_offset)
    validate_variant(variant)
    directory = OUT / variant['name']
    write_path(directory).mkdir()
    dest = directory / 'boot3.img'
    with write_path(dest).open('xb') as stream:
        stream.write(out_image)
    dest.chmod(0o600)
    reread = dest.read_bytes()
    assert layout(reread)['sha1'] == reread[576:596].hex() == after['sha1']
    assert sha(reread) == sha(out_image)
    output = {
        'profile': variant['name'], 'variant_id': variant['id'], 'device_run_allowed': False,
        'dry_run': bool(verified.get('dry_run')), 'packer_release': 'v143',
        'packer_version': 4, **phase2,
        'kernel_source_release': 'v142' if verified.get('dry_run') else 'verified-input',
        'stage_ro': bool(variant.get('stage_ro')), 'probe': variant.get('probe'),
        'earlylog_requested': bool(variant.get('earlylog')),
        'earlylog_runtime_verified': False, 'silicon_markers_verified': False,
        'run_id': verified['run_id'], 'head_sha': verified['head_sha'],
        'kernel_sha256': verified['kernel_sha256'], 'kernel_bytes': len(kernel),
        'boot3_sha256': sha(reread), 'boot3_bytes': len(reread), 'android_boot_id_sha1': after['sha1'],
        'cmdline': command.decode(), 'cmdline_bytes': len(command), 'cmdline_sha256': sha(command),
        'cmdline_nul_in_slot': reread[PAGE + cmd_at + len(command)] == 0,
        'boot_flags': old_flags, 'm7_bit12': bool(m7 & (1 << 12)), 'm7_bit15': bool(m7 & (1 << 15)),
        'tc21_hits': 1, 'tc21_bytes': len(tc), 'tc21_sha256': sha(tc), 'ramdisk_sha256': sha(ramdisk),
        'tc21_source_sha256': source_tc_sha, 'tc21_region_absolute': [PAGE + tc_at, PAGE + tc_at + tc_size],
        'tc21_dual_slot': bool(variant.get('dual_tc21')), 'ctl_v17_preserved': dual.CTL_V17.hex(),
        'source_ramdisk_sha256': source_ramdisk_sha, 'ms_guard_added': bool(variant.get('ms_guard')),
        'adt_sha256': sha(adt), 'qcdt_sha256': sha(dt), 'ramdisk_property_pa': rd_property_pa,
        'android_second_addr': after['second_addr'], 'ramdisk_scratch_source': SCRATCH + new_so,
        'kernel_data_offset': old_kernel_offset, 'segment_table': new_rows,
        'memory_layout': memory_layout,
        'dynamic_entry': {**addresses, **path_info, 'copy_simulation': simulation, 'verified': rederived},
        'relocated_literals': relocated, 'source_boot3': str(source / 'boot3.img'),
        'source_boot3_sha256': sha(image), 'ok': True,
    }
    save(directory / 'manifest.json', output)
    print('PACK_OK', variant['id'], variant['name'], output['boot3_sha256'], 'cmdline=' + str(len(command)), flush=True)
    return output

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kernel-verification', type=Path, required=True)
    parser.add_argument('--execute-artifacts', type=Path, default=ROOT / 'inputs/execute-artifacts-v142.json')
    parser.add_argument('--ms-ramdisk-verification', type=Path, default=ROOT / 'inputs/ms-ramdisk-verification-v142.json')
    parser.add_argument('--dry-run-v142', action='store_true', help='pin the old v142 kernel; no v143 runtime claim')
    parser.add_argument('--bind-dw-b2-receipts', action='store_true',
                        help='explicit isolated extension: pin the three DW var images in a non-final v142 dry-run')
    parser.add_argument('--phase2-ramdisk-verification', type=Path,
                        help='new-BB receipts: schema 2 profiles indexed by source var SHA-256 (schema 1 exact-match supported); mandatory outside v142 dry-run')
    parser.add_argument('--run-dir', type=Path, default=RUN_ROOT,
                        help='fresh run directory inside the exclusive packer directory')
    args = parser.parse_args()
    verified = json.loads(args.kernel_verification.read_text())
    require(verified['ok'] is True, 'KERNEL: verification not successful')
    execution = json.loads(args.execute_artifacts.read_text())
    require(execution['run']['conclusion'] == 'success' and execution['run']['id'] == verified['run_id']
            and execution['run']['head_sha'] == verified['head_sha'], 'KERNEL: CI receipt mismatch')
    kernel = Path(verified['kernel_path']).read_bytes()
    require(sha(kernel) == verified['kernel_sha256'], 'KERNEL: SHA-256 mismatch')
    require(len(kernel) == verified['kernel_bytes'], 'KERNEL: byte length mismatch')
    if args.dry_run_v142:
        require(sha(kernel) == V142_KERNEL_SHA, 'KERNEL: v142 dry-run requires af010f91')
        if args.bind_dw_b2_receipts:
            require(args.phase2_ramdisk_verification is not None, 'DW_BIND: explicit receipts required')
        else:
            require(args.phase2_ramdisk_verification is None,
                    'PHASE2: dry-run preserves OLD BB; omit new-var receipts')
    else:
        require(not args.bind_dw_b2_receipts, 'DW_BIND: --dry-run-v142 required')
        require(sha(kernel) != V142_KERNEL_SHA, 'KERNEL: v142 requires --dry-run-v142')
        require(args.phase2_ramdisk_verification is not None,
                'PHASE2: --phase2-ramdisk-verification required for a new kernel')
    if args.phase2_ramdisk_verification is not None:
        bundle_bytes = args.phase2_ramdisk_verification.read_bytes()
        verified.update(phase2_ramdisks=json.loads(bundle_bytes),
                        phase2_ramdisk_receipt_source=str(args.phase2_ramdisk_verification.absolute()),
                        phase2_ramdisk_receipt_sha256=sha(bundle_bytes))
    verified.update(dry_run=args.dry_run_v142, device_run_allowed=False,
                    dw_b2_receipts_bound=args.bind_dw_b2_receipts,
                    phase2_final_ready=False, runtime_init_verified=False, target_execution_verified=False)
    assert sha((FX / 'fix_entry_path.py').read_bytes()) == '184e6b10d4485f87871e12328c46eda61fcf0b7b470dd3e1d8990a12d42dd617'
    all_items = variants()
    items = [item for item in all_items if not item.get('stage_ro')]
    excluded = [{'id': item['id'], 'reason': 'frozen stage_ro needs reviewed successor'}
                for item in all_items if item.get('stage_ro')]
    # Preflight the entire batch before creating any image or JSON receipt.
    run_dir = args.run_dir.absolute()
    write_path(run_dir)
    require(run_dir.parent.is_dir(), 'OUTPUT: parent directory must already exist')
    ms_receipt = json.loads(args.ms_ramdisk_verification.read_text())
    for item in items:
        reference = 'tc21-v139-audio-wdt100' if item['id'] == 'T1' else 'tc21-v139-rv5b-dtserial'
        source = PREP / 'm7-v139-ci-pkgs/imgs' / reference
        manifest = json.loads((source / 'manifest.json').read_text())
        # Existing reference entry copies __TEXT to the declared physical base.
        with (source / 'boot3.img').open('rb') as stream:
            entry_head = stream.read(PAGE + 0x1000)[PAGE:]
        kernel_pa, _, _ = fxp.kernel_pa_from_entry(entry_head, kernel)
        validate_handoff(BOOT_ARGS_PA, kernel_copy_end(parse_macho(kernel), kernel_pa))
        data = (source / 'boot3.img').read_bytes()
        require(sha(data) == manifest['boot3_sha256'], 'SOURCE: boot image changed')
        domains = layout(data)
        ramdisk = data[domains['so']:domains['so'] + domains['ss']]
        require(sha(ramdisk) == manifest['var_ramdisk_sha256'], 'SOURCE: var changed')
        parent_tc = data[PAGE:PAGE + domains['ks']]
        tc_at = unique(parent_tc, dual.HEADER)
        parent_tc = parent_tc[tc_at:tc_at + dual.SIZE]
        dual.validate_parent(parent_tc)
        tc = parent_tc
        if item.get('dual_tc21'):
            tc = (PREP / 'v142-xc-real-d887b95c-dual-tc21' / dual.CANDIDATE_NAME).read_bytes()
            dual.validate_candidate(parent_tc, tc)
        validate_phase2_tc21(bind_phase2_tc21(tc, item), item)
        if item.get('ms_guard'):
            require(ms_receipt.get('ok') is True and ms_receipt.get('existing_entries_preserved', 0) > 0
                    and ms_receipt.get('source_var_sha256') == sha(ramdisk), 'SOURCE: MS receipt mismatch')
            ramdisk = Path(ms_receipt['path']).read_bytes()
            require(sha(ramdisk) == ms_receipt['sha256'] and len(ramdisk) == domains['ss'],
                    'SOURCE: MS ramdisk changed')
        select_phase2_ramdisk(ramdisk, item, verified)
    run_dir.mkdir()
    global_run(run_dir)
    OUT.mkdir()
    save(RUN_ROOT / 'kernel-verification-v4.json', verified)
    save(RUN_ROOT / 'ms-ramdisk-verification-v4.json', ms_receipt)
    save(RUN_ROOT / 'v143-variants-v4.json', {'schema_version': 1, 'dry_run': args.dry_run_v142,
         'device_run_allowed': False, 'boot_args_pa': BOOT_ARGS_PA,
         'minimum_headroom_bytes': MIN_HEADROOM, 'maximum_cmdline_bytes': MAX_CMDLINE,
         'variants': items, 'excluded_variants': excluded})
    summary = [pack(v, kernel, verified, 'tc21-v139-audio-wdt100' if v['id'] == 'T1' else 'tc21-v139-rv5b-dtserial') for v in items]
    save(RUN_ROOT / 'verify-v143-v4-images.json', {'ok': True, 'dry_run': args.dry_run_v142,
         'artifact_kind': artifact_kind(verified),
         'phase2_final_ready': False, 'device_run_allowed': False, 'images': summary})

def global_run(run_dir):
    global RUN_ROOT, OUT
    RUN_ROOT = run_dir
    OUT = RUN_ROOT / 'images'

if __name__ == '__main__':
    main()
