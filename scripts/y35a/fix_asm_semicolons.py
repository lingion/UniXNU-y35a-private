#!/usr/bin/env python3
"""One-shot surgical fix: Apple Mach-O ARM64 assembler treats ';' inside an
inline-asm template string as a line-comment start, silently dropping every
instruction after the first semicolon (exp-27 LESSONS precedent).

Split each affected template into separate __asm__ volatile statements in
source order, preserving operands, clobbers and statement semantics:
  - instructions with operands keep their original operand mapping
  - pure barrier instructions (isb / dsb ...) become ::: "memory" statements
  - leading/trailing barriers around a single op are emitted as their own
    statements before/after it

Targets (exp-30 pre-build hygiene gate):
  patches/xnu/native-y35a-armcpu-gic-v1.patch        (whole-file add, '+' lines)
  patches/arm-driver-4903/0002-armcpu-boot-only.patch (context line in hunk)
  patches/arm-driver-4903/0004-armcpu-sgi-probe-constraints.patch
      (context line + '-' line + '+' line in hunk)

Patch 33 (gicv2-phys-timer) context lines are intentionally NOT touched:
they must keep matching the intermediate tree produced by patch 30.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

ASM_RE = re.compile(r'__asm__ volatile \("(?P<tpl>[^"]*;[^"]*)"(?P<tail>[^;]*?)\);')

BARRIER_RE = re.compile(r'^(isb|dsb\s+\w+|dmb\s+\w+)$')


def parse_tail(tail: str):
    """tail looks like ' : "=r" (a), "=r" (b) :: "memory"' or ' :: "r" (v) : "memory"'.
    Return (outputs, inputs, clobbers) as raw strings (may be empty)."""
    # split on top-level ':' (no colons appear inside these operand strings)
    parts = tail.split(':')
    # parts[0] is '' (space before first colon)
    sections = [p.strip() for p in parts[1:]]
    outputs = sections[0] if len(sections) > 0 else ''
    inputs = sections[1] if len(sections) > 1 else ''
    clobbers = sections[2] if len(sections) > 2 else ''
    return outputs, inputs, clobbers


def operand_items(section: str):
    """Split an operand section like '"=r" (ta), "=r" (tb)' into items."""
    if not section:
        return []
    return [s.strip() for s in re.split(r',\s*(?=")', section)]


def op_index(token: str):
    m = re.fullmatch(r'%(\d+)', token.strip())
    return int(m.group(1)) if m else None


def split_statement(match: re.Match) -> str:
    tpl = match.group('tpl')
    outputs, inputs, clobbers = parse_tail(match.group('tail'))
    out_items = operand_items(outputs)
    in_items = operand_items(inputs)
    n_out = len(out_items)

    instructions = [s.strip() for s in tpl.split(';') if s.strip()]
    pieces = []
    for ins in instructions:
        if BARRIER_RE.fullmatch(ins):
            pieces.append(f'__asm__ volatile ("{ins}" ::: "memory");')
            continue
        toks = re.findall(r'%\d+', ins)
        idxs = [op_index(t) for t in toks]
        used_out = [out_items[i] for i in idxs if i < n_out]
        used_in = [in_items[i - n_out] for i in idxs if i >= n_out]
        # renumber: outputs first (in order of appearance), then inputs
        order = []
        for i in idxs:
            if i not in order:
                order.append(i)
        new_out = [out_items[i] for i in order if i < n_out]
        new_in = [in_items[i - n_out] for i in order if i >= n_out]
        remap = {}
        n = 0
        for i in order:
            if i < n_out:
                remap[i] = n
                n += 1
        for i in order:
            if i >= n_out:
                remap[i] = n
                n += 1
        new_ins = re.sub(r'%(\d+)', lambda m: f'%{remap[int(m.group(1))]}', ins)
        segs = ['"' + new_ins + '"']
        segs.append(', '.join(new_out))
        segs.append(', '.join(new_in))
        cl = clobbers
        if not used_out and not used_in and 'memory' not in cl:
            cl = (cl + ', "memory"').strip(', ') if cl else '"memory"'
        segs.append(cl)
        # drop empty trailing sections but keep positional colons
        while segs and segs[-1] == '':
            segs.pop()
        body = ' : '.join(segs)
        pieces.append(f'__asm__ volatile ({body});')
    return ' '.join(pieces)


def fix_line(line: str):
    prefix = line[0]
    rest = line[1:]
    new_rest, count = ASM_RE.subn(split_statement, rest)
    if count:
        return prefix + new_rest, count
    return line, 0


def process(path: Path, allowed_prefixes: str, skip_lines: set[int] | None = None):
    text = path.read_text()
    lines = text.split('\n')
    total = 0
    for i, line in enumerate(lines):
        if not line or line[0] not in allowed_prefixes:
            continue
        if skip_lines and (i + 1) in skip_lines:
            continue
        new_line, count = fix_line(line)
        if count:
            lines[i] = new_line
            total += count
    if total:
        path.write_text('\n'.join(lines))
    print(f'{path.relative_to(ROOT)}: {total} statements split')
    return total


def main():
    n = 0
    # Lines 155/194/753 of patch 30 are superseded by patch 33's '-' hunks;
    # rewriting them here would break patch 33's apply. Patch 33 already
    # emits the split form for exactly those three sites.
    n += process(ROOT / 'patches/xnu/native-y35a-armcpu-gic-v1.patch', '+',
                 skip_lines={155, 194, 753})
    # Only '+' (added) lines may be rewritten in incremental patches: context
    # and '-' lines must keep matching the pinned external ArmCpu base tree.
    n += process(ROOT / 'patches/arm-driver-4903/0004-armcpu-sgi-probe-constraints.patch', '+')
    print(f'total: {n}')
    if n == 0:
        sys.exit('no semicolon asm found - check regex')


if __name__ == '__main__':
    main()