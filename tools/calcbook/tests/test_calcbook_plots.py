"""Tests for chart generation from formulas."""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from kicad_mcp.calcbook import engine, plots  # noqa: E402

pytest.importorskip("matplotlib", reason="matplotlib not installed")

DOC = {
    "inputs": [
        {"symbol": "V_IN", "expr": "550 V"},
        {"symbol": "V_OUT", "expr": "230 V"},
        {"symbol": "delta_I", "expr": "22.136 A"},
        {"symbol": "f_SW", "expr": "19.2 kHz"},
    ],
    "steps": [
        {
            "symbol": "L_req",
            "expr": "(V_IN-V_OUT*sqrt(2))*V_OUT*sqrt(2)/(delta_I*f_SW*V_IN)",
            "unit": "mH",
        }
    ],
}


@pytest.fixture()
def evaluated():
    return engine.evaluate(DOC)


def _png(path: Path) -> Path:
    assert path.exists() and path.stat().st_size > 4000, f"chart not written: {path}"
    assert path.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n"
    return path


def test_curve_finds_the_peak(evaluated, tmp_path):
    spec = {
        "type": "curve",
        "title": "需求电感量随输出电压变化",
        "step": "L_req",
        "x": {"symbol": "V_OUT", "from": "60 V", "to": "300 V", "points": 80},
        "vars": {"V_IN": "550 V"},
    }
    outcome = plots.make_plot(spec, DOC, evaluated, evaluated["variables"], tmp_path / "curve.png")
    assert outcome["ok"], outcome.get("error")
    _png(Path(outcome["path"]))
    # the peak of (V_IN - V_PK)*V_PK sits at V_PK = V_IN/2 -> V_OUT_RMS = 194.5 V
    assert outcome["max_at"] == pytest.approx(194.5, abs=6)
    assert outcome["unit"] == "mH"


def test_surface_plot(evaluated, tmp_path):
    spec = {
        "type": "surface",
        "title": "需求电感量三维曲面",
        "expr": "(V_IN-V_OUT_PK)*V_OUT_PK/(delta_I*f_SW*V_IN)",
        "unit": "mH",
        "x": {"symbol": "V_IN", "from": "360 V", "to": "600 V", "points": 20},
        "y": {"symbol": "V_OUT_PK", "from": "150 V", "to": "400 V", "points": 20},
    }
    outcome = plots.make_plot(spec, DOC, evaluated, evaluated["variables"], tmp_path / "surface.png")
    assert outcome["ok"], outcome.get("error")
    _png(Path(outcome["path"]))
    assert outcome["max"] > 0
    assert 350 <= outcome["max_at"]["V_IN"] <= 600


def test_family_plot(evaluated, tmp_path):
    spec = {
        "type": "family",
        "title": "不同母线电压下的电感需求",
        "step": "L_req",
        "x": {"symbol": "V_OUT", "from": "60 V", "to": "300 V", "points": 50},
        "param": {"symbol": "V_IN", "values": ["360 V", "450 V", "550 V"]},
    }
    outcome = plots.make_plot(spec, DOC, evaluated, evaluated["variables"], tmp_path / "family.png")
    assert outcome["ok"], outcome.get("error")
    _png(Path(outcome["path"]))
    assert len(outcome["per_param"]) == 3


def test_tolerance_histogram(evaluated, tmp_path):
    spec = {
        "type": "tolerance",
        "title": "考虑容差后的电感需求分布",
        "step": "L_req",
        "unit": "mH",
        "tolerances": {"delta_I": 0.1, "V_IN": 0.05},
        "samples": 400,
        "vars": {"V_IN": "550 V"},
    }
    outcome = plots.make_plot(spec, DOC, evaluated, evaluated["variables"], tmp_path / "tol.png")
    assert outcome["ok"], outcome.get("error")
    _png(Path(outcome["path"]))
    assert outcome["p5"] < outcome["p50"] < outcome["p95"]
    assert outcome["min"] <= outcome["mean"] <= outcome["max"]


def test_unknown_variable_is_explained(evaluated, tmp_path):
    spec = {"type": "curve", "expr": "NOPE*2", "x": {"symbol": "V_OUT", "from": "1 V", "to": "2 V"}}
    outcome = plots.make_plot(spec, DOC, evaluated, evaluated["variables"], tmp_path / "bad.png")
    assert outcome["ok"] is False
    assert "未知变量 NOPE" in outcome["error"]


def test_bad_type_is_rejected(evaluated, tmp_path):
    outcome = plots.make_plot(
        {"type": "pie", "expr": "1"}, DOC, evaluated, evaluated["variables"], tmp_path / "x.png"
    )
    assert outcome["ok"] is False
    assert "不支持的图表类型" in outcome["error"]
