"""Calc-book session persistence.

A 计算书 takes several turns (ask the user for design requirements, compute,
review, render), so the state must survive between separate MCP requests.  The
session is a plain JSON file under ``<project>/calcbook/<session>/session.json``
plus a ``current.json`` pointer.
"""

from __future__ import annotations

import copy
import json
import os
import re
import time
from datetime import datetime
from pathlib import Path
from typing import Any

_APP_DIR = Path(os.getenv("LOCALAPPDATA") or os.getenv("TEMP") or ".") / "kicad-calcbook"

STAGES = ("started", "collecting", "computing", "reviewing", "rendered")


def _now() -> str:
    return datetime.now().strftime("%Y-%m-%d %H:%M:%S")


def _slug(text: str, limit: int = 24) -> str:
    text = re.sub(r"[^\w\u4e00-\u9fff]+", "-", text or "").strip("-")
    return text[:limit] or "calcbook"


def resolve_root(project_path: str | None) -> Path:
    """``<project dir>/calcbook`` when we know the project, else a app data dir."""
    if project_path:
        try:
            path = Path(project_path)
            base = path.parent if path.suffix else path
            if base.exists() and base.is_dir():
                root = base / "calcbook"
                root.mkdir(parents=True, exist_ok=True)
                return root
        except OSError:
            pass
    _APP_DIR.mkdir(parents=True, exist_ok=True)
    return _APP_DIR


def new_session(request: str, title: str | None = None, project_path: str | None = None) -> dict[str, Any]:
    root = resolve_root(project_path)
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    session_id = f"{stamp}-{_slug(title or request)}"
    session = {
        "id": session_id,
        "created": _now(),
        "updated": _now(),
        "root": str(root),
        "project": project_path or "",
        "request": request,
        "title": title or "",
        "stage": "started",
        "schematic": {"anchors": [], "extract": None, "source": ""},
        "knowledge": [],
        "datasheets": [],
        "questions": [],
        "formats": ["docx", "pdf", "md"],
        "doc": {
            "title": title or "",
            "designer": "",
            "date": datetime.now().strftime("%Y-%m-%d"),
            "revision": "V1.0",
            "requirements": [],
            "inputs": [],
            "cases": [],
            "steps": [],
            "checks": [],
            "sections": [],
            "sources": [],
            "conclusions": [],
        },
        "results": None,
        "review": None,
        "outputs": [],
        "history": [{"ts": _now(), "event": "start", "detail": request[:200]}],
    }
    save(session)
    _write_pointer(root, session_id)
    return session


def _write_pointer(root: Path, session_id: str) -> None:
    payload = json.dumps(
        {"session_id": session_id, "root": str(root), "updated": _now()},
        ensure_ascii=False,
        indent=2,
    )
    for target in {root, _APP_DIR}:
        try:
            target.mkdir(parents=True, exist_ok=True)
            (target / "current.json").write_text(payload, encoding="utf-8")
        except OSError:
            pass


def _update_index(session: dict[str, Any]) -> None:
    """Global index of all sessions, whatever project they live in."""
    _APP_DIR.mkdir(parents=True, exist_ok=True)
    path = _APP_DIR / "sessions.json"
    try:
        index = json.loads(path.read_text(encoding="utf-8")) if path.exists() else []
    except (OSError, json.JSONDecodeError):
        index = []
    entry = {
        "id": session.get("id"),
        "root": session.get("root"),
        "title": session.get("title"),
        "stage": session.get("stage"),
        "updated": session.get("updated"),
        "outputs": len(session.get("outputs") or []),
    }
    index = [item for item in index if item.get("id") != entry["id"]]
    index.insert(0, entry)
    try:
        path.write_text(json.dumps(index[:80], ensure_ascii=False, indent=2), encoding="utf-8")
    except OSError:
        pass


def session_path(session: dict[str, Any]) -> Path:
    root = Path(session["root"])
    folder = root / session["id"]
    folder.mkdir(parents=True, exist_ok=True)
    return folder / "session.json"


