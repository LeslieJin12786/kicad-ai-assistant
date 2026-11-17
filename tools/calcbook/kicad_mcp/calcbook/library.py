"""Reusable device / core parameter library.

Reading a magnetics catalogue or a MOSFET datasheet once should be enough: the
extracted numbers land in a small JSON library and later calculation books can
use them without re-reading the PDF (and without the model inventing values).

Files live in ``library/*.json`` under the calc-book root:

    %LOCALAPPDATA%\\kicad-calcbook\\library\\cores.json
    <project>\\calcbook\\library\\cores.json

Each file holds a list of entries.  An entry always has ``id``, ``kind`` and
``name``; every other field is a value string with a unit (``"600 mm^2"``) so it
can be copied straight into ``calcbook_update`` inputs.
"""

from __future__ import annotations

import json
import os
import re
from pathlib import Path
from typing import Any

APP_LIBRARY = Path(os.getenv("LOCALAPPDATA") or os.getenv("TEMP") or ".") / "kicad-calcbook" / "library"

KINDS = ("core", "mosfet", "diode", "capacitor", "inductor", "resistor", "other")

TEMPLATE = {
    "cores": [
        {
            "id": "NPC60_066A",
            "kind": "core",
            "name": "POCO NPC60 环形磁芯 066A",
            "material": "NPC60",
            "A_e": "600 mm^2",
            "l_e": "500 mm",
            "A_L": "0.09 uH",
            "B_sat": "1.25 T",
            "mu_i": 60,
            "dc_bias": {"model": "a/(1+(H/b)^c)+d", "a": 96.2184, "b": 133.3088, "c": 2.6102, "d": 2.4737},
            "core_loss": {
                "model": "steinmetz",
                "k": 1.9638,
                "alpha": 1.0279,
                "beta": 2.4023,
                "unit": "mW/cm^3",
                "B_unit": "Gauss",
                "f_unit": "kHz",
            },
            "source": "POCO NPC 磁芯目录 2023.4 第 12 页",
            "_note": "换料前请用实物手册核对：Al、Bsat 随温度下降、拟合参数适用范围",
        }
    ],
    "mosfets": [
        {
            "id": "EXAMPLE_NMOS",
            "kind": "mosfet",
            "name": "示例：某 650V SiC MOSFET",
            "V_DS": "650 V",
            "I_D": "30 A",
            "Rds_on_25C": "45 mohm",
            "Rds_on_125C": "70 mohm",
            "Q_g": "30 nC",
            "C_oss": "120 pF",
            "R_th_jc": "1.2 K/W",
            "T_J_max": "175 degC",
            "source": "示例条目，请替换为实际手册数据",
        }
    ],
}


def roots(project_root: str | None = None) -> list[Path]:
    found: list[Path] = []
    if project_root:
        candidate = Path(project_root) / "calcbook" / "library"
        if candidate.exists():
            found.append(candidate)
    if APP_LIBRARY.exists():
        found.append(APP_LIBRARY)
    return found


def _load_file(path: Path) -> list[dict[str, Any]]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return []
    entries: list[dict[str, Any]] = []
    if isinstance(data, list):
        entries = data
    elif isinstance(data, dict):
        for value in data.values():
            if isinstance(value, list):
                entries.extend(item for item in value if isinstance(item, dict))
            elif isinstance(value, dict) and value.get("id"):
                entries.append(value)
    for entry in entries:
        entry.setdefault("_file", str(path))
    return entries


def all_entries(project_root: str | None = None) -> list[dict[str, Any]]:
    entries: list[dict[str, Any]] = []
    for folder in roots(project_root):
        for path in sorted(folder.glob("*.json")):
            if path.name.startswith("_"):
                continue  # templates / scratch files are not part of the library
            entries.extend(_load_file(path))
    return entries


def find(identifier: str, project_root: str | None = None) -> dict[str, Any] | None:
    wanted = (identifier or "").strip().lower()
    if not wanted:
        return None
    for entry in all_entries(project_root):
        if str(entry.get("id", "")).lower() == wanted:
            return entry
    # fall back to a name / material substring match
    for entry in all_entries(project_root):
        blob = " ".join(str(x) for x in (entry.get("name"), entry.get("material"), entry.get("id"))).lower()
        if wanted in blob:
            return entry
    return None


def search(keyword: str, project_root: str | None = None, limit: int = 10) -> list[dict[str, Any]]:
    keyword = (keyword or "").lower()
    hits = []
    for entry in all_entries(project_root):
        blob = json.dumps(entry, ensure_ascii=False).lower()
        if not keyword or keyword in blob:
            hits.append(entry)
    return hits[:limit]


def summarise(entry: dict[str, Any]) -> dict[str, Any]:
    """Entry with values grouped for copying into calcbook_update inputs."""
    skip = {"_file", "_note"}
    values = {
        key: value
        for key, value in entry.items()
        if key not in skip and key not in ("id", "kind", "name", "source", "model")
        and isinstance(value, (str, int, float))
    }
    return {
        "id": entry.get("id"),
        "kind": entry.get("kind"),
        "name": entry.get("name"),
        "material": entry.get("material"),
        "source": entry.get("source"),
        "values": values,
        "curves": {
            key: entry[key]
            for key in ("dc_bias", "core_loss")
            if isinstance(entry.get(key), dict)
        },
        "note": entry.get("_note"),
    }


def ensure_template(project_root: str | None = None, folder: Path | None = None) -> Path:
    target_dir = folder or (Path(project_root) / "calcbook" / "library" if project_root else APP_LIBRARY)
    target_dir.mkdir(parents=True, exist_ok=True)
    # leading underscore: the template is documentation, not library data
    path = target_dir / "_template.json"
    if not path.exists():
        path.write_text(json.dumps(TEMPLATE, ensure_ascii=False, indent=2), encoding="utf-8")
    return path


def save(entry: dict[str, Any], library: str = "parts", project_root: str | None = None) -> Path:
    if not entry.get("id"):
        raise ValueError("条目必须有 id")
    if entry.get("kind") and entry["kind"] not in KINDS:
        raise ValueError(f"kind 只能是 {list(KINDS)}")
    name = re.sub(r"[^\w.-]+", "_", (library or "parts").strip()) or "parts"
    target_dir = Path(project_root) / "calcbook" / "library" if project_root else APP_LIBRARY
    target_dir.mkdir(parents=True, exist_ok=True)
    path = target_dir / f"{name}.json"

    data: dict[str, Any] = {}
    if path.exists():
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError):
            data = {}
    if not isinstance(data, dict):
        data = {}

    bucket = data.setdefault("entries", [])
    if not isinstance(bucket, list):
        bucket = data["entries"] = []
    bucket = [item for item in bucket if str(item.get("id")) != str(entry["id"])]
    bucket.append(entry)
    data["entries"] = bucket
    path.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")
    return path
