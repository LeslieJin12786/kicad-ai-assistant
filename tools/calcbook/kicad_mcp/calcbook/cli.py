"""计算书命令行入口 —— 供 KiCad 原生 AI 侧边栏调用。

侧边栏自己带着模型和工具循环，所以这里**不做 LLM 调用**，只做三件事：

* ``knowledge`` —— 查某个拓扑的专家知识卡片
* ``compute`` / ``review`` —— 带单位求值、多工况、校核判定、文档自审
* ``render`` / ``plot`` —— 生成 docx / pdf / md / ipynb / Mathcad 与图表

每次调用都是无状态的：文档以 JSON 传进来，结果以 JSON 写回去（``--output`` 文件，
避免 Windows 控制台编码问题）。

用法::

    python -m kicad_mcp.calcbook.cli compute --input job.json --output result.json

job.json 形如 ``{"doc": {...}}``，具体见各子命令说明。
"""

from __future__ import annotations

import argparse
import json
import sys
import traceback
from pathlib import Path
from typing import Any

from . import engine, knowledge, library, plots, report, session as session_mod


# --------------------------------------------------------------------------
# helpers
# --------------------------------------------------------------------------

def _doc(payload: dict[str, Any]) -> dict[str, Any]:
    doc = payload.get("doc")
    if not isinstance(doc, dict):
        raise ValueError("job 里必须有 doc 对象")
    return engine.normalise_doc(doc)


def _evaluate(payload: dict[str, Any]) -> tuple[dict[str, Any], dict[str, Any]]:
    doc = _doc(payload)
    result = engine.evaluate(doc)
    result["doc_hash"] = _hash(doc)
    return doc, result


def _hash(doc: dict[str, Any]) -> str:
    import hashlib

    blob = json.dumps(doc, sort_keys=True, ensure_ascii=False, default=str)
    return hashlib.sha1(blob.encode("utf-8")).hexdigest()[:12]


def _compact_variables(result: dict[str, Any]) -> dict[str, Any]:
    return {
        symbol: {
            "display": var.get("display"),
            "kind": var.get("kind"),
            "desc": var.get("desc", ""),
            "source": var.get("source", ""),
            "assume": var.get("assume", False),
        }
        for symbol, var in (result.get("variables") or {}).items()
    }


def _out_dir(payload: dict[str, Any], sub: str = "") -> Path:
    base = payload.get("out_dir") or str(Path.cwd() / "calcbook-output")
    folder = Path(base)
    if sub:
        folder = folder / sub
    folder.mkdir(parents=True, exist_ok=True)
    return folder


# --------------------------------------------------------------------------
# commands
# --------------------------------------------------------------------------

def cmd_knowledge(payload: dict[str, Any]) -> dict[str, Any]:
    card_id = payload.get("card_id")
    query = payload.get("query") or ""
    only = payload.get("sections") or None

    if card_id:
        card = knowledge.get(card_id)
        if not card:
            return {
                "ok": False,
                "error": f"没有 id={card_id} 的卡片",
                "available": [c["id"] for c in knowledge.list_cards()],
            }
        return {"ok": True, "matched": [card["id"]], "content": knowledge.render_card(card, only=only)}

    matched = knowledge.search(query, limit=int(payload.get("limit") or 2)) if query else []
    if not matched:
        general = knowledge.general_card()
        return {
            "ok": True,
            "matched": [],
            "available": [c["id"] for c in knowledge.list_cards()],
            "note": "没有匹配到专用卡片，下面是通用清单；这份计算书请自行规划公式并提示用户重点人工审核",
            "content": knowledge.render_card(general) if general else "",
        }
    return {
        "ok": True,
        "matched": [card["id"] for card in matched],
        "content": "\n\n---\n\n".join(knowledge.render_card(card, only=only) for card in matched),
    }


def cmd_compute(payload: dict[str, Any]) -> dict[str, Any]:
    doc, result = _evaluate(payload)
    return {
        "ok": not result["errors"],
        "errors": result["errors"],
        "variables": _compact_variables(result),
        "cases": [c["name"] for c in result["cases"]],
        "case_table": {
            symbol: {case["name"]: case["values"].get(symbol, "") for case in result["cases"]}
            for symbol in (step["symbol"] for step in result["steps"])
        },
        "worst": result["worst"],
        "checks": result["checks"],
        "check_summary": result["check_summary"],
        "hint": "errors 非空就改公式；checks 不通过就调参数或在文档里写清风险",
    }


def cmd_review(payload: dict[str, Any]) -> dict[str, Any]:
    doc, result = _evaluate(payload)
    review = engine.review(doc, result)
    review["errors"] = result["errors"]
    review["check_summary"] = result["check_summary"]
    return review


