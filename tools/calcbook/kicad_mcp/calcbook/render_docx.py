"""Word (.docx) renderer - the main deliverable format.

Layout follows the style hardware engineers use in Mathcad worksheets: a label
column on the left, the formula on the right, the result in bold, and yellow
callouts for values that still need confirmation.
"""

from __future__ import annotations

import re
from pathlib import Path
from typing import Any

from docx import Document
from docx.enum.section import WD_SECTION
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.enum.text import WD_ALIGN_PARAGRAPH, WD_TAB_ALIGNMENT
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Cm, Pt, RGBColor

from .render_common import STATUS_MARK, STATUS_TEXT, inline_runs

CJK_FONT = "宋体"
CJK_HEAD_FONT = "微软雅黑"
LATIN_FONT = "Times New Roman"
LABEL_COL_CM = 4.6

FORMULA_COLOR = RGBColor(0x1F, 0x38, 0x64)
RESULT_COLOR = RGBColor(0xC0, 0x00, 0x00)
MUTED_COLOR = RGBColor(0x59, 0x59, 0x59)
STATUS_COLOR = {
    "pass": RGBColor(0x1E, 0x7B, 0x34),
    "fail": RGBColor(0xC0, 0x00, 0x00),
    "unknown": RGBColor(0xB0, 0x6A, 0x00),
}
NOTE_FILL = {"assume": "FFF2CC", "warn": "FDE7E9", "info": "EAF1FA", "pass": "E9F5EC"}
NOTE_LABEL = {"assume": "假设", "warn": "注意", "info": "说明", "pass": "结论"}


# --------------------------------------------------------------------------
# low level helpers
# --------------------------------------------------------------------------

def _set_font(
    run,
    name: str = CJK_FONT,
    size: float | None = None,
    bold: bool | None = None,
    italic: bool | None = None,
    color: RGBColor | None = None,
) -> None:
    run.font.name = LATIN_FONT if name == CJK_FONT else name
    rpr = run._element.get_or_add_rPr()
    rfonts = rpr.find(qn("w:rFonts"))
    if rfonts is None:
        rfonts = OxmlElement("w:rFonts")
        rpr.insert(0, rfonts)
    rfonts.set(qn("w:ascii"), LATIN_FONT if name == CJK_FONT else name)
    rfonts.set(qn("w:hAnsi"), LATIN_FONT if name == CJK_FONT else name)
    rfonts.set(qn("w:eastAsia"), name)
    if size is not None:
        run.font.size = Pt(size)
    if bold is not None:
        run.font.bold = bold
    if italic is not None:
        run.font.italic = italic
    if color is not None:
        run.font.color.rgb = color


def _shade_paragraph(paragraph, fill: str) -> None:
    p_pr = paragraph._p.get_or_add_pPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:val"), "clear")
    shd.set(qn("w:color"), "auto")
    shd.set(qn("w:fill"), fill)
    p_pr.append(shd)


def _shade_cell(cell, fill: str) -> None:
    tc_pr = cell._tc.get_or_add_tcPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:val"), "clear")
    shd.set(qn("w:color"), "auto")
    shd.set(qn("w:fill"), fill)
    tc_pr.append(shd)


def _add_bottom_border(paragraph, color: str = "1F3864", size: int = 12) -> None:
    p_pr = paragraph._p.get_or_add_pPr()
    borders = OxmlElement("w:pBdr")
    bottom = OxmlElement("w:bottom")
    bottom.set(qn("w:val"), "single")
    bottom.set(qn("w:sz"), str(size))
    bottom.set(qn("w:space"), "1")
    bottom.set(qn("w:color"), color)
    borders.append(bottom)
    p_pr.append(borders)


def _add_page_footer(section) -> None:
    paragraph = section.footer.paragraphs[0]
    paragraph.alignment = WD_ALIGN_PARAGRAPH.CENTER
    run = paragraph.add_run("第 ")
    _set_font(run, size=9, color=MUTED_COLOR)
    _add_field(paragraph, "PAGE")
    run = paragraph.add_run(" 页 / 共 ")
    _set_font(run, size=9, color=MUTED_COLOR)
    _add_field(paragraph, "NUMPAGES")
    run = paragraph.add_run(" 页")
    _set_font(run, size=9, color=MUTED_COLOR)


