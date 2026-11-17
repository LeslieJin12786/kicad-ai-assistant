"""Plots generated from the model's formulas.

The reference calculation book shows a 3-D surface of "required inductance vs
input/output voltage" - that figure is derived data, not a drawing, so it must be
generated from the same expressions the engine evaluates.
"""

from __future__ import annotations

import math
from pathlib import Path
from typing import Any

from .engine import EVAL_ENV, _Scope, evaluate, normalise
from .units import Quantity, format_quantity, from_json_value, parse_quantity, ureg

try:  # matplotlib is optional: plots fail gracefully without it
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.font_manager import FontProperties

    _HAVE_MPL = True
except Exception:  # pragma: no cover
    _HAVE_MPL = False

try:
    import numpy as np

    _HAVE_NUMPY = True
except Exception:  # pragma: no cover
    _HAVE_NUMPY = False


_CJK_FONT_CANDIDATES = [
    r"C:\Windows\Fonts\msyh.ttc",
    r"C:\Windows\Fonts\msyhl.ttc",
    r"C:\Windows\Fonts\simhei.ttf",
    r"C:\Windows\Fonts\simsun.ttc",
    r"C:\Windows\Fonts\Deng.ttf",
]

PLOT_TYPES = ("curve", "surface", "family", "tolerance")


def _cjk_font():
    for candidate in _CJK_FONT_CANDIDATES:
        if Path(candidate).exists():
            try:
                return FontProperties(fname=candidate)
            except Exception:
                continue
    return None


def _namespace(doc: dict[str, Any], result: dict[str, Any] | None, variables: dict[str, Any] | None) -> dict[str, Any]:
    """Inputs + computed step values, so a plot expression can reference them."""
    namespace: dict[str, Any] = {}
    for item in doc.get("inputs") or []:
        symbol = str(item.get("symbol") or "").strip()
        if not symbol:
            continue
        try:
            value = parse_quantity(item.get("expr"), item.get("unit"))
        except ValueError:
            continue
        if isinstance(value, list):
            continue
        namespace[symbol] = value
    for symbol, var in (variables or {}).items():
        if var.get("kind") in ("range", "step_range"):
            continue  # a range is not a scalar; the plot must sweep it explicitly
        try:
            value = from_json_value(var.get("value"))
        except Exception:
            continue
        if isinstance(value, (Quantity, int, float)):
            namespace.setdefault(symbol, value)
    return namespace


def _resolve_expr(spec: dict[str, Any], doc: dict[str, Any], result: dict[str, Any] | None) -> tuple[str, str | None]:
    """Either an explicit ``expr`` or the expression of a computed ``step``."""
    if spec.get("expr"):
        return str(spec["expr"]), spec.get("unit")
    step_symbol = spec.get("step")
    if step_symbol:
        for step in doc.get("steps") or []:
            if step.get("symbol") == step_symbol:
                return str(step.get("expr", "")), spec.get("unit") or step.get("unit")
        for step in (result or {}).get("steps") or []:
            if step["symbol"] == step_symbol:
                return step.get("expr", ""), spec.get("unit") or step.get("unit")
    return "", None


def _apply_overrides(namespace: dict[str, Any], overrides: dict[str, Any] | None) -> None:
    for key, raw in (overrides or {}).items():
        try:
            namespace[key] = parse_quantity(raw)
        except ValueError as exc:
            raise ValueError(f"固定值 {key}={raw!r} 无法解析: {exc}") from exc


def _eval_array(expr: str, namespace: dict[str, Any]) -> Any:
    text = normalise(expr).replace("^", "**")
    scope = _Scope(EVAL_ENV)
    scope.update(namespace)
    if _HAVE_NUMPY:
        scope.setdefault("ceil", np.ceil)
        scope.setdefault("floor", np.floor)
    return eval(text, {"__builtins__": {}}, scope)  # noqa: S307 - same guard as engine


