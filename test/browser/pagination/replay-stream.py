#!/usr/bin/env python3
"""Apply check-stream.cjs's transactions one by one through a core edit session,
then compare what core holds, also after save/reopen, with what the page showed."""

import json
from pathlib import Path
import sys

import pyodr

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from replay_snapshot import snapshot  # noqa: E402

recorded = json.loads(Path(sys.argv[1]).read_text())
document = pyodr.open(str(HERE / "demo-document.fodt")).as_document_file().document()
session = pyodr.html.translate(document, pyodr.HtmlConfig()).edit_session()
for transaction in recorded["transactions"]:
    result = json.loads(session.apply(json.dumps(transaction, ensure_ascii=False)))
    assert result["revision"] == transaction["base"] + 1, result
expected = {key: recorded[key] for key in ("paragraphs", "runs")}
assert snapshot(document) == expected, (
    "the session differs from the page",
    snapshot(document),
    expected,
)


def joined(state):
    """Adjacent runs of one style as one: a file keeps no boundary between
    two runs that look alike, so a reopen reads them as one."""
    runs = []
    for run in state["runs"]:
        if runs and runs[-1]["bold"] == run["bold"]:
            runs[-1] = {"text": runs[-1]["text"] + run["text"], "bold": run["bold"]}
        else:
            runs.append(dict(run))
    return {"paragraphs": state["paragraphs"], "runs": runs}


reopened = (
    pyodr.open(pyodr.File.from_memory(document.save_to_memory()))
    .as_document_file()
    .document()
)
assert joined(snapshot(reopened)) == joined(
    expected
), "save/reopen changed what the session held"
print(
    "PASS",
    len(recorded["transactions"]),
    "transactions apply in a core session and match the page, also after save/reopen",
)
