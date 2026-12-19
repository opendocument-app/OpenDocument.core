"""The edit corpus: documents and the gestures a reader makes in them.

A step is one of
- `{"at": [paragraph, offset]}`: the caret, `offset` UTF-16 units into the
  paragraph's runs;
- `{"select": [paragraph, offset, paragraph, offset]}`;
- `{"press": key}` and `{"type": text}`: real key events;
- `{"compose": [update, ...], "commit": text}`: an IME composition;
- `{"call": name}` or `{"call": name, "argument": value}`: an `odr.editing`
  method, as a toolbar calls it.
"""

STYLES = """<office:automatic-styles>
 <style:style style:name="B" style:family="text"><style:text-properties fo:font-weight="bold"/></style:style>
 <style:style style:name="I" style:family="text"><style:text-properties fo:font-style="italic"/></style:style>
</office:automatic-styles>"""


def fodt(body):
    """A flat text document of the paragraphs in @p body."""
    return f"""<office:document
 xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
 xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"
 xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"
 xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0"
 xmlns:xlink="http://www.w3.org/1999/xlink"
 office:mimetype="application/vnd.oasis.opendocument.text" office:version="1.3">
{STYLES}
<office:body><office:text>{body}</office:text></office:body>
</office:document>"""


TWO = "<text:p>hello world</text:p><text:p>second line</text:p>"
STYLED = (
    '<text:p>plain <text:span text:style-name="B">bold part</text:span> tail</text:p>'
)
LINKED = '<text:p>go <text:a xlink:href="https://example.org">over here</text:a> now</text:p>'

CASES = {
    # a paragraph split, cut by cut
    "split-middle": (TWO, [{"at": [0, 5]}, {"press": "Enter"}]),
    "split-start": (TWO, [{"at": [0, 0]}, {"press": "Enter"}]),
    "split-end": (TWO, [{"at": [0, 11]}, {"press": "Enter"}, {"type": "new"}]),
    "split-empty": (
        "<text:p>before</text:p><text:p/><text:p>after</text:p>",
        [{"at": [1, 0]}, {"press": "Enter"}, {"type": "x"}],
    ),
    "split-styled": (STYLED, [{"at": [0, 10]}, {"press": "Enter"}]),
    "split-styled-edge": (STYLED, [{"at": [0, 6]}, {"press": "Enter"}]),
    "split-link": (LINKED, [{"at": [0, 7]}, {"press": "Enter"}]),
    "split-twice": (
        TWO,
        [{"at": [0, 3]}, {"press": "Enter"}, {"press": "Enter"}, {"type": "mid"}],
    ),
    # the other direction
    "merge-backspace": (TWO, [{"at": [1, 0]}, {"press": "Backspace"}]),
    "merge-delete": (TWO, [{"at": [0, 11]}, {"press": "Delete"}]),
    "merge-styled": (
        STYLED + "<text:p>next</text:p>",
        [{"at": [1, 0]}, {"press": "Backspace"}],
    ),
    # text
    "type-unicode": (
        "<text:p>a\U0001f600b</text:p>",
        [{"at": [0, 3]}, {"type": "é\U0001f30d"}, {"press": "Backspace"}],
    ),
    "type-in-bold": (STYLED, [{"at": [0, 8]}, {"type": "XY"}]),
    "type-in-link": (LINKED, [{"at": [0, 5]}, {"type": "!"}]),
    "replace-across": (TWO, [{"select": [0, 6, 1, 6]}, {"type": "Z"}]),
    "delete-range": (STYLED, [{"select": [0, 3, 0, 12]}, {"press": "Delete"}]),
    "compose": (
        TWO,
        [{"at": [0, 5]}, {"compose": ["k", "か", "かん"], "commit": "漢"}],
    ),
    "compose-in-new-line": (
        TWO,
        [
            {"at": [0, 11]},
            {"press": "Enter"},
            {"compose": ["n", "ne", "new"], "commit": "new"},
            {"type": " line"},
        ],
    ),
    "compose-in-cleared-line": (
        "<text:p>ab</text:p><text:p>next</text:p>",
        [
            {"at": [0, 2]},
            {"press": "Backspace"},
            {"press": "Backspace"},
            {"compose": ["c"], "commit": "cd"},
        ],
    ),
    "compose-erased": (
        TWO,
        [
            {"at": [0, 11]},
            {"press": "Enter"},
            {"compose": ["a", ""], "commit": ""},
        ],
    ),
    "compose-over-marks": (
        STYLED,
        [{"select": [0, 3, 0, 18]}, {"compose": ["n", "ne"], "commit": "new"}],
    ),
    "compose-over-line": (
        STYLED,
        [{"select": [0, 0, 0, 20]}, {"compose": ["n", "ne"], "commit": "new"}],
    ),
    "compose-over-paragraphs": (
        TWO,
        [{"select": [0, 6, 1, 7]}, {"compose": ["n", "ne"], "commit": "new"}],
    ),
    # marks and history
    "mark-bold": (
        TWO,
        [{"select": [0, 6, 0, 11]}, {"call": "toggle", "argument": "bold"}],
    ),
    "mark-italic-across": (
        TWO,
        [{"select": [0, 2, 1, 3]}, {"call": "toggle", "argument": "italic"}],
    ),
    "undo-redo": (
        TWO,
        [
            {"at": [0, 5]},
            {"type": "ab"},
            {"press": "Enter"},
            {"call": "undo"},
            {"call": "undo"},
            {"call": "redo"},
        ],
    ),
    # what the editor does not know
    "around-a-bookmark": (
        '<text:p>one<text:bookmark text:name="m"/>two</text:p>',
        [{"at": [0, 3]}, {"press": "Enter"}, {"type": "x"}],
    ),
    "around-a-break-and-tab": (
        "<text:p>one<text:line-break/>two<text:tab/>three</text:p>",
        [{"at": [0, 5]}, {"type": "!"}, {"at": [0, 1]}, {"press": "Enter"}],
    ),
}
