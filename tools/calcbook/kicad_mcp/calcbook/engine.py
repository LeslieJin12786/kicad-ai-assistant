"""The calc-book engine: evaluates formulas with units and turns a document
specification into numbers.

The language model never computes a number itself.  It writes
``inputs`` / ``cases`` / ``steps`` / ``checks`` as expressions and this module
evaluates them, so every value in the produced 计算书 is traceable to a formula
and a unit.
"""

from __future__ import annotations

import math
import re
from typing import Any

from .units import (
    Quantity,
    ceil,
    collapse,
    floor,
    format_quantity,
    guard_expression,
    latex_symbol,
    normalise,
    parse_quantity,
    to_json_number,
    unit_of,
    ureg,
)

try:  # sympy is optional: without it we fall back to plain text formulas
    import sympy as _sympy

    _HAVE_SYMPY = True
except Exception:  # pragma: no cover
    _sympy = None
    _HAVE_SYMPY = False


# --------------------------------------------------------------------------
# expression environment
# --------------------------------------------------------------------------

def _sqrt(x: Any) -> Any:
    return x ** 0.5


def _ln(x: Any) -> Any:
    if isinstance(x, Quantity):
        raise ValueError("log 的参数不能带单位")
    return math.log(x)


def _log10(x: Any) -> Any:
    if isinstance(x, Quantity):
        raise ValueError("log10 的参数不能带单位")
    return math.log10(x)


EVAL_ENV: dict[str, Any] = {
    "sqrt": _sqrt,
    "exp": math.exp,
    "log": _ln,
    "ln": _ln,
    "log10": _log10,
    "sin": math.sin,
    "cos": math.cos,
    "tan": math.tan,
    "asin": math.asin,
    "acos": math.acos,
    "atan": math.atan,
    "atan2": math.atan2,
    "abs": abs,
    "min": min,
    "max": max,
    "ceil": ceil,
    "floor": floor,
    "round": round,
    "pow": pow,
    "pi": math.pi,
    "e": math.e,
    "inf": math.inf,
    # physical constants commonly needed in magnetics / thermal work
    "mu_0": Quantity(4e-7 * math.pi, "H/m"),
    "mu0": Quantity(4e-7 * math.pi, "H/m"),
    "epsilon_0": Quantity(8.8541878128e-12, "F/m"),
}


# Units a formula may use directly.  Deliberately an explicit allow list: a bare
# "C" or "A" is a variable name (capacitance, area) far more often than a unit,
# and silently treating a typo as a unit would put a wrong number in the report.
_UNIT_TOKENS = frozenset(
    """
    mm cm km um nm m s ms us ns
    mA uA A mV kV V mW kW MW W
    Hz kHz MHz GHz
    mohm kohm Mohm ohm
    mH uH nH H mF uF nF pF F
    mT T Wb J kJ K degC
    N Nm Pa rpm deg rad
    """.split()
)


class _Scope(dict):
    """Name lookup that falls back to a small set of unit names.

    Lets a formula be written naturally, e.g.
    ``sqrt(rho*mm^2/m/(pi*f_SW*mu_0))`` with ``mm`` meaning millimetre.
    Known variables always win over unit names.
    """

    def __missing__(self, key: str) -> Any:
        if key in _UNIT_TOKENS:
            return Quantity(1, key)
        raise NameError(f"name '{key}' is not defined")

_SYMPY_ENV = {}
if _HAVE_SYMPY:
    _SYMPY_ENV = {
        "sqrt": _sympy.sqrt,
        "exp": _sympy.exp,
        "log": _sympy.log,
        "ln": _sympy.log,
        "log10": lambda x: _sympy.log(x, 10),
        "sin": _sympy.sin,
        "cos": _sympy.cos,
        "tan": _sympy.tan,
        "atan": _sympy.atan,
        "abs": _sympy.Abs,
        "min": _sympy.Min,
        "max": _sympy.Max,
        "ceil": _sympy.ceiling,
        "floor": _sympy.floor,
        "pi": _sympy.pi,
        "e": _sympy.E,
    }

