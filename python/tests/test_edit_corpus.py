"""The edit corpus of `test/browser/corpus`: gestures a browser recorded,
replayed through core as a save envelope and as streamed transactions."""

import json
from pathlib import Path
import sys

import pytest

CORPUS = Path(__file__).resolve().parents[2] / "test" / "browser" / "corpus"
sys.path.insert(0, str(CORPUS))

from cases import CASES  # noqa: E402
import replay  # noqa: E402

RECORDED = json.loads((CORPUS / "recorded.json").read_text())


@pytest.mark.parametrize("name", list(CASES))
def test_a_recorded_gesture_holds_in_core(name):
    assert replay.check(name, RECORDED[name]) == []
