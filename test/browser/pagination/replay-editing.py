#!/usr/bin/env python3
"""Replay check-editing.cjs's export, then compare saved/reopened text and style."""

import json
from pathlib import Path
import sys

import pyodr

sys.path.insert(0, str(Path(__file__).resolve().parent))
from replay_snapshot import snapshot  # noqa: E402

HERE = Path(__file__).resolve().parent


expected = json.loads(Path(sys.argv[1]).read_text())
document = pyodr.open(str(HERE / "demo-document.fodt")).as_document_file().document()
document.edit(json.dumps(expected["operations"], ensure_ascii=False))
expected = {key: expected[key] for key in ("paragraphs", "runs")}
assert snapshot(document) == expected, "core replay differs from browser source"
saved = document.save_to_memory()
reopened = pyodr.open(pyodr.File.from_memory(saved)).as_document_file().document()
assert (
    snapshot(reopened) == expected
), "save/reopen changed logical text, structure or style"
print(
    "PASS browser edits replay into core and survive save/reopen with matching paragraphs and styles"
)
