"""The logical text and the bold runs of a document, as the replay checks compare them."""

import pyodr


def walk(element):
    yield element
    for child in element.children():
        yield from walk(child)


def snapshot(document):
    elements = list(walk(document.root_element()))
    paragraphs = [e for e in elements if e.type() == pyodr.ElementType.paragraph]
    runs = [e.as_text() for e in elements if e.type() == pyodr.ElementType.text]
    return {
        "paragraphs": [
            "".join(
                e.as_text().content()
                for e in walk(p)
                if e.type() == pyodr.ElementType.text
            )
            for p in paragraphs
        ],
        "runs": [
            {
                "text": run.content(),
                "bold": run.style().font_weight == pyodr.FontWeight.bold,
            }
            for run in runs
        ],
    }
