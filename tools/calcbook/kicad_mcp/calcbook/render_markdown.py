"""Markdown renderer (LaTeX formulas).

This format is the best one to hand to Mathcad: every formula is real LaTeX and
every block is plain text, so a hardware engineer can copy a line into Mathcad
Prime or Word's equation editor.
"""

from __future__ import annotations

import re
from typing import Any

from .render_common import STATUS_MARK, STATUS_TEXT, formula_text

NOTE_LABEL = {
    "assume": "⚠️ 假设",
    "warn": "❗ 注意",
    "info": "ℹ️ 说明",
    "pass": "✔ 结论",
}


def latex_value(display: str) -> str:
    """``22.136 A`` -> ``22.136\\ \\mathrm{A}``."""
    m = re.match(r"^([-+0-9.eE]+)\s*(.*)$", (display or "").strip())
    if not m:
        return display or ""
    number, unit = m.group(1), m.group(2).strip()
    if not unit:
        return number
    unit = unit.replace("°", r"^{\circ}").replace("Ω", r"\Omega").replace("µ", r"\mu ")
    unit = unit.replace("·", r"\cdot ")
    return f"{number}\\ \\mathrm{{{unit}}}"


def render(doc: dict[str, Any], result: dict[str, Any], blocks: list[dict[str, Any]]) -> str:
    lines: list[str] = []
    for block in blocks:
        kind = block["kind"]
        if kind == "title":
            lines.append(f"# {block['text']}")
            if block.get("subtitle"):
                lines.append(f"*{block['subtitle']}*")
            lines.append("")
        elif kind == "heading":
            lines.append(f"{'#' * max(2, block['level'] + 1)} {block['text']}")
            lines.append("")
        elif kind == "para":
            lines.append(block["text"])
            lines.append("")
        elif kind == "bullets":
            for item in block["items"]:
                lines.append(f"- {item}")
            lines.append("")
        elif kind == "numbered":
            for index, item in enumerate(block["items"], start=1):
                lines.append(f"{index}. {item}")
            lines.append("")
        elif kind == "note":
            label = NOTE_LABEL.get(block.get("level", "info"), "说明")
            body = block["text"].replace("\n", "\n> ")
            lines.append(f"> **{label}**：{body}")
            lines.append("")
        elif kind == "knowledge":
            body = block["text"].replace("\n", "\n> ")
            lines.append(f"> 💡 **知识点**：{body}")
            lines.append("")
        elif kind == "step":
            lines.extend(_render_step(block))
        elif kind == "vars":
            lines.extend(_render_table(block["header"], block["rows"]))
        elif kind == "table":
            if block.get("caption"):
                lines.append(f"**{block['caption']}**")
                lines.append("")
            lines.extend(_render_table(block["header"], block["rows"]))
        elif kind == "checks":
            lines.extend(_render_checks(block["rows"]))
        elif kind == "image":
            lines.append(f"![{block.get('caption', '')}]({block['path']})")
            if block.get("caption"):
                lines.append(f"*{block['caption']}*")
            lines.append("")
    return "\n".join(lines).strip() + "\n"


def _render_step(block: dict[str, Any]) -> list[str]:
    out = [f"**{block['label']}**", ""]
    formula = block.get("formula", "")
    results = block.get("results") or []
    if block.get("latex"):
        latex = block["latex"]
        if len(results) == 1:
            out.append(f"$$ {latex} = {latex_value(results[0]['display'])} $$")
        elif len(results) > 1:
            out.append(f"$$ {latex} $$")
            for item in results:
                out.append(f"- {item['case']}：{_bold_value(item['display'])}")
        else:
            out.append(f"$$ {latex} $$")
    else:
        out.append(f"`{formula_text(block)}`")
    if block.get("desc"):
        out.append(f"*{block['desc']}*")
    out.append("")
    return out


def _bold_value(display: str) -> str:
    m = re.match(r"^([-+0-9.eE]+)\s*(.*)$", display or "")
    if not m:
        return display
    number, unit = m.group(1), m.group(2)
    return f"**{number}** {unit}".strip()


def _render_table(header: list[str], rows: list[list[str]]) -> list[str]:
    out = []
    header = [h or " " for h in header]
    out.append("| " + " | ".join(header) + " |")
    out.append("|" + "|".join(["---"] * len(header)) + "|")
    for row in rows:
        padded = list(row) + [""] * (len(header) - len(row))
        out.append("| " + " | ".join(str(cell).replace("|", r"\|") for cell in padded[: len(header)]) + " |")
    out.append("")
    return out


def _render_checks(rows: list[dict[str, Any]]) -> list[str]:
    if not rows:
        return ["*（暂无校核项）*", ""]
    out = ["| 校核项 | 判据 | 计算结果 | 结论 |", "|---|---|---|---|"]
    for row in rows:
        status = STATUS_TEXT.get(row["status"], "待确认")
        mark = STATUS_MARK.get(row["status"], "?")
        detail = str(row.get("detail", "")).replace("|", r"\|")
        out.append(
            f"| {row['name']} | `{row['expr']}` | {detail} | {mark} {status} |"
        )
    out.append("")
    return out
