"""KiCad AI 计算书 (engineering calculation book) generation.

Pipeline::

    KiCad XML netlist
          -> extract.py    sub-circuit around an anchor reference
          -> engine.py     unit-aware evaluation of the formulas the model writes
          -> knowledge.py  expert checklist cards (reference, not a template)
          -> render_*.py   docx / pdf / md / ipynb from one block list
"""

from __future__ import annotations

__version__ = "0.1.0"

from . import engine, extract, knowledge, report, session  # noqa: F401

__all__ = ["engine", "extract", "knowledge", "report", "session", "__version__"]
