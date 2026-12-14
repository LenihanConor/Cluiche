"""Pure measurements for the showcase `living` beat (living-weather.md AC 1, 3, 9). No game, no dia_client.

Everything takes plain lists and a `neighbour(cell, d) -> cell | None` callable (d in 0..5), so the scenario passes its hex
neighbour function and the unit tests pass a trivial one.
"""


def median(xs):
    s = sorted(xs)
    assert s, "median of nothing"
    mid = len(s) // 2
    return s[mid] if len(s) % 2 else 0.5 * (s[mid - 1] + s[mid])


def weekly_abs_change(values):
    """|v[k] - v[k-1]| for k = 1..len-1."""
    return [abs(b - a) for a, b in zip(values, values[1:])]


def low_cells(anomaly, threshold):
    """Cells whose pressure anomaly is below the storm line."""
    return {i for i, a in enumerate(anomaly) if a < threshold}


def components(cells, neighbour):
    """Connected groups of `cells` (a set) under hex adjacency, each a sorted list, ordered by their lowest cell."""
    seen, out = set(), []
    for start in sorted(cells):
        if start in seen:
            continue
        group, queue = [], [start]
        seen.add(start)
        while queue:
            c = queue.pop()
            group.append(c)
            for d in range(6):
                nb = neighbour(c, d)
                if nb is not None and nb in cells and nb not in seen:
                    seen.add(nb)
                    queue.append(nb)
        out.append(sorted(group))
    return out


def dilate(cells, neighbour, steps):
    """`cells` plus everything within `steps` hex steps of them."""
    reach = set(cells)
    frontier = set(cells)
    for _ in range(steps):
        nxt = set()
        for c in frontier:
            for d in range(6):
                nb = neighbour(c, d)
                if nb is not None and nb not in reach:
                    nxt.add(nb)
        reach |= nxt
        frontier = nxt
    return reach


def storm_onsets(prev_cells, groups, neighbour, steps=2):
    """Number of groups that start a new storm: none of their cells lie within `steps` hex steps of last week's low cells.
    A low that only drifted or shrank overlaps that dilated set, so it is not counted again."""
    reach = dilate(prev_cells, neighbour, steps) if prev_cells else set()
    return sum(1 for g in groups if not any(c in reach for c in g))


def value_range(rows):
    """max - min over every value of every row (rows = per-week lists of land-cell values)."""
    lo = min(min(r) for r in rows)
    hi = max(max(r) for r in rows)
    return hi - lo


def fraction_of_weeks_changing(rows, eps=1e-4):
    """Mean over cells of the share of week-to-week steps in which the cell's value changes by more than eps.
    rows[k][j] = value of cell j in week k; needs at least two rows."""
    assert len(rows) >= 2, "need two weeks to compare"
    cells, steps = len(rows[0]), len(rows) - 1
    total = 0.0
    for j in range(cells):
        changed = sum(1 for k in range(1, len(rows)) if abs(rows[k][j] - rows[k - 1][j]) > eps)
        total += changed / steps
    return total / cells


def split_weeks(peak_week, weeks=52):
    """(stormy, calm) week sets: the stormy half is the 26-week window centred on the storm peak (wrapping the year);
    weeks are numbered 1..`weeks`. The calm half is the rest."""
    half = weeks // 2
    stormy = set()
    for k in range(half):
        w = (int(round(peak_week)) - half // 2 + k) % weeks
        stormy.add(w if w != 0 else weeks)
    calm = {w for w in range(1, weeks + 1)} - stormy
    return stormy, calm
