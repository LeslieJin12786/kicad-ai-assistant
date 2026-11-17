"""HTML renderer + PDF export (headless Edge / Chrome).

There is no LaTeX and no LibreOffice on a typical KiCad workstation, so the PDF
is produced from this HTML with the Edge that already ships with Windows.
"""

from __future__ import annotations

import html as html_lib
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path
from typing import Any

from .render_common import STATUS_MARK, STATUS_TEXT

# 浏览器无头打印的超时；调用方可能是 KiCad 的 UI 线程，不能久等
BROWSER_TIMEOUT = 25

NOTE_STYLE = {
    "assume": ("#FFF2CC", "#7F6000", "假设"),
    "warn": ("#FDE7E9", "#A61B29", "注意"),
    "info": ("#EAF1FA", "#1F3864", "说明"),
    "pass": ("#E9F5EC", "#1E7B34", "结论"),
    "knowledge": ("#EFF7EE", "#1E5B2E", "知识点"),
}

_EDGE_CANDIDATES = [
    r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Google\Chrome\Application\chrome.exe",
    r"C:\Program Files (x86)\Google\Chrome\Application\chrome.exe",
]

CSS = """
@page { size: A4; margin: 18mm 16mm 16mm 16mm; }
body { font-family: "Microsoft YaHei", "微软雅黑", "SimSun", serif; font-size: 10.5pt;
       line-height: 1.55; color: #1a1a1a; }
h1.doc-title { font-size: 19pt; text-align: center; color: #1F3864; margin: 0 0 2pt 0; }
.subtitle { text-align: center; font-size: 9.5pt; color: #595959;
            border-bottom: 1.5pt solid #1F3864; padding-bottom: 5pt; margin-bottom: 14pt; }
h1 { font-size: 14pt; color: #1F3864; margin: 16pt 0 6pt; border-left: 4pt solid #1F3864;
     padding-left: 6pt; }
h2 { font-size: 12pt; color: #1F3864; margin: 12pt 0 5pt; }
h3 { font-size: 11pt; color: #1F3864; margin: 10pt 0 4pt; }
p { margin: 4pt 0; }
ul, ol { margin: 4pt 0 4pt 18pt; padding: 0; }
li { margin: 1pt 0; }
table { border-collapse: collapse; width: 100%; margin: 6pt 0 10pt; font-size: 9pt; }
th { background: #D9E2F3; border: 0.6pt solid #8EA9DB; padding: 3pt 4pt; text-align: left; }
td { border: 0.6pt solid #A6A6A6; padding: 3pt 4pt; vertical-align: top; }
tr { page-break-inside: avoid; }
.step { margin: 7pt 0 3pt; display: flex; }
.step .label { width: 42mm; flex: 0 0 42mm; color: #595959; font-size: 10pt; padding-right: 4pt; }
.step .formula-box { flex: 1 1 auto; }
.formula { font-family: "Cambria Math", "Times New Roman", serif; font-style: italic;
           color: #1F3864; font-size: 11pt; }
.formula sub, .formula sup { font-size: 70%; font-style: normal; }
.num { color: #C00000; font-weight: 700; font-style: normal; }
.unit { color: #1F3864; }
.cases { font-size: 9.5pt; color: #404040; margin-left: 42mm; margin-top: 1pt; }
.cases b { color: #C00000; }
.desc { font-size: 8.5pt; color: #595959; margin-left: 42mm; margin-bottom: 4pt; }
.callout { border-left: 3pt solid #BF9000; padding: 5pt 8pt; margin: 7pt 0; font-size: 10pt;
           page-break-inside: avoid; }
.callout .badge { font-weight: 700; margin-right: 4pt; }
.result-pass { color: #1E7B34; font-weight: 700; }
.result-fail { color: #C00000; font-weight: 700; }
.result-unknown { color: #B06A00; font-weight: 700; }
img { max-width: 100%; display: block; margin: 8pt auto; }
.caption { text-align: center; font-size: 9pt; color: #595959; margin-top: -4pt; }
"""


