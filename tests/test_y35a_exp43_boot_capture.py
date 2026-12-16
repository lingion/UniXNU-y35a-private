"""exp43 entry-script contract (DRAFT, stage2 S1-exp43-land).

exp43_boot.py / exp43_capture.py are copy-and-reanchor of the exp42 pair:
only EXP/binding/transcript/prefix/baseline anchors move; the PENDING_PROBE
guard refuses to run, and device_run_allowed stays false.
"""
import json, os, pathlib, subprocess, sys
import pytest

ROOT = pathlib.Path(os.environ.get("Y35A_EXP43_ROOT", pathlib.Path(__file__).resolve().parents[1]))
EV = ROOT / "evidence/device-runs/Y35A-EXP-20261215-43"
SCRIPTS = ("exp43_boot.py", "exp43_capture.py")


def _src(n):
    return (EV / n).read_text()


@pytest.mark.parametrize("n", SCRIPTS)
def test_compiles(n):
    subprocess.run([sys.executable, "-m", "py_compile", str(EV / n)], check=True)


@pytest.mark.parametrize("n", SCRIPTS)
def test_reanchored(n):
    s = _src(n)
    assert 'EXP = "Y35A-EXP-20261215-43"' in s
    assert 'BINDING = EV / "exp43-binding.json"' in s
    assert "exp42-binding.json" not in s and 'EXP = "Y35A-EXP-20261214-42"' not in s


@pytest.mark.parametrize("n", SCRIPTS)
def test_pending_probe_guard_first_in_verify_bound(n):
    s = _src(n)
    assert 'BASELINE_STATUS_PENDING = "PENDING_PROBE"' in s
    assert "def verify_bound(b):\n    verify_baseline_not_pending(b)\n" in s


def test_boot_requires_dra_true_capture_requires_false():
    assert 'b.get("device_run_allowed") is not True' in _src("exp43_boot.py")
    assert 'b.get("device_run_allowed") is not False' in _src("exp43_capture.py")


def test_boot_baseline_is_exp42_page_and_pending():
    s = _src("exp43_boot.py")
    assert "Y35A-EXP-20261214-42/captures/candidate-page.bin" in s
    assert "55c11b52d0854e505270d9b7519629b36c5e8a08ced82726b7c931b5f1ede218" not in s


def _load(n):
    import importlib.util
    spec = importlib.util.spec_from_file_location(n[:-3], EV / n)
    m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m


@pytest.mark.parametrize("n", SCRIPTS)
def test_guard_refuses(n):
    m = _load(n)
    for b in ({"baseline_status": "PENDING_PROBE", "baseline_allowed": ["a" * 64]},
              {"baseline_status": "FROZEN", "baseline_allowed": []},
              {"baseline_status": "FROZEN", "baseline_allowed": ["xyz"]}):
        with pytest.raises(SystemExit):
            m.verify_baseline_not_pending(b)
    m.verify_baseline_not_pending({"baseline_status": "FROZEN", "baseline_allowed": ["a" * 64]})


def test_binding_keeps_dra_false():
    b = json.loads((EV / "exp43-binding.json").read_text())
    assert b["device_run_allowed"] is False and b["bound"] is False
