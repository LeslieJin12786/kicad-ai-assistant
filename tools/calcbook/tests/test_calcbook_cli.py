"""Tests for the CLI that the native KiCad AI sidebar calls.

These run the module in a subprocess exactly the way the C++ side does:
a job JSON file in, a result JSON file out.
"""

from __future__ import annotations

import json
import os
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]

DOC = {
    "title": "CLI 测试计算书",
    "requirements": [{"name": "输入电压", "value": "360 V ~ 550 V"}],
    "inputs": [
        {"symbol": "V_IN", "expr": "550 V", "source": "user"},
        {"symbol": "V_OUT", "expr": "230 V", "source": "schematic"},
        {"symbol": "delta_I", "expr": "22.136 A", "source": "user"},
        {"symbol": "f_SW", "expr": "19.2 kHz", "source": "schematic"},
        {"symbol": "L_sel", "expr": "0.8 mH", "source": "schematic"},
    ],
    "cases": [{"name": "低", "set": {"V_IN": "360 V"}}, {"name": "高", "set": {"V_IN": "550 V"}}],
    "steps": [
        {
            "symbol": "L_req",
            "name": "需求电感",
            "expr": "(V_IN-V_OUT*sqrt(2))*V_OUT*sqrt(2)/(delta_I*f_SW*V_IN)",
            "unit": "mH",
            "worst": "max",
        }
    ],
    "checks": [{"name": "电感满足", "expr": "L_sel >= L_req_max"}],
    "sections": [
        {"title": "计算", "blocks": [{"type": "steps", "symbols": ["L_req"]}]},
        {"title": "结论", "blocks": [{"type": "text", "md": "满足要求。"}]},
    ],
}


def run_cli(command: str, payload: dict, tmp_path: Path) -> tuple[int, dict]:
    job = tmp_path / f"job-{command}.json"
    out = tmp_path / f"out-{command}.json"
    job.write_text(json.dumps(payload, ensure_ascii=False), encoding="utf-8")
    env = dict(os.environ)
    env["PYTHONPATH"] = str(ROOT)
    env["PYTHONIOENCODING"] = "utf-8"
    completed = subprocess.run(
        [sys.executable, "-m", "kicad_mcp.calcbook.cli", command, "--input", str(job), "--output", str(out)],
        cwd=str(ROOT),
        env=env,
        capture_output=True,
        text=True,
        timeout=180,
    )
    assert out.exists(), completed.stderr
    return completed.returncode, json.loads(out.read_text(encoding="utf-8"))


def test_compute(tmp_path):
    code, data = run_cli("compute", {"doc": DOC}, tmp_path)
    assert code == 0
    assert data["ok"] is True, data.get("errors")
    assert data["worst"]["L_req_max"]["display"].endswith("mH")
    assert data["check_summary"]["fail"] == 0
    assert "L_req" in data["case_table"]


def test_render_writes_into_requested_folder(tmp_path):
    out_dir = tmp_path / "deliverables"
    code, data = run_cli(
        "render",
        {"doc": DOC, "out_dir": str(out_dir), "formats": ["md"], "filename": "cli产物"},
        tmp_path,
    )
    assert code == 0, data
    assert data["ok"] is True, data.get("failures")
    produced = data["outputs"][0]
    assert Path(produced["path"]).parent == out_dir  # no extra nesting
    assert "0.31" in Path(produced["path"]).read_text(encoding="utf-8")
    assert data["review"]["ok"] is True


def test_review_reports_problems(tmp_path):
    broken = {"title": "缺校核", "inputs": [{"symbol": "A", "expr": "1 V"}], "steps": [{"symbol": "B", "expr": "A*2"}]}
    code, data = run_cli("review", {"doc": broken}, tmp_path)
    assert code == 1  # ok=false -> exit 1 so the caller can tell
    assert data["ok"] is False
    assert {i["code"] for i in data["issues"]} >= {"checks", "requirements"}


def test_knowledge_hit_and_fallback(tmp_path):
    code, data = run_cli("knowledge", {"query": "LLC"}, tmp_path)
    assert code == 0 and data["ok"] is True
    assert "llc" in data["matched"]
    assert "核心公式" in data["content"]

    code, data = run_cli("knowledge", {"query": "某种没人见过的电路"}, tmp_path)
    assert code == 0 and data["ok"] is True
    assert data["matched"] == []
    assert "通用" in data["note"] + data["content"]


def test_bad_job_is_reported_not_crashed(tmp_path):
    code, data = run_cli("compute", {"nothing": 1}, tmp_path)
    assert code == 1
    assert data["ok"] is False
    assert "doc" in data["error"]


def test_job_file_with_utf8_bom(tmp_path):
    """Windows tools often write UTF-8 with BOM; the backend must tolerate it."""
    job = tmp_path / "bom-job.json"
    job.write_bytes("\ufeff".encode("utf-8") + json.dumps({"query": "LLC"}, ensure_ascii=False).encode("utf-8"))
    out = tmp_path / "bom-out.json"
    env = dict(os.environ)
    env["PYTHONPATH"] = str(ROOT)
    env["PYTHONIOENCODING"] = "utf-8"
    completed = subprocess.run(
        [sys.executable, "-m", "kicad_mcp.calcbook.cli", "knowledge", "--input", str(job), "--output", str(out)],
        cwd=str(ROOT), env=env, capture_output=True, text=True, timeout=120,
    )
    data = json.loads(out.read_text(encoding="utf-8"))
    assert data["ok"] is True, data
    assert "llc" in data["matched"]


def test_plot(tmp_path):
    pytest.importorskip("matplotlib")
    code, data = run_cli(
        "plot",
        {
            "doc": DOC,
            "out_dir": str(tmp_path / "plots"),
            "spec": {
                "type": "curve",
                "title": "电感需求",
                "step": "L_req",
                "x": {"symbol": "V_IN", "from": "360 V", "to": "550 V", "points": 20},
                "vars": {"V_OUT": "230 V"},
            },
        },
        tmp_path,
    )
    assert code == 0, data
    assert data["ok"] is True, data.get("error")
    assert Path(data["image_block"]["path"]).exists()
