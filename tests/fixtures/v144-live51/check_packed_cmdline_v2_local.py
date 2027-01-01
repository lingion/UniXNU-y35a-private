#!/usr/bin/env python3
"""Pre-pack guard for v143 AWS-HJ live-49 boot command lines, v2. Standard library only.

Local v2 copy: MAX_BYTES raised to 255 (BOOT_LINE_LENGTH 256 minus NUL). The shared module is unchanged.

Trial and mount words mirror the kernel at b5d64301:
- trial words sdccw, y35a_cache_trial, y35a_cache_mode, y35a_cache_restore are matched
  case-insensitively as substrings, as y35a_sdcc_cache_trial_line() does in
  drivers/QcomSdcc/y35a_sdcc_cache_rw_jail_v1.h (lines 89-111);
- the writable cache mount word is y35a_cache_rw, accepted only as the exact token
  y35a_cache_rw=1 (y35a_sdcc_cache_rw_requested, lines 36-39).
"""
import argparse
import sys

MAX_BYTES = 255
REQUIRED_TOKENS = ('serial=3', 'cpus=4', 'y35a_ctl_inject=1')
SINGLE_KEYS = ('y35a_g', 'y35a_hid_edgemask')
TRIAL_WORDS = ('sdccw', 'y35a_cache_trial', 'y35a_cache_mode', 'y35a_cache_restore')
MOUNT_WORD = 'y35a_cache_rw'
MOUNT_TOKEN = 'y35a_cache_rw=1'


def check(cmdline):
    violations = []
    try:
        raw = cmdline.encode('ascii')
    except UnicodeEncodeError:
        return ['cmdline is not pure ASCII']
    if len(raw) > MAX_BYTES:
        violations.append(f'length {len(raw)} B exceeds {MAX_BYTES} B')
    if any(byte < 0x21 or byte > 0x7e for byte in raw if byte != 0x20):
        violations.append('cmdline contains control or non-printable characters')
    tokens = cmdline.split(' ')
    if any(token == '' for token in tokens):
        violations.append('cmdline has empty tokens (leading, trailing or double spaces)')
    for required in REQUIRED_TOKENS:
        if tokens.count(required) != 1:
            violations.append(f'required token {required} must appear exactly once')
    for key in SINGLE_KEYS:
        matches = [token for token in tokens if token.split('=', 1)[0] == key]
        if len(matches) > 1:
            violations.append(f'{key}= appears {len(matches)} times: {matches}')
    folded = cmdline.lower()
    trial = [word for word in TRIAL_WORDS if word in folded]
    mount_tokens = [token for token in tokens if MOUNT_WORD in token.lower()]
    if mount_tokens and mount_tokens != [MOUNT_TOKEN]:
        violations.append(f'{MOUNT_WORD} must appear only as the single exact token {MOUNT_TOKEN}, found {mount_tokens}')
    if trial and mount_tokens:
        violations.append(f'trial words {trial} conflict with mount token {mount_tokens}')
    return violations


def assert_variants_valid(variants):
    if isinstance(variants, dict):
        items = list(variants.items())
    else:
        items = [(f'variant[{index}]', cmdline) for index, cmdline in enumerate(variants)]
    if not items:
        raise AssertionError('no packed cmdline variants supplied')
    failures = []
    for name, cmdline in items:
        if not isinstance(cmdline, str):
            failures.append(f'{name}: cmdline must be str, got {type(cmdline).__name__}')
            continue
        for violation in check(cmdline):
            failures.append(f'{name}: {violation}')
    if failures:
        raise AssertionError('packed cmdline gate failed:\n  - ' + '\n  - '.join(failures))
    return len(items)


def build_parser():
    parser = argparse.ArgumentParser(
        prog='check_packed_cmdline_v2_cli.py',
        description='Pre-pack guard for v143 AWS-HJ live-49 boot command lines, v2. Standard library only.',
        epilog='exit status: 0 every cmdline passes, 1 a cmdline fails, 2 no cmdline given',
    )
    parser.add_argument('cmdlines', nargs='*', metavar='cmdline', help='boot command line to check')
    parser.add_argument('--cmdline', action='append', default=[], metavar='CMDLINE',
                        help='boot command line to check; repeatable, may be mixed with positional cmdlines')
    return parser


def main(argv):
    args = build_parser().parse_intermixed_args(argv)
    cmdlines = list(args.cmdlines) + list(args.cmdline)
    if not cmdlines:
        print('usage: check_packed_cmdline_v2_cli.py [--help] [--cmdline CMDLINE] <cmdline> [<cmdline> ...]', file=sys.stderr)
        return 2
    status = 0
    for cmdline in cmdlines:
        violations = check(cmdline)
        size = len(cmdline.encode('ascii', errors='replace'))
        if violations:
            status = 1
            print(f'FAIL ({size} B): {cmdline}')
            for violation in violations:
                print(f'  - {violation}')
        else:
            print(f'PASS ({size} B): {cmdline}')
    return status


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
