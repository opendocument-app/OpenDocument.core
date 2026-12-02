#!/usr/bin/env python3
"""Render every case of `cases.py` as an editable page into `out/`, with the
`pyodr` on `PYTHONPATH`. `serve` answers for the scripts from the source
tree, so a script change needs no new render."""

import json
from pathlib import Path

import pyodr

from cases import CASES, fodt

HERE = Path(__file__).resolve().parent
OUT = HERE / "out"
OUT.mkdir(exist_ok=True)

config = pyodr.HtmlConfig()
config.editable = True
config.embed_shipped_resources = False
for name, (body, steps) in CASES.items():
    source = fodt(body)
    service = pyodr.html.translate(
        pyodr.open(pyodr.File.from_memory(source.encode())), config
    )
    html, _ = service.list_views()[0].write_html()
    (OUT / f"{name}.html").write_text(html)
(OUT / "cases.json").write_text(
    json.dumps({name: steps for name, (_, steps) in CASES.items()}, indent=1)
)
print(f"{len(CASES)} cases in {OUT}")