def cmd_render(payload: dict[str, Any]) -> dict[str, Any]:
    doc, result = _evaluate(payload)
    review = engine.review(doc, result)
    formats = report.normalise_formats(payload.get("formats"))
    out_dir = _out_dir(payload)

    fake_session = {
        "id": "cli",
        "root": str(out_dir),
        "title": doc.get("title") or "计算书",
        "doc": doc,
        "results": result,
        "review": review,
        "formats": formats,
        "outputs": [],
    }
    payload_out = report.render_report(
        fake_session,
        formats=formats,
        filename=payload.get("filename") or doc.get("title") or "",
        out_dir=out_dir,
    )
    payload_out["review"] = {
        "ok": review.get("ok"),
        "counts": review.get("counts"),
        "issues": review.get("issues", [])[:20],
    }
    payload_out["check_summary"] = result["check_summary"]
    payload_out["assumptions"] = [v.get("symbol") for v in doc.get("inputs") or [] if v.get("assume")]
    if result["errors"]:
        payload_out["errors"] = result["errors"]
    return payload_out


def cmd_plot(payload: dict[str, Any]) -> dict[str, Any]:
    doc, result = _evaluate(payload)
    spec = payload.get("spec") or {}
    title = str(spec.get("title") or "chart")
    import re

    safe = re.sub(r"[^\w\u4e00-\u9fff]+", "_", title)[:40] or "chart"
    target = _out_dir(payload, "plots") / f"{safe}.png"
    outcome = plots.make_plot(spec, doc, result, result.get("variables"), target)
    if outcome.get("ok"):
        outcome["image_block"] = {
            "type": "image",
            "path": outcome["path"],
            "caption": spec.get("caption") or title,
        }
    return outcome


def cmd_library(payload: dict[str, Any]) -> dict[str, Any]:
    action = payload.get("action") or "list"
    project_root = payload.get("project_root") or ""
    if action == "list":
        entries = library.search(payload.get("query") or "", project_root, limit=30)
        return {
            "ok": True,
            "count": len(entries),
            "entries": [
                {
                    "id": e.get("id"),
                    "kind": e.get("kind"),
                    "name": e.get("name"),
                    "source": e.get("source"),
                }
                for e in entries
            ],
        }
    if action == "get":
        found = library.find(payload.get("query") or "", project_root)
        if not found:
            return {"ok": False, "error": f"库里没有 {payload.get('query')!r}"}
        data = library.summarise(found)
        data["ok"] = True
        return data
    if action == "template":
        path = library.ensure_template(project_root or None)
        return {"ok": True, "path": str(path)}
    if action == "save":
        entry = payload.get("entry")
        if not isinstance(entry, dict):
            return {"ok": False, "error": "save 需要 entry 对象"}
        try:
            path = library.save(entry, library=payload.get("library") or "parts", project_root=project_root or None)
        except ValueError as exc:
            return {"ok": False, "error": str(exc)}
        return {"ok": True, "path": str(path)}
    return {"ok": False, "error": f"未知 action {action!r}"}


COMMANDS = {
    "knowledge": cmd_knowledge,
    "compute": cmd_compute,
    "review": cmd_review,
    "render": cmd_render,
    "plot": cmd_plot,
    "library": cmd_library,
}


# --------------------------------------------------------------------------
# entry point
# --------------------------------------------------------------------------

def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog="python -m kicad_mcp.calcbook.cli",
        description="KiCad AI 计算书后端：知识卡片 / 计算 / 自审 / 渲染 / 图表",
    )
    parser.add_argument("command", choices=sorted(COMMANDS))
    parser.add_argument("--input", help="job JSON 文件路径；省略则从 stdin 读")
    parser.add_argument("--output", help="结果 JSON 写到哪里；省略则打到 stdout")
    args = parser.parse_args(argv)

    try:
        if args.input:
            # utf-8-sig: 容忍带 BOM 的 job 文件（Windows 工具常写出 BOM）
            payload = json.loads(Path(args.input).read_text(encoding="utf-8-sig"))
        else:
            payload = json.loads(sys.stdin.read().lstrip("\ufeff") or "{}")
        if not isinstance(payload, dict):
            raise ValueError("job 必须是一个 JSON 对象")
        outcome = COMMANDS[args.command](payload)
    except Exception as exc:  # noqa: BLE001 - 后端把错误交给调用方展示
        outcome = {
            "ok": False,
            "error": f"{exc.__class__.__name__}: {exc}",
            "traceback": traceback.format_exc(limit=3),
        }

    text = json.dumps(outcome, ensure_ascii=False, indent=1, default=str)
    if args.output:
        Path(args.output).write_text(text, encoding="utf-8")
    else:
        try:
            sys.stdout.reconfigure(encoding="utf-8")  # type: ignore[attr-defined]
        except Exception:
            pass
        sys.stdout.write(text + "\n")
    return 0 if outcome.get("ok", True) else 1


if __name__ == "__main__":
    raise SystemExit(main())
