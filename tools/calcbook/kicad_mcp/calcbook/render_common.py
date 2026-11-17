"""Turn ``doc + results`` into a backend independent list of blocks.

``render_docx`` / ``render_markdown`` / ``render_html`` / ``render_ipynb`` all
consume the same block list, so every output format shows identical numbers.
"""

from __future__ import annotations

import re
from typing import Any

from .engine import normalise_doc, pretty_expr

STATUS_TEXT = {"pass": "通过", "fail": "不通过", "unknown": "待确认"}
STATUS_MARK = {"pass": "✔", "fail": "✘", "unknown": "?"}


# --------------------------------------------------------------------------
# inline formatting
# --------------------------------------------------------------------------

_INLINE = re.compile(r"(\*\*.+?\*\*|`.+?`|\*.+?\*)")


def inline_runs(text: str) -> list[dict[str, Any]]:
    """``"**粗** 和 `code`"`` -> runs for python-docx."""
    runs: list[dict[str, Any]] = []
    for piece in _INLINE.split(text or ""):
        if not piece:
            continue
        if piece.startswith("**") and piece.endswith("**") and len(piece) > 4:
            runs.append({"text": piece[2:-2], "bold": True})
        elif piece.startswith("`") and piece.endswith("`") and len(piece) > 2:
            runs.append({"text": piece[1:-1], "code": True})
        elif piece.startswith("*") and piece.endswith("*") and len(piece) > 2:
            runs.append({"text": piece[1:-1], "italic": True})
        else:
            runs.append({"text": piece})
    return runs


def markdown_to_blocks(text: str, level_offset: int = 2) -> list[dict[str, Any]]:
    """Minimal markdown: headings, bullets, numbered lists, paragraphs."""
    blocks: list[dict[str, Any]] = []
    buffer: list[str] = []
    bullets: list[str] = []
    numbers: list[str] = []

    def flush_para() -> None:
        nonlocal buffer
        if buffer:
            blocks.append({"kind": "para", "text": " ".join(buffer).strip()})
            buffer = []

    def flush_lists() -> None:
        nonlocal bullets, numbers
        if bullets:
            blocks.append({"kind": "bullets", "items": bullets})
            bullets = []
        if numbers:
            blocks.append({"kind": "numbered", "items": numbers})
            numbers = []

    for raw_line in (text or "").splitlines():
        line = raw_line.rstrip()
        stripped = line.strip()
        if not stripped:
            flush_para()
            flush_lists()
            continue
        heading = re.match(r"^(#{1,6})\s+(.*)$", stripped)
        if heading:
            flush_para()
            flush_lists()
            blocks.append(
                {
                    "kind": "heading",
                    "level": min(6, len(heading.group(1)) + level_offset - 2),
                    "text": heading.group(2).strip(),
                }
            )
            continue
        bullet = re.match(r"^[-*+]\s+(.*)$", stripped)
        if bullet:
            flush_para()
            if numbers:
                flush_lists()
            bullets.append(bullet.group(1).strip())
            continue
        numbered = re.match(r"^\d+[.)]\s+(.*)$", stripped)
        if numbered:
            flush_para()
            if bullets:
                flush_lists()
            numbers.append(numbered.group(1).strip())
            continue
        if bullets or numbers:
            flush_lists()
        buffer.append(stripped)
    flush_para()
    flush_lists()
    return blocks


# --------------------------------------------------------------------------
# value lookup
# --------------------------------------------------------------------------

def _display(variable: dict[str, Any] | None) -> str:
    if not variable:
        return "?"
    return str(variable.get("display", variable.get("value", "?")))


