#!/usr/bin/env python3
"""Validate the offline R208 TF/SD source and artifact contract."""
from __future__ import annotations
import argparse, hashlib, json, subprocess, tempfile
from pathlib import Path

def sha(path: Path) -> str:
    h=hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda:f.read(1024*1024), b''): h.update(block)
    return h.hexdigest()

def fail(items):
    print(json.dumps({'ok':False,'failures':items},indent=2))
    return 1

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('--manifest',type=Path,required=True)
    ap.add_argument('--repo-root',type=Path,default=Path.cwd())
    ap.add_argument('--xnu-source',type=Path)
    a=ap.parse_args(); root=a.repo_root.resolve(); mpath=a.manifest.resolve()
    m=json.loads(mpath.read_text()); errors=[]
    if m.get('candidate')!='R208-tf-sd': errors.append('candidate must be R208-tf-sd')
    if m.get('device_run_allowed') is not False: errors.append('device_run_allowed must remain false')
    if m.get('status')!='offline-plan-only': errors.append('status must be offline-plan-only')
    if m.get('source',{}).get('commit')!='494ffe1c29d37ca720c37328feb83069c9641b67': errors.append('XNU source commit mismatch')
    storage_bundle=m.get('storage_driver_bundle',{})
    expected_components=[('QcomSdcard','tf-storage'),('QcomSdcc','userdata-window')]
    components=storage_bundle.get('components',[])
    if storage_bundle.get('schema_version')!=1: errors.append('storage bundle schema_version must be 1')
    if storage_bundle.get('archive')!='libQcomStorage.a': errors.append('storage bundle must use the unified libQcomStorage.a archive')
    if storage_bundle.get('device_run_allowed') is not False: errors.append('storage bundle must keep device_run_allowed=false')
    if storage_bundle.get('iostorage_commit')!='0e637763592184691a0e51a0995f10fa110f0780': errors.append('storage bundle IOStorageFamily commit mismatch')
    if [(item.get('component'),item.get('role')) for item in components]!=expected_components: errors.append('storage bundle must bind TF and eMMC roles in order')
    if [item.get('order') for item in components]!=[0,1]: errors.append('storage bundle component order must be [0,1]')
    for item in components:
        if not item.get('source') or item.get('source') not in item.get('source_inputs',[]): errors.append(f"storage bundle source/input mismatch: {item.get('component')}")
        if not item.get('required_symbols'): errors.append(f"storage bundle required symbols missing: {item.get('component')}")
    patches=m.get('patches',[])
    for i,item in enumerate(patches):
        if item.get('order')!=i: errors.append(f'patch order mismatch at {i}')
        p=root/item['path']
        if not p.is_file(): errors.append(f'missing patch: {item.get("path")}')
        elif sha(p)!=item.get('sha256'): errors.append(f'patch hash mismatch: {item["path"]}')
    prereqs=m.get('xnu_patch_prerequisites',[])
    for i,item in enumerate(prereqs):
        if item.get('order')!=i: errors.append(f'prerequisite order mismatch at {i}')
        p=root/item['path']
        if not p.is_file(): errors.append(f'missing prerequisite patch: {item.get("path")}')
        elif sha(p)!=item.get('sha256'): errors.append(f'prerequisite patch hash mismatch: {item["path"]}')
    lk=m.get('lk2nd_patch',{}); lp=root/lk.get('path','')
    if not lp.is_file(): errors.append('missing lk2nd patch')
    elif sha(lp)!=lk.get('sha256'): errors.append('lk2nd patch hash mismatch')
    for path,digest in m.get('driver',{}).get('source_sha256',{}).items():
        p=root/path
        if not p.is_file(): errors.append(f'missing driver source: {path}')
        elif sha(p)!=digest: errors.append(f'driver source hash mismatch: {path}')
    for path,digest in m.get('source_files',{}).items():
        p=root/path
        if not p.is_file(): errors.append(f'missing source file: {path}')
        elif sha(p)!=digest: errors.append(f'source file hash mismatch: {path}')
    expected_archive = m.get('expected',{}).get('driver_archive_sha256')
    latest = m.get('latest_ci',{})
    if latest.get('status') == 'success':
        if not expected_archive or expected_archive != latest.get('archive_sha256'):
            errors.append('expected driver archive SHA does not match latest CI artifact record')
        if not isinstance(latest.get('run_id'), int) or not isinstance(latest.get('commit'), str):
            errors.append('latest CI success must bind a run_id and full commit SHA')
        if (latest.get('archive_size', 0) <= 0 or latest.get('driver_manifest_sha256') is None
                or latest.get('artifact_id') is None or not latest.get('artifact_zip_digest')):
            errors.append('latest CI success must bind archive size, artifact identity/digest, and producer manifest SHA')
    elif latest.get('status') == 'pending':
        if expected_archive is not None:
            errors.append('pending driver bundle must not claim a previous archive SHA as its expected output')
    else:
        errors.append('latest_ci.status must be success or pending')
    adt=m.get('adt',{})
    for key in ('script','contract_test'):
        p=root/adt[key]; expected=adt[key+'_sha256']
        if not p.is_file(): errors.append(f'missing ADT file: {adt[key]}')
        elif sha(p)!=expected: errors.append(f'ADT hash mismatch: {adt[key]}')
    if a.xnu_source:
        source=a.xnu_source.resolve()
        if not source.is_dir(): errors.append('XNU source root missing')
        else:
            r=subprocess.run(['git','-C',str(source),'rev-parse','HEAD'],capture_output=True,text=True)
            if r.returncode or r.stdout.strip()!=m['source']['commit']: errors.append('XNU source checkout commit mismatch')
            if patches and not errors:
                # The personality patches stack on KernelConfigTables.cpp: apply the
                # pinned prerequisite series in a throwaway clone, then check every
                # manifest patch in order. The caller's source tree is never modified.
                with tempfile.TemporaryDirectory(prefix='r208-tf-xnu-') as tmp:
                    work=Path(tmp)/'xnu'
                    r=subprocess.run(['git','clone','-q','--shared','--no-checkout',str(source),str(work)],capture_output=True,text=True)
                    if not r.returncode:
                        r=subprocess.run(['git','-C',str(work),'checkout','-q','--detach',m['source']['commit']],capture_output=True,text=True)
                    if r.returncode: errors.append('XNU scratch clone failed')
                    else:
                        for item in prereqs:
                            r=subprocess.run(['git','-C',str(work),'apply',str(root/item['path'])],capture_output=True,text=True)
                            if r.returncode: errors.append(f'R208 XNU prerequisite patch apply failed: {item["path"]}'); break
                        else:
                            for item in patches:
                                r=subprocess.run(['git','-C',str(work),'apply','--check',str(root/item['path'])],capture_output=True,text=True)
                                if r.returncode: errors.append(f'R208 XNU personality patch apply-check failed: {item["path"]}'); break
                                subprocess.run(['git','-C',str(work),'apply',str(root/item['path'])],capture_output=True,text=True)
    if errors: return fail(errors)
    print(json.dumps({'ok':True,'manifest_sha256':sha(mpath),'candidate':m['candidate'],'device_run_allowed':False,'driver_compile':'pending','root_mount':'unverified'},indent=2))
    return 0
if __name__=='__main__': raise SystemExit(main())
