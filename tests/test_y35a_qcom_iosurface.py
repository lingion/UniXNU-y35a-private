"""W10-3: QcomIOSurface (IOCoreSurfaceRoot, TMARK 0xED) integration contract."""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
SURF = ROOT / 'drivers/QcomIOSurface'
ROOT_CPP = (SURF / 'NativeIOSurfaceRoot.cpp').read_text()
DISPLAY_DIR = ROOT / 'drivers/QcomDisplay'
P0009 = ROOT / 'patches/arm-driver-4903/0009-qcom-iosurface-personality.patch'


def test_display_has_no_iosurface_include_coupling():
    for f in DISPLAY_DIR.rglob('*'):
        if f.suffix in ('.cpp', '.h', '.hpp'):
            text = f.read_text()
            assert not re.search(r'#\s*include\s*[<"][^>"]*(QcomIOSurface|IOSurfaceCore|NativeIOSurfaceRoot)', text), f


def test_resolver_bridge_is_weak_and_registered_in_start_stop():
    assert 'native_display_set_surface_resolver' in ROOT_CPP
    assert '__attribute__((weak_import))' in ROOT_CPP
    assert ROOT_CPP.count('registerDisplayResolver(') >= 3  # def + start + stop
    assert 'registerDisplayResolver(nullptr);' in ROOT_CPP
    assert 'registerDisplayResolver(this);' in ROOT_CPP


def test_personality_patch_0009():
    text = P0009.read_text()
    assert 'XNU_NATIVE_IOSURFACE' in text
    assert "'IOClass'         = QcomIOSurfaceRoot;" in text
    assert "'IOMatchCategory' = IOCoreSurfaceRoot;" in text


def test_started_symbol_exported():
    assert 'volatile uint32_t native_iosurface_started' in ROOT_CPP


def test_w34_selectors_dispatched():
    for sel in ('kSelSetYCbCrMatrix', 'kSelIsTiled', 'kSelSetBulkAttachments'):
        assert f'case {sel}' in ROOT_CPP, sel
    assert 'a->scalarOutput[0] = 0;' in ROOT_CPP


def test_setvalues_handles_osarray_payload():
    body = ROOT_CPP.split('QcomIOSurfaceRoot::setValuesLocked', 1)[1].split('copyValuesLocked', 1)[0]
    assert 'OSDynamicCast(OSArray, o)' in body
    assert 'OSDynamicCast(OSString, arr->getObject(1))' in body
    assert 'OSDynamicCast(OSDictionary, arr->getObject(0))' in body
    assert 'count == 2' in body and 'count == 1' in body
    assert 'OSDynamicCast(OSDictionary, o)' in body  # legacy dictionary path kept


def test_reject_log_distinguishes_selector_from_shape():
    assert 'ErrSelector ? "selector" : "shape"' in ROOT_CPP
    assert 'reason=%s' in ROOT_CPP


def test_sel_0x21_kernel_owned_lookup_fallback():
    # sel 0x21: strict idFromPort first; on failure fall back to raw id only when
    # a live kernel-owned surface has exactly that id (backboardd default layer).
    body = ROOT_CPP.split('case kSelLookupFromMachPort', 1)[1].split('case kSelLock', 1)[0]
    assert 'idFromPort(tok, &id)' in body
    assert 'isKernelOwned(tok)' in body
    assert 'return toIOReturn(e);' in body  # non-kernel-owned failures stay strict
    assert 'id = tok;' in body  # kernel-owned raw-id acceptance


def test_is_kernel_owned_declared_strict_cpp11():
    header = (SURF / 'IOSurfaceCore.h').read_text()
    assert 'bool isKernelOwned(uint32_t id) const' in header
    assert 's && s->kernelOwned' in header
    # idFromPort stays strict: only issued tokens (port match) resolve.
    assert 's->port != tok' in header and 'return ErrUnknown;' in header


def test_pid_logged_on_new_user_client_and_selectors():
    assert '#include <sys/proc.h>' in ROOT_CPP
    assert 'proc_selfpid' in ROOT_CPP
    assert 'Y35A-IOSURF: newUserClient type=%u pid=%d rc=0' in ROOT_CPP
    assert 'Y35A-IOSURF: sel=0x%x in0=%u rc=0x%x out=%u pid=%d' in ROOT_CPP
    assert 'Y35A-IOSURF: reject sel=0x%x' in ROOT_CPP
    # pid reads happen after the gate unlock, matching NativeDisplay's pattern.
    assert ROOT_CPP.count('proc_selfpid()') >= 4
    pid_read = ROOT_CPP.index('const int pid = proc_selfpid();')
    assert ROOT_CPP.index('IOLockUnlock(owner_->gate());') < pid_read


