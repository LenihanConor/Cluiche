"""Unit tests for living_measures (pure Python, no game, no dia_client fixture)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import living_measures as lm  # noqa: E402


def line(n):
    """A 1-D strip of n cells: directions 0 and 1 are the right and left neighbours, the rest do not exist."""
    def neighbour(c, d):
        if d == 0:
            return c + 1 if c + 1 < n else None
        if d == 1:
            return c - 1 if c >= 1 else None
        return None
    return neighbour


def test_median_even_and_odd():
    assert lm.median([3.0, 1.0, 2.0]) == 2.0
    assert lm.median([4.0, 1.0, 2.0, 3.0]) == 2.5


def test_weekly_abs_change():
    assert lm.weekly_abs_change([1.0, 3.0, 2.0]) == [2.0, 1.0]
    assert lm.weekly_abs_change([5.0]) == []


def test_low_cells_uses_strict_threshold():
    assert lm.low_cells([0.0, -0.2, -0.15, -0.3], -0.15) == {1, 3}


def test_components_group_adjacent_cells_only():
    groups = lm.components({1, 2, 3, 7, 8, 12}, line(20))
    assert groups == [[1, 2, 3], [7, 8], [12]]


def test_dilate_grows_by_steps():
    assert lm.dilate({5}, line(20), 0) == {5}
    assert lm.dilate({5}, line(20), 2) == {3, 4, 5, 6, 7}


def test_a_drifting_low_is_not_a_new_storm_but_a_far_one_is():
    nb = line(40)
    last_week = {10, 11, 12}
    drifted = lm.components({11, 12, 13}, nb)
    assert lm.storm_onsets(last_week, drifted, nb) == 0
    new_far = lm.components({11, 12, 13, 30, 31}, nb)
    assert lm.storm_onsets(last_week, new_far, nb) == 1
    assert lm.storm_onsets(set(), new_far, nb) == 2            # no low last week: every group is new


def test_value_range_spans_all_rows():
    assert lm.value_range([[0.6, 0.6], [0.2, 0.9]]) == 0.9 - 0.2


def test_fraction_of_weeks_changing():
    constant = [[0.6, 0.6, 0.6] for _ in range(5)]
    assert lm.fraction_of_weeks_changing(constant) == 0.0
    moving = [[0.1 * k, 0.6, 0.6 + 0.01 * k] for k in range(5)]    # two of three cells change every week
    assert abs(lm.fraction_of_weeks_changing(moving) - 2.0 / 3.0) < 1e-9
    tiny = [[0.6 + 1e-6 * k] for k in range(5)]                   # below the 1e-4 tolerance: not a change
    assert lm.fraction_of_weeks_changing(tiny) == 0.0


def test_split_weeks_centres_a_26_week_stormy_half_on_the_peak():
    stormy, calm = lm.split_weeks(39)
    assert len(stormy) == 26 and len(calm) == 26 and stormy | calm == set(range(1, 53)) and not (stormy & calm)
    assert 39 in stormy and 1 in calm
    wrapped, other = lm.split_weeks(2)                             # a peak near the year start wraps round the end
    assert 2 in wrapped and 52 in wrapped and 40 in other
