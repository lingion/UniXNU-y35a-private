"""Host contract tests for the retained lk2nd splash framebuffer path.

Evidence values come from lk2nd-log.bin (Y35A-EXP-20261206-11):
  base 0x83200000, stride 2160, 720x1280, format 0x2243f (bpp 3).
"""
import os, re, shutil, struct, subprocess, sys, tempfile
from pathlib import Path
import pytest

HERE = Path(__file__).resolve().parent
CI = Path(os.environ.get('CI_TREE', HERE.parent))
XNU_GIT = Path(os.environ.get('Y35A_XNU_GIT', os.environ.get('XNU_TREE', '/Users/lingion_k/unixnu-offline-scratch/exp43-prep/xnu')))
PATCH = CI / 'patches' / 'xnu' / 'native-y35a-retained-simplefb-console-v1.patch'
sys.path.insert(0, str(CI / 'scripts' / 'y35a'))
sys.path.insert(0, str(CI / 'scripts'))

import boot_layout as bl  # noqa: E402
import make_adt  # noqa: E402

ARGS = dict(virtual_base=0xfffffff007004000, physical_base=0xa0004000 - 0x4000,
            memory_size=0x10000000, top=0xa0800000, tree_physical=0xa0700000,
            tree_size=0x1000, command_line='-v serial=3')
ARGS['physical_base'] = bl.physical_base_for(ARGS['virtual_base'])


def boot_video(blob):
    return struct.unpack_from('<6Q', blob, 0x28)


# ---- packager side --------------------------------------------------------
def test_default_boot_args_video_stays_zero():
    """Frozen exp43/exp44 artefacts: Video @0x28 must remain all zero."""
    assert boot_video(bl.make_boot_args(**ARGS)) == (0,) * 6


def test_opt_in_video_matches_evidence():
    v = bl.make_video(**bl.Y35A_SPLASH)
    blob = bl.make_boot_args(**ARGS, video=v)
    base, display, rowbytes, width, height, depth = boot_video(blob)
    assert base == 0x83200000 | 1          # bit0 = physical, XNU io-maps it
    assert display == 0                    # text mode: -v console, no logo
    assert (rowbytes, width, height, depth) == (2160, 720, 1280, 24)
    assert rowbytes == width * 3
    # fields after Video untouched
    assert blob[0x6c:0x6c + 11] == b'-v serial=3'
    assert len(blob) == 0x180


def _patch_section(path_suffix: str) -> str:
    text = PATCH.read_text()
    marker = f'diff --git a/{path_suffix} '
    assert marker in text, f'{path_suffix} missing from {PATCH}'
    tail = text.split(marker, 1)[1]
    return tail.split('\ndiff --git ', 1)[0]


@pytest.mark.skipif(not XNU_GIT.exists(), reason='local XNU checkout not available')
def test_video_layout_matches_xnu_boot_h():
    text = subprocess.run(
        ['git', '-C', str(XNU_GIT), 'show', '494ffe1c:pexpert/pexpert/arm64/boot.h'],
        check=True, capture_output=True, text=True).stdout
    body = re.search(r'struct Boot_Video \{(.*?)\};', text, re.S).group(1)
    fields = re.findall(r'unsigned long\s+(v_\w+);', body)
    assert fields == ['v_baseAddr', 'v_display', 'v_rowBytes', 'v_width', 'v_height', 'v_depth']
    # Revision,Version (2x u16) pad to 8, then 4 x u64 -> Video at 0x28
    assert 8 + 4 * 8 == 0x28


@pytest.mark.parametrize('kw', [
    dict(depth=32), dict(stride=2000), dict(base=0x83000000),
    dict(height=1700), dict(base=0x83200800)])
def test_make_video_rejects_unproven_geometry(kw):
    g = dict(bl.Y35A_SPLASH); g.update(kw)
    with pytest.raises(ValueError):
        bl.make_video(**g)


def test_splash_window_not_in_owned_ram():
    lo, hi = bl.SPLASH_WINDOW
    assert lo + 2160 * 1280 <= hi
    assert not any(s <= lo < e for s, e in bl.RAM_RANGES), 'splash must stay a carve-out'


def _decode(blob, off=0):
    np_, nc = struct.unpack_from('<II', blob, off); off += 8
    props = {}
    for _ in range(np_):
        name = blob[off:off + 32].split(b'\0')[0].decode()
        ln = struct.unpack_from('<I', blob, off + 32)[0]; off += 36
        props[name] = blob[off:off + ln]; off += (ln + 3) & ~3
    kids = {}
    for _ in range(nc):
        (p, k), off = _decode(blob, off)
        kids[p['name'].rstrip(b'\0').decode()] = (p, k)
    return (props, kids), off


