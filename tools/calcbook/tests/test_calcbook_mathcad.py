"""Tests for the Mathcad export (paste-ready definition block)."""

from __future__ import annotations

import re
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from kicad_mcp.calcbook import engine, report  # noqa: E402
from kicad_mcp.calcbook.render_mathcad import build_assignments, mathcad_expr  # noqa: E402

DOC = {
    "title": "Mathcad 导出测试",
    "inputs": [
        {"symbol": "V_IN", "expr": "550 V"},
        {"symbol": "V_OUT", "expr": "230 V"},
        {"symbol": "delta_I", "expr": "22.136 A"},
        {"symbol": "f_SW", "expr": "19.2 kHz"},
        {"symbol": "A_e", "expr": "600 mm^2"},
        {"symbol": "L_sel", "expr": "0.8 mH"},
        {"symbol": "I_sat", "expr": "75 A"},
        {"symbol": "B_sat", "expr": "1.25 T"},
    ],
    "cases": [{"name": "最低", "set": {"V_IN": "360 V"}}, {"name": "最高", "set": {"V_IN": "550 V"}}],
    "steps": [
        {"symbol": "V_PK", "name": "峰值电压", "expr": "V_OUT*sqrt(2)", "unit": "V"},
        {"symbol": "L_req", "name": "需求电感", "expr": "(V_IN-V_PK)*V_PK/(delta_I*f_SW*V_IN)", "unit": "mH", "worst": "max"},
        {"symbol": "margin", "name": "裕量", "expr": "L_sel/L_req_max", "unit": ""},
        {"symbol": "B_pk", "name": "磁通密度", "expr": "L_sel*delta_I/(A_e*10)", "unit": "T"},
        {"symbol": "skin", "name": "集肤深度", "expr": "sqrt(1.72e-8*ohm*m/(pi*f_SW*mu_0))", "unit": "mm"},
    ],
    "checks": [
        {"name": "电感满足", "expr": "L_sel >= L_req_max"},
        {"name": "饱和裕量", "expr": "I_sat >= 1.2*delta_I"},
    ],
}

UNIT_WORDS = {
    "V", "A", "W", "H", "F", "Hz", "ohm", "T", "K", "m", "mm", "mm^2", "kW", "kHz",
    "mH", "uH", "μH", "μF", "π", "μ0", "s", "N",
}


def test_formula_translation():
    assert mathcad_expr("sqrt(2)*V_OUT") == "√(2)*V_OUT"
    assert mathcad_expr("x**2") == "x^2"
    assert mathcad_expr("2*pi*f") == "2*π*f"
    assert mathcad_expr("sqrt(1.72e-8*ohm*m/(pi*f*mu_0))") == "√(1.72e-8*ohm*m/(π*f*μ0))"
    # a variable that merely contains "pi" must not be rewritten
    assert mathcad_expr("spin_dry") == "spin_dry"


def test_no_forward_references():
    """Every symbol a line uses must be defined earlier in the block.

    Mathcad evaluates top-down, so a forward reference silently breaks the
    whole worksheet - this is the check that keeps the paste usable.
    """
    result = engine.evaluate(DOC)
    payload = build_assignments(DOC, result)
    defined: set[str] = set()
    for line in payload["lines"]:
        left, _, right = line.partition(":=")
        left = left.strip()
        used = set(re.findall(r"[A-Za-z_\u0370-\u03ff][A-Za-z0-9_\u0370-\u03ff]*", right))
        unknown = {
            name
            for name in used
            if name not in defined and name not in UNIT_WORDS and not _is_number_part(name)
        }
        assert not unknown, f"{left} 引用了未定义的符号 {unknown}"
        defined.add(left)


def _is_number_part(name: str) -> bool:
    # identifiers such as the "e" in 1.72e-8 are handled by the regex boundary
    return name in ("e", "E")


def test_worst_aggregate_is_defined_and_live():
    result = engine.evaluate(DOC)
    payload = build_assignments(DOC, result)
    lines = payload["lines"]
    assert any(line.startswith("L_req_max :=") for line in lines)
    # the chosen design point is the case that produced the worst value
    assert payload["case"] == result["worst"]["L_req_max"]["case"]


def test_render_writes_both_files(tmp_path):
    result = engine.evaluate(DOC)
    session = {
        "id": "mc",
        "root": str(tmp_path),
        "title": DOC["title"],
        "doc": DOC,
        "results": result,
        "formats": ["mcdx"],
    }
    payload = report.render_report(session, formats=["mcdx"], filename="mc测试")
    assert payload["ok"] is True, payload["failures"]
    out = payload["outputs"][0]
    text = Path(out["path"]).read_text(encoding="utf-8")
    assert ":=" in text and "√(" in text
    companion = Path(out["companion"])
    assert companion.exists()
    guide = companion.read_text(encoding="utf-8")
    assert "Mathcad" in guide and "使用方法" in guide