def test_w36b3_bounded_create_lock_resolve_diagnostics():
    # create (sel=0 path): first-16 budget, phys from the descriptor, null bmd guarded.
    assert ('Y35A-IOSURF: create id=%u w=%u h=%u bpr=%u bytes=%u fourcc=0x%x '
            'planes=%u phys=0x%llx pid=%d') in ROOT_CPP
    assert 'kCreateLogBudget = 16' in ROOT_CPP
    assert 'bmd->getPhysicalSegment(0, nullptr)' in ROOT_CPP
    assert 'if (!bmd) return 0;' in ROOT_CPP
    # lock/unlock: shared budget of 24 calls total.
    assert 'Y35A-IOSURF: lock id=%u opt=0x%x seed=%u locks=%u pid=%d' in ROOT_CPP
    assert 'Y35A-IOSURF: unlock id=%u opt=0x%x seed=%u locks=%u pid=%d' in ROOT_CPP
    assert 'kLockLogBudget = 24' in ROOT_CPP
    assert ROOT_CPP.count('lockLogDue(') >= 3  # def + lock + unlock
    # resolve: once per id (<16) or on seed change, 24 lines max.
    assert ('Y35A-IOSURF: resolve id=%u w=%u h=%u bpr=%u fourcc=0x%x seed=%u locks=%u '
            'phys=0x%llx') in ROOT_CPP
    assert 'kResolveLogBudget = 24' in ROOT_CPP and 'kResolveIdSlots = 16' in ROOT_CPP
    assert 'gResolveSeed[id] != s->seed' in ROOT_CPP
    # existing behaviour intact: BGRA/4-byte gate still decides resolution.
    assert 's->pixelFormat == kFourccBGRA && s->bytesPerElement == 4' in ROOT_CPP


def test_m7_v38_secondary_budgets_and_named_create_budget():
    # M7 v38: the "sel=" line uses the named create budget, not a literal 16.
    assert "if (n < 16)" not in ROOT_CPP
    sel_line = ROOT_CPP.index('IOLog("Y35A-IOSURF: sel=0x%x in0=%u rc=0x%x out=%u pid=%d\\n"')
    assert ROOT_CPP.rindex("if (n < kCreateLogBudget)", 0, sel_line) < sel_line
    # Secondary budgets are small, named and separate from the primary ones.
    assert "constexpr uint32_t kSbMinId = 20;" in ROOT_CPP
    assert "constexpr uint32_t kSbCreateLogBudget = 16;" in ROOT_CPP
    assert "constexpr uint32_t kSbLockLogBudget = 16;" in ROOT_CPP
    assert "constexpr int kSbPid = 35;" in ROOT_CPP
    # create: the snapshot is taken for the first 16 creates of id >= 20 even
    # after the primary budget is spent.
    # (M7 v39 appends the backboardd term to the same condition.)
    assert "if (createLogDue() || sbCreateLogDue(nid) || bbCreateLogDue()) {" in ROOT_CPP
    assert "if (id < kSbMinId || gSbCreateLog >= kSbCreateLogBudget) return false;" in ROOT_CPP
    # lock/unlock: primary 24 first, then SpringBoard (pid 35) or id >= 20,
    # at most 16 more lines; both call sites pass the surface id.
    assert ROOT_CPP.count("if (lockLogDue(id)) {") == 2
    assert "lockLogDue()" not in ROOT_CPP.replace("lockLogDue(id)", "")
    assert "const bool sb = proc_selfpid() == kSbPid || id >= kSbMinId;" in ROOT_CPP
    assert "if (!sb || gSbLockLog >= kSbLockLogBudget) return false;" in ROOT_CPP
    # Primary budgets are unchanged.
    assert "kCreateLogBudget = 16" in ROOT_CPP and "kLockLogBudget = 24" in ROOT_CPP
    # The create_kernel line reads the same named budget.
    ck = ROOT_CPP.split("qcom_iosurface_create_kernel", 1)[1].split("// --- user client", 1)[0]
    assert "if (n < kCreateLogBudget)" in ck