def _add_field(paragraph, field: str) -> None:
    run = paragraph.add_run()
    begin = OxmlElement("w:fldChar")
    begin.set(qn("w:fldCharType"), "begin")
    instr = OxmlElement("w:instrText")
    instr.set(qn("xml:space"), "preserve")
    instr.text = f" {field} "
    separate = OxmlElement("w:fldChar")
    separate.set(qn("w:fldCharType"), "separate")
    text = OxmlElement("w:t")
    text.text = "1"
    end = OxmlElement("w:fldChar")
    end.set(qn("w:fldCharType"), "end")
    run._r.append(begin)
    run._r.append(instr)
    run._r.append(separate)
    run._r.append(text)
    run._r.append(end)
    _set_font(run, size=9, color=MUTED_COLOR)


def _new_table(doc, rows: int, cols: int, widths_cm: list[float] | None = None):
    table = doc.add_table(rows=rows, cols=cols)
    table.style = "Table Grid"
    table.alignment = WD_TABLE_ALIGNMENT.CENTER
    table.autofit = True
    if widths_cm:
        for row in table.rows:
            for index, width in enumerate(widths_cm[: len(row.cells)]):
                row.cells[index].width = Cm(width)
    return table


def _cell_text(cell, text: str, size: float = 9, bold: bool = False, color: RGBColor | None = None) -> None:
    cell.text = ""
    paragraph = cell.paragraphs[0]
    paragraph.paragraph_format.space_before = Pt(1)
    paragraph.paragraph_format.space_after = Pt(1)
    for run_data in inline_runs(text or ""):
        run = paragraph.add_run(run_data["text"])
        _set_font(
            run,
            name="Consolas" if run_data.get("code") else CJK_FONT,
            size=size,
            bold=bold or run_data.get("bold"),
            italic=run_data.get("italic"),
            color=color,
        )


# --------------------------------------------------------------------------
# block renderers
# --------------------------------------------------------------------------

def render(doc_spec: dict[str, Any], result: dict[str, Any], blocks: list[dict[str, Any]], path: Path) -> Path:
    document = Document()

    section = document.sections[0]
    section.page_height = Cm(29.7)
    section.page_width = Cm(21.0)
    section.top_margin = Cm(2.0)
    section.bottom_margin = Cm(2.0)
    section.left_margin = Cm(2.2)
    section.right_margin = Cm(2.2)
    _add_page_footer(section)

    normal = document.styles["Normal"]
    normal.font.name = LATIN_FONT
    normal.font.size = Pt(10.5)
    normal.element.rPr.rFonts.set(qn("w:eastAsia"), CJK_FONT)
    normal.paragraph_format.space_after = Pt(3)
    normal.paragraph_format.line_spacing = 1.25

    for level, size in ((1, 14.0), (2, 12.0), (3, 11.0)):
        style = document.styles[f"Heading {level}"]
        style.font.name = CJK_HEAD_FONT
        style.font.size = Pt(size)
        style.font.bold = True
        style.font.color.rgb = RGBColor(0x1F, 0x38, 0x64)
        rpr = style.element.get_or_add_rPr()
        rfonts = rpr.find(qn("w:rFonts"))
        if rfonts is None:
            rfonts = OxmlElement("w:rFonts")
            rpr.insert(0, rfonts)
        rfonts.set(qn("w:eastAsia"), CJK_HEAD_FONT)

    for block in blocks:
        _render_block(document, block)

    document.core_properties.title = doc_spec.get("title", "计算书")
    document.core_properties.author = doc_spec.get("designer") or "KiCad AI 助手"
    document.core_properties.comments = "由 KiCad AI 助手生成"
    path.parent.mkdir(parents=True, exist_ok=True)
    document.save(str(path))
    return path


