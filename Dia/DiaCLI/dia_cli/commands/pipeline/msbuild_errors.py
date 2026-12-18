"""Extract a compact, de-duplicated error list from MSBuild output."""
from __future__ import annotations

import re

MAX_ERRORS = 30

_TIMESTAMP = re.compile(r"^\[\d{2}:\d{2}:\d{2}\]\s*")
_PROJECT_SUFFIX = re.compile(r"\s*\[[^\]]*\.(?:vcxproj|csproj|proj)\]\s*$", re.IGNORECASE)
_ERROR = re.compile(
    r"^(?P<loc>.*?)\s*:\s*(?:fatal\s+)?error\s*(?P<code>[A-Za-z]+\d+)?\s*:?\s*(?P<msg>.*)$"
)
_LOC_LINE = re.compile(r"^(?P<file>.*)\((?P<line>\d+)(?:,\d+)?\)$")


def _clean(line: str) -> str:
    line = _TIMESTAMP.sub("", line.strip())
    return _PROJECT_SUFFIX.sub("", line).strip()


def _format(loc: str, code: str, msg: str) -> str:
    m = _LOC_LINE.match(loc)
    if m:
        loc = f"{m.group('file').replace('/', chr(92))}({m.group('line')})"
    head = f"{loc}: error {code}" if code else f"{loc}: error"
    return f"{head}: {msg}" if msg else head


def parse_msbuild_errors(text: str) -> list[str]:
    """Return unique normalised error lines in first-seen order."""
    lines = [_clean(l) for l in (text or "").splitlines()]
    found: list[str] = []
    seen: set[str] = set()
    i = 0
    while i < len(lines):
        line = lines[i]
        i += 1
        if not line:
            continue
        m = _ERROR.match(line)
        if not m or "warning" in m.group("loc").lower():
            continue
        loc, code, msg = m.group("loc").strip(), m.group("code") or "", m.group("msg").strip()
        if not msg:
            j = i
            while j < len(lines) and not lines[j]:
                j += 1
            if j < len(lines) and not _ERROR.match(lines[j]):
                msg = lines[j]
                i = j + 1
        text_out = _format(loc, code, msg)
        if text_out not in seen:
            seen.add(text_out)
            found.append(text_out)
    return found


def summarise_errors(errors: list[str], cap: int = MAX_ERRORS) -> list[str]:
    """Apply the display cap, adding a trailing '... and N more' line."""
    if len(errors) <= cap:
        return list(errors)
    return errors[:cap] + [f"... and {len(errors) - cap} more"]