def build_blocks(doc: dict[str, Any], result: dict[str, Any] | None) -> list[dict[str, Any]]:
    doc = normalise_doc(doc)
    result = result or {}
    variables = result.get("variables") or {}
    step_index = {s["symbol"]: s for s in (result.get("steps") or [])}
    case_names = [c["name"] for c in (result.get("cases") or [])]
    state: dict[str, bool] = {"worst_shown": False}

    blocks: list[dict[str, Any]] = []

    # ---- title --------------------------------------------------------
    blocks.append(
        {
            "kind": "title",
            "text": doc.get("title") or "计算书",
            "subtitle": "　".join(
                part
                for part in (
                    f"设计人：{doc['designer']}" if doc.get("designer") else "",
                    f"版本：{doc['revision']}" if doc.get("revision") else "",
                    f"时间：{doc['date']}" if doc.get("date") else "",
                )
                if part
            ),
        }
    )

    # ---- design requirements (always shown) ---------------------------
    if doc["requirements"]:
        blocks.append({"kind": "heading", "level": 1, "text": "1. 设计要求"})
        rows = []
        for item in doc["requirements"]:
            if isinstance(item, dict):
                rows.append(
                    [
                        str(item.get("name", "")),
                        str(item.get("value", "")),
                        str(item.get("note", "") or item.get("source", "")),
                    ]
                )
            else:
                rows.append(["", str(item), ""])
        blocks.append({"kind": "table", "header": ["项目", "要求", "说明"], "rows": rows})

    # ---- the narrative written by the model --------------------------
    section_no = len(doc["requirements"]) and 2 or 1
    for section in doc["sections"]:
        title = str(section.get("title") or "").strip()
        if title:
            blocks.append({"kind": "heading", "level": 1, "text": _numbered(section_no, title)})
            section_no += 1
        for block in section.get("blocks") or []:
            blocks.extend(_render_block(block, doc, result, variables, step_index, case_names, state))

    # ---- assumptions appendix ----------------------------------------
    assumed = [v for v in doc["inputs"] if isinstance(v, dict) and v.get("assume")]
    if assumed:
        blocks.append({"kind": "heading", "level": 1, "text": _numbered(section_no, "附录：假设与待确认项")})
        rows = []
        for item in assumed:
            symbol = item.get("symbol", "")
            rows.append(
                [
                    symbol,
                    _display(variables.get(symbol)) if symbol in variables else str(item.get("expr", "")),
                    str(item.get("desc", "")),
                ]
            )
        blocks.append({"kind": "table", "header": ["变量", "取值", "说明"], "rows": rows})

    if doc["sources"]:
        blocks.append({"kind": "heading", "level": 2, "text": "参考文件"})
        rows = []
        for source in doc["sources"]:
            if isinstance(source, dict):
                rows.append(
                    [
                        str(source.get("name", "")),
                        str(source.get("page", "")),
                        str(source.get("quote", ""))[:80],
                    ]
                )
            else:
                rows.append(["", "", str(source)])
        blocks.append({"kind": "table", "header": ["文件", "位置", "引用内容"], "rows": rows})

    return blocks


def _numbered(index: int, title: str) -> str:
    if re.match(r"^\d+[.、]", title):
        return title
    return f"{index}. {title}"


