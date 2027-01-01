#!/usr/bin/env python3
"""Run the v143 Phase 1 host contracts without accessing hardware."""
from pathlib import Path
import argparse
import json
import os
import re
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--repo-root', type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    root = args.repo_root.resolve(strict=True)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    records = []
    env = dict(os.environ, TMPDIR=str(output), ASAN_OPTIONS='detect_leaks=0:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1')

    def run(name, argv, cwd=root, negative_symbol=None):
        result = subprocess.run(list(map(str, argv)), cwd=cwd, env=env, capture_output=True, text=True)
        log = result.stdout + result.stderr
        (output / (name + '.log')).write_text(log)
        if negative_symbol:
            diagnostic = r'error:.*(?:undeclared|implicit).*' + re.escape(negative_symbol)
            ok = result.returncode != 0 and re.search(diagnostic, log) is not None
        else:
            ok = result.returncode == 0
        records.append({'name': name, 'argv': list(map(str, argv)), 'cwd': str(cwd), 'returncode': result.returncode, 'negative_control': bool(negative_symbol), 'expected_undeclared_symbol': negative_symbol, 'ok': ok})
        print(name, 'PASS' if ok else 'FAIL', 'rc=' + str(result.returncode), flush=True)
        if not ok:
            print(log, flush=True)
            raise RuntimeError(name + ' did not meet its expected result')

    def suite(name, std, sources, includes=(), cwd=root, arguments=(), defines=()):
        binary = output / name
        compiler = 'clang++' if std.startswith('c++') else 'clang'
        argv = [compiler, '-std=' + std, '-Wall', '-Wextra', '-Werror', '-pedantic', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer', '-save-temps=obj']
        if std.startswith('c++') and any(p.endswith('.c') for p in sources):
            argv += ['-x', 'c++']
        argv += ['-I' + str(root / d) for d in includes]
        argv += ['-D' + definition for definition in defines]
        argv += [str(root / p) for p in sources] + ['-o', str(binary)]
        run(name + '-compile', argv, output)
        run(name + '-run', [binary, *arguments], cwd)

    try:
        for std in ['c++11', 'c++14', 'c++17']:
            d = 'drivers/QcomAudio'
            suite('audio-mic-' + std, std, [d + '/Test/test_pm8916_mic_codec_and_input_contract.cpp', d + '/QcomAudioNullSinkV3.cpp'], [d], root / d)
            d = 'drivers/QcomWcnssBt'
            suite('bt-stage3-' + std, std, [d + '/test_qcom_wcnss_bt_stage3_host.cpp'], [d])
            d = 'drivers/QcomDisplay'
            suite('backlight-dsw-' + std, std, [d + '/Test/backlight_pwm_dsw_bridge_host.cpp'], [d])
            for case in ('lazy_timeout', 'recovery_exit'):
                suite('backlight-dsw-' + case + '-' + std, std,
                      [d + '/Test/backlight_pwm_dsw_' + case + '_host.cpp'], [d])
        for std in ['c11', 'c++17']:
            d = 'drivers/QcomBattery'
            suite('battery-stage4-' + std, std, [d + '/stage4-tests/test_batt_stage4.c'], [d])
            suite('battery-id-off-' + std, std,
                  [d + '/stage4-tests/y35a_pd1502_batt_id_select_off_test.c'], [d])
            suite('battery-id-on-' + std, std,
                  [d + '/stage4-tests/y35a_pd1502_batt_id_select_test.c'], [d],
                  defines=('Y35A_PD1502_BATT_ID_SELECT_ENABLE=1', 'Y35A_PD1502_OCV_LUT_ENABLE=1'))
            d = 'drivers/Y35aTsensThermalRo'
            suite('tsens-' + std, std, [d + '/tests/test_y35a_tsens_thermal_bridge.c'], [d])
            d = 'drivers/Pd1502PeriphsRo'
            suite('periphs-' + std, std, [d + '/test_pd1502_periphs_ro_integration.c', d + '/pd1502_stage2_ro_probe.c', d + '/pd1502_periphs_ro_integration.c'], [d])
            d = 'drivers/QcomCamera'
            suite('cci-' + std, std, [d + '/test_camera_cci_stage3_ro_wrap.c', d + '/y35a_camera_cci_stage3_ro_v1.c', d + '/y35a_camera_cci_stage3_ro_wrap_v1.c'], [d])
        probe = root / 'drivers/QcomBattery/stage4-tests/negative/write_api_probe.c'
        run('battery-write-api-negative', ['clang', '-std=c11', '-Wall', '-Wextra', '-Werror', '-I' + str(root / 'drivers/QcomBattery'), '-fsyntax-only', probe], output, negative_symbol='y35a_smb358_write_register')
    finally:
        (output / 'results.json').write_text(json.dumps(records, indent=2) + chr(10))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