def math_html(text: str) -> str:
    """Typeset identifiers: ``V_OUT_MIN`` -> ``V<sub>OUT_MIN</sub>``."""
    escaped = html_lib.escape(text or "")

    def symbol(match: re.Match[str]) -> str:
        head, subs = match.group(1), match.group(2)
        return f"{head}<sub>{subs.strip('_')}</sub>"

    escaped = re.sub(r"\b([A-Za-zΔδ]{1,4})((?:_[A-Za-z0-9]+)+)\b", symbol, escaped)
    escaped = re.sub(r"\^([-0-9.]+)", r"<sup>\1</sup>", escaped)
    return escaped


def _split_value(display: str) -> tuple[str, str]:
    m = re.match(r"^([-+0-9.eE]+)\s*(.*)$", (display or "").strip())
    if not m:
        return display or "", ""
    return m.group(1), m.group(2)


def render(doc_spec: dict[str, Any], result: dict[str, Any], blocks: list[dict[str, Any]], path: Path) -> Path:
    body: list[str] = []
    for block in blocks:
        kind = block["kind"]
        if kind == "title":
            body.append(f'<h1 class="doc-title">{html_lib.escape(block["text"])}</h1>')
            if block.get("subtitle"):
                body.append(f'<div class="subtitle">{html_lib.escape(block["subtitle"])}</div>')
        elif kind == "heading":
            level = min(3, max(1, block["level"]))
            body.append(f"<h{level}>{html_lib.escape(block['text'])}</h{level}>")
        elif kind == "para":
            body.append(f"<p>{inline_html(block['text'])}</p>")
        elif kind == "bullets":
            items = "".join(f"<li>{inline_html(i)}</li>" for i in block["items"])
            body.append(f"<ul>{items}</ul>")
        elif kind == "numbered":
            items = "".join(f"<li>{inline_html(i)}</li>" for i in block["items"])
            body.append(f"<ol>{items}</ol>")
        elif kind in ("note", "knowledge"):
            level = block.get("level", "info") if kind == "note" else "knowledge"
            fill, color, label = NOTE_STYLE.get(level, NOTE_STYLE["info"])
            body.append(
                f'<div class="callout" style="background:{fill};border-left-color:{color}">'
                f'<span class="badge" style="color:{color}">{label}</span>'
                f"{inline_html(block['text'])}</div>"
            )
        elif kind == "step":
            body.append(_step_html(block))
        elif kind in ("vars", "table"):
            body.append(_table_html(block))
        elif kind == "checks":
            body.append(_checks_html(block["rows"]))
        elif kind == "image":
            image = Path(str(block["path"]))
            if image.exists():
                uri = image.as_uri()
                body.append(f'<img src="{uri}" alt="{html_lib.escape(block.get("caption", ""))}">')
                if block.get("caption"):
                    body.append(f'<div class="caption">{html_lib.escape(block["caption"])}</div>')

    document = f"""<!DOCTYPE html>
<html lang="zh-CN"><head><meta charset="utf-8">
<title>{html_lib.escape(doc_spec.get("title", "计算书"))}</title>
<style>{CSS}</style></head>
<body>
{chr(10).join(body)}
</body></html>
"""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(document, encoding="utf-8")
    return path


def inline_html(text: str) -> str:
    escaped = html_lib.escape(text or "")
    escaped = re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", escaped)
    escaped = re.sub(r"`(.+?)`", r"<code>\1</code>", escaped)
    return escaped


def _step_html(block: dict[str, Any]) -> str:
    results = block.get("results") or []
    formula = math_html(block.get("formula", ""))
    if len(results) == 1:
        number, unit = _split_value(results[0]["display"])
        formula += f' <span style="font-style:normal">=</span> <span class="num">{html_lib.escape(number)}</span>'
        if unit:
            formula += f' <span class="unit">{html_lib.escape(unit)}</span>'
    parts = [
        '<div class="step">',
        f'<div class="label">{html_lib.escape(block["label"])}</div>',
        f'<div class="formula-box"><span class="formula">{formula}</span></div>',
        "</div>",
    ]
    if len(results) > 1:
        items = "".join(
            f'{html_lib.escape(r["case"])}：<b>{html_lib.escape(_split_value(r["display"])[0])}</b> '
            f'{html_lib.escape(_split_value(r["display"])[1])}　'
            for r in results
        )
        parts.append(f'<div class="cases">{items}</div>')
    if block.get("desc"):
        parts.append(f'<div class="desc">{html_lib.escape(block["desc"])}</div>')
    return "".join(parts)


