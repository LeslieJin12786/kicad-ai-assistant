"""Unit-aware helpers for the calc-book (计算书) engine.

Everything the language model writes as a value goes through this module, so
``360 V``, ``12 kΩ``, ``0.074 mH`` and ``4.7 µF`` are all understood the same
way and every number in the produced document carries a unit.

Only dependency: ``pint`` (pure python).
"""

from __future__ import annotations

import math
import re
from typing import Any

import pint

ureg = pint.UnitRegistry(autoconvert_offset_to_baseunit=True)
try:  # pint >= 0.24
    ureg.formatter.default_format = "~P"
except Exception:  # pragma: no cover - older pint
    ureg.default_format = "~P"
Quantity = ureg.Quantity

# --------------------------------------------------------------------------
# text normalisation
# --------------------------------------------------------------------------

# single character replacements (symbols people actually paste from KiCad,
# datasheets and Mathcad worksheets)
_CHAR_MAP = {
    "×": "*",
    "·": "*",
    "⋅": "*",
    "∙": "*",
    "✕": "*",
    "÷": "/",
    "−": "-",
    "–": "-",
    "—": "-",
    "≈": "=",
    "≒": "=",
    "≤": "<=",
    "≥": ">=",
    "≠": "!=",
    "²": "^2",
    "³": "^3",
    "㎡": "m^2",
    "㎟": "mm^2",
    "㎠": "cm^2",
    "㎤": "cm^3",
    "℃": "degC",
    "°C": "degC",
    "Ω": "ohm",       # U+03A9 / U+2126, in circuit docs this is always ohm
    "㏀": "kohm",
    "㏁": "Mohm",
    "µ": "u",
    "μ": "u",
    "⁰": "^0",
    "¹": "^1",
    "⁴": "^4",
    "⁵": "^5",
    "⁶": "^6",
    "⁷": "^7",
    "⁸": "^8",
    "⁹": "^9",
}

_UNIT_ALIASES = {
    "sec": "s",
    "secs": "s",
    "Vrms": "V",
    "Arms": "A",
    "amp": "A",
    "amps": "A",
    "volt": "V",
    "volts": "V",
    "watt": "W",
    "watts": "W",
    "henry": "H",
    "farad": "F",
    "ohm": "ohm",
    "Ohm": "ohm",
    "ohms": "ohm",
    "K": "K",
    "degK": "K",
}

_DANGEROUS = re.compile(
    r"(__|\bimport\b|\bexec\b|\beval\b|\bopen\b|\bos\b|\bsys\b|\blambda\b)"
)


def _fix_sqrt(text: str) -> str:
    """``√2`` -> ``sqrt(2)``, ``√(a*b)`` -> ``sqrt(a*b)``."""
    if "√" not in text:
        return text
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch != "√":
            out.append(ch)
            i += 1
            continue
        i += 1
        if i < n and text[i] == "(":
            depth = 0
            j = i
            while j < n:
                if text[j] == "(":
                    depth += 1
                elif text[j] == ")":
                    depth -= 1
                    if depth == 0:
                        break
                j += 1
            out.append("sqrt" + text[i : j + 1])
            i = j + 1
        else:
            m = re.match(r"[0-9]*\.?[0-9]+", text[i:])
            if m:
                out.append("sqrt(%s)" % m.group(0))
                i += m.end()
            else:
                out.append("sqrt")
    return "".join(out)


def normalise(text: str) -> str:
    """Normalise a human/LLM written expression into python-ish syntax."""
    if text is None:
        return ""
    text = str(text)
    text = _fix_sqrt(text)
    for src, dst in _CHAR_MAP.items():
        text = text.replace(src, dst)
    return text.strip()


def guard_expression(text: str) -> None:
    """Raise if the expression looks like it tries to escape the sandbox."""
    if _DANGEROUS.search(text or ""):
        raise ValueError(
            "表达式包含不允许的内容（只支持四则运算、幂、sqrt/log/exp/三角/ceil/floor 和已定义变量）"
        )


# --------------------------------------------------------------------------
# parsing
# --------------------------------------------------------------------------