def _render_block(document, block: dict[str, Any]) -> None:
    kind = block["kind"]

    if kind == "title":
        paragraph = document.add_paragraph()
        paragraph.alignment = WD_ALIGN_PARAGRAPH.CENTER
        paragraph.paragraph_format.space_before = Pt(0)
        paragraph.paragraph_format.space_after = Pt(2)
        run = paragraph.add_run(block["text"])
        _set_font(run, name=CJK_HEAD_FONT, size=18, bold=True, color=FORMULA_COLOR)
        if block.get("subtitle"):
            sub = document.add_paragraph()
            sub.alignment = WD_ALIGN_PARAGRAPH.CENTER
            run = sub.add_run(block["subtitle"])
            _set_font(run, size=9.5, color=MUTED_COLOR)
            _add_bottom_border(sub)
        return

    if kind == "heading":
        level = min(3, max(1, block["level"]))
        paragraph = document.add_heading(level=level)
        run = paragraph.add_run(block["text"])
        _set_font(run, name=CJK_HEAD_FONT, size={1: 14.0, 2: 12.0, 3: 11.0}[level], bold=True, color=FORMULA_COLOR)
        paragraph.paragraph_format.space_before = Pt(12 if level == 1 else 8)
        paragraph.paragraph_format.space_after = Pt(4)
        return

    if kind == "para":
        paragraph = document.add_paragraph()
        for run_data in inline_runs(block["text"]):
            run = paragraph.add_run(run_data["text"])
            _set_font(
                run,
                name="Consolas" if run_data.get("code") else CJK_FONT,
                size=10.5,
                bold=run_data.get("bold"),
                italic=run_data.get("italic"),
            )
        return

    if kind in ("bullets", "numbered"):
        style = "List Bullet" if kind == "bullets" else "List Number"
        for item in block["items"]:
            paragraph = document.add_paragraph(style=style)
            paragraph.paragraph_format.space_after = Pt(1)
            for run_data in inline_runs(item):
                run = paragraph.add_run(run_data["text"])
                _set_font(
                    run,
                    name="Consolas" if run_data.get("code") else CJK_FONT,
                    size=10.5,
                    bold=run_data.get("bold"),
                    italic=run_data.get("italic"),
                )
        return

    if kind in ("note", "knowledge"):
        level = block.get("level", "info") if kind == "note" else "knowledge"
        fill = {"knowledge": "EFF7EE"}.get(level, NOTE_FILL.get(level, NOTE_FILL["info"]))
        label = "知识点" if kind == "knowledge" else NOTE_LABEL.get(level, "说明")
        paragraph = document.add_paragraph()
        paragraph.paragraph_format.left_indent = Cm(0.3)
        paragraph.paragraph_format.space_before = Pt(4)
        paragraph.paragraph_format.space_after = Pt(6)
        _shade_paragraph(paragraph, fill)
        badge = paragraph.add_run(f"【{label}】")
        _set_font(
            badge,
            name=CJK_HEAD_FONT,
            size=10,
            bold=True,
            color=RGBColor(0x7F, 0x60, 0x00) if level in ("assume", "warn") else RGBColor(0x1E, 0x5B, 0x2E),
        )
        for run_data in inline_runs(block["text"]):
            run = paragraph.add_run(run_data["text"])
            _set_font(run, size=10, bold=run_data.get("bold"), italic=run_data.get("italic"))
        return

    if kind == "step":
        _render_step(document, block)
        return

    if kind in ("vars", "table"):
        rows = [[str(c) for c in row] for row in block["rows"]]
        if not rows:
            return
        header = [str(h) for h in block["header"]]
        if block.get("caption"):
            caption = document.add_paragraph()
            run = caption.add_run(block["caption"])
            _set_font(run, size=9.5, bold=True)
        table = _new_table(document, len(rows) + 1, len(header))
        for index, name in enumerate(header):
            cell = table.rows[0].cells[index]
            _cell_text(cell, name, size=9, bold=True)
            _shade_cell(cell, "D9E2F3")
        for r_index, row in enumerate(rows, start=1):
            for c_index, value in enumerate(row[: len(header)]):
                _cell_text(table.rows[r_index].cells[c_index], value)
        document.add_paragraph().paragraph_format.space_after = Pt(2)
        return

    if kind == "checks":
        _render_checks(document, block["rows"])
        return

    if kind == "image":
        path = Path(str(block["path"]))
        if not path.exists():
            paragraph = document.add_paragraph()
            run = paragraph.add_run(f"（图片缺失：{path}）")
            _set_font(run, size=9, color=MUTED_COLOR)
            return
        paragraph = document.add_paragraph()
        paragraph.alignment = WD_ALIGN_PARAGRAPH.CENTER
        paragraph.add_run().add_picture(str(path), width=Cm(15))
        if block.get("caption"):
            caption = document.add_paragraph()
            caption.alignment = WD_ALIGN_PARAGRAPH.CENTER
            run = caption.add_run(block["caption"])
            _set_font(run, size=9, italic=True, color=MUTED_COLOR)
        return