def test_m7_v39_backboardd_budgets():
    # M7 v39: pid 36 (backboardd) has its own budgets, apart from the primary
    # ones and the SpringBoard ones, which stay as v38 left them.
    assert "constexpr int kBBPid = 36;" in ROOT_CPP
    assert "constexpr int kSbPid = 35;" in ROOT_CPP
    assert "constexpr uint32_t kBBCreateLogBudget = 12;" in ROOT_CPP
    assert "constexpr uint32_t kBBRejectLogBudget = 12;" in ROOT_CPP
    assert "constexpr uint32_t kBBLockLogBudget = 64;" in ROOT_CPP  # v40 raised it from 24
    assert "constexpr uint32_t kBBBulkLogBudget = 12;" in ROOT_CPP
    assert "kCreateLogBudget = 16" in ROOT_CPP and "kLockLogBudget = 24" in ROOT_CPP
    assert "kSbCreateLogBudget = 16" in ROOT_CPP and "kSbLockLogBudget = 16" in ROOT_CPP
    # create: every create by pid 36 is snapshotted, whatever the surface id.
    assert "bool bbCreateLogDue() { return proc_selfpid() == kBBPid && gBBCreateLog++ < kBBCreateLogBudget; }" in ROOT_CPP
    assert "if (createLogDue() || sbCreateLogDue(nid) || bbCreateLogDue()) {" in ROOT_CPP
    # lock/unlock: pid 36 is tested before the primary budget, so its lines
    # never depend on the surface id or on what other processes have logged.
    lock = ROOT_CPP.split("bool lockLogDue(uint32_t id) {", 1)[1].split("bool takeLockSnap", 1)[0]
    bb_at = lock.index("proc_selfpid() == kBBPid && gBBLockLog < kBBLockLogBudget")
    primary_at = lock.index("gLockLog++ < kLockLogBudget")
    assert bb_at < primary_at
    assert "++gBBLockLog;" in lock and "gBBLockLine = true;" in lock
    assert "if (!sb || gSbLockLog >= kSbLockLogBudget) return false;" in lock
    assert ROOT_CPP.count("if (lockLogDue(id)) {") == 2
    # both branches copy the cumulative count and the protection word only for
    # a pid 36 line; the word comes from sharedInfo + 0x28 with a null guard.
    assert ROOT_CPP.count("gLockSnap.bb = bb;") == 2
    assert ROOT_CPP.count("gLockSnap.total = bb ? bbLockTotal(id) : 0;") == 2
    assert ROOT_CPP.count("gLockSnap.prot = bb ? bbSurfaceProt(") == 2
    assert "s && s->kva ? get64(s->kva + s->infoOffset + info::protection) : 0ULL" in ROOT_CPP
    core = (SURF / 'IOSurfaceCore.h').read_text()
    assert "constexpr uint32_t protection = 0x28;" in core
    assert "return ++gBBLockTotal[i];" in ROOT_CPP
    # v40 appends tid=0x%llx to the end of the same line.
    assert ('IOLog("Y35A-IOSURF: %s id=%u opt=0x%x seed=%u locks=%u pid=%d total=%u prot=0x%llx '
            'tid=0x%llx\\n",'
            '\n          l.isUnlock ? "unlock" : "lock"') in ROOT_CPP
    # selector 0x1a: the request pair and the stored pair are copied under the
    # gate and printed after the unlock.
    bulk = ROOT_CPP.split("case kSelSetBulkAttachments: {", 1)[1].split("case kSelCreateMachPort", 1)[0]
    assert bulk.index("const bool bbBulk = bbBulkLogDue();") < bulk.index("setBulkAttachments(in, inLen)")
    assert bulk.index("setBulkAttachments(in, inLen)") < bulk.index("if (bbBulk) fillBulkSnap(in, inLen, id,")
    assert "++gBBBulkLog;" in ROOT_CPP
    assert "bool bbBulkLogDue() { return proc_selfpid() == kBBPid && gBBBulkLog < kBBBulkLogBudget; }" in ROOT_CPP
    assert 'IOLog("Y35A-IOSURF: bulk id=%u mask=0x%llx in=%u,%u stored=%u,%u pid=%d\\n"' in ROOT_CPP
    ext = ROOT_CPP.split('QcomIOSurfaceUserClient::externalMethod', 1)[1]
    unlock_at = ext.index('IOLockUnlock(owner_->gate());')
    assert ext.index("takeBulkSnap(&bsnap)") < unlock_at < ext.index("logBulkSnap(bsnap, pid)")
    # reject: every failed call of pid 36 is logged, apart from the reject budget.
    assert "bool bbRejectLogDue() { return proc_selfpid() == kBBPid && gBBRejectLog++ < kBBRejectLogBudget; }" in ROOT_CPP
    assert ROOT_CPP.count("rejLogDue() || bbRejectLogDue()") == 4
    # every IOLog of the new lines still sits after the gate release.
    assert ext.index("logBulkSnap(bsnap, pid)") > unlock_at
    assert ext.index("logLockSnap(lsnap, pid)") > unlock_at