def _table_html(block: dict[str, Any]) -> str:
    header = block.get("header") or []
    rows = block.get("rows") or []
    if not header and not rows:
        return ""
    out = []
    if block.get("caption"):
        out.append(f'<p><b>{html_lib.escape(block["caption"])}</b></p>')
    out.append("<table>")
    if header:
        out.append("<tr>" + "".join(f"<th>{inline_html(str(h))}</th>" for h in header) + "</tr>")
    for row in rows:
        out.append("<tr>" + "".join(f"<td>{inline_html(str(c))}</td>" for c in row) + "</tr>")
    out.append("</table>")
    return "".join(out)


def _checks_html(rows: list[dict[str, Any]]) -> str:
    if not rows:
        return '<p style="color:#595959">（暂无校核项）</p>'
    out = [
        "<table><tr><th>校核项</th><th>判据</th><th>计算结果</th><th>结论</th></tr>"
    ]
    for row in rows:
        status = row.get("status", "unknown")
        css = {"pass": "result-pass", "fail": "result-fail"}.get(status, "result-unknown")
        out.append(
            "<tr>"
            f"<td>{inline_html(str(row.get('name', '')))}</td>"
            f"<td><code>{html_lib.escape(str(row.get('expr', '')))}</code></td>"
            f"<td>{html_lib.escape(str(row.get('detail', '')))}</td>"
            f'<td class="{css}">{STATUS_MARK.get(status, "?")} {STATUS_TEXT.get(status, "待确认")}</td>'
            "</tr>"
        )
    out.append("</table>")
    return "".join(out)


# --------------------------------------------------------------------------
# pdf
# --------------------------------------------------------------------------

def find_browser() -> str | None:
    for candidate in _EDGE_CANDIDATES:
        if os.path.exists(candidate):
            return candidate
    return None


def html_to_pdf(html_path: Path, pdf_path: Path) -> tuple[bool, str]:
    """Print HTML to PDF with headless Edge/Chrome.

    Rendering happens on the UI thread of the caller (KiCad), so the timeout is
    deliberately short: a hung browser must not freeze the editor.  Word/Markdown
    output is unaffected when this fails.
    """
    browser = find_browser()
    if not browser:
        return False, "本机没有找到 Edge / Chrome，无法导出 PDF（docx / md / ipynb 不受影响）"
    pdf_path.parent.mkdir(parents=True, exist_ok=True)
    profile = Path(tempfile.mkdtemp(prefix="kicad-calcbook-"))
    command = [
        browser,
        "--headless=new",
        "--disable-gpu",
        "--no-sandbox",
        "--no-pdf-header-footer",
        "--no-first-run",
        "--no-default-browser-check",
        "--disable-extensions",
        "--disable-background-networking",
        "--disable-sync",
        "--disable-features=Translate,MediaRouter",
        f"--user-data-dir={profile}",
        f"--print-to-pdf={pdf_path}",
        html_path.as_uri(),
    ]

    process = None
    try:
        process = subprocess.Popen(
            command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
        )
        process.wait(timeout=BROWSER_TIMEOUT)
    except subprocess.TimeoutExpired:
        _kill_tree(process.pid if process else 0)
        return False, (
            f"生成 PDF 超时（{BROWSER_TIMEOUT} 秒内浏览器无响应）。"
            "docx / md 已正常生成，PDF 可稍后重试或改用 docx"
        )
    except Exception as exc:  # noqa: BLE001 - report, don't crash the tool
        return False, f"调用 {Path(browser).name} 生成 PDF 失败: {exc}"
    finally:
        shutil.rmtree(profile, ignore_errors=True)

    if pdf_path.exists() and pdf_path.stat().st_size > 1024:
        return True, ""
    code = process.returncode if process else -1
    return False, f"{Path(browser).name} 退出码 {code}，未生成有效 PDF"


def _kill_tree(pid: int) -> None:
    if not pid:
        return
    try:
        if os.name == "nt":
            subprocess.run(
                ["taskkill", "/F", "/T", "/PID", str(pid)],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                timeout=15,
            )
        else:
            os.kill(pid, 9)
    except Exception:
        pass