_SQRT_NUM = re.compile(r"sqrt\(\s*([-+]?\d*\.?\d+(?:[eE][-+]?\d+)?)\s*\)")


def _reduce_sqrt(text: str) -> str:
    """``sqrt(2)*276 V`` -> ``1.4142...*276 V`` so pint can parse it.

    Only used for *values*; formulas keep the ``sqrt(...)`` symbolically.
    """
    for _ in range(20):
        match = _SQRT_NUM.search(text)
        if not match:
            break
        value = float(match.group(1))
        if value < 0:
            raise ValueError("sqrt 的参数不能为负数")
        text = text[: match.start()] + repr(value**0.5) + text[match.end() :]
    return text


def parse_quantity(text: Any, default_unit: str | None = None) -> Any:
    """Parse ``"360 V"`` -> Quantity, ``"0.5"`` -> float (or Quantity if
    ``default_unit`` is given).

    Raises ``ValueError`` with a readable message when the unit is unknown.
    """
    if isinstance(text, Quantity):
        return text

    raw = _reduce_sqrt(normalise(text))

    # a range such as "360 V ~ 550 V" or "360~550V": take the bounds
    if "~" in raw and default_unit:
        parts = [p.strip() for p in raw.split("~") if p.strip()]
        if len(parts) == 2:
            lo, hi = parts
            if not re.search(r"[A-Za-z]", lo):
                lo = f"{lo} {default_unit}"
            if not re.search(r"[A-Za-z]", hi):
                hi = f"{hi} {default_unit}"
            return [parse_quantity(lo), parse_quantity(hi)]

    expr = raw
    if default_unit and not re.search(r"[A-Za-z\u0370-\u03ff]", expr.split()[0] if expr.split() else ""):
        # e.g. text "276" + default unit V -> "276 V"
        if re.fullmatch(r"[-+0-9.eE*/().\s]+", expr):
            expr = f"({expr}) * {default_unit}"

    try:
        value = ureg.parse_expression(expr)
    except Exception as exc:  # pragma: no cover - message matters more
        if default_unit:
            try:
                value = ureg.parse_expression(f"({normalise(text)}) * {default_unit}")
                return _collapse(value)
            except Exception:
                pass
        raise ValueError(
            f"无法解析数值 {text!r}（{exc}）。请写成「数值 + 单位」，例如 「360 V」/「0.074 mH」/「12 kohm」"
        ) from exc

    return _collapse(value)


def _collapse(value: Any) -> Any:
    """Turn a dimensionless Quantity into a plain float."""
    if isinstance(value, Quantity) and value.dimensionless:
        return float(value.magnitude)
    if isinstance(value, Quantity) and not hasattr(value.units, "name"):
        return value
    return value


# component values as written on a schematic: 10k, 4u7, 2n2, 100R, 1M, 4.7k
_RKM = re.compile(
    r"^\s*(?P<num>\d+(?:\.\d+)?|\.\d+)\s*(?P<mult>[pnuµmkKMGT]?)\s*(?P<frac>\d*)\s*(?P<suffix>[a-zA-ZΩ]*)\s*$"
)

_MULT = {
    "p": 1e-12,
    "n": 1e-9,
    "u": 1e-6,
    "µ": 1e-6,
    "m": 1e-3,
    "": 1.0,
    "k": 1e3,
    "K": 1e3,
    "M": 1e6,
    "G": 1e9,
    "T": 1e12,
}

_UNIT_BY_PREFIX = {
    "R": "ohm",
    "C": "F",
    "L": "H",
    "D": None,
    "FB": None,
    "Q": None,
}


