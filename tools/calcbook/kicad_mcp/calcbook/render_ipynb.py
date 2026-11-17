"""Jupyter notebook renderer.

This is the "living document" output: re-run it and every number updates, which
is the closest thing to a Mathcad worksheet that still works everywhere.
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any

from .engine import normalise_doc
from .render_common import STATUS_MARK, STATUS_TEXT
from .render_markdown import latex_value
from .units import format_quantity, parse_quantity, Quantity

SETUP = '''import pint

ureg = pint.UnitRegistry(autoconvert_offset_to_baseunit=True)
Q_ = ureg.Quantity


def show(name, value):
    """打印「符号 = 数值+单位」"""
    try:
        print(f"{name} = {value:.4~P}")
    except Exception:
        print(f"{name} = {value}")


def sqrt(x):
    return x ** 0.5


pi = 3.141592653589793
'''


def _cell_md(text: str) -> dict[str, Any]:
    return {
        "cell_type": "markdown",
        "metadata": {},
        "source": _lines(text),
    }


def _cell_code(text: str) -> dict[str, Any]:
    return {
        "cell_type": "code",
        "execution_count": None,
        "metadata": {},
        "outputs": [],
        "source": _lines(text),
    }


def _lines(text: str) -> list[str]:
    lines = (text or "").rstrip("\n").split("\n")
    return [line + "\n" for line in lines[:-1]] + [lines[-1]] if lines else []


def render(doc: dict[str, Any], result: dict[str, Any], blocks: list[dict[str, Any]], path: Path) -> Path:
    doc = normalise_doc(doc)
    cells: list[dict[str, Any]] = []

    cells.append(_cell_md(f"# {doc.get('title') or '计算书'}\n\n" + _subtitle(doc)))
    cells.append(
        _cell_md(
            "> 本 notebook 由 KiCad AI 助手根据原理图生成。所有公式可直接运行重算；"
            "修改下方输入参数后，重新运行全部单元格即可得到更新后的结果。"
        )
    )
    cells.append(_cell_code(SETUP))

    if doc["requirements"]:
        cells.append(_cell_md("## 1. 设计要求\n\n" + _requirements_md(doc)))

    if doc["inputs"]:
        title = "## 2. 变量定义与输入参数"
        cells.append(_cell_md(title))
        cells.append(_cell_code(_inputs_code(doc, result)))

    section_no = 3 if doc["inputs"] else 2
    for section in doc["sections"]:
        title = str(section.get("title") or "")
        chunks = [f"## {section_no}. {title}" if title else "## 计算"]
        section_no += 1
        code_buffer: list[str] = []

        def flush_code() -> None:
            nonlocal code_buffer
            if code_buffer:
                cells.append(_cell_code("\n".join(code_buffer)))
                code_buffer = []

        for block in section.get("blocks") or []:
            btype = block.get("type")
            if btype == "text":
                flush_code()
                chunks.append(str(block.get("md") or ""))
            elif btype == "note":
                flush_code()
                label = {"assume": "⚠️ 假设", "warn": "❗ 注意", "pass": "✔ 结论"}.get(
                    block.get("level", "info"), "ℹ️ 说明"
                )
                chunks.append(f"> {label}：{block.get('md') or ''}")
            elif btype == "knowledge":
                flush_code()
                chunks.append(f"> 💡 **知识点**：{block.get('md') or ''}")
            elif btype == "steps":
                flush_code()
                symbols = block.get("symbols") or [s["symbol"] for s in result.get("steps") or []]
                cells.append(_cell_md("\n\n".join(chunks)))
                chunks = []
                for symbol in symbols:
                    cells.extend(_step_cells(str(symbol), doc, result))
            elif btype in ("vars", "table"):
                flush_code()
                chunks.append(_table_md(block))
            elif btype == "checks":
                flush_code()
                cells.append(_cell_md("\n\n".join(chunks)))
                chunks = []
                cells.append(_cell_code(_checks_code(result)))

        flush_code()
        if len(chunks) > 1 or (chunks and chunks[0]):
            cells.append(_cell_md("\n\n".join(chunks)))

    if result.get("checks"):
        cells.append(_cell_md("## 附：校核项汇总（可重算）"))
        cells.append(_cell_code(_checks_code(result, summary_only=True)))

    cells.append(
        _cell_md(
            "> 提示：把 `Q_(360, \"V\")` 里的数字改掉再运行，就能看到所有下游结果自动更新。"
            "\n>\n> 单位换算由 pint 完成，例如 `Q_(1, \"mH\").to(\"uH\")`。"
        )
    )

    notebook = {
        "cells": cells,
        "metadata": {
            "kernelspec": {"display_name": "Python 3", "language": "python", "name": "python3"},
            "language_info": {"name": "python", "version": "3"},
            "title": doc.get("title") or "计算书",
        },
        "nbformat": 4,
        "nbformat_minor": 5,
    }
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(notebook, ensure_ascii=False, indent=1), encoding="utf-8")
    return path


def _subtitle(doc: dict[str, Any]) -> str:
    parts = []
    if doc.get("designer"):
        parts.append(f"设计人：{doc['designer']}")
    if doc.get("revision"):
        parts.append(f"版本：{doc['revision']}")
    if doc.get("date"):
        parts.append(f"时间：{doc['date']}")
    return "*" + "　".join(parts) + "*" if parts else ""


def _requirements_md(doc: dict[str, Any]) -> str:
    rows = ["| 项目 | 要求 | 说明 |", "|---|---|---|"]
    for item in doc["requirements"]:
        if isinstance(item, dict):
            rows.append(f"| {item.get('name', '')} | {item.get('value', '')} | {item.get('note', '')} |")
        else:
            rows.append(f"| | {item} | |")
    return "\n".join(rows)


def _table_md(block: dict[str, Any]) -> str:
    header = block.get("header") or []
    rows = block.get("rows") or []
    out = []
    if block.get("caption"):
        out.append(f"**{block['caption']}**")
    out.append("| " + " | ".join(str(h) for h in header) + " |")
    out.append("|" + "|".join(["---"] * len(header)) + "|")
    for row in rows:
        out.append("| " + " | ".join(str(c) for c in row) + " |")
    return "\n".join(out)


def _inputs_code(doc: dict[str, Any], result: dict[str, Any]) -> str:
    lines = ["# ---- 输入参数（改动这里，重新运行即可更新全篇）----"]
    for item in doc["inputs"]:
        symbol = str(item.get("symbol", "")).strip()
        if not symbol:
            continue
        try:
            value = parse_quantity(item.get("expr"), item.get("unit"))
        except ValueError:
            lines.append(f"# {symbol} = ?  # 无法解析: {item.get('expr')}")
            continue
        if isinstance(value, list):
            lines.append(f"# {symbol} 是一个范围：{format_quantity(value[0])} ~ {format_quantity(value[1])}")
            continue
        if isinstance(value, Quantity):
            unit = f"{value.units:~P}"
            lines.append(f"{symbol} = Q_({float(value.magnitude):g}, '{unit}')")
        else:
            lines.append(f"{symbol} = {float(value):g}")
        comment = item.get("desc") or ""
        source = item.get("source") or ""
        if item.get("assume"):
            comment = (comment + "  [假设值，需确认]").strip()
        if source:
            comment = (comment + f"  （来源：{source}）").strip()
        if comment:
            lines.append(f"# {comment}")
    worst = result.get("worst") or {}
    if worst:
        lines.append("")
        lines.append("# ---- 最恶劣工况（由引擎扫描得到）----")
        for symbol, info in worst.items():
            lines.append(f"# {symbol} = {info['display']}   （出现在 {info['case']}）")
    return "\n".join(lines)


def _step_cells(symbol: str, doc: dict[str, Any], result: dict[str, Any]) -> list[dict[str, Any]]:
    meta = next((s for s in (result.get("steps") or []) if s["symbol"] == symbol), None)
    if not meta:
        return [_cell_md(f"*（未计算的步骤 {symbol}）*")]

    cells: list[dict[str, Any]] = []
    header = f"### {meta.get('name') or symbol}\n\n"
    if meta.get("latex"):
        header += f"$$ {meta['latex']} $$\n\n"
    else:
        header += f"$$ {meta.get('expr', '')} $$\n\n"
    if meta.get("desc"):
        header += f"*{meta['desc']}*\n"
    cells.append(_cell_md(header))

    cases = result.get("cases") or [{"name": "默认", "values": {}}]
    case_sets = {c.get("name"): c.get("set", {}) for c in doc.get("cases") or []}

    if len(cases) == 1:
        code = f"{symbol} = {meta.get('expr')}\nshow('{symbol}', {symbol})"
        if meta.get("unit"):
            code = f"{symbol} = ({meta.get('expr')}).to('{meta['unit']}')\nshow('{symbol}', {symbol})"
        cells.append(_cell_code(code))
        return cells

    for case in cases:
        name = case["name"]
        overrides = case_sets.get(name) or {}
        lines = [f"# ---- {name} ----"]
        for key, raw in overrides.items():
            try:
                value = parse_quantity(raw)
            except ValueError:
                continue
            if isinstance(value, Quantity):
                lines.append(f"{key} = Q_({float(value.magnitude):g}, '{value.units:~P}')")
            else:
                lines.append(f"{key} = {float(value):g}")
        lines.append(f"{symbol} = {meta.get('expr')}")
        lines.append(f"show('{name} / {symbol}', {symbol})")
        cells.append(_cell_code("\n".join(lines)))
    return cells


def _checks_code(result: dict[str, Any], summary_only: bool = False) -> str:
    rows = result.get("checks") or []
    lines = ["checks = ["]
    for row in rows:
        lines.append(f"    ({row.get('name')!r}, {row.get('expr')!r}),")
    lines.append("]")
    lines.append("")
    lines.append("for name, expr in checks:")
    lines.append("    try:")
    lines.append("        ok = bool(eval(expr))")
    lines.append('        print(("✔ 通过  " if ok else "✘ 不通过") , name, "|", expr)')
    lines.append("    except Exception as exc:")
    lines.append('        print("? 待确认", name, "|", expr, "->", exc)')
    return "\n".join(lines)