_COMPARATORS = ["<=", ">=", "==", "!=", "<", ">"]


def pretty_expr(expr: str) -> str:
    """``sqrt(2)*I_out*(1+lam/2)`` -> ``sqrt(2)·I_out·(1+lam/2)``."""
    text = normalise(expr)
    text = text.replace("**", "^")
    text = text.replace("*", "·")
    return text


def _validate_symbol(symbol: str) -> str:
    symbol = (symbol or "").strip()
    if not symbol:
        raise ValueError("变量必须有 symbol")
    if not symbol.isidentifier():
        raise ValueError(
            f"变量名 {symbol!r} 不合法：只能用字母/数字/下划线（如 V_OUT_NOR_RMS、L_req）"
        )
    if symbol in EVAL_ENV:
        raise ValueError(f"变量名 {symbol!r} 与内置函数重名")
    if symbol in ("True", "False", "None"):
        raise ValueError(f"变量名 {symbol!r} 是保留字")
    return symbol


def _symbolic(expr: str) -> Any:
    """sympy expression for LaTeX, or None."""
    if not _HAVE_SYMPY:
        return None
    text = normalise(expr)
    if not text:
        return None
    try:
        local = dict(_SYMPY_ENV)
        return _sympy.sympify(text, locals=local, evaluate=False)
    except Exception:
        try:
            return _sympy.sympify(text, locals=_SYMPY_ENV)
        except Exception:
            return None


def looks_like_unit(name: str) -> bool:
    """True for the unit names a formula may use directly (``mm``, ``mH``...)."""
    return name in _UNIT_TOKENS


def latex_of(expr: str) -> str | None:
    """LaTeX for an expression with readable subscript symbols."""
    symbolic = _symbolic(expr)
    if symbolic is None:
        return None
    try:
        names = {}
        for atom in symbolic.free_symbols:
            text = str(atom)
            if looks_like_unit(text):
                names[atom] = _sympy.Symbol(r"\mathrm{%s}" % text)
            else:
                names[atom] = _sympy.Symbol(latex_symbol(text))
        return _sympy.latex(symbolic, symbol_names=names)
    except Exception:
        try:
            return _sympy.latex(symbolic)
        except Exception:
            return None


def _eval(expr: str, namespace: dict[str, Any]) -> Any:
    text = normalise(expr).replace("^", "**")
    guard_expression(text)
    scope = _Scope(EVAL_ENV)
    scope.update(namespace)
    return eval(text, {"__builtins__": {}}, scope)  # noqa: S307 - guarded above


# --------------------------------------------------------------------------
# document specification
# --------------------------------------------------------------------------

_DEFAULT = {
    "title": "计算书",
    "designer": "",
    "date": "",
    "revision": "V1.0",
    "requirements": [],
    "inputs": [],
    "cases": [],
    "steps": [],
    "checks": [],
    "sections": [],
    "sources": [],
    "conclusions": [],
}


def normalise_doc(doc: dict[str, Any] | None) -> dict[str, Any]:
    out = dict(_DEFAULT)
    doc = doc or {}
    for key in _DEFAULT:
        if key in doc and doc[key] is not None:
            out[key] = doc[key]
    for key in ("requirements", "inputs", "cases", "steps", "checks", "sections", "sources", "conclusions"):
        if not isinstance(out[key], list):
            out[key] = []
    return out


# --------------------------------------------------------------------------
# evaluation
# --------------------------------------------------------------------------

def _describe_error(exc: Exception) -> str:
    text = str(exc).strip()
    if isinstance(exc, NameError):
        missing = re.search(r"name '([^']+)' is not defined", text)
        if missing:
            return f"未定义的变量 {missing.group(1)}（先定义它，或用 calcbook_update 补充输入）"
    if isinstance(exc, SyntaxError):
        return (
            "公式语法错误。常见原因：数值和单位之间漏了乘号（写 1.0*T，不要写 1.0 T）、"
            "用了 × 或 ÷、括号不配对"
        )
    if isinstance(exc, ZeroDivisionError):
        return "除零：检查某个输入是否取了 0"
    return text or exc.__class__.__name__


