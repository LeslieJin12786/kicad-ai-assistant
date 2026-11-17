"""Knowledge cards (知识卡片).

Cards are plain markdown files under ``knowledge/``.  They are **reference
material, not templates**: the language model plans the calculation book itself
and reads a card as an expert checklist for the topology at hand.  A circuit
with no matching card still gets a calculation book (with a warning).
"""

from __future__ import annotations

import re
from functools import lru_cache
from pathlib import Path
from typing import Any

KNOWLEDGE_DIR = Path(__file__).parent / "knowledge"
_CACHE: dict[str, Any] = {"mtime": 0.0, "cards": {}}


def _parse_front_matter(text: str) -> tuple[dict[str, Any], str]:
    meta: dict[str, Any] = {}
    body = text
    if text.startswith("---"):
        parts = text.split("---", 2)
        if len(parts) >= 3:
            header, body = parts[1], parts[2]
            for line in header.splitlines():
                line = line.strip()
                if not line or line.startswith("#") or ":" not in line:
                    continue
                key, _, value = line.partition(":")
                key = key.strip()
                value = value.strip()
                if value.startswith("[") and value.endswith("]"):
                    meta[key] = [
                        item.strip().strip("'\"")
                        for item in value[1:-1].split(",")
                        if item.strip()
                    ]
                else:
                    meta[key] = value.strip().strip("'\"")
    return meta, body.lstrip("\n")


@lru_cache(maxsize=1)
def _load_all(_stamp: float) -> dict[str, dict[str, Any]]:
    cards: dict[str, dict[str, Any]] = {}
    if not KNOWLEDGE_DIR.exists():
        return cards
    for path in sorted(KNOWLEDGE_DIR.glob("*.md")):
        try:
            text = path.read_text(encoding="utf-8")
        except OSError:
            continue
        meta, body = _parse_front_matter(text)
        card_id = (meta.get("id") or path.stem).strip()
        cards[card_id] = {
            "id": card_id,
            "name": meta.get("name") or path.stem,
            "aliases": meta.get("aliases") or [],
            "keywords": meta.get("keywords") or [],
            "body": body,
            "path": str(path),
        }
    return cards


def cards() -> dict[str, dict[str, Any]]:
    stamp = 0.0
    if KNOWLEDGE_DIR.exists():
        stamp = max((p.stat().st_mtime for p in KNOWLEDGE_DIR.glob("*.md")), default=0.0)
    return _load_all(stamp)


def list_cards() -> list[dict[str, Any]]:
    out = []
    for card in sorted(cards().values(), key=lambda c: c["id"]):
        summary = _first_paragraph(card["body"])
        out.append(
            {
                "id": card["id"],
                "name": card["name"],
                "aliases": card["aliases"][:4],
                "summary": summary,
            }
        )
    return out


def _first_paragraph(body: str) -> str:
    m = re.search(r"##\s*适用场景\s*\n+(.+?)(?:\n##|\Z)", body, re.S)
    text = (m.group(1) if m else body[:400]).strip()
    text = re.sub(r"\s+", " ", text)
    return text[:180]


def _hit(token: str, haystack: str) -> bool:
    """Substring match, but ASCII tokens need a word boundary.

    Without this, a query token like ``lc`` matches ``llc`` and the model gets a
    totally unrelated card.  Chinese tokens keep plain substring matching since
    there are no word boundaries to use.
    """
    if not token or not haystack:
        return False
    if token.isascii():
        pattern = rf"(?<![a-z0-9]){re.escape(token)}(?![a-z0-9])"
        return re.search(pattern, haystack) is not None
    return token in haystack


def _score(card: dict[str, Any], query: str) -> int:
    query = (query or "").strip().lower()
    if not query:
        return 0
    tokens = [t for t in re.split(r"[\s,，、/|]+", query) if t]
    score = 0
    haystacks = {
        "id": card["id"].lower(),
        "name": card["name"].lower(),
        "aliases": " ".join(card["aliases"]).lower(),
        "keywords": " ".join(card["keywords"]).lower(),
        "body": card["body"].lower(),
    }
    for token in tokens:
        if token == haystacks["id"]:
            score += 120
        if _hit(token, haystacks["name"]):
            score += 60
        if _hit(token, haystacks["aliases"]):
            score += 50
        if _hit(token, haystacks["keywords"]):
            score += 40
        if len(token) > 2 and _hit(token, haystacks["id"]):
            score += 30
        if _hit(token, haystacks["body"]):
            score += 8
    return score


def search(query: str, limit: int = 2) -> list[dict[str, Any]]:
    scored = []
    for card in cards().values():
        score = _score(card, query)
        if score > 0:
            scored.append((score, card))
    scored.sort(key=lambda item: -item[0])
    return [card for _, card in scored[:limit]]


def get(card_id: str) -> dict[str, Any] | None:
    return cards().get(card_id)


def sections(card: dict[str, Any]) -> dict[str, str]:
    """``{"核心公式": "...", "校核项": "..."}``"""
    out: dict[str, str] = {}
    matches = list(re.finditer(r"^##\s+(.+?)\s*$", card["body"], re.M))
    for index, match in enumerate(matches):
        start = match.end()
        end = matches[index + 1].start() if index + 1 < len(matches) else len(card["body"])
        out[match.group(1).strip()] = card["body"][start:end].strip()
    return out


def general_card() -> dict[str, Any] | None:
    for key in ("general", "checklist", "_general"):
        if key in cards():
            return cards()[key]
    return None


def render_card(card: dict[str, Any], max_chars: int = 9000, only: list[str] | None = None) -> str:
    """Card as markdown, optionally restricted to some sections."""
    if not only:
        text = f"# 知识卡片：{card['name']}（{card['id']}）\n\n{card['body']}"
        return text[:max_chars]
    parts = sections(card)
    chunks = [f"# 知识卡片：{card['name']}（{card['id']}）"]
    for name in only:
        value = parts.get(name)
        if value:
            chunks.append(f"## {name}\n\n{value}")
    return "\n\n".join(chunks)[:max_chars]
