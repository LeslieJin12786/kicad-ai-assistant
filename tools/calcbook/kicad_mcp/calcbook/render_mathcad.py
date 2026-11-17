"""Mathcad output.

True ``.mcdx`` files are a proprietary zipped XML format with no public schema,
and writing one blind would produce worksheets Mathcad refuses to open.  What is
reliable (and what engineers actually want) is a block of Mathcad-syntax
definitions that can be pasted straight into a worksheet: every input becomes a
live definition and every step a live formula, so Mathcad recomputes everything
with its own engine.

So this module emits:

* ``<name>.mathcad.txt``  - paste-ready math region content (``x := ...``)
* ``<name>.mathcad.md``   - the same steps with their expected values, so the
  user can confirm Mathcad reproduces the engine's numbers.

A future step (needs Mathcad Prime + its automation API on the same machine) is
to open a template ``.mcdx`` and fill the inputs by name; see
``docs/calcbook.md``.
"""

from __future__ import annotations

from pathlib import Path
from typing import Any

from .engine import normalise
from .units import Quantity, format_quantity, parse_quantity


def mathcad_expr(expr: str) -> str:
    """Python-ish formula -> Mathcad formula."""
    text = normalise(expr)
    text = text.replace("**", "^")
    text = text.replace("sqrt(", "√(")
    # Mathcad's constant is the symbol π, not the identifier pi
    text = _replace_word(text, "pi", "π")
    # physical constants Mathcad knows under their greek symbols
    text = _replace_word(text, "mu_0", "μ0")
    text = _replace_word(text, "mu0", "μ0")
    text = _replace_word(text, "epsilon_0", "ε0")
    text = _replace_word(text, "eps0", "ε0")
    return text


def _mathcad_unit_text(text: str) -> str:
    """``600 mm²`` -> ``600 mm^2`` (Mathcad's ^ is unambiguous)."""
    return text.replace("²", "^2").replace("³", "^3").replace("·", "*")


def _replace_word(text: str, word: str, replacement: str) -> str:
    out = []
    index = 0
    while True:
        found = text.find(word, index)
        if found < 0:
            out.append(text[index:])
            break
        before = text[found - 1] if found else " "
        after = text[found + len(word)] if found + len(word) < len(text) else " "
        if (before.isalnum() or before == "_") or (after.isalnum() or after == "_"):
            out.append(text[index : found + len(word)])
        else:
            out.append(text[index:found])
            out.append(replacement)
        index = found + len(word)
    return "".join(out)


def _value_text(raw: Any, unit: str | None) -> str:
    value = parse_quantity(raw, unit)
    if isinstance(value, list):
        return " ".join(format_quantity(item) for item in value)
    if isinstance(value, Quantity):
        magnitude = f"{float(value.magnitude):g}"
        return _mathcad_unit_text(f"{magnitude} {value.units:~P}")
    return f"{float(value):g}"


def _pick_case(doc: dict[str, Any], result: dict[str, Any]) -> tuple[dict[str, Any], str]:
    """The design point: the case that produced the worst value, if any."""
    worst = result.get("worst") or {}
    cases = {c.get("name"): c.get("set") or {} for c in doc.get("cases") or []}
    for info in worst.values():
        name = info.get("case")
        if name in cases:
            return cases[name], str(name)
    first = (doc.get("cases") or [{}])[0]
    return first.get("set") or {}, str(first.get("name") or "默认")