def evaluate(doc: dict[str, Any]) -> dict[str, Any]:
    """Evaluate inputs, per-case steps, worst-case aggregation and checks."""
    doc = normalise_doc(doc)
    errors: list[dict[str, str]] = []
    variables: dict[str, Any] = {}

    base_ns: dict[str, Any] = {}

    # ---- inputs -------------------------------------------------------
    for item in doc["inputs"]:
        symbol = str(item.get("symbol", "")).strip()
        try:
            symbol = _validate_symbol(symbol)
        except ValueError as exc:
            errors.append({"where": "inputs", "message": str(exc)})
            continue

        raw = item.get("expr", item.get("value"))
        if raw is None or raw == "":
            errors.append({"where": f"输入 {symbol}", "message": "缺少数值"})
            continue
        try:
            value = parse_quantity(raw, item.get("unit"))
        except ValueError as exc:
            # a range (list) is only allowed for range inputs
            errors.append({"where": f"输入 {symbol}", "message": str(exc)})
            continue
        if isinstance(value, list):
            variables[symbol] = {
                "symbol": symbol,
                "display": " ~ ".join(format_quantity(v) for v in value),
                "kind": "range",
                "expr": str(raw),
                "desc": item.get("desc", ""),
                "source": item.get("source", ""),
                "assume": bool(item.get("assume", False)),
                "latex": latex_symbol(symbol),
                "value": {"kind": "range", "display": " ~ ".join(format_quantity(v) for v in value)},
            }
            continue
        base_ns[symbol] = value
        variables[symbol] = {
            "symbol": symbol,
            "display": format_quantity(value, item.get("unit")),
            "kind": "input",
            "expr": pretty_expr(str(raw)),
            "desc": item.get("desc", ""),
            "source": item.get("source", ""),
            "assume": bool(item.get("assume", False)),
            "latex": latex_symbol(symbol),
            "value": to_json_number(value),
        }

    # ---- cases --------------------------------------------------------
    raw_cases = doc["cases"] or [{"name": "默认", "set": {}}]
    case_ns_list: list[tuple[str, dict[str, Any]]] = []
    for index, case in enumerate(raw_cases, start=1):
        name = str(case.get("name") or f"工况{index}")
        ns = dict(base_ns)
        for key, raw in (case.get("set") or {}).items():
            try:
                key = _validate_symbol(key)
                ns[key] = parse_quantity(raw, None)
            except ValueError as exc:
                errors.append({"where": f"{name} 的 {key}", "message": str(exc)})
        case_ns_list.append((name, ns))

    # ---- steps --------------------------------------------------------
    step_meta = []
    worst: dict[str, Any] = {}
    per_case_values: dict[str, dict[str, Any]] = {name: {} for name, _ in case_ns_list}

    for step in doc["steps"]:
        symbol = str(step.get("symbol", "")).strip()
        try:
            symbol = _validate_symbol(symbol)
        except ValueError as exc:
            errors.append({"where": "steps", "message": str(exc)})
            continue

        expr = str(step.get("expr", "")).strip()
        meta = {
            "symbol": symbol,
            "name": step.get("name", ""),
            "desc": step.get("desc", ""),
            "expr": pretty_expr(expr),
            "latex": latex_of(expr),
            "unit": step.get("unit"),
            "worst": step.get("worst"),
            "values": {},
        }
        if not expr:
            errors.append({"where": f"{symbol}", "message": "缺少 expr"})
            step_meta.append(meta)
            continue

        for name, ns in case_ns_list:
            try:
                value = _eval(expr, ns)
            except Exception as exc:
                errors.append({"where": f"{symbol} ({name})", "message": _describe_error(exc)})
                continue
            value = collapse(value)
            if step.get("unit") and not isinstance(value, Quantity):
                try:
                    value = Quantity(float(value), step["unit"])
                except Exception:
                    pass
            ns[symbol] = value
            display = format_quantity(value, step.get("unit"))
            meta["values"][name] = {"display": display, "value": to_json_number(value)}
            per_case_values[name][symbol] = {"display": display, "value": to_json_number(value), "raw": value}

        # aggregate immediately, so a later step can use ``L_req_max``
        mode = step.get("worst")
        if mode in ("max", "min"):
            candidates: list[tuple[float, str]] = []
            for case_name, _ns in case_ns_list:
                entry = per_case_values[case_name].get(symbol)
                if not entry:
                    continue
                try:
                    magnitude = (
                        float(entry["raw"].to_base_units().magnitude)
                        if isinstance(entry["raw"], Quantity)
                        else float(entry["raw"])
                    )
                except Exception:
                    continue
                candidates.append((magnitude, case_name))
            if candidates:
                best_name = (max(candidates) if mode == "max" else min(candidates))[1]
                entry = per_case_values[best_name][symbol]
                agg_symbol = f"{symbol}_{mode}"
                variables[agg_symbol] = {
                    "symbol": agg_symbol,
                    "display": entry["display"],
                    "kind": f"worst_{mode}",
                    "expr": f"{mode}({symbol}) over {len(case_ns_list)} 工况",
                    "desc": f"{meta.get('name') or symbol} 的最恶劣值（出现在 {best_name}）",
                    "source": "计算",
                    "assume": False,
                    "latex": latex_symbol(agg_symbol),
                    "value": entry["value"],
                }
                worst[agg_symbol] = {
                    "display": entry["display"],
                    "case": best_name,
                    "symbol": symbol,
                    "raw": entry["raw"],
                }
                for _case_name, ns in case_ns_list:
                    ns[agg_symbol] = entry["raw"]

        step_meta.append(meta)

    # ---- publish step values as named variables ----------------------
    # so that sections can reference {{L_req}} and the AI can see every symbol.
    for meta in step_meta:
        symbol = meta["symbol"]
        values = [meta["values"].get(name) for name, _ in case_ns_list]
        displays = {v["display"] for v in values if v}
        if meta.get("worst") in ("max", "min") and f"{symbol}_{meta['worst']}" in variables:
            aggregated = variables[f"{symbol}_{meta['worst']}"]
            variables[symbol] = {
                **aggregated,
                "symbol": symbol,
                "kind": f"step_{meta['worst']}",
                "expr": meta["expr"],
                "latex": meta["latex"] or latex_symbol(symbol),
            }
        elif len(displays) == 1:
            only = values[0]
            variables[symbol] = {
                "symbol": symbol,
                "display": only["display"],
                "kind": "step",
                "expr": meta["expr"],
                "desc": meta.get("desc", ""),
                "source": "计算",
                "assume": False,
                "latex": meta["latex"] or latex_symbol(symbol),
                "value": only["value"],
            }
        else:
            # varies with the operating point: keep it addressable, show the range
            rows = []
            for case_name, _ns in case_ns_list:
                entry = meta["values"].get(case_name)
                if not entry:
                    continue
                try:
                    magnitude = (
                        float(entry["value"].get("magnitude"))
                        if isinstance(entry.get("value"), dict)
                        else float(entry["display"].split()[0])
                    )
                except Exception:
                    continue
                rows.append((magnitude, entry["display"]))
            if rows:
                low = min(rows)[1]
                high = max(rows)[1]
                variables[symbol] = {
                    "symbol": symbol,
                    "display": low if low == high else f"{low} ~ {high}",
                    "kind": "step_range",
                    "expr": meta["expr"],
                    "desc": (meta.get("desc") or "") + "（随工况变化）",
                    "source": "计算",
                    "assume": False,
                    "latex": meta["latex"] or latex_symbol(symbol),
                    "value": {"kind": "range", "display": f"{low} ~ {high}"},
                }

    # ---- checks -------------------------------------------------------
    check_ns = dict(base_ns)
    for meta in step_meta:
        for name, values in per_case_values.items():
            entry = values.get(meta["symbol"])
            if entry is not None:
                check_ns.setdefault(meta["symbol"], entry["raw"])
    for agg, info in worst.items():
        check_ns[agg] = info["raw"]

    checks = []
    for check in doc["checks"]:
        name = str(check.get("name") or check.get("expr") or "校核")
        expr = str(check.get("expr", "")).strip()
        record = {
            "name": name,
            "expr": pretty_expr(expr),
            "desc": check.get("desc", ""),
            "status": "unknown",
            "detail": "",
        }
        if not expr:
            record["detail"] = "缺少判据表达式"
            checks.append(record)
            continue

        if check.get("per_case") and len(case_ns_list) > 1:
            outcomes: list[tuple[str, Any, str]] = []
            for case_name, ns in case_ns_list:
                try:
                    value = _eval(expr, ns)
                except Exception as exc:
                    outcomes.append((case_name, None, _describe_error(exc)))
                    continue
                if not isinstance(value, bool):
                    outcomes.append((case_name, None, "判据必须是比较表达式"))
                    continue
                outcomes.append((case_name, value, _check_detail(expr, ns)))
            if any(ok is None for _, ok, _ in outcomes):
                record["status"] = "unknown"
            elif any(ok is False for _, ok, _ in outcomes):
                record["status"] = "fail"
            else:
                record["status"] = "pass"
            record["detail"] = "；".join(
                f"{case}: {'通过' if ok else ('不通过' if ok is False else '待确认')}"
                for case, ok, _ in outcomes
            )
            record["per_case"] = True
            checks.append(record)
            continue

        try:
            result = _eval(expr, check_ns)
        except Exception as exc:
            record["detail"] = _describe_error(exc)
            checks.append(record)
            continue
        detail = _check_detail(expr, check_ns)
        record["detail"] = detail
        if isinstance(result, bool):
            record["status"] = "pass" if result else "fail"
        else:
            record["status"] = "poorly-formed"
            record["detail"] = (detail + " ") if detail else ""
            record["detail"] += "判据必须是一个比较表达式（如 A >= B）"
        checks.append(record)

    ok = not errors
    return {
        "ok": ok,
        "errors": errors,
        "variables": variables,
        "steps": step_meta,
        "cases": [{"name": name, "values": {s: e["display"] for s, e in vals.items()}} for name, vals in per_case_values.items()],
        "worst": {k: {"display": v["display"], "case": v["case"]} for k, v in worst.items()},
        "checks": checks,
        "check_summary": {
            "pass": sum(1 for c in checks if c["status"] == "pass"),
            "fail": sum(1 for c in checks if c["status"] == "fail"),
            "unknown": sum(1 for c in checks if c["status"] not in ("pass", "fail")),
        },
        "has_cases": len(raw_cases) > 1,
        "unit_engine": "pint",
        "latex_engine": "sympy" if _HAVE_SYMPY else None,
    }