def test_m7_v40_thread_id_and_page_surface_pixel_probe():
    # M7 v40: the pid 36 lock lines carry the thread id, the lock budget covers
    # the pairs past the first frames, and the page render unlock of pid 36
    # samples the page surfaces, all still bounded and still logged after the
    # gate. No IOSurface decision changes.
    assert "constexpr uint32_t kBBPxProbeBudget = 12;" in ROOT_CPP
    assert "constexpr uint32_t kBBLockLogBudget = 64;" in ROOT_CPP
    # thread id: kern/thread.h declares current_thread and thread_tid against
    # the thread_t IOLib.h already uses; no hand-written redeclaration.
    assert ROOT_CPP.count("#include <kern/thread.h>") == 1
    # one call; a comment mentions it; it is never redeclared in the driver.
    assert ROOT_CPP.count("thread_tid(") == 2
    assert "uint64_t bbThreadTid() { return thread_tid(current_thread()); }" in ROOT_CPP
    assert not re.search(r'thread_tid\s*\(\s*thread_t', ROOT_CPP)
    assert "uint64_t bbThreadTid() { return thread_tid(current_thread()); }" in ROOT_CPP
    assert "uint64_t tid;" in ROOT_CPP
    assert ROOT_CPP.count("gLockSnap.tid = bb ? bbThreadTid() : 0;") == 2
    assert ('IOLog("Y35A-IOSURF: %s id=%u opt=0x%x seed=%u locks=%u pid=%d total=%u prot=0x%llx '
            'tid=0x%llx\\n",') in ROOT_CPP
    # the probe is gated on pid 36, page surfaces 1..3, the render unlock (opt 0)
    # and its own budget, and it samples after the unlock reply was built.
    unlock_branch = ROOT_CPP.split("      put32(out, seed);", 1)[1].split("      return kIOReturnSuccess;", 1)[0]
    assert ("if (proc_selfpid() == kBBPid && (id == 1 || id == 2 || id == 3) && opts == 0 &&\n"
            "          gBBPxProbeLog < kBBPxProbeBudget)") in unlock_branch
    assert "fillPxSnap(id, seed, owner_->tableLocked().find(id));" in unlock_branch
    fill = ROOT_CPP.split("void fillPxSnap(", 1)[1].split("bool takePxSnap", 1)[0]
    # a surface without backing is still reported (all zeros), never dropped.
    assert fill.index("gPxSnap.valid = true;") < fill.index("if (s && s->kva && s->bytesPerElement == 4")
    assert not re.search(r'gPxSnap\.valid\s*=\s*false;', fill)  # takePxSnap clears, not fill
    # every read is guarded: 32-bit elements, non-zero size, a row of at least
    # width * 4, and the image inside mapBytes before any pixel is touched.
    assert ("if (s && s->kva && s->bytesPerElement == 4 && s->width > 0 && s->height > 0 &&\n"
            "      s->bytesPerRow >= uint64_t(s->width) * 4 &&\n"
            "      uint64_t(s->height) * s->bytesPerRow <= s->mapBytes) {") in fill
    assert fill.index("s->mapBytes) {") < fill.index("reinterpret_cast<const uint32_t *>(s->kva)")
    assert "gPxSnap.pxQ1 = px[(s->height / 4) * stride + s->width / 2] & 0xffffffu;" in fill
    assert "gPxSnap.pxMid = px[(s->height / 2) * stride + s->width / 2] & 0xffffffu;" in fill
    assert "const uint32_t v = row[x] & 0xffffffu;" in fill
    assert "++gBBPxProbeLog;" in fill
    assert "gPxSnap.tid = bbThreadTid();" in fill
    assert ("IOLog(\"Y35A-IOSURF: PxProbe id=%u seed=%u fullNz=%u sum=%08x first=%u,%u:%06x "
            "pxQ1=%06x \"") in ROOT_CPP
    assert '"pxMid=%06x tid=0x%llx' in ROOT_CPP
    ext = ROOT_CPP.split('QcomIOSurfaceUserClient::externalMethod', 1)[1]
    unlock_at = ext.index('IOLockUnlock(owner_->gate());')
    assert ext.index("takePxSnap(&psnap)") < unlock_at < ext.index("logPxSnap(psnap)")


