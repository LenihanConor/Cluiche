"""AC6 against the real editor: a missing data-testid fails fast with a diagnosable message."""
import time

import pytest

from editor_ui import EditorUiTimeout

TIMEOUT = 2.0


def test_missing_testid_times_out_with_dom_dump(editor_ui):
    pb = editor_ui.plugin("pluginbrowser")
    pb.wait_for("pb-list", timeout=30)

    start = time.monotonic()
    with pytest.raises(EditorUiTimeout) as ei:
        pb.wait_for("pb-does-not-exist", timeout=TIMEOUT)
    elapsed = time.monotonic() - start

    assert elapsed < TIMEOUT + 3.0, elapsed
    msg = str(ei.value)
    assert "pb-does-not-exist" in msg, msg
    assert "pluginbrowser" in msg, msg
    assert "pb-list" in msg, msg                              # real DOM dump
