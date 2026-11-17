"""Render a computed calc book into one or more output formats."""

from __future__ import annotations

import re
from pathlib import Path
from typing import Any

from . import session as session_mod
from .render_common import build_blocks
from .render_docx import render as render_docx
from .render_html import html_to_pdf, render as render_html
from .render_ipynb import render as render_ipynb
from .render_markdown import render as render_markdown
from .render_mathcad import companion_markdown, render as render_mathcad

SUPPORTED = ("docx", "pdf", "md", "ipynb", "html", "mcdx")
ALIASES = {
    "word": "docx",
    "doc": "docx",
    "docx": "docx",
    "pdf": "pdf",
    "markdown": "md",
    "md": "md",
    "notebook": "ipynb",
    "jupyter": "ipynb",
    "ipynb": "ipynb",
    "html": "html",
    "mcdx": "mcdx",
    "mathcad": "mcdx",
    "prime": "mcdx",
}


def normalise_formats(formats: list[str] | None) -> list[str]:
    if not formats:
        return ["docx", "pdf", "md"]
    out: list[str] = []
    for item in formats:
        key = str(item).strip().lower().lstrip(".")
        target = ALIASES.get(key)
        if not target:
            continue
        if target not in out:
            out.append(target)
    return out or ["docx", "pdf", "md"]


def safe_filename(text: str, fallback: str = "计算书") -> str:
    cleaned = re.sub(r'[\\/:*?"<>|\r\n\t]+', "_", (text or "").strip())
    cleaned = cleaned.strip("._ ")
    return cleaned[:80] or fallback


def render_report(
    session: dict[str, Any],
    formats: list[str] | None = None,
    filename: str = "",
    out_dir: Path | str | None = None,
) -> dict[str, Any]:
    doc = session.get("doc") or {}
    result = session.get("results")
    if not result:
        return {"ok": False, "error": "还没有计算，先调用 calcbook_compute"}

    wanted_raw = formats or session.get("formats") or ["docx", "pdf", "md"]
    formats_out = normalise_formats(wanted_raw)

    blocks = build_blocks(doc, result)
    target_dir = Path(out_dir) if out_dir else session_mod.output_dir(session)
    target_dir.mkdir(parents=True, exist_ok=True)
    out_dir = target_dir
    base = safe_filename(filename or doc.get("title") or session.get("title") or "计算书")

    outputs: list[dict[str, Any]] = []
    failures: list[dict[str, str]] = []

    for fmt in formats_out:
        try:
            if fmt == "docx":
                path = render_docx(doc, result, blocks, out_dir / f"{base}.docx")
            elif fmt == "md":
                text = render_markdown(doc, result, blocks)
                path = out_dir / f"{base}.md"
                path.write_text(text, encoding="utf-8")
            elif fmt == "ipynb":
                path = render_ipynb(doc, result, blocks, out_dir / f"{base}.ipynb")
            elif fmt == "html":
                path = render_html(doc, result, blocks, out_dir / f"{base}.html")
            elif fmt == "mcdx":
                path = render_mathcad(doc, result, out_dir / f"{base}.mathcad.txt")
                companion = out_dir / f"{base}.mathcad.md"
                companion.write_text(companion_markdown(doc, result), encoding="utf-8")
                outputs.append(
                    {
                        "format": "mcdx",
                        "path": str(path),
                        "bytes": path.stat().st_size,
                        "note": "Mathcad 定义块（可直接粘贴进 Mathcad Prime）；.mcdx 本身不可凭空生成",
                        "companion": str(companion),
                    }
                )
                continue
            elif fmt == "pdf":
                html_path = render_html(doc, result, blocks, out_dir / f"{base}.html")
                pdf_path = out_dir / f"{base}.pdf"
                ok, reason = html_to_pdf(html_path, pdf_path)
                if not ok:
                    failures.append({"format": "pdf", "reason": reason})
                    continue
                path = pdf_path
            else:
                continue
            outputs.append(
                {
                    "format": fmt,
                    "path": str(path),
                    "bytes": Path(path).stat().st_size if Path(path).exists() else 0,
                }
            )
        except Exception as exc:  # noqa: BLE001 - report instead of killing the tool
            failures.append({"format": fmt, "reason": f"{exc.__class__.__name__}: {exc}"})

    session["outputs"] = outputs
    session.setdefault("formats", formats_out)
    if outputs:
        session["stage"] = "rendered"
    session_mod.history(session, "render", f"{[o['format'] for o in outputs]} failures={len(failures)}")
    session_mod.save(session)

    return {
        "ok": bool(outputs),
        "outputs": outputs,
        "failures": failures,
        "folder": str(out_dir),
        "hint": "把 path 告诉用户；docx 可直接编辑，md 里的公式是 LaTeX 可直接粘进 Mathcad，ipynb 可重算",
    }