def test_w99_pxprobe_geometry_diagnostics():
    # W99: fillPxSnap now records surface geometry unconditionally, before the
    # scan gate runs, so a fullNz=0 PxProbe line can be told apart from a
    # geometry-gate rejection (zero w/h, wrong bytesPerElement, no kva yet,
    # or an undersized mapBytes) versus a scan that genuinely found no
    # non-zero pixels.
    fill = ROOT_CPP.split("void fillPxSnap(", 1)[1].split("bool takePxSnap", 1)[0]
    geom_set = fill.split("gPxSnap.pxQ1 = gPxSnap.pxMid = 0;", 1)[1].split(
        "if (s && s->kva", 1)[0]
    assert "gPxSnap.gW = s ? s->width : 0;" in geom_set
    assert "gPxSnap.gH = s ? s->height : 0;" in geom_set
    assert "gPxSnap.gBpe = s ? s->bytesPerElement : 0;" in geom_set
    assert "gPxSnap.gBpr = s ? s->bytesPerRow : 0;" in geom_set
    assert "gPxSnap.gHasKva = (s && s->kva) ? 1u : 0u;" in geom_set
    assert "gPxSnap.gPlaneCount = s ? s->planeCount : 0;" in geom_set
    assert "gPxSnap.gMapBytes = s ? s->mapBytes : 0;" in geom_set
    # the geometry fields are set before the scan gate, not inside it.
    assert fill.index("gPxSnap.gMapBytes") < fill.index("if (s && s->kva")
    # PxSnap carries the new fields and logPxSnap prints them after tid.
    assert ("uint32_t gW, gH, gBpe, gBpr, gHasKva, gPlaneCount;") in ROOT_CPP
    assert "uint64_t gMapBytes;" in ROOT_CPP
    assert ("\"pxMid=%06x tid=0x%llx geom w=%u h=%u bpe=%u bpr=%u hasKva=%u "
            "planes=%u mapBytes=%llu\\n\",") in ROOT_CPP
    assert ("p.gHasKva, p.gPlaneCount, static_cast<unsigned long long>(p.gMapBytes));") in ROOT_CPP


# M7 v41: the XNU user backtrace entry point (patches/xnu/native-y35a-cur-bt-v1.patch).
CBT_DECL = ('extern "C" void y35a_log_cur_bt(const char *tag, uint32_t a, uint32_t b)\n'
            '    __attribute__((weak_import));')
CBT_CALL = 'if (&y35a_log_cur_bt != nullptr) y35a_log_cur_bt('


def test_m7_v41_backtrace_extern_is_weak_and_checked():
    # The DisplayBundle archive is force-loaded into XNU, so a plain undefined
    # extern would fail the kext link in a kernel without patch 89. The weak
    # reference resolves to null there, and every call site tests it.
    assert ROOT_CPP.count(CBT_DECL) == 1
    assert ROOT_CPP.count('y35a_log_cur_bt(') == 3  # 1 declaration + 2 calls
    assert ROOT_CPP.count(CBT_CALL) == 2