def _render_step(document, block: dict[str, Any]) -> None:
    paragraph = document.add_paragraph()
    fmt = paragraph.paragraph_format
    fmt.left_indent = Cm(LABEL_COL_CM)
    fmt.first_line_indent = Cm(-LABEL_COL_CM)
    fmt.tab_stops.add_tab_stop(Cm(LABEL_COL_CM), WD_TAB_ALIGNMENT.LEFT)
    fmt.space_before = Pt(4)
    fmt.space_after = Pt(2)

    label = paragraph.add_run(f"{block['label']}\t")
    _set_font(label, size=10, bold=False, color=MUTED_COLOR)

    formula = block.get("formula", "")
    run = paragraph.add_run(formula)
    _set_font(run, size=10.5, italic=True, color=FORMULA_COLOR)

    results = block.get("results") or []
    if len(results) == 1:
        value_run = paragraph.add_run(" = ")
        _set_font(value_run, size=10.5, color=FORMULA_COLOR)
        number, _, unit = _split_value(results[0]["display"])
        run = paragraph.add_run(number)
        _set_font(run, size=10.5, bold=True, color=RESULT_COLOR)
        if unit:
            run = paragraph.add_run(f" {unit}")
            _set_font(run, size=10.5, bold=True, color=FORMULA_COLOR)
    elif len(results) > 1:
        run = paragraph.add_run(f"（{len(results)} 个工况）")
        _set_font(run, size=9, color=MUTED_COLOR)

    if block.get("desc"):
        desc = document.add_paragraph()
        desc.paragraph_format.left_indent = Cm(LABEL_COL_CM)
        desc.paragraph_format.space_after = Pt(3)
        run = desc.add_run(block["desc"])
        _set_font(run, size=8.5, color=MUTED_COLOR)

    for item in results if len(results) > 1 else []:
        line = document.add_paragraph()
        line.paragraph_format.left_indent = Cm(LABEL_COL_CM)
        line.paragraph_format.space_after = Pt(1)
        run = line.add_run(f"{item['case']}：")
        _set_font(run, size=9.5, color=MUTED_COLOR)
        number, _, unit = _split_value(item["display"])
        run = line.add_run(number)
        _set_font(run, size=10, bold=True, color=RESULT_COLOR)
        if unit:
            run = line.add_run(f" {unit}")
            _set_font(run, size=9.5, color=FORMULA_COLOR)


def _split_value(display: str) -> tuple[str, str, str]:
    m = re.match(r"^([-+0-9.eE]+)\s*(.*)$", (display or "").strip())
    if not m:
        return display or "", "", ""
    return m.group(1), "", m.group(2)


def _render_checks(document, rows: list[dict[str, Any]]) -> None:
    if not rows:
        paragraph = document.add_paragraph()
        run = paragraph.add_run("（暂无校核项）")
        _set_font(run, size=9, color=MUTED_COLOR)
        return
    table = _new_table(document, len(rows) + 1, 4, widths_cm=[3.4, 4.6, 5.0, 2.2])
    headers = ["校核项", "判据", "计算结果", "结论"]
    for index, name in enumerate(headers):
        cell = table.rows[0].cells[index]
        _cell_text(cell, name, size=9, bold=True)
        _shade_cell(cell, "D9E2F3")
    for r_index, row in enumerate(rows, start=1):
        _cell_text(table.rows[r_index].cells[0], str(row.get("name", "")))
        _cell_text(table.rows[r_index].cells[1], str(row.get("expr", "")), size=8.5)
        _cell_text(table.rows[r_index].cells[2], str(row.get("detail", "")), size=8.5)
        status = row.get("status", "unknown")
        cell = table.rows[r_index].cells[3]
        _cell_text(
            cell,
            f"{STATUS_MARK.get(status, '?')} {STATUS_TEXT.get(status, '待确认')}",
            size=9,
            bold=True,
            color=STATUS_COLOR.get(status, MUTED_COLOR),
        )
        _shade_cell(cell, {"pass": "E9F5EC", "fail": "FDE7E9"}.get(status, "FFF2CC"))
    document.add_paragraph().paragraph_format.space_after = Pt(2)