def _axis(spec: dict[str, Any], key: str) -> dict[str, Any]:
    axis = spec.get(key) or {}
    if not axis.get("symbol"):
        raise ValueError(f"缺少 {key}.symbol")
    low = parse_quantity(axis.get("from"))
    high = parse_quantity(axis.get("to"))
    if isinstance(low, list) or isinstance(high, list):
        raise ValueError(f"{key} 的 from/to 必须是单个数值+单位")
    points = int(axis.get("points") or 60)
    points = max(2, min(400, points))
    if isinstance(low, Quantity) and isinstance(high, Quantity):
        low = low.to(high.units)
        unit = high.units
        values = np.linspace(float(low.magnitude), float(high.magnitude), points)
        array = Quantity(values, unit)
        label = _axis_label(axis, axis["symbol"], f"{unit:~P}")
    else:
        values = np.linspace(float(low), float(high), points)
        array = values
        label = _axis_label(axis, axis["symbol"], None)
    return {"symbol": axis["symbol"], "array": array, "values": values, "label": label}


def _axis_label(axis: dict[str, Any], fallback: str, unit: str | None) -> str:
    label = str(axis.get("label") or fallback)
    if unit and "(" not in label and "（" not in label:
        label = f"{label} ({unit})"
    return label


def _magnitude(value: Any, prefer_unit: str | None) -> tuple[Any, str]:
    """Quantity (or array) -> (float array, unit text)."""
    if isinstance(value, Quantity):
        if prefer_unit:
            try:
                value = value.to(prefer_unit)
            except Exception:
                pass
        return np.asarray(value.magnitude, dtype=float), f"{value.units:~P}"
    return np.asarray(value, dtype=float), ""


