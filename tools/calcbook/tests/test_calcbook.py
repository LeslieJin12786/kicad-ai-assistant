"""Tests for the calc-book (计算书) pipeline.

Run with::

    .calcvenv\\Scripts\\python.exe -m pytest kicad-mcp\\tests -q

The HERIC numbers below are taken from a real 12 kW inverter calculation book so
the engine is validated against engineering output, not against itself.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from kicad_mcp.calcbook import engine, extract  # noqa: E402
from kicad_mcp.calcbook.units import (  # noqa: E402
    format_quantity,
    parse_component_value,
    parse_quantity,
)
from kicad_mcp.calcbook.render_common import build_blocks  # noqa: E402


# --------------------------------------------------------------------------
# units
# --------------------------------------------------------------------------

def test_component_values():
    assert parse_component_value("10k", "R1")[0] == pytest.approx(1e4)
    assert parse_component_value("4u7", "C1")[0] == pytest.approx(4.7e-6)
    assert parse_component_value("100n", "C2")[0] == pytest.approx(100e-9)
    assert parse_component_value("2n2", "C3")[0] == pytest.approx(2.2e-9)
    assert parse_component_value("10uF", "C4")[0] == pytest.approx(10e-6)
    assert parse_component_value("4.7uH", "L1")[0] == pytest.approx(4.7e-6)
    assert parse_component_value("100R", "R2")[0] == pytest.approx(100)
    value, unit, note = parse_component_value("10uF/25V", "C5")
    assert value == pytest.approx(10e-6) and unit == "F" and "25V" in note


def test_parse_quantity_with_unicode_units():
    assert format_quantity(parse_quantity("360 V")) == "360 V"
    kilo_ohm = parse_quantity("12 kΩ")
    assert kilo_ohm.magnitude == pytest.approx(12)
    assert kilo_ohm.to("ohm").magnitude == pytest.approx(12000)
    assert format_quantity(parse_quantity("0.074 mH")) == "0.074 mH"
    assert parse_quantity("√2·276 V").magnitude == pytest.approx(390.3229, rel=1e-4)
    # a bare number with a declared unit
    assert format_quantity(parse_quantity("276", "V")) == "276 V"


# --------------------------------------------------------------------------
# engine, validated against a real calculation book
# --------------------------------------------------------------------------

HERIC_DOC = {
    "title": "12kW 输出 HERIC 拓扑逆变器计算书（引擎回归用例）",
    "requirements": [
        {"name": "输入电压", "value": "360 V ~ 550 V"},
        {"name": "输出功率", "value": "12 kW"},
    ],
    "inputs": [
        {"symbol": "P_OUT_MAX", "expr": "12 kW", "source": "user", "desc": "最大输出功率"},
        {"symbol": "V_OUT_MAX_RMS", "expr": "276 V", "source": "user", "desc": "最大输出电压"},
        {"symbol": "V_OUT_NOR_RMS", "expr": "230 V", "source": "user", "desc": "额定输出电压"},
        {"symbol": "V_IN_MIN", "expr": "360 V", "source": "user", "desc": "最小输入电压"},
        {"symbol": "V_IN_MAX", "expr": "550 V", "source": "user", "desc": "最大输入电压"},
        {"symbol": "f_SW", "expr": "19.2 kHz", "source": "schematic", "desc": "开关频率"},
        {"symbol": "lambda_max", "expr": "0.3", "source": "user", "desc": "允许纹波系数"},
        {"symbol": "V_IN", "expr": "360 V", "source": "assume", "desc": "工况输入电压"},
        {"symbol": "V_OUT", "expr": "230 V", "source": "assume", "desc": "工况输出电压"},
    ],
    "cases": [
        {"name": "工况1 360V/230V", "set": {"V_IN": "360 V", "V_OUT": "230 V"}},
        {"name": "工况2 550V/230V", "set": {"V_IN": "550 V", "V_OUT": "230 V"}},
    ],
    "steps": [
        {"symbol": "I_OUT_NOR_RMS", "name": "输出额定电流", "expr": "P_OUT_MAX/V_OUT_NOR_RMS", "unit": "A"},
        {"symbol": "I_OUT_NOR_MAX", "name": "最大电流", "expr": "P_OUT_MAX*sqrt(2)/V_OUT_NOR_RMS", "unit": "A"},
        {"symbol": "V_OUT_NOR_PK", "name": "额定输出峰值电压", "expr": "sqrt(2)*V_OUT_NOR_RMS", "unit": "V"},
        {
            "symbol": "delta_I_Lmax",
            "name": "允许最大纹波电流",
            "expr": "sqrt(2)*I_OUT_NOR_RMS*lambda_max",
            "unit": "A",
        },
        {
            "symbol": "I_L_PK",
            "name": "电感电流峰值",
            "expr": "sqrt(2)*I_OUT_NOR_RMS*(1+lambda_max/2)",
            "unit": "A",
        },
        {
            "symbol": "L_req",
            "name": "需求电感量",
            "expr": "(V_IN-V_OUT_NOR_PK)*V_OUT_NOR_PK/(delta_I_Lmax*f_SW*V_IN)",
            "unit": "mH",
            "worst": "max",
        },
    ],
    "checks": [
        {"name": "电感量满足需求", "expr": "L_sel >= L_req_max"},
        {"name": "饱和裕量", "expr": "I_sat >= I_L_PK*1.2"},
    ],
}


def test_heric_reference_numbers():
    """The first-case chain must reproduce the reference calculation book."""
    result = engine.evaluate(HERIC_DOC)
    assert result["ok"], result["errors"]
    values = {k: v["display"] for k, v in result["variables"].items()}

    # numbers straight from the reference PDF (pages 1-4)
    assert _num(values["I_OUT_NOR_RMS"]) == pytest.approx(52.174, rel=1e-4)
    assert _num(values["I_OUT_NOR_MAX"]) == pytest.approx(73.785, rel=1e-4)
    assert _num(values["delta_I_Lmax"]) == pytest.approx(22.136, rel=1e-4)
    assert _num(values["I_L_PK"]) == pytest.approx(84.853, rel=1e-4)
    assert _num(values["V_OUT_NOR_PK"]) == pytest.approx(325.269, rel=1e-4)

    # 工况1 (360 V / 230 V) -> 0.074 mH, as in the reference
    l_req = next(s for s in result["steps"] if s["symbol"] == "L_req")
    case_1 = l_req["values"]["工况1 360V/230V"]["display"]
    assert _num(case_1) == pytest.approx(0.074, abs=0.002)

    # the worst case is aggregated across the sweep
    assert "L_req_max" in result["worst"]


def test_inductor_demand_peaks_at_half_bus():
    """L_req ∝ (V_IN - V_PK)·V_PK peaks when V_OUT_PK = V_IN/2.

    This is the engineering point the reference book makes on page 3; the
    engine must find it by scanning, not by assuming the rated point.
    """
    cases = [
        {"name": f"VOUT_{rms}", "set": {"V_OUT": f"{rms} V"}}
        for rms in (60, 100, 150, 184, 195, 230, 276, 320)
    ]
    doc = {
        "inputs": [
            {"symbol": "V_IN", "expr": "550 V"},
            {"symbol": "V_OUT", "expr": "230 V"},
            {"symbol": "delta_I", "expr": "22.136 A"},
            {"symbol": "f_SW", "expr": "19.2 kHz"},
        ],
        "cases": cases,
        "steps": [{"symbol": "L_req", "expr": "(V_IN-V_OUT*sqrt(2))*V_OUT*sqrt(2)/(delta_I*f_SW*V_IN)", "unit": "mH"}],
    }
    result = engine.evaluate(doc)
    per_case = {
        name: _num(value["display"])
        for name, value in (
            (case["name"], next(s for s in result["steps"] if s["symbol"] == "L_req")["values"][case["name"]])
            for case in cases
        )
    }
    peak_case = max(per_case, key=per_case.get)
    # V_IN/2 = 275 V peak -> 194.4 V RMS, the sweep point nearest to it
    assert peak_case in ("VOUT_195", "VOUT_184")


def test_checks_are_judged():
    doc = dict(HERIC_DOC)
    doc["inputs"] = HERIC_DOC["inputs"] + [
        {"symbol": "L_sel", "expr": "0.8 mH", "source": "schematic"},
        {"symbol": "I_sat", "expr": "75 A", "source": "datasheet"},
    ]
    result = engine.evaluate(doc)
    status = {c["name"]: c["status"] for c in result["checks"]}
    assert status["电感量满足需求"] == "pass"
    assert status["饱和裕量"] == "fail"  # 75 A < 84.853*1.2
    assert result["check_summary"]["fail"] == 1


def test_unknown_symbol_is_reported_readably():
    doc = {
        "inputs": [{"symbol": "A", "expr": "1 V"}],
        "steps": [{"symbol": "B", "expr": "A/C"}],
    }
    result = engine.evaluate(doc)
    assert not result["ok"]
    assert any("未定义的变量 C" in e["message"] for e in result["errors"])


def test_worst_case_aggregation_picks_extreme():
    doc = {
        "inputs": [{"symbol": "X", "expr": "1 V"}, {"symbol": "Y", "expr": "1 A"}],
        "cases": [
            {"name": "低", "set": {"X": "10 V"}},
            {"name": "高", "set": {"X": "40 V"}},
        ],
        "steps": [{"symbol": "P", "expr": "X*Y", "worst": "max"}],
    }
    result = engine.evaluate(doc)
    assert result["worst"]["P_max"]["case"] == "高"
    assert _num(result["variables"]["P_max"]["display"]) == pytest.approx(40)


def test_review_flags_missing_pieces():
    doc = {"title": "测试", "inputs": [{"symbol": "A", "expr": "1 V"}], "steps": [{"symbol": "B", "expr": "A*2"}]}
    result = engine.evaluate(doc)
    review = engine.review(doc, result)
    codes = {i["code"] for i in review["issues"]}
    assert "checks" in codes and "requirements" in codes
    assert not review["ok"]


# --------------------------------------------------------------------------
# netlist extraction
# --------------------------------------------------------------------------

NETLIST = """<?xml version="1.0" encoding="UTF-8"?>
<export version="E">
  <design>
    <source>D:/work/demo/demo.kicad_sch</source>
    <tool>Eeschema 9.0.0</tool>
    <sheet number="1" name="/">
      <title_block><title>DEMO BUCK</title><company>ACME</company></title_block>
    </sheet>
  </design>
  <components>
    <comp ref="U1"><value>TPS5430</value><footprint>Package_SO:SOIC-8</footprint>
      <libsource lib="Regulator_Switching" part="TPS5430DDA" description="Buck 3A"/>
      <property name="MPN" value="TPS5430DDA"/>
    </comp>
    <comp ref="L1"><value>10uH</value><footprint>L_10x10</footprint>
      <libsource lib="Device" part="L" description="Inductor"/>
    </comp>
    <comp ref="C1"><value>100uF</value><footprint>C_1210</footprint>
      <libsource lib="Device" part="C" description="Capacitor"/>
    </comp>
    <comp ref="D1"><value>SS34</value><footprint>D_SMA</footprint>
      <libsource lib="Device" part="D_Schottky" description="Schottky diode"/>
    </comp>
    <comp ref="R1"><value>10k</value><footprint>R_0603</footprint>
      <libsource lib="Device" part="R" description="Resistor"/>
    </comp>
    <comp ref="R2"><value>3k3</value><footprint>R_0603</footprint>
      <libsource lib="Device" part="R" description="Resistor"/>
    </comp>
    <comp ref="U2"><value>TL072</value><footprint>SOIC-8</footprint>
      <libsource lib="Amplifier" part="TL072" description="Opamp"/>
    </comp>
    <comp ref="R9"><value>1k</value><footprint>R_0603</footprint>
      <libsource lib="Device" part="R" description="Resistor"/>
    </comp>
  </components>
  <nets>
    <net code="1" name="VIN">
      <node ref="U1" pin="1" pinfunction="VIN" pintype="power_in"/>
      <node ref="C1" pin="1" pinfunction="~" pintype="passive"/>
    </net>
    <net code="2" name="SW">
      <node ref="U1" pin="2" pinfunction="PH" pintype="output"/>
      <node ref="L1" pin="1" pinfunction="1" pintype="passive"/>
      <node ref="D1" pin="1" pinfunction="K" pintype="passive"/>
    </net>
    <net code="3" name="VOUT">
      <node ref="L1" pin="2" pinfunction="2" pintype="passive"/>
      <node ref="C1" pin="2" pinfunction="~" pintype="passive"/>
      <node ref="R1" pin="1" pinfunction="1" pintype="passive"/>
    </net>
    <net code="4" name="FB">
      <node ref="R1" pin="2" pinfunction="2" pintype="passive"/>
      <node ref="R2" pin="1" pinfunction="1" pintype="passive"/>
      <node ref="U1" pin="4" pinfunction="VSENSE" pintype="input"/>
    </net>
    <net code="5" name="GND">
      <node ref="C1" pin="2" pinfunction="~" pintype="passive"/>
      <node ref="D1" pin="2" pinfunction="A" pintype="passive"/>
      <node ref="R2" pin="2" pinfunction="2" pintype="passive"/>
    </net>
    <net code="6" name="SIG">
      <node ref="R2" pin="1" pinfunction="1" pintype="passive"/>
      <node ref="U2" pin="3" pinfunction="+" pintype="input"/>
    </net>
    <net code="7" name="OUT2">
      <node ref="U2" pin="1" pinfunction="~" pintype="output"/>
      <node ref="R9" pin="1" pinfunction="1" pintype="passive"/>
    </net>
  </nets>
