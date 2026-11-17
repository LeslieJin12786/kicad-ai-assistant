"""Schematic netlist parsing and sub-circuit extraction.

The AI cannot read a whole board netlist (too many tokens) and should not try:
it asks for a compact overview first, then for one sub-circuit around an anchor
reference designator.  Everything here works on the KiCad XML netlist.
"""

from __future__ import annotations

import re
import time
import xml.etree.ElementTree as ET
from collections import defaultdict
from typing import Any

from .units import format_quantity, parse_component_value, Quantity

# nets that almost never help identify a topology
_GENERIC_NET = re.compile(
    r"^(gnd|agnd|dgnd|pgnd|sgnd|earth|pe|vss|vcc|vdd|vbus|\+?\d+v\d*|nc|no_?connect|unnamed.*)$",
    re.IGNORECASE,
)

# reference prefixes that usually anchor a functional block
_ANCHOR_PREFIX = ("U", "IC", "Q", "T", "TR", "M", "K", "RL", "SSR", "OC", "OP")

_MAX_LABEL = 120


class NetlistError(RuntimeError):
    pass


# --------------------------------------------------------------------------
# parsing
# --------------------------------------------------------------------------

def parse_netlist(xml_text: str) -> dict[str, Any]:
    """XML netlist -> {components, nets, design}."""
    if not xml_text or "<export" not in xml_text:
        raise NetlistError(
            "没有拿到有效的 XML 网表（当前编辑器可能不是原理图，或 KiCad 未连接）"
        )
    try:
        root = ET.fromstring(xml_text)
    except ET.ParseError as exc:
        raise NetlistError(f"网表 XML 解析失败: {exc}") from exc

    design = {"sheets": [], "title": "", "company": "", "tool": ""}
    design_node = root.find("design")
    if design_node is not None:
        tool = design_node.findtext("tool")
        design["tool"] = (tool or "").strip()
        for sheet in design_node.findall("sheet"):
            title_block = sheet.find("title_block")
            block = {}
            if title_block is not None:
                block["title"] = title_block.findtext("title") or ""
                block["company"] = title_block.findtext("company") or ""
                block["comments"] = [
                    (c.text or "").strip()
                    for c in title_block.findall("comment")
                    if (c.text or "").strip()
                ]
                if block["title"]:
                    design["title"] = block["title"]
                if block["company"]:
                    design["company"] = block["company"]
            design["sheets"].append(
                {
                    "number": sheet.get("number"),
                    "name": sheet.get("name"),
                    "title": block.get("title", ""),
                    "comments": block.get("comments", []),
                }
            )

    components: dict[str, dict[str, Any]] = {}
    for comp in root.findall("./components/comp"):
        ref = (comp.get("ref") or "").strip()
        if not ref:
            continue
        libsource = comp.find("libsource")
        lib = (libsource.get("lib") if libsource is not None else "") or ""
        part = (libsource.get("part") if libsource is not None else "") or ""
        description = (libsource.get("description") if libsource is not None else "") or ""
        value = (comp.findtext("value") or "").strip()
        footprint = (comp.findtext("footprint") or "").strip()
        properties = {}
        for prop in comp.findall("property"):
            name = prop.get("name") or ""
            if name in ("Sheetname", "Sheetfile"):
                continue
            properties[name] = (prop.get("value") or "")[:200]
        sheetpath = comp.find("sheetpath")
        sheet_name = sheetpath.get("names") if sheetpath is not None else ""

        si_value, unit, note = parse_component_value(value, ref)
        components[ref] = {
            "ref": ref,
            "value": value,
            "si_value": si_value,
            "unit": unit,
            "value_note": note,
            "lib": lib,
            "part": part,
            "description": description[:_MAX_LABEL],
            "footprint": footprint,
            "sheet": sheet_name,
            "properties": properties,
        }

    nets: dict[str, list[dict[str, str]]] = defaultdict(list)
    net_codes: dict[str, str] = {}
    for net in root.findall("./nets/net"):
        name = (net.get("name") or "").strip() or f"Net{net.get('code')}"
        net_codes[name] = net.get("code") or ""
        for node in net.findall("node"):
            ref = (node.get("ref") or "").strip()
            if ref not in components:
                continue
            nets[name].append(
                {
                    "ref": ref,
                    "pin": node.get("pin") or "",
                    "pinfunction": (node.get("pinfunction") or "").strip(),
                    "pintype": node.get("pintype") or "",
                }
            )

    # component -> nets index
    comp_nets: dict[str, list[str]] = defaultdict(list)
    for net_name, nodes in nets.items():
        for node in nodes:
            if net_name not in comp_nets[node["ref"]]:
                comp_nets[node["ref"]].append(net_name)

    return {
        "design": design,
        "components": components,
        "nets": dict(nets),
        "net_codes": net_codes,
        "comp_nets": comp_nets,
    }


