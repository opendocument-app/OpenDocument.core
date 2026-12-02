#!/usr/bin/env python3
"""Apply what `record.cjs` recorded through core, twice per case: the save
envelope through `Document.edit`, and the transactions one by one through an
edit session. Each must hold what the page showed, also after a save and a
reopen. Usage: replay.py [recorded.json]"""

import json
from pathlib import Path
import sys

import pyodr

from cases import CASES, fodt

HERE = Path(__file__).resolve().parent


def walk(element, paragraph=None, link=False):
    """Every text run, with the paragraph and the link it sits in."""
    if element.type() == pyodr.ElementType.paragraph:
        paragraph = element
        link = False
    link = link or element.type() == pyodr.ElementType.link
    if element.type() == pyodr.ElementType.text:
        yield element, paragraph, link
    for child in element.children():
        yield from walk(child, paragraph, link)


def snapshot(document):
    """What the page shows, as `record.cjs` reads it off the page."""
    paragraphs = {}
    order = []

    def visit(element):
        if element.type() == pyodr.ElementType.paragraph:
            order.append(element.identifier())
            paragraphs[element.identifier()] = []
        for child in element.children():
            visit(child)

    visit(document.root_element())
    for run, paragraph, link in walk(document.root_element()):
        text = run.as_text().content()
        if paragraph is None or text == "":
            continue
        style = run.as_text().style()
        shown = {
            "text": text,
            "bold": style.font_weight == pyodr.FontWeight.bold,
            "italic": style.font_style == pyodr.FontStyle.italic,
            "link": link,
        }
        runs = paragraphs[paragraph.identifier()]
        if runs and all(
            runs[-1][key] == shown[key] for key in ("bold", "italic", "link")
        ):
            runs[-1]["text"] += text
        else:
            runs.append(shown)
    return [paragraphs[identifier] for identifier in order]


def fresh(name):
    return (
        pyodr.open(pyodr.File.from_memory(fodt(CASES[name][0]).encode()))
        .as_document_file()
        .document()
    )


def reopened(document):
    return (
        pyodr.open(pyodr.File.from_memory(document.save_to_memory()))
        .as_document_file()
        .document()
    )


def check(name, recorded):
    """The failures of one case, empty where it holds."""
    failures = []
    expected = recorded["page"]

    envelope = fresh(name)
    envelope.edit(json.dumps(recorded["envelope"], ensure_ascii=False))
    for label, document in (
        ("envelope", envelope),
        ("envelope reopened", reopened(envelope)),
    ):
        if snapshot(document) != expected:
            failures.append((label, snapshot(document), expected))

    streamed = fresh(name)
    session = pyodr.html.translate(streamed, pyodr.HtmlConfig()).edit_session()
    for transaction in recorded["transactions"]:
        session.apply(json.dumps(transaction, ensure_ascii=False))
    for label, document in (
        ("session", streamed),
        ("session reopened", reopened(streamed)),
    ):
        if snapshot(document) != expected:
            failures.append((label, snapshot(document), expected))
    return failures


def main():
    recorded = json.loads(
        Path(sys.argv[1] if len(sys.argv) > 1 else HERE / "recorded.json").read_text()
    )
    failed = 0
    for name in CASES:
        failures = check(name, recorded[name])
        failed += bool(failures)
        print(("FAIL " if failures else "PASS ") + name)
        for label, got, expected in failures:
            print(f"  {label}:\n    core {got}\n    page {expected}")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