def make_plot(
    spec: dict[str, Any],
    doc: dict[str, Any],
    result: dict[str, Any] | None,
    variables: dict[str, Any] | None,
    target: Path,
) -> dict[str, Any]:
    if not _HAVE_MPL or not _HAVE_NUMPY:
        return {"ok": False, "error": "本机没有 matplotlib，无法生成图表（文字/表格输出不受影响）"}

    plot_type = str(spec.get("type") or "curve")
    if plot_type not in PLOT_TYPES:
        return {"ok": False, "error": f"不支持的图表类型 {plot_type}，可用: {list(PLOT_TYPES)}"}

    expr, unit = _resolve_expr(spec, doc, result)
    if not expr:
        return {"ok": False, "error": "必须给 expr，或用 step 指定某个已计算的步骤符号"}

    namespace = _namespace(doc, result, variables)
    _apply_overrides(namespace, spec.get("vars"))

    font = _cjk_font()
    title = str(spec.get("title") or "")
    x_label = str(spec.get("x_label") or "")
    y_label = str(spec.get("y_label") or "")
    dpi = int(spec.get("dpi") or 160)

    plt.rcParams["axes.unicode_minus"] = False
    target.parent.mkdir(parents=True, exist_ok=True)

    if plot_type == "curve":
        axis = _axis(spec, "x")
        namespace[axis["symbol"]] = axis["array"]
        try:
            values = _eval_array(expr, namespace)
        except Exception as exc:
            return {"ok": False, "error": _explain(exc)}
        magnitudes, unit_text = _magnitude(values, unit)
        figure, ax = plt.subplots(figsize=(7.2, 4.2))
        ax.plot(axis["values"], magnitudes, color="#1F3864", linewidth=1.8)
        ax.grid(True, linestyle=":", alpha=0.6)
        ax.set_xlabel(x_label or axis["label"], fontproperties=font)
        ax.set_ylabel(y_label or f"{spec.get('expr_name') or unit_text or '值'}", fontproperties=font)
        if title:
            ax.set_title(title, fontproperties=font)
        _annotate_extremes(ax, axis["values"], magnitudes, font)
        figure.tight_layout()
        summary = _summary(axis["values"], magnitudes)
        figure.savefig(target, dpi=dpi)
        plt.close(figure)
        return {"ok": True, "path": str(target), "type": plot_type, "unit": unit_text, **summary}

    if plot_type == "family":
        axis = _axis(spec, "x")
        param = spec.get("param") or {}
        symbol = param.get("symbol")
        raw_values = param.get("values") or []
        if not symbol or not raw_values:
            return {"ok": False, "error": "family 图需要 param.symbol 和 param.values 列表"}
        figure, ax = plt.subplots(figsize=(7.2, 4.4))
        summary: dict[str, Any] = {}
        for index, raw in enumerate(raw_values):
            namespace[axis["symbol"]] = axis["array"]
            namespace[symbol] = parse_quantity(raw)
            try:
                values = _eval_array(expr, namespace)
            except Exception as exc:
                plt.close(figure)
                return {"ok": False, "error": _explain(exc)}
            magnitudes, unit_text = _magnitude(values, unit)
            ax.plot(axis["values"], magnitudes, linewidth=1.6, label=f"{symbol} = {raw}")
            summary[str(raw)] = _summary(axis["values"], magnitudes)
        ax.grid(True, linestyle=":", alpha=0.6)
        ax.set_xlabel(x_label or axis["label"], fontproperties=font)
        ax.set_ylabel(y_label or (unit_text or "值"), fontproperties=font)
        if title:
            ax.set_title(title, fontproperties=font)
        legend = ax.legend(prop=font) if font else ax.legend()
        figure.tight_layout()
        figure.savefig(target, dpi=dpi)
        plt.close(figure)
        return {"ok": True, "path": str(target), "type": plot_type, "unit": unit_text, "per_param": summary}

    if plot_type == "surface":
        x_axis = _axis(spec, "x")
        y_axis = _axis(spec, "y")
        grid_x, grid_y = np.meshgrid(x_axis["values"], y_axis["values"])
        namespace[x_axis["symbol"]] = Quantity(grid_x, x_axis["array"].units) if isinstance(
            x_axis["array"], Quantity
        ) else grid_x
        namespace[y_axis["symbol"]] = Quantity(grid_y, y_axis["array"].units) if isinstance(
            y_axis["array"], Quantity
        ) else grid_y
        try:
            values = _eval_array(expr, namespace)
        except Exception as exc:
            return {"ok": False, "error": _explain(exc)}
        magnitudes, unit_text = _magnitude(values, unit)
        figure = plt.figure(figsize=(8.0, 5.2))
        ax = figure.add_subplot(111, projection="3d")
        surface = ax.plot_surface(
            grid_x, grid_y, magnitudes, cmap="viridis", edgecolor="k", linewidth=0.15, alpha=0.92
        )
        ax.set_xlabel(code_label(x_axis["label"]), fontproperties=font, labelpad=8)
        ax.set_ylabel(code_label(y_axis["label"]), fontproperties=font, labelpad=8)
        ax.set_zlabel(code_label(y_label or (unit_text or "值")), fontproperties=font, labelpad=8)
        if title:
            ax.set_title(title, fontproperties=font, pad=14)
        figure.colorbar(surface, shrink=0.6, label=unit_text or None)
        figure.tight_layout()
        figure.savefig(target, dpi=dpi)
        plt.close(figure)
        flat = np.asarray(magnitudes, dtype=float)
        index = np.unravel_index(np.nanargmax(flat), flat.shape)
        return {
            "ok": True,
            "path": str(target),
            "type": plot_type,
            "unit": unit_text,
            "max": float(flat[index]),
            "max_at": {
                x_axis["symbol"]: float(x_axis["values"][index[1]]),
                y_axis["symbol"]: float(y_axis["values"][index[0]]),
            },
            "min": float(np.nanmin(flat)),
        }

    # ---- tolerance / Monte Carlo ------------------------------------
    tolerances = spec.get("tolerances") or {}
    if not tolerances:
        return {"ok": False, "error": 'tolerance 图需要 tolerances，如 {"lambda_max": 0.1}'}
    samples = int(spec.get("samples") or 2000)
    samples = max(100, min(20000, samples))
    rng = np.random.default_rng(int(spec.get("seed") or 20261117))
    outcomes = []
    base = dict(namespace)
    for _ in range(samples):
        namespace = dict(base)
        for key, tolerance in tolerances.items():
            origin = base.get(key)
            if origin is None:
                return {"ok": False, "error": f"tolerances 里的 {key} 不在输入变量里"}
            factor = 1.0 + rng.uniform(-abs(float(tolerance)), abs(float(tolerance)))
            namespace[key] = origin * factor if isinstance(origin, Quantity) else origin * factor
        try:
            values = _eval_array(expr, namespace)
            magnitude, unit_text = _magnitude(values, unit)
            outcomes.append(float(magnitude))
        except Exception as exc:
            return {"ok": False, "error": _explain(exc)}
    array = np.asarray(outcomes, dtype=float)
    figure, ax = plt.subplots(figsize=(7.2, 4.2))
    ax.hist(array, bins=50, color="#4472C4", alpha=0.85, edgecolor="white")
    low, high = float(array.min()), float(array.max())
    top = ax.get_ylim()[1] * 1.16
    ax.set_ylim(0, top)
    for percentile, color in ((5, "#C00000"), (50, "#1F3864"), (95, "#C00000")):
        value = float(np.percentile(array, percentile))
        ax.axvline(value, color=color, linestyle="--", linewidth=1.2)
        ax.text(
            value,
            top * 0.97,
            f"P{percentile}={value:.4g}",
            fontproperties=font,
            fontsize=8,
            color=color,
            ha="center",
            va="top",
        )
    ax.set_xlim(min(low, low) - (high - low) * 0.03, high + (high - low) * 0.03)
    ax.set_xlabel(y_label or (unit_text or "值"), fontproperties=font)
    ax.set_ylabel("样本数", fontproperties=font)
    if title:
        ax.set_title(title, fontproperties=font)
    ax.grid(True, linestyle=":", alpha=0.5)
    figure.tight_layout()
    figure.savefig(target, dpi=dpi)
    plt.close(figure)
    return {
        "ok": True,
        "path": str(target),
        "type": plot_type,
        "unit": unit_text,
        "samples": samples,
        "mean": float(array.mean()),
        "std": float(array.std()),
        "p5": float(np.percentile(array, 5)),
        "p50": float(np.percentile(array, 50)),
        "p95": float(np.percentile(array, 95)),
        "min": float(array.min()),
        "max": float(array.max()),
    }