def output_dir(session: dict[str, Any]) -> Path:
    folder = Path(session["root"]) / session["id"] / "out"
    folder.mkdir(parents=True, exist_ok=True)
    return folder


def save(session: dict[str, Any]) -> Path:
    session["updated"] = _now()
    path = session_path(session)
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(session, ensure_ascii=False, indent=2, default=str), encoding="utf-8")
    tmp.replace(path)
    _update_index(session)
    return path


def load_current() -> dict[str, Any] | None:
    pointer = _APP_DIR / "current.json"
    if not pointer.exists():
        return None
    try:
        data = json.loads(pointer.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return None
    session = load(data.get("session_id", ""), data.get("root"))
    return session


def load(session_id: str, root: Path | str | None = None) -> dict[str, Any] | None:
    if not session_id:
        return None
    roots = [Path(root)] if root else []
    if _APP_DIR.exists():
        roots.append(_APP_DIR)
    for base in roots:
        path = Path(base) / session_id / "session.json"
        if path.exists():
            try:
                return json.loads(path.read_text(encoding="utf-8"))
            except (OSError, json.JSONDecodeError):
                continue
    return None


def list_sessions(limit: int = 20) -> list[dict[str, Any]]:
    path = _APP_DIR / "sessions.json"
    if not path.exists():
        return []
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return []
    return data[:limit]


# --------------------------------------------------------------------------
# merging
# --------------------------------------------------------------------------

def merge_doc(doc: dict[str, Any], patch: dict[str, Any]) -> dict[str, Any]:
    """Deep merge.

    ``inputs`` / ``steps`` / ``checks`` are **upserted by symbol** (or by name),
    because changing one parameter must never wipe the rest of the document.
    Use ``remove_inputs`` / ``remove_steps`` / ``remove_checks`` to delete, and
    ``append_sections`` / ``append_requirements`` to append ordered content.
    """
    out = copy.deepcopy(doc)

    for key, value in (patch or {}).items():
        if key in _UPSERT_KEYS:
            out[key] = _upsert(out.get(key, []), value, _UPSERT_KEYS[key])
        elif key.startswith("remove_"):
            target = key[len("remove_") :]
            marker = _UPSERT_KEYS.get(target, "symbol")
            drop = set(value or [])
            out[target] = [
                item for item in out.get(target, []) if item.get(marker) not in drop
            ]
        elif key == "append_inputs":
            out["inputs"] = _upsert(out.get("inputs", []), value, "symbol")
        elif key == "append_steps":
            out["steps"] = _upsert(out.get("steps", []), value, "symbol")
        elif key == "append_checks":
            out["checks"] = _upsert(out.get("checks", []), value, "name")
        elif key == "append_sections":
            out.setdefault("sections", []).extend(value or [])
        elif key == "append_requirements":
            out.setdefault("requirements", []).extend(value or [])
        elif key == "append_sources":
            out.setdefault("sources", []).extend(value or [])
        elif isinstance(value, dict) and isinstance(out.get(key), dict):
            out[key] = {**out[key], **value}
        else:
            out[key] = value
    return out


_UPSERT_KEYS = {"inputs": "symbol", "steps": "symbol", "checks": "name"}


def _upsert(existing: list[dict[str, Any]], items: Any, key: str) -> list[dict[str, Any]]:
    if isinstance(items, dict):
        items = [items]
    out = list(existing or [])
    for item in items or []:
        if not isinstance(item, dict):
            continue
        marker = item.get(key)
        replaced = False
        for index, old in enumerate(out):
            if marker and old.get(key) == marker:
                out[index] = {**old, **item}
                replaced = True
                break
        if not replaced:
            out.append(item)
    return out


def history(session: dict[str, Any], event: str, detail: str = "") -> None:
    session.setdefault("history", []).append(
        {"ts": _now(), "event": event, "detail": str(detail)[:300]}
    )
    session["history"] = session["history"][-60:]