def build_assignments(doc: dict[str, Any], result: dict[str, Any]) -> dict[str, Any]:
    overrides, case_name = _pick_case(doc, result)

    lines: list[str] = []
    table: list[dict[str, Any]] = []

    for item in doc.get("inputs") or []:
        symbol = str(item.get("symbol") or "").strip()
        if not symbol:
            continue
        try:
            value = _value_text(item.get("expr"), item.get("unit"))
        except ValueError:
            continue
        if symbol in overrides:
            value = _value_text(overrides[symbol], None)
        lines.append(f"{symbol} := {value}")
        table.append(
            {
                "symbol": symbol,
                "formula": value,
                "value": value,
                "desc": item.get("desc", ""),
                "source": item.get("source", ""),
                "assume": bool(item.get("assume")),
            }
        )

    # case overrides that are not inputs of their own
    for key, raw in overrides.items():
        if any(row["symbol"] == key for row in table):
            continue
        lines.append(f"{key} := {_value_text(raw, None)}")
        table.append({"symbol": key, "formula": _value_text(raw, None), "value": "", "desc": "工况设定"})

    step_values = {s["symbol"]: s for s in result.get("steps") or []}
    worst_info = result.get("worst") or {}
    for step in doc.get("steps") or []:
        symbol = str(step.get("symbol") or "").strip()
        if not symbol or not step.get("expr"):
            continue
        formula = mathcad_expr(str(step["expr"]))
        lines.append(f"{symbol} := {formula}")
        meta = step_values.get(symbol, {})
        display = (meta.get("values") or {}).get(case_name, {}).get("display", "")
        if not display:
            display = next(
                (v["display"] for v in (meta.get("values") or {}).values()), ""
            )
        table.append(
            {
                "symbol": symbol,
                "formula": formula,
                "value": display,
                "desc": step.get("desc", ""),
                "name": step.get("name", ""),
            }
        )

        # a later formula may reference the worst-case aggregate, so define it here
        mode = step.get("worst")
        aggregate = f"{symbol}_{mode}"
        if mode in ("max", "min") and aggregate in worst_info:
            info = worst_info[aggregate]
            if info.get("case") == case_name:
                definition = symbol
            else:
                definition = _mathcad_unit_text(str(info.get("display") or ""))
            lines.append(f"{aggregate} := {definition}")
            table.append(
                {
                    "symbol": aggregate,
                    "formula": definition,
                    "value": str(info.get("display") or ""),
                    "desc": f"最恶劣值（出现在 {info.get('case')}）",
                }
            )

    checks: list[dict[str, str]] = []
    for index, check in enumerate(doc.get("checks") or [], start=1):
        expr = mathcad_expr(str(check.get("expr") or ""))
        if not expr:
            continue
        name = f"chk{index}"
        lines.append(f"{name} := {expr}")
        checks.append(
            {
                "name": str(check.get("name") or f"校核{index}"),
                "symbol": name,
                "expr": expr,
            }
        )

    return {
        "case": case_name,
        "overrides": overrides,
        "lines": lines,
        "rows": table,
        "checks": checks,
    }


def render(doc: dict[str, Any], result: dict[str, Any], target: Path) -> Path:
    payload = build_assignments(doc, result)
    body = "\n".join(payload["lines"])
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(body + "\n", encoding="utf-8")
    return target


def companion_markdown(doc: dict[str, Any], result: dict[str, Any]) -> str:
    payload = build_assignments(doc, result)
    rows = payload["rows"]
    out = [
        f"# {doc.get('title') or '计算书'} —— Mathcad 粘贴说明",
        "",
        f"设计点工况：**{payload['case']}**",
        "",
        "## 使用方法",
        "",
        "1. 打开 Mathcad Prime，新建工作表。",
        "2. 把同目录下 `.mathcad.txt` 的全部内容复制，粘贴到一个**数学区域**中。",
        "3. Mathcad 会按定义式自动算出全部结果；需要显示某个值时，在下方输入 `变量名 =`。",
        "4. 想改参数就直接改对应的定义行，全篇会自动重算——这就是计算书的“活公式”。",
        "",
        "> 说明：`.mcdx` 是未公开的压缩 XML 格式，程序无法可靠地凭空生成；"
        "本文件提供的是一段可信的 Mathcad 定义块，效果等价且不会产生打不开的文件。",
        "",
        "## 变量与预期结果",
        "",
        "| 变量 | 定义式 | 该项计算结果 | 说明 |",
        "|---|---|---|---|",
    ]
    for row in rows:
        out.append(
            f"| `{row['symbol']}` | `{row['formula']}` | {row.get('value') or ''} | {row.get('desc') or ''} |"
        )
    if payload["checks"]:
        out += ["", "## 校核项（Mathcad 里为 1/0 布尔值）", "", "| 变量 | 判据 | 校核项 |", "|---|---|---|"]
        for check in payload["checks"]:
            out.append(f"| `{check['symbol']}` | `{check['expr']}` | {check['name']} |")
    out.append("")
    return "\n".join(out)