def code_label(text: str) -> str:
    """3-D axes need short labels, symbols are already short."""
    return text


def _summary(x_values: Any, y_values: Any) -> dict[str, Any]:
    try:
        flat = np.asarray(y_values, dtype=float)
        index = int(np.nanargmax(flat))
        return {
            "max": float(flat[index]),
            "max_at": float(np.asarray(x_values, dtype=float)[index]),
            "min": float(np.nanmin(flat)),
        }
    except Exception:
        return {}


def _annotate_extremes(ax, x_values, y_values, font) -> None:
    try:
        flat = np.asarray(y_values, dtype=float)
        index = int(np.nanargmax(flat))
        ax.plot([x_values[index]], [flat[index]], "o", color="#C00000", markersize=5)
        ax.annotate(
            f"最大 {flat[index]:.4g}",
            xy=(x_values[index], flat[index]),
            xytext=(8, 8),
            textcoords="offset points",
            color="#C00000",
            fontproperties=font,
            fontsize=8,
        )
    except Exception:
        pass


def _explain(exc: Exception) -> str:
    text = str(exc)
    if isinstance(exc, NameError):
        import re

        missing = re.search(r"name '([^']+)' is not defined", text)
        if missing:
            return f"未知变量 {missing.group(1)}：请用 vars 固定它，或先把它定义成输入"
    if isinstance(exc, ZeroDivisionError):
        return "除零：扫描范围里包含使分母为 0 的点（常见于 V_IN=0 或占空比=1）"
    return f"{exc.__class__.__name__}: {text}"
