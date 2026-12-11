import hashlib
import subprocess
import types

REPO = '/Users/lingion_k/unixnu-ci-package-worktree'
GATE_PATH = 'evidence/gates/2026-12-10T1455Z-exp30b/gen_linked_gate_30b.py'
GENERATIONS = {
    'b0c': ('b0c75b50c7ed3938cc8328ee2d9cdb83d65c75fc', '9573412544acee4f888ad053492bd3cd8105ce70c11cff3a5e8b1bf9c194d318'),
    '99b': ('99b3cb3feb1b3b99b7d161d51da5681b570301e1', 'c6942729ae3de093864e1a4319cd77435cae67265a1dac4f0b6e7aa0cf919dd8'),
    'bc2cb702': ('d7a2ec12ed30a70d372160250fc323e1be94e2a5', 'bc2cb7028beb6c8cefc3ec1f35aae0b0de1e23a376cf2fb9f86d80315cf5e7f2'),
}
CASES = {
    'C1_movk_across_bl': ([('mov', 'w8, #61440'), ('bl', '0x2000'), ('movk', 'w8, #0, lsl #16'), ('str', 'x0, [x8, #520]')], {0x41}, set()),
    'C2_movk_across_blr': ([('mov', 'w8, #61440'), ('blr', 'x9'), ('movk', 'w8, #0, lsl #16'), ('str', 'x0, [x8, #520]')], {0x41}, set()),
    'C3_movk_no_call': ([('mov', 'w8, #61440'), ('movk', 'w8, #0, lsl #16'), ('str', 'x0, [x8, #520]')], {0x41}, {0x41}),
    'C4_movk_callee_saved': ([('mov', 'w20, #61440'), ('bl', '0x2000'), ('movk', 'w20, #0, lsl #16'), ('str', 'x0, [x20, #520]')], {0x41}, {0x41}),
    'C5_full_write_after_call': ([('mov', 'w8, #0'), ('bl', '0x2000'), ('mov', 'w8, #61440'), ('movk', 'w8, #0, lsl #16'), ('str', 'x0, [x8, #520]')], {0x41}, {0x41}),
    'C6_full_write_repairs_movk': ([('mov', 'w8, #61440'), ('bl', '0x2000'), ('movk', 'w8, #0, lsl #16'), ('mov', 'w8, #61440'), ('str', 'x0, [x8, #520]')], {0x41}, {0x41}),
    'C7_callee_saved_two_calls': ([('mov', 'w20, #61440'), ('bl', '0x2000'), ('bl', '0x3000'), ('movk', 'w20, #0, lsl #16'), ('str', 'x0, [x20, #520]')], {0x41}, {0x41}),
    'C8_movk_x64_across_bl': ([('mov', 'x8, #61440'), ('bl', '0x2000'), ('movk', 'x8, #0, lsl #16'), ('str', 'x0, [x8, #520]')], {0x41}, set()),
}
results = {}
for generation, (commit, expected_sha) in GENERATIONS.items():
    data = subprocess.check_output(['git', '-C', REPO, 'show', f'{commit}:{GATE_PATH}'])
    actual_sha = hashlib.sha256(data).hexdigest()
    assert actual_sha == expected_sha, (generation, actual_sha)
    module = types.ModuleType('audit_movk_' + generation)
    exec(compile(data, f'{commit}:{GATE_PATH}', 'exec'), module.__dict__)
    print('GENERATION', generation, commit, actual_sha, flush=True)
    for name, (stream, expected_plain, expected_rich) in CASES.items():
        rich_stream = [(0x1000 + 4 * i,) + tuple(item) for i, item in enumerate(stream)]
        plain = module.slot_offsets(list(stream))
        rich = module.slot_offsets(rich_stream)
        results[generation, name] = (plain, rich)
        print(name, 'plain', sorted(plain), 'rich', sorted(rich), 'expected_plain', sorted(expected_plain), 'expected_rich', sorted(expected_rich), flush=True)
        assert plain == expected_plain and rich == expected_rich, (generation, name, plain, rich)
for name in CASES:
    assert len({(frozenset(results[generation, name][0]), frozenset(results[generation, name][1])) for generation in GENERATIONS}) == 1, name
print('SUMMARY generations=3 cases=8 inherited_plain_red=C1,C2,C8 greens=C3,C4,C5,C6,C7', flush=True)
print('MOVK_GENERATIONAL_MATRIX_COMPLETE', flush=True)