def _check_detail(expr: str, namespace: dict[str, Any]) -> str:
    text = normalise(expr)
    for comparator in _COMPARATORS:
        if comparator in text:
            left, _, right = text.partition(comparator)
            try:
                lv = _eval(left, namespace)
                rv = _eval(right, namespace)
            except Exception:
                return ""
            # show both sides in the same unit so the comparison is readable
            if isinstance(lv, Quantity) and isinstance(rv, Quantity):
                try:
                    if lv.dimensionality == rv.dimensionality:
                        rv = rv.to(lv.units)
                except Exception:
                    pass
            return f"LHS={format_quantity(lv)} {comparator} RHS={format_quantity(rv)}"
    return ""


# --------------------------------------------------------------------------
# completeness review (deterministic, no LLM)
# --------------------------------------------------------------------------

GENERIC_SECTIONS = [
    "设计要求",
    "变量定义",
    "计算",
    "校核",
    "结论",
]


def review(doc: dict[str, Any], result: dict[str, Any]) -> dict[str, Any]:
    """Structural review of a calc book.  Returns issues with severity."""
    doc = normalise_doc(doc)
    issues: list[dict[str, str]] = []

    def issue(severity: str, code: str, message: str, hint: str = "") -> None:
        issues.append({"severity": severity, "code": code, "message": message, "hint": hint})

    if not doc["title"] or doc["title"] == "计算书":
        issue("warn", "title", "标题没有设置", "设置一个能说明对象和范围的标题")
    if not doc["requirements"]:
        issue("error", "requirements", "没有『设计要求』章节内容（输入电压/功率/温度等）", "用 requirements 列出设计输入")
    if not doc["inputs"]:
        issue("error", "inputs", "没有任何输入变量", "原理图取值 + 用户提供 + 手册参数至少要有一条")
    if not doc["steps"]:
        issue("error", "steps", "没有任何计算步骤", "用 steps 写公式")
    if len(doc["cases"]) <= 1 and len(doc["steps"]) >= 2:
        issue(
            "warn",
            "cases",
            "只算了一个工况，没有做最恶劣工况扫描",
            "至少补充最高/最低输入电压或满载/过载两种工况，并用 worst: max 取最恶劣值",
        )
    if not doc["checks"]:
        issue("error", "checks", "没有任何校核项", "每个关键选型都要有 >= / <= 的判据")

    for meta in result.get("steps", []):
        if not meta.get("values") and meta.get("worst") is None:
            continue
    for step in doc["steps"]:
        if step.get("worst") not in (None, "", "max", "min"):
            issue("error", "worst", f"步骤 {step.get('symbol')} 的 worst 只能是 max 或 min")

    # errors from the engine are hard errors
    for err in result.get("errors", []):
        issue("error", "engine", f"{err['where']}: {err['message']}")

    # checks that failed or could not be judged
    for check in result.get("checks", []):
        if check["status"] == "fail":
            issue(
                "error",
                "check_fail",
                f"校核不通过：{check['name']}（{check['detail']}）",
                "调整选型参数后重算，或在文档里明确写清风险与处置",
            )
        elif check["status"] not in ("pass",):
            issue("error", "check_unknown", f"校核无法判定：{check['name']}（{check['detail']}）")

    # assumptions must be surfaced
    assumptions = [v for v in doc["inputs"] if v.get("assume")]
    if assumptions and not any(
        b.get("type") == "note" and b.get("level") == "assume"
        for section in doc["sections"]
        for b in (section.get("blocks") or [])
    ):
        issue(
            "warn",
            "assume_note",
            f"有 {len(assumptions)} 个输入是假设值，但文档里没有『假设说明』提示块",
            "加一个 type=note level=assume 的块把假设列出来",
        )

    # unknown sources
    for v in doc["inputs"]:
        if not v.get("source"):
            issue("info", "source", f"输入 {v.get('symbol')} 没有标注来源（原理图/用户/手册/假设）")

    # sections referencing unknown symbols
    known = set(result.get("variables", {}))
    known.update(step.get("symbol") for step in result.get("steps", []) if step.get("symbol"))
    for section in doc["sections"]:
        for block in section.get("blocks") or []:
            for symbol in block.get("symbols") or []:
                if symbol not in known:
                    issue("error", "bad_symbol", f"文档引用了未计算的变量 {symbol}")

    # completeness of the narrative
    heading_text = " ".join(str(s.get("title", "")) for s in doc["sections"])
    if not doc["sections"]:
        issue("warn", "sections", "文档没有任何章节，只有计算数据", "用 sections 组织文字说明")
    if doc["sections"] and not any(k in heading_text for k in ("结论", "小结", "总结")):
        issue("warn", "conclusion", "没有结论/小结章节", "补一节结论，写清关键选型结果和风险")
    if doc["sections"] and not any(k in heading_text for k in ("知识点", "原理", "说明")):
        issue(
            "info",
            "knowledge",
            "没有知识点/原理解释章节（用户要求的『知识点全面』靠这一节体现）",
            "用 calcbook_knowledge 取卡片里的知识点，写成一节",
        )

    errors = [i for i in issues if i["severity"] == "error"]
    return {
        "ok": not errors,
        "issues": issues,
        "counts": {
            "error": len(errors),
            "warn": sum(1 for i in issues if i["severity"] == "warn"),
            "info": sum(1 for i in issues if i["severity"] == "info"),
        },
        "next": "issues 里没有 error 就可以 calcbook_render 生成文档" if not errors else "先修掉 error 级问题再生成",
    }
