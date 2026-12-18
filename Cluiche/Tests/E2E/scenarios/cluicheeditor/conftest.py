import sys
from pathlib import Path

import pytest

_HERE = Path(__file__).resolve().parent
if str(_HERE) not in sys.path:
    sys.path.insert(0, str(_HERE))

from editor_process import EditorProcess  # noqa: E402


@pytest.fixture
def editors():
    """Factory for EditorProcess objects; every one is killed and cleaned up at teardown."""
    made = []

    def make(**kw):
        e = EditorProcess(**kw)
        made.append(e)
        return e

    yield make
    for e in made:
        e.cleanup()