# --------------------------------------------------------------------------
# overview
# --------------------------------------------------------------------------

def overview(parsed: dict[str, Any], max_blocks: int = 40, max_nets: int = 25) -> dict[str, Any]:
    """Compact summary used to pick an anchor."""
    components = parsed["components"]
    nets = parsed["nets"]

    by_prefix: dict[str, int] = defaultdict(int)
    for ref in components:
        by_prefix[_prefix(ref)] += 1

    candidates = []
    for ref, comp in components.items():
        prefix = _prefix(ref)
        if prefix in _ANCHOR_PREFIX or (comp.get("part") or "").lower().startswith(("q_", "u_", "transformer")):
            candidates.append(
                {
                    "ref": ref,
                    "value": comp["value"],
                    "part": comp["part"],
                    "description": comp["description"][:60],
                    "nets": len(parsed["comp_nets"].get(ref, [])),
                }
            )
    candidates.sort(key=lambda c: (-c["nets"], c["ref"]))
    candidates = candidates[:max_blocks]

    named_nets = []
    for name, nodes in nets.items():
        if _GENERIC_NET.match(name):
            continue
        if len(nodes) < 2:
            continue
        named_nets.append((len(nodes), name, [n["ref"] for n in nodes][:6]))
    named_nets.sort(reverse=True)

    return {
        "tool": parsed["design"].get("tool", ""),
        "title": parsed["design"].get("title", ""),
        "sheets": [
            {"name": s.get("name"), "title": s.get("title")}
            for s in parsed["design"].get("sheets", [])
        ][:10],
        "total_components": len(components),
        "by_prefix": dict(sorted(by_prefix.items(), key=lambda kv: -kv[1])),
        "blocks": candidates,
        "key_nets": [
            {"name": name, "pins": count, "refs": refs} for count, name, refs in named_nets[:max_nets]
        ],
        "hint": "用 blocks 里的 ref 作为 anchor 调用 calcbook_extract_circuit",
    }


def _prefix(ref: str) -> str:
    m = re.match(r"^([A-Za-z]+)", ref or "")
    return m.group(1).upper() if m else ""


# --------------------------------------------------------------------------
# extraction
# --------------------------------------------------------------------------

