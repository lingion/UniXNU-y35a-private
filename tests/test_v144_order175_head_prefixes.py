"""Lock order 175: it only keeps two bounded boot lines in the lock-once earlylog head."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATCH = ROOT / "patches/xnu/native-y35a-earlylog-head-spmi-batt-v144.patch"


def test_order175_only_adds_the_spmi_and_battery_head_prefixes():
    lines = PATCH.read_text().splitlines()
    files = [line for line in lines if line.startswith("diff --git ")]
    added = [line[1:].strip() for line in lines if line.startswith("+") and not line.startswith("+++")]
    removed = [line for line in lines if line.startswith("-") and not line.startswith("---")]
    assert files == ["diff --git a/osfmk/arm/y35a_earlylog_route_v2_optionb.h "
                     "b/osfmk/arm/y35a_earlylog_route_v2_optionb.h"]
    assert [line for line in added if line.startswith('"')] == ['"Y35A-SPMI-APID:",', '"Y35A-BATT:",']
    assert removed == []
