"""Inspector topic coverage (pure logic): game-published topics (``debug.topics``) vs the topics each editor
inspector subscribes to (``<prefix>.get_state``). Gaps are listed in inspector_topic_gaps.json with a reason and
owner; a listed gap that no longer reproduces is itself a failure, so the file cannot go stale.
"""
import json
from collections import namedtuple
from pathlib import Path

E2E_DIR = Path(__file__).resolve().parent
TOPIC_GAPS_FILE = E2E_DIR / "inspector_topic_gaps.json"

Failure = namedtuple("Failure", "kind stage inspector topic message")


def load_gaps(path=TOPIC_GAPS_FILE):
    """{(stage, inspector, topic): {reason, owner}}; missing file = {}. ValueError on a bad entry."""
    path = Path(path)
    if not path.exists():
        return {}
    data = json.loads(path.read_text(encoding="utf-8"))
    gaps = {}
    for idx, entry in enumerate(data.get("gaps", [])):
        label = "gap entry %d (%s)" % (idx, json.dumps(entry, sort_keys=True))
        for field in ("stage", "inspector", "topic", "reason", "owner"):
            value = entry.get(field)
            if not isinstance(value, str) or not value.strip():
                raise ValueError("%s: missing or empty '%s'" % (label, field))
        key = (entry["stage"], entry["inspector"], entry["topic"])
        if key in gaps:
            raise ValueError("%s: duplicate key %s" % (label, "/".join(key)))
        gaps[key] = {"reason": entry["reason"], "owner": entry["owner"]}
    return gaps


def subscribed_from_get_state(prefix, state):
    """``<prefix>.get_state`` response -> {topic: count}."""
    topics = (state or {}).get("topics") or {}
    return {name: int((info or {}).get("count", 0)) for name, info in topics.items()}


def compute_coverage(stage, subscribed, published, gaps):
    published_names = {p["name"] for p in published}
    all_subscribed = {t for topics in subscribed.values() for t in topics}
    unsubscribed = sorted(published_names - all_subscribed)
    failures = []
    for inspector, topics in sorted(subscribed.items()):
        for topic, count in sorted(topics.items()):
            listed = (stage, inspector, topic) in gaps
            if topic not in published_names:
                if not listed:
                    failures.append(Failure(
                        "missing_publisher", stage, inspector, topic,
                        "%s: %s subscribes to '%s' but the game never published it; "
                        "published names not subscribed: %s" % (stage, inspector, topic, unsubscribed)))
            elif count == 0 and not listed:
                failures.append(Failure(
                    "no_data", stage, inspector, topic,
                    "%s: %s subscribes to '%s' which is published, but received no data" % (stage, inspector, topic)))
    for (g_stage, inspector, topic) in sorted(gaps):
        if g_stage != stage:
            continue
        count = subscribed.get(inspector, {}).get(topic)
        reproduces = count is not None and (topic not in published_names or count == 0)
        if not reproduces:
            failures.append(Failure(
                "stale_gap", stage, inspector, topic,
                "%s: listed gap %s/%s no longer reproduces; remove it from the gaps file" % (stage, inspector, topic)))
    return failures


def format_failures(failures):
    if not failures:
        return "inspector topic coverage: no gaps"
    lines = ["inspector topic coverage: %d failure(s)" % len(failures)]
    lines += ["  [%s] %s" % (f.kind, f.message) for f in failures]
    return "\n".join(lines)