def parse_component_value(value: str, ref: str = "") -> tuple[float | None, str | None, str]:
    """Parse a KiCad component value field into ``(si_value, unit, note)``.

    Handles ``10k``, ``4u7``, ``2n2``, ``100R``, ``1M``, ``4.7kΩ``, ``100nF``,
    ``10uF/25V`` (voltage rating is dropped into the note), ``0R05``.
    """
    if value is None:
        return None, None, ""
    text = str(value).strip()
    if not text:
        return None, None, ""

    note = ""
    if "/" in text:
        text, _, tail = text.partition("/")
        note = f"额外标注: {tail.strip()}"
        text = text.strip()

    prefix = re.match(r"^[A-Za-z]+", ref or "")
    unit_hint = None
    if prefix:
        base = prefix.group(0).rstrip("0123456789")
        for key in ("FB", "R", "C", "L", "D", "Q"):
            if base.upper().startswith(key):
                unit_hint = _UNIT_BY_PREFIX.get(key)
                break

    m = _RKM.match(text.replace("Ω", "").replace("ohm", ""))
    if not m:
        return None, None, note or "无法识别的器件值"

    num = m.group("num")
    mult = m.group("mult")
    frac = m.group("frac") or ""
    suffix = m.group("suffix") or ""

    # 4u7 / 2n2 / 0R05 style: the trailing digit continues the mantissa
    if frac:
        num = f"{num}.{frac}"

    try:
        base_value = float(num) * _MULT.get(mult, 1.0)
    except ValueError:
        return None, None, note or "无法识别的器件值"

    # explicit unit in the value string wins over the reference-designator hint
    explicit = suffix.strip().lower()
    unit = unit_hint
    if explicit in ("f", "h", "v", "a", "w", "hz", "s", "ohm", "r"):
        mapping = {
            "f": "F",
            "h": "H",
            "v": "V",
            "a": "A",
            "w": "W",
            "hz": "Hz",
            "s": "s",
            "ohm": "ohm",
            "r": "ohm",
        }
        unit = mapping[explicit]
    elif suffix:
        note = (note + " " if note else "") + f"原始后缀 {suffix}"

    return base_value, unit, note


# --------------------------------------------------------------------------
# formatting
# --------------------------------------------------------------------------

def _fmt_number(magnitude: Any, sig: int = 5) -> str:
    if magnitude is None:
        return "?"
    try:
        value = float(magnitude)
    except (TypeError, ValueError):
        return str(magnitude)
    if value == 0:
        return "0"
    if float(value).is_integer() and abs(value) < 1e15:
        return str(int(value))
    text = f"{value:.{sig}g}"
    if "e" in text:
        mantissa, exponent = text.split("e")
        exponent = int(exponent)
        return f"{mantissa}e{exponent}"
    return text


_PREFERRED_UNITS = (
    "A", "V", "W", "T", "H", "F", "ohm", "Hz", "Wb", "K", "J", "C", "S",
    "m", "m^2", "m^3", "m/s", "s", "kg", "N", "Pa",
)


def collapse(value: Any) -> Any:
    """A dimensionless quantity is a plain number: ``0.8mH/0.32mH`` -> ``2.48``.

    Without this a ratio keeps the unit pair (``mH/mH``, ``W/V``...) and a later
    ``ceil()`` would round the wrong magnitude.
    """
    if not isinstance(value, Quantity):
        return value
    try:
        if value.dimensionless:
            return float(value.to("").magnitude)
    except Exception:
        pass
    return simplify(value)


def simplify(value: Any) -> Any:
    """``0.10182 kW/V`` -> ``101.82 A``.

    pint happily keeps compound units such as ``W/V``; a calculation book needs
    to read like an engineering document, so map equal dimensionalities onto the
    unit an engineer would have written.
    """
    if not isinstance(value, Quantity):
        return value
    try:
        dimension = value.dimensionality
    except Exception:
        return value
    unit_text = f"{value.units:~P}"
    # keep simple single units exactly as the author wrote them (mH stays mH)
    if not any(ch in unit_text for ch in "*·⋅/ "):
        return value
    for unit_name in _PREFERRED_UNITS:
        try:
            target = ureg.Unit(unit_name)
            if target.dimensionality == dimension:
                return value.to(target)
        except Exception:
            continue
    return value