def test_m7_v41_backboardd_lock_backtraces_are_bounded_and_logged_after_unlock():
    # The first kBBLck0BtBudget lock (opts 0) and kBBLck1BtBudget lock (opts 1)
    # calls of pid 36 on page surfaces 1..3, each after the gate release.
    assert 'constexpr uint32_t kBBLck0BtBudget = 3;' in ROOT_CPP
    assert 'constexpr uint32_t kBBLck1BtBudget = 3;' in ROOT_CPP
    assert 'uint32_t gBBLck0Bt = 0;' in ROOT_CPP
    assert 'uint32_t gBBLck1Bt = 0;' in ROOT_CPP
    ext = ROOT_CPP.split('QcomIOSurfaceUserClient::externalMethod', 1)[1]
    unlock_at = ext.index('IOLockUnlock(owner_->gate());')
    bt_at = ext.index('if (r == kIOReturnSuccess && selector == kSelLock && proc_selfpid() == kBBPid &&')
    assert unlock_at < bt_at
    block = ext[bt_at:].split('\n  }\n', 1)[0]
    # the two inputs are read only once the 8-byte lock input is known to fit,
    # from the caller's structureInput the shape check already bounded (the
    # scratch copy is not named in this scope).
    assert 'inLen >= 8) {' in block
    # structureInput is a void pointer in the kernel SDK; cast it once.
    assert 'const uint8_t *bin = static_cast<const uint8_t *>(a->structureInput);' in block
    assert 'const uint32_t bid = get32(bin), bopts = get32(bin + 4);' in block
    assert 'const bool page = bid == 1 || bid == 2 || bid == 3;' in block
    assert ('if (page && bopts == 0 && __atomic_fetch_add(&gBBLck0Bt, 1, __ATOMIC_RELAXED) '
            '< kBBLck0BtBudget) {') in block
    assert 'y35a_log_cur_bt("lck0", bid, bopts);' in block
    assert ('if (page && bopts == 1 && __atomic_fetch_add(&gBBLck1Bt, 1, __ATOMIC_RELAXED) '
            '< kBBLck1BtBudget) {') in block
    assert 'y35a_log_cur_bt("lck1", bid, bopts);' in block
    # neither selector nor lock result changes: the block returns nothing and
    # writes no output.
    assert 'return' not in block and 'put32' not in block
    # the lock line itself (v40) still precedes the backtrace decision.
    assert ext.index('if (haveLock) logLockSnap(lsnap, pid);') < bt_at


def test_m7_v41_springboard_byte_probe_is_bounded_and_logged_after_unlock():
    # M7 v41: the first kSbPxProbeBudget opt 0 unlocks of the SpringBoard
    # surfaces with id >= kSbMinId are scanned byte by byte under the gate,
    # never past allocSize, mapBytes or kSbPxProbeScanMax, and printed after
    # the unlock. No IOSurface decision changes.
    assert 'constexpr uint32_t kSbPxProbeBudget = 6;' in ROOT_CPP
    assert 'constexpr uint32_t kSbPxProbeScanMax = 524288;' in ROOT_CPP
    assert 'uint32_t gSbPxProbeLog = 0;' in ROOT_CPP
    unlock_branch = ROOT_CPP.split("      put32(out, seed);", 1)[1].split("      return kIOReturnSuccess;", 1)[0]
    gate = ('if (proc_selfpid() == kSbPid && id >= kSbMinId && opts == 0 &&\n'
            '          gSbPxProbeLog < kSbPxProbeBudget)')
    assert gate in unlock_branch
    assert 'fillSbPxSnap(id, owner_->tableLocked().find(id));' in unlock_branch
    # the byte probe never takes a slot of the v40 page probe, and vice versa.
    assert 'kBBPxProbeBudget' not in unlock_branch.split(gate, 1)[1].split('return kIOReturnSuccess;', 1)[0]
    fill = ROOT_CPP.split('void fillSbPxSnap(', 1)[1].split('bool takeSbPxSnap', 1)[0]
    # backing, then the payload size, then the mapping, then the scan cap.
    assert 'const uint8_t *b = (s && s->kva) ? s->kva : nullptr;' in fill
    assert 'uint32_t cap = b ? s->allocSize : 0;' in fill
    assert fill.index('uint32_t cap = b ? s->allocSize : 0;') < \
        fill.index('if (uint64_t(cap) > s->mapBytes) cap = uint32_t(s->mapBytes);') < \
        fill.index('if (cap > kSbPxProbeScanMax) cap = kSbPxProbeScanMax;')
    assert fill.index('gSbPxSnap.valid = true;') < fill.index('for (uint32_t i = 0; i < cap; ++i) {')
    assert 'for (uint32_t i = 0; i < cap; ++i) {' in fill
    assert '++gSbPxProbeLog;' in fill
    assert ('IOLog("Y35A-IOSURF: SbPxProbe id=%u fourcc=0x%08x bytes=%u nzBytes=%u first=%u:%02x\\n"') in ROOT_CPP
    ext = ROOT_CPP.split('QcomIOSurfaceUserClient::externalMethod', 1)[1]
    unlock_at = ext.index('IOLockUnlock(owner_->gate());')
    assert ext.index('takeSbPxSnap(&ssnp)') < unlock_at < ext.index('logSbPxSnap(ssnp);')

    # Behaviour of the scan as the driver computes it: first non-zero byte and
    # its value, zeros never counted, the count capped by the scan bound.
    def scan(data, cap):
        data = data[:cap]
        nz = [i for i, v in enumerate(data) if v]
        return len(nz), (nz[0], data[nz[0]]) if nz else (0, 0)

    assert scan(b'\x00\x00\x07\x00\x09', 5) == (2, (2, 7))
    assert scan(b'\x00' * 5, 5) == (0, (0, 0))
    assert scan(b'\x01' * 8, 3) == (3, (0, 1))
    assert scan(b'', 0) == (0, (0, 0))