def extract(
    parsed: dict[str, Any],
    anchors: list[str],
    depth: int = 2,
    max_components: int = 40,
    include_nets: list[str] | None = None,
    stop_at: list[str] | None = None,
) -> dict[str, Any]:
    """BFS around the anchor references; returns a self-contained sub-circuit."""
    components = parsed["components"]
    nets = parsed["nets"]
    comp_nets = parsed["comp_nets"]

    anchors = [a.strip() for a in anchors if a and a.strip()]
    unknown = [a for a in anchors if a not in components]
    if unknown:
        raise NetlistError(
            f"原理图里找不到位号 {unknown}。可先用 calcbook_schematic_overview 查看可用的位号"
        )
    if not anchors:
        raise NetlistError("至少需要一个 anchor 位号")

    include_nets = [n for n in (include_nets or []) if n]
    stop_at = set(stop_at or [])

    inside: set[str] = set(anchors)
    frontier = list(anchors)
    boundary_only = set()
    for _ in range(max(0, depth)):
        next_frontier: list[str] = []
        for ref in frontier:
            for net_name in comp_nets.get(ref, []):
                if net_name in stop_at:
                    continue
                for node in nets.get(net_name, []):
                    other = node["ref"]
                    if other in inside or other in stop_at:
                        continue
                    if len(inside) >= max_components:
                        boundary_only.add(other)
                        continue
                    inside.add(other)
                    next_frontier.append(other)
        frontier = next_frontier
        if not frontier:
            break

    # explicit net pulls (e.g. the user names the nets that define the block)
    for net_name in include_nets:
        for node in nets.get(net_name, []):
            if node["ref"] not in inside and len(inside) < max_components:
                inside.add(node["ref"])

    inside_sorted = sorted(inside, key=_ref_sort_key)

    internal_nets = []
    boundary = []
    for net_name, nodes in nets.items():
        refs = {n["ref"] for n in nodes}
        if not refs & inside:
            continue
        inside_nodes = [n for n in nodes if n["ref"] in inside]
        outside_nodes = [n for n in nodes if n["ref"] not in inside]
        if not outside_nodes:
            internal_nets.append(
                {
                    "name": net_name,
                    "nodes": [
                        f"{n['ref']}.{n['pin']}" + (f"({n['pinfunction']})" if n["pinfunction"] and n["pinfunction"] != "~" else "")
                        for n in inside_nodes
                    ],
                }
            )
        else:
            boundary.append(
                {
                    "net": net_name,
                    "inside": [
                        f"{n['ref']}.{n['pin']}" + (f"({n['pinfunction']})" if n["pinfunction"] and n["pinfunction"] != "~" else "")
                        for n in inside_nodes
                    ],
                    "outside": sorted({n["ref"] for n in outside_nodes})[:6],
                }
            )

    comps = []
    for ref in inside_sorted:
        comp = components[ref]
        entry = {
            "ref": ref,
            "value": comp["value"],
            "part": comp["part"],
        }
        if comp["si_value"] is not None and comp["unit"]:
            entry["si"] = format_quantity(Quantity(comp["si_value"], comp["unit"]))
            entry["si_value"] = comp["si_value"]
            entry["si_unit"] = comp["unit"]
        if comp["description"]:
            entry["desc"] = comp["description"][:80]
        extra = {
            k: v
            for k, v in comp["properties"].items()
            if k.lower() in ("mpn", "manufacturer", "tolerance", "voltage", "current", "power", "rating", "datasheet")
        }
        if extra:
            entry["fields"] = extra
        if ref in anchors:
            entry["anchor"] = True
        comps.append(entry)

    truncated = sorted(boundary_only - inside)
    return {
        "anchors": anchors,
        "depth": depth,
        "components": comps,
        "internal_nets": sorted(internal_nets, key=lambda n: -len(n["nodes"]))[:60],
        "boundary_nets": sorted(boundary, key=lambda n: n["net"])[:40],
        "truncated_refs": truncated[:10],
        "counts": {
            "components": len(comps),
            "internal_nets": len(internal_nets),
            "boundary_nets": len(boundary),
        },
        "hint": "si_value/si_unit 是从器件值解析出的数值，可以直接作为输入用；boundary_nets 是这个功能块对外的接口",
    }


def net_members(parsed: dict[str, Any], net_name: str) -> list[dict[str, str]]:
    return parsed["nets"].get(net_name, [])


def _ref_sort_key(ref: str) -> tuple[str, int]:
    prefix = _prefix(ref)
    number = re.sub(r"^[A-Za-z]+", "", ref)
    try:
        return prefix, int(re.sub(r"\D", "", number) or 0)
    except ValueError:
        return prefix, 0


def text_search(parsed: dict[str, Any], keyword: str, limit: int = 30) -> list[dict[str, Any]]:
    """Find components by value / part / description / fields."""
    keyword_l = (keyword or "").lower()
    hits = []
    for ref, comp in parsed["components"].items():
        blob = " ".join(
            str(x).lower()
            for x in (
                comp["value"],
                comp["part"],
                comp["description"],
                comp["footprint"],
                " ".join(comp["properties"].values()),
            )
        )
        if keyword_l and keyword_l in blob:
            hits.append(
                {
                    "ref": ref,
                    "value": comp["value"],
                    "part": comp["part"],
                    "description": comp["description"][:60],
                }
            )
    return hits[:limit]