</export>
"""


def test_parse_and_overview():
    parsed = extract.parse_netlist(NETLIST)
    assert parsed["design"]["title"] == "DEMO BUCK"
    assert len(parsed["components"]) == 8
    data = extract.overview(parsed)
    refs = [b["ref"] for b in data["blocks"]]
    assert "U1" in refs
    assert data["by_prefix"]["R"] == 3


def test_extract_subcircuit_around_u1():
    parsed = extract.parse_netlist(NETLIST)
    data = extract.extract(parsed, anchors=["U1"], depth=2)
    refs = {c["ref"] for c in data["components"]}
    assert {"U1", "L1", "C1", "D1", "R1", "R2"} <= refs

    l1 = next(c for c in data["components"] if c["ref"] == "L1")
    assert l1["si_unit"] == "H" and l1["si_value"] == pytest.approx(10e-6)

    # depth=1 stops before the neighbouring op-amp, whose net becomes a boundary
    shallow = extract.extract(parsed, anchors=["U1"], depth=1)
    shallow_refs = {c["ref"] for c in shallow["components"]}
    assert "U2" not in shallow_refs
    assert "SIG" in {b["net"] for b in shallow["boundary_nets"]}

    # stop_at cuts the traversal at a reference designator
    stopped = extract.extract(parsed, anchors=["U1"], depth=2, stop_at=["R2"])
    assert "U2" not in {c["ref"] for c in stopped["components"]}


def test_extract_unknown_anchor():
    parsed = extract.parse_netlist(NETLIST)
    with pytest.raises(extract.NetlistError):
        extract.extract(parsed, anchors=["U99"], depth=1)


# --------------------------------------------------------------------------
# rendering
# --------------------------------------------------------------------------

def _full_doc():
    doc = json.loads(json.dumps(HERIC_DOC))
    doc["inputs"] = doc["inputs"] + [
        {"symbol": "L_sel", "expr": "0.8 mH", "source": "schematic", "desc": "原理图选用的电感"},
        {"symbol": "I_sat", "expr": "75 A", "source": "datasheet", "desc": "饱和电流"},
    ]
    doc["sections"] = [
        {
            "title": "方案与原理",
            "blocks": [
                {"type": "text", "md": "本电路采用 HERIC 拓扑，**续流期间交流侧与直流侧断开**。"},
                {"type": "note", "level": "assume", "md": "输入电压范围按用户提供的 360~550 V 计算。"},
            ],
        },
        {
            "title": "变量定义",
            "blocks": [
                {"type": "vars", "symbols": ["P_OUT_MAX", "V_OUT_NOR_RMS", "f_SW", "lambda_max"]}
            ],
        },
        {
            "title": "电流值计算",
            "blocks": [
                {
                    "type": "steps",
                    "symbols": ["I_OUT_NOR_RMS", "I_OUT_NOR_MAX", "delta_I_Lmax", "I_L_PK"],
                }
            ],
        },
        {
            "title": "电感量计算",
            "blocks": [
                {"type": "steps", "symbols": ["V_OUT_NOR_PK", "L_req"]},
                {"type": "case_table", "symbols": ["L_req"]},
            ],
        },
        {
            "title": "校核",
            "blocks": [
                {"type": "checks"},
                {"type": "table", "header": ["项目", "值"], "rows": [["最恶劣电感需求", "{{L_req_max}}"]]},
            ],
        },
        {
            "title": "知识点",
            "blocks": [
                {"type": "knowledge", "md": "电感需求量在 V_OUT_PK ≈ V_IN/2 附近取最大，必须扫描工况。"}
            ],
        },
        {"title": "结论", "blocks": [{"type": "text", "md": "电感量校核通过。"}]},
    ]
    return doc


def test_build_blocks_and_all_renderers(tmp_path):
    from kicad_mcp.calcbook import report

    doc = _full_doc()
    result = engine.evaluate(doc)
    result["doc_hash"] = "test"
    assert result["ok"], result["errors"]

    blocks = build_blocks(doc, result)
    kinds = {b["kind"] for b in blocks}
    assert {"title", "heading", "step", "vars", "checks", "knowledge"} <= kinds

    session = {
        "id": "test-session",
        "root": str(tmp_path),
        "title": doc["title"],
        "doc": doc,
        "results": result,
        "formats": ["docx", "md", "ipynb"],
    }
    payload = report.render_report(session, formats=["docx", "md", "ipynb"], filename="回归用例")
    produced = {o["format"]: o for o in payload["outputs"]}
    assert {"docx", "md", "ipynb"} <= set(produced)
    for item in payload["outputs"]:
        path = Path(item["path"])
        assert path.exists() and path.stat().st_size > 500

    md = Path(produced["md"]["path"]).read_text(encoding="utf-8")
    assert "52.174" in md  # reference numbers made it into the document
    assert "mH" in md
    assert "$$" in md

    notebook = json.loads(Path(produced["ipynb"]["path"]).read_text(encoding="utf-8"))
    assert notebook["nbformat"] == 4
    code_cells = "\n".join(
        "".join(cell["source"]) for cell in notebook["cells"] if cell["cell_type"] == "code"
    )
    assert "P_OUT_MAX = Q_(12, 'kW')" in code_cells
    assert "L_req = " in code_cells

    from docx import Document

    document = Document(produced["docx"]["path"])
    text = "\n".join(p.text for p in document.paragraphs)
    assert "12kW" in text
    assert any("L_req" in cell.text for table in document.tables for row in table.rows for cell in row.cells)


def test_render_pdf_uses_edge(tmp_path):
    from kicad_mcp.calcbook import report

    doc = _full_doc()
    result = engine.evaluate(doc)
    result["doc_hash"] = "test"
    session = {
        "id": "pdf-session",
        "root": str(tmp_path),
        "title": doc["title"],
        "doc": doc,
        "results": result,
        "formats": ["pdf"],
    }
    payload = report.render_report(session, formats=["pdf"], filename="pdf用例")
    pdfs = [o for o in payload["outputs"] if o["format"] == "pdf"]
    if not pdfs:
        pytest.skip(f"PDF backend unavailable: {payload['failures']}")
    assert Path(pdfs[0]["path"]).stat().st_size > 2048


def _num(display: str) -> float:
    return float(str(display).split()[0])