def _render_block(
    block: dict[str, Any],
    doc: dict[str, Any],
    result: dict[str, Any],
    variables: dict[str, Any],
    step_index: dict[str, Any],
    case_names: list[str],
    state: dict[str, bool] | None = None,
) -> list[dict[str, Any]]:
    state = state if state is not None else {}
    kind = (block or {}).get("type")
    out: list[dict[str, Any]] = []

    if kind == "text":
        out.extend(markdown_to_blocks(str(block.get("md") or block.get("text") or "")))
        return out

    if kind == "note":
        level = block.get("level") or "info"
        out.append({"kind": "note", "level": level, "text": str(block.get("md") or block.get("text") or "")})
        return out

    if kind in ("vars", "variables"):
        symbols = block.get("symbols")
        if not symbols:
            symbols = [k for k, v in variables.items() if v.get("kind") == "input"]
        rows = []
        for symbol in symbols:
            var = variables.get(str(symbol))
            if not var:
                continue
            rows.append(
                [
                    str(symbol),
                    _display(var),
                    str(var.get("desc", "")),
                    str(var.get("source", "")),
                    "假设" if var.get("assume") else "",
                ]
            )
        out.append(
            {
                "kind": "vars",
                "header": ["变量", "取值", "含义", "来源", ""],
                "rows": rows,
            }
        )
        return out

    if kind == "steps":
        symbols = block.get("symbols") or [s["symbol"] for s in result.get("steps") or []]
        for symbol in symbols:
            meta = step_index.get(str(symbol))
            if not meta:
                out.append({"kind": "para", "text": f"（未计算的步骤：{symbol}）"})
                continue
            results = [
                {"case": name, "display": meta["values"][name]["display"]}
                for name in case_names
                if name in (meta.get("values") or {})
            ]
            # a case independent step shows one value, not the same value 5 times
            if len({item["display"] for item in results}) == 1:
                results = results[:1]
            out.append(
                {
                    "kind": "step",
                    "label": meta.get("name") or str(symbol),
                    "symbol": str(symbol),
                    "formula": f"{symbol} = {meta.get('expr', '')}",
                    "latex": f"{_latex_sym(symbol)} = {meta['latex']}" if meta.get("latex") else None,
                    "results": results,
                    "desc": meta.get("desc", ""),
                }
            )
        if result.get("worst") and not state.get("worst_shown"):
            state["worst_shown"] = True
            worst_rows = [
                [agg_symbol, info.get("display", ""), info.get("case", "")]
                for agg_symbol, info in (result.get("worst") or {}).items()
            ]
            out.append(
                {"kind": "table", "header": ["最恶劣值", "结果", "出现在"], "rows": worst_rows}
            )
        return out

    if kind == "case_table":
        symbols = block.get("symbols") or [s["symbol"] for s in result.get("steps") or []]
        header = ["项目"] + case_names
        rows = []
        for symbol in symbols:
            meta = step_index.get(str(symbol))
            if not meta:
                continue
            rows.append(
                [f"{symbol}" + (f"（{meta.get('name')}）" if meta.get("name") else "")]
                + [meta["values"].get(name, {}).get("display", "") for name in case_names]
            )
        out.append({"kind": "table", "header": header, "rows": rows, "caption": "各工况计算结果"})
        return out

    if kind == "checks":
        wanted = block.get("names")
        rows = []
        for check in result.get("checks") or []:
            if wanted and check.get("name") not in wanted:
                continue
            rows.append(
                {
                    "name": check.get("name", ""),
                    "expr": check.get("expr", ""),
                    "detail": check.get("detail", ""),
                    "status": check.get("status", "unknown"),
                }
            )
        out.append({"kind": "checks", "rows": rows})
        return out

    if kind == "table":
        rows = [[str(cell) for cell in row] for row in (block.get("rows") or [])]
        # allow "{{SYMBOL}}" placeholders so tables can show computed values
        resolved = []
        for row in rows:
            resolved.append([_substitute(cell, variables) for cell in row])
        out.append(
            {
                "kind": "table",
                "header": [str(h) for h in (block.get("header") or [])],
                "rows": resolved,
                "caption": block.get("caption", ""),
            }
        )
        return out

    if kind in ("image", "plot"):
        path = block.get("path")
        if path:
            out.append({"kind": "image", "path": str(path), "caption": block.get("caption", "")})
        return out

    if kind == "knowledge":
        out.append({"kind": "knowledge", "text": str(block.get("md") or block.get("text") or "")})
        return out

    out.append({"kind": "para", "text": f"（未知块类型 {kind}）"})
    return out


def _substitute(text: str, variables: dict[str, Any]) -> str:
    def repl(match: re.Match[str]) -> str:
        symbol = match.group(1)
        return _display(variables.get(symbol))

    return re.sub(r"\{\{([A-Za-z_][A-Za-z0-9_]*)\}\}", repl, text)


def _latex_sym(symbol: str) -> str:
    from .units import latex_symbol

    return latex_symbol(symbol)


def formula_text(block: dict[str, Any]) -> str:
    """``L_req = (V_IN − V_OUT)·V_OUT / (...) = 0.074 mH`` as plain text."""
    formula = block.get("formula", "")
    results = block.get("results") or []
    if len(results) == 1:
        return f"{pretty_expr(formula)} = {results[0]['display']}"
    if len(results) > 1:
        joined = "；".join(f"{r['case']}: {r['display']}" for r in results)
        return f"{pretty_expr(formula)} → {joined}"
    return pretty_expr(formula)