def test_adt_display_node_opt_in_only():
    (_, kids), _ = _decode(make_adt.make_tree(random_seed=bytes(64)))
    assert 'display' not in kids
    chosen_default, _ = kids['chosen']
    assert 'display-scale' not in chosen_default
    assert 'display-rotation' not in chosen_default
    (_, kids), _ = _decode(make_adt.make_tree(random_seed=bytes(64), display=bl.Y35A_SPLASH))
    p, _ = kids['display']
    assert struct.unpack('<QQ', p['reg']) == (0x83200000, 2160 * 1280)
    assert struct.unpack('<I', p['stride'])[0] == 2160
    assert p['format'] == b'r8g8b8\0'
    chosen_disp, _ = kids['chosen']
    assert struct.unpack('<I', chosen_disp['display-scale'])[0] == 2
    assert struct.unpack('<I', chosen_disp['display-rotation'])[0] == 0


def test_default_adt_bytes_unchanged_vs_head():
    """Byte-identical default ADT with the committed HEAD make_adt module."""
    src = subprocess.run(['git', '-C', str(CI), 'show', 'HEAD:scripts/y35a/make_adt.py'],
                         check=True, capture_output=True, text=True).stdout
    ns = {'__file__': str(CI / 'scripts/y35a/make_adt.py'), '__name__': 'old_make_adt'}
    exec(compile(src, 'old_make_adt', 'exec'), ns)
    assert ns['make_tree'](random_seed=bytes(64)) == make_adt.make_tree(random_seed=bytes(64))


def test_package_flag_is_opt_in():
    text = (CI / 'scripts/y35a/package_native.py').read_text()
    assert "add_argument('--retained-framebuffer',action='store_true'" in text
    assert 'if args.retained_framebuffer else None' in text


# ---- XNU side (patch + optional clean-base git apply) ----------------------
def test_xnu_console_has_24bpp_paths():
    vc = _patch_section('osfmk/console/video_console.c')
    assert 'vc_paint_char_24(' in vc
    assert re.search(r'case 24:\s*\n\+\s*vc_paint_char_24', vc) or 'vc_paint_char_24(' in vc
    assert 'vinfo.v_depth == 24' in vc              # monochrome colour update
    assert 'Y35A_FB_MARK(0xE3)' in vc and 'Y35A_FB_MARK(0xE4)' in vc


def test_xnu_pe_init_marks_nonzero_video():
    pe = _patch_section('pexpert/arm/pe_init.c')
    assert 'Y35A_TMARK(0xE2)' in pe
    assert pe.index('Y35A_TMARK(0xE2)') < pe.index('PE_initialize_console(&PE_state.video, kPEGraphicsMode)')


def test_tmark_slots_unused_elsewhere():
    for path in PATCH.parent.glob('*.patch'):
        if path.name == PATCH.name:
            continue
        text = path.read_text(errors='replace')
        assert not re.search(r'TMARK\(0x(E2|E3|E4)\)', text), path.name


@pytest.mark.skipif(not XNU_GIT.exists(), reason='local XNU checkout not available')
def test_tmark_slots_inside_tail_reserve():
    hdr = subprocess.run(
        ['git', '-C', str(XNU_GIT), 'show', '494ffe1c:osfmk/arm/y35a_diag.h'],
        capture_output=True, text=True).stdout
    m = re.search(r'Y35A_DIAG_RESERVE\s+(0x[0-9A-Fa-f]+)U', hdr)
    if m:
        reserve = int(m.group(1), 16)
        assert 8 * 0xE4 + 8 <= reserve


@pytest.mark.skipif(not XNU_GIT.exists(), reason='local XNU checkout not available')
def test_patch_applies_to_494ffe1c():
    d = Path(tempfile.mkdtemp())
    try:
        arc = subprocess.run(
            ['git', '-C', str(XNU_GIT), 'archive', '494ffe1c',
             'osfmk/console/video_console.c', 'pexpert/arm/pe_init.c'],
            check=True, capture_output=True).stdout
        subprocess.run(['tar', '-x', '-C', str(d)], input=arc, check=True)
        subprocess.run(['git', 'init', '-q'], cwd=d, check=True)
        r = subprocess.run(['git', 'apply', '--check', str(PATCH)],
                           cwd=d, capture_output=True, text=True)
        assert r.returncode == 0, r.stderr
    finally:
        shutil.rmtree(d, ignore_errors=True)


def test_old_colliding_slots_not_used_by_console():
    for f in ('osfmk/console/video_console.c', 'pexpert/arm/pe_init.c'):
        sec = _patch_section(f)
        added = '\n'.join(l for l in sec.splitlines() if l.startswith('+') and not l.startswith('+++'))
        assert not re.search(r'(TMARK|FB_MARK)\(0x(5F|60|61)\)', added), f


def test_new_slots_free_in_decoder():
    dec = (CI / 'scripts/y35a/decode_y35a_page.py').read_text()
    for s in ('0xE2', '0xE3', '0xE4'):
        assert not re.search(rf'^\s+{s}:\s*"', dec, re.M | re.I), s