def test_w36b3_diagnostic_logs_run_after_gate_unlock():
    # Every new IOLog is emitted from a helper or after IOLockUnlock, never inside
    # the gate: the snapshot helpers copy under the lock, log after.
    ext = ROOT_CPP.split('QcomIOSurfaceUserClient::externalMethod', 1)[1]
    unlock_at = ext.index('IOLockUnlock(owner_->gate());')
    assert ext.index('logCreateSnap(csnap, pid)') > unlock_at
    assert ext.index('logLockSnap(lsnap, pid)') > unlock_at
    # resolveForDisplay logs only after releasing the IOSurface gate.
    body = ROOT_CPP.split('bool resolveForDisplay', 1)[1].split('void registerDisplayResolver', 1)[0]
    assert body.index('IOLockUnlock(r->gate());') < body.index('Y35A-IOSURF: resolve id=')
    # kernel-create path drains its snapshot before unlocking, logs after.
    kc = ROOT_CPP.split('qcom_iosurface_create_kernel', 1)[1].split('// --- user client', 1)[0]
    assert kc.index('takeCreateSnap(&snap)') < kc.index('IOLockUnlock(r->gate());')
    assert kc.index('IOLockUnlock(r->gate());') < kc.index('logCreateSnap(snap, proc_selfpid())')


def test_w36b3_host_tests_registered():
    host = (SURF / 'Test/iosurface_host.cpp').read_text()
    for name in ('test_seed_bumps_on_rw_unlock_only', 'test_resolve_rejects_non_bgra'):
        assert host.count(name) >= 2, name  # definition + call in main()


def test_real_mach_port_tokens_and_no_lock_inversion():
    hdr = (SURF / 'NativeIOSurfaceRoot.h').read_text()
    core = (SURF / 'IOSurfaceCore.h').read_text()
    assert 'kMaxSurfaces = 128' in core
    assert 'class QcomIOSurfacePortToken : public OSObject' in hdr
    assert 'OSDefineMetaClassAndStructors(QcomIOSurfacePortToken, OSObject)' in ROOT_CPP
    assert 'IOUserClient::copyObjectForPortNameInTask' in ROOT_CPP
    assert 'IOUserClient::copyPortNameForObjectInTask' in ROOT_CPP
    ext = ROOT_CPP.split('QcomIOSurfaceUserClient::externalMethod', 1)[1]
    lock_at = ext.index('IOLockLock(owner_->gate());')
    unlock_at = ext.index('IOLockUnlock(owner_->gate());')
    assert ext.index('IOUserClient::copyObjectForPortNameInTask') < lock_at
    assert ext.index('IOUserClient::copyPortNameForObjectInTask') > unlock_at


@pytest.mark.parametrize('std', ['c++11', 'c++14', 'c++17'])
def test_iosurface_host_runs(std, tmp_path):
    cxx = shutil.which('clang++')
    if not cxx:
        pytest.skip('clang++ unavailable')
    exe = tmp_path / 'iosurface_host'
    subprocess.run([cxx, f'-std={std}', '-Wall', '-Wextra', '-Werror', '-pthread',
                    '-I', str(ROOT / 'drivers/QcomQupI2c/Test'),
                    str(SURF / 'Test/iosurface_host.cpp'), '-o', str(exe)], check=True)
    r = subprocess.run([str(exe)], capture_output=True, text=True)
    assert r.returncode == 0 and ' 0 failed' in r.stdout, r.stdout + r.stderr