def format_quantity(value: Any, prefer_unit: str | None = None, sig: int = 5) -> str:
    """Human readable ``"22.136 A"`` / ``"0.074 mH"`` / ``"0.38"``."""
    if value is None:
        return "?"
    if not isinstance(value, Quantity):
        return _fmt_number(value, sig)

    quantity = value
    if prefer_unit:
        try:
            quantity = quantity.to(prefer_unit)
        except Exception:
            quantity = simplify(quantity)
    else:
        quantity = simplify(quantity)
        try:
            magnitude = float(quantity.magnitude)
            if magnitude != 0 and not (0.01 <= abs(magnitude) < 10000):
                quantity = quantity.to_compact()
        except Exception:
            pass

    unit_text = f"{quantity.units:~P}"
    return f"{_fmt_number(quantity.magnitude, sig)} {unit_text}".strip()


def unit_of(value: Any) -> str | None:
    if isinstance(value, Quantity):
        try:
            return f"{value.units:~P}"
        except Exception:
            return None
    return None


# --------------------------------------------------------------------------
# latex helpers
# --------------------------------------------------------------------------

_GREEK_LATEX = {
    "alpha": r"\alpha", "beta": r"\beta", "gamma": r"\gamma", "delta": r"\delta",
    "Delta": r"\Delta", "epsilon": r"\varepsilon", "eta": r"\eta", "theta": r"\theta",
    "lambda": r"\lambda", "mu": r"\mu", "nu": r"\nu", "pi": r"\pi", "rho": r"\rho",
    "sigma": r"\sigma", "tau": r"\tau", "phi": r"\phi", "varphi": r"\varphi",
    "omega": r"\omega", "Omega": r"\Omega",
    "α": r"\alpha", "β": r"\beta", "γ": r"\gamma", "δ": r"\delta", "Δ": r"\Delta",
    "ε": r"\varepsilon", "η": r"\eta", "θ": r"\theta", "λ": r"\lambda", "μ": r"\mu",
    "ν": r"\nu", "π": r"\pi", "ρ": r"\rho", "σ": r"\sigma", "τ": r"\tau", "φ": r"\phi",
    "ω": r"\omega", "Ω": r"\Omega", "λ_max": r"\lambda_{max}",
}


def latex_symbol(name: str) -> str:
    """``V_OUT_MAX_RMS`` -> ``V_{OUT\\_MAX\\_RMS}``, ``lambda_max`` -> ``\\lambda_{max}``."""
    if not name:
        return ""
    if name in _GREEK_LATEX:
        return _GREEK_LATEX[name]

    # greek word prefixes: lambda_max, delta_I_L
    for greek, latex in _GREEK_LATEX.items():
        if name.startswith(greek + "_") and greek.isascii():
            rest = name[len(greek) + 1 :]
            return f"{latex}_{{{_escape_sub(rest)}}}"

    if "_" in name:
        head, _, tail = name.partition("_")
        return f"{_latex_head(head)}_{{{_escape_sub(tail)}}}"
    return _latex_head(name)


def _latex_head(head: str) -> str:
    if head in _GREEK_LATEX:
        return _GREEK_LATEX[head]
    if len(head) == 1:
        return head
    # multi letter heads read better inside \mathrm
    return r"\mathrm{%s}" % head.replace("\\", "")


def _escape_sub(tail: str) -> str:
    return tail.replace("_", r"\_")


# --------------------------------------------------------------------------
# misc
# --------------------------------------------------------------------------

def ceil(value: Any) -> Any:
    if isinstance(value, Quantity):
        return Quantity(math.ceil(float(value.magnitude)), value.units)
    return math.ceil(value)


def floor(value: Any) -> Any:
    if isinstance(value, Quantity):
        return Quantity(math.floor(float(value.magnitude)), value.units)
    return math.floor(value)


def to_json_number(value: Any) -> dict[str, Any] | float:
    """A JSON friendly snapshot of a value (used for session persistence)."""
    if isinstance(value, Quantity):
        base = value.to_base_units()
        return {
            "kind": "quantity",
            "magnitude": float(base.magnitude),
            "unit": f"{base.units:~P}",
            "display": format_quantity(value),
        }
    return {"kind": "number", "magnitude": float(value), "display": _fmt_number(value)}


def from_json_value(data: Any) -> Any:
    if isinstance(data, dict) and data.get("kind") == "quantity":
        return Quantity(data["magnitude"], data["unit"])
    if isinstance(data, dict) and data.get("kind") == "number":
        return float(data["magnitude"])
    return data
