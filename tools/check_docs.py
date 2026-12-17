#!/usr/bin/env python3
from pathlib import Path
from urllib.parse import unquote
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT / "docs"

LINK_RE = re.compile(r"(?<!!)\[[^\]]+\]\(([^)]+)\)")
H1_RE = re.compile(r"(?m)^# .+")

SKIP_PREFIXES = (
    "http://",
    "https://",
    "mailto:",
    "tel:",
)


def strip_link_target(raw: str) -> str:
    target = raw.strip()
    if not target:
        return target
    if target.startswith("<") and target.endswith(">"):
        target = target[1:-1].strip()
    if " " in target:
        first, rest = target.split(" ", 1)
        if rest.strip().startswith('"') or rest.strip().startswith("'"):
            target = first
    return unquote(target)


def is_external(target: str) -> bool:
    return target.lower().startswith(SKIP_PREFIXES)


def check_file(path: Path) -> list[str]:
    errors = []
    text = path.read_text(encoding="utf-8")
    rel_path = path.relative_to(ROOT)
    rel = rel_path.as_posix()

    if not H1_RE.search(text):
        errors.append(f"{rel}: missing top-level '# ' heading")

    # Files under history/ are immutable evidence snapshots copied from their old
    # locations. Their original relative links are intentionally preserved and may
    # no longer resolve after archival. The local history README is validated and
    # provides the current navigation boundary.
    if "history" in rel_path.parts:
        return errors

    # Navigation semantics are enforced by the index/reachability checks. Requiring
    # every document to use literal 'Navigation' and 'Back' headings forced completed
    # and historical documents into the same presentation as active entrypoints.
    for match in LINK_RE.finditer(text):
        raw_target = strip_link_target(match.group(1))
        if not raw_target or is_external(raw_target) or raw_target.startswith("#"):
            continue

        target_without_anchor = raw_target.split("#", 1)[0]
        if not target_without_anchor:
            continue

        if target_without_anchor.startswith("/"):
            candidate = ROOT / target_without_anchor.lstrip("/")
        else:
            candidate = path.parent / target_without_anchor

        candidate = candidate.resolve()
        try:
            candidate.relative_to(ROOT)
        except ValueError:
            errors.append(f"{rel}: link escapes repository: {raw_target}")
            continue

        if not candidate.exists():
            errors.append(f"{rel}: broken link: {raw_target}")

    return errors


def markdown_lines(text: str):
    """ATX headings and links outside fenced code (advisory approximation)."""
    fence = None
    for number, line in enumerate(text.splitlines(), 1):
        marker = re.match(r"^\s*(`{3,}|~{3,})(.*)$", line)
        if marker:
            chars, tail = marker.groups()
            if fence is None:
                fence = chars
            elif chars[0] == fence[0] and len(chars) >= len(fence) and not tail.strip():
                fence = None
            continue
        if fence is None:
            yield number, line


def markdown_anchors(text: str) -> set[str]:
    """Common GitHub ATX heading slugs plus explicit HTML anchors."""
    anchors = set()
    used_headings = set()
    for _, line in markdown_lines(text):
        for name in re.findall(r'<a\b[^>]*\b(?:name|id)=["\x27]([^"\x27]+)["\x27]', line, re.I):
            anchors.add(name)
        heading = re.match(r"^ {0,3}#{1,6}\s+(.+?)\s*#*\s*$", line)
        if not heading:
            continue
        value = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", heading.group(1))
        value = re.sub(r"<[^>]+>", "", value).lower()
        slug = "".join(c for c in value if c.isalnum() or c in "_- ")
        slug = slug.replace(" ", "-")
        if not slug:
            continue
        unique, suffix = slug, 1
        while unique in used_headings:
            unique = f"{slug}-{suffix}"
            suffix += 1
        used_headings.add(unique)
        anchors.add(unique)
    return anchors


def anchor_findings(root: Path, sources: list[Path]) -> list[str]:
    """Report likely broken local Markdown fragments, never a new gate."""
    cache = {}
    findings = []
    for source in sources:
        rel = source.relative_to(root)
        if "history" in rel.parts:
            continue
        for number, line in markdown_lines(source.read_text(encoding="utf-8")):
            for match in LINK_RE.finditer(line):
                target = strip_link_target(match.group(1))
                if not target or is_external(target) or "#" not in target:
                    continue
                filename, fragment = target.split("#", 1)
                if not fragment or re.fullmatch(r"L\d+(?:-L\d+)?", fragment):
                    continue
                candidate = ((root / filename.lstrip("/")) if filename.startswith("/")
                             else (source.parent / filename) if filename else source).resolve()
                if not candidate.is_relative_to(root) or candidate.suffix.lower() != ".md" or not candidate.is_file():
                    continue
                if candidate not in cache:
                    cache[candidate] = markdown_anchors(candidate.read_text(encoding="utf-8"))
                if fragment not in cache[candidate]:
                    findings.append(f"{rel}:{number}: possible missing anchor: {target}")
    return findings


def report_anchors() -> None:
    sources = [ROOT / "README.md", ROOT / "ROADMAP.md"]
    for folder in ("docs", "api", "addons", "packaging", "debian", "vdr-plugin-suite-bridge"):
        sources.extend((ROOT / folder).rglob("*.md"))
    findings = anchor_findings(ROOT, sorted(p for p in set(sources) if p.is_file()))
    for finding in findings:
        print(f"- {finding}")
    print(f"DOC_ANCHORS_ADVISORY={len(findings)} (non-blocking; approximate Markdown parsing)")


def main() -> int:
    if "--anchors" in sys.argv[1:]:
        report_anchors()
        return 0
    if not DOCS.exists():
        print("docs directory not found", file=sys.stderr)
        return 2

    errors = []
    for path in sorted(DOCS.rglob("*.md")):
        errors.extend(check_file(path))

    if errors:
        print("Documentation check failed:")
        for error in errors:
            print(f"- {error}")
        print(f"\nTotal errors: {len(errors)}")
        return 1

    print("Documentation link/heading check passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
