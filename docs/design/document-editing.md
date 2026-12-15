# Document editing design

The editor of the document view, `frontend/document.js`, and the decisions
that are its own. The shared mode frame is in [`editing.md`](editing.md);
[`spreadsheet-editing.md`](spreadsheet-editing.md) covers the sheet view and
[`txt-editing.md`](txt-editing.md) the plain-text view. Text documents,
presentations and drawings share this editor: it edits runs and paragraphs
wherever the format puts them.

Status: landed, inline formatting included. The open items are at the end.

## What the editor has to express

1. Type over a selection that spans two runs.
2. Press Enter: the paragraph splits at the caret.
3. Press Backspace at the start of a paragraph: it merges into the one before.
4. Delete a selection that spans paragraphs.

Each one creates or destroys elements, so the schema and the adapters both
have structural operations.

## Decisions

### 1. An op names an element by its id, not by its path

`data-odr-id` carries the `ElementIdentifier` the registry assigns, and
`Document::element_by_id` turns it back into an `Element` at replay. A path is
positional: after one inserted paragraph every later path in the log names a
different element. Ids do not move, because a registry id is the index plus
one in a `std::deque` that only grows and no op renumbers. An id holds for one
`translate`, `edit`, `save` cycle only. `back_translate` replays against a
fresh decode of the same bytes, which assigns the same ids because parsing is
deterministic.

### 2. Text changes travel as offsets, in UTF-16 code units

`insertText` and `deleteText` name a run and an offset into it, so two
participants typing into one run both keep their text. Offsets count UTF-16
code units, as JavaScript does; core converts to the bytes of its UTF-8
string, and refuses an offset inside a surrogate pair. Whole-run `setText`
stays for a composition the editor reads back as a whole.

### 3. A split point is a run boundary, so `splitParagraph` needs no offset

Enter in the middle of a run is three ops: `deleteText` takes the tail out of
the run, `insertRun` puts it in a new run after it, `splitParagraph` splits
after the first run. ODF and OOXML both store a styled stretch as its own run,
so the split of the paragraph is then a move of whole children.

### 4. A created element is addressed by a client-scoped id

An op that creates an element names it `"<client>:<n>"`, a string, where a
page's own elements are numbers. A later op names it by that string. Replay
keeps the map from the string to the minted id: `Document::edit` with the
document, so a page kept after a save can name what it created before, and a
session for its length. Two clients cannot collide; a page that is not connected
draws a random client. A string used before it is created, or created twice,
throws.

**Why not the registry id:** core assigns it at replay, after the page needed a
name for its next op, and `Document::edit` answers nothing. Answering the ids
for `committed()` to rename the page would put that step on every host.

### 5. Formatting fits this schema unchanged

Toggling bold on part of a run is, in both formats, "split the run, restyle
the middle one". The split is decision 3's first two ops. What is left is one
op that names whole runs, `setTextStyle`. See [Inline formatting](#inline-formatting).

### 6. The browser applies the edit itself, so undo is ours

The editor cancels `beforeinput` and mutates the DOM itself. Contenteditable's
result for a selection that spans two paragraphs is browser specific and does
not map onto the element tree, so reading the DOM back after the browser edits
it does not work. The cost is that the browser's undo stack goes empty, so the
editor carries undo and redo. One `beforeinput` is one undo step.

### 6b. The source DOM is the model

The runs and paragraphs addressed by `data-odr-id` in the source DOM are the
model; there is no second one. A renderer may display fragments of the source
instead, and [an adapter](paginated-editing.md) maps selection and input between
the two.

A composition cannot be cancelled, so there the browser does write inside a
run. The editor notes the run's text before the browser writes and reads it
back after every `input`, and the difference is the operation. It reads after
every change, not once at `compositionend`, because an Android keyboard holds a
composition open on the word under the caret.

### 7. Read-only engines say nothing

The structural adapter hooks default to throwing `UnsupportedOperation`. Ten
engines have a `TextAdapter` and two can write, so a pure virtual would cost
eight identical throwing bodies.

## The op envelope

Version 3. Replay refuses every other version: the envelope is not a stable
format, page and core come from one build.

```json
{"version": 3, "ops": [{"op": "insertText", "id": 41, "offset": 3, "text": "x"}]}
```

Replay rolls back completed reversible operations if a later operation fails.
Operations with an inverse carry what they replace (`from`, or the text they
delete), or name state retained by the document. Core checks the old value where the model
states it exactly, the text of a run, and refuses a mismatch; elsewhere it
trusts it.

| op | fields | what it does | inverse |
|---|---|---|---|
| `setText` | `id`, `from`, `text` | replaces the whole text of one run | `setText`, swapped |
| `insertText` | `id`, `offset`, `text` | inserts into one run | `deleteText` |
| `deleteText` | `id`, `offset`, `text` | deletes `text`, which must be there | `insertText` |
| `insertRun` | `after`, `before` or `parent`, `text`, `id` | a new run beside the named one with the same style, or the last in `parent`; may create a format wrapper | `removeElement` |
| `insertLineBreak` | `after`, `before` or `parent`, `id` | a line break beside the named run, in its style, or the last in the paragraph `parent` | `removeElement` |
| `removeElement` | `id` | unlinks the element and keeps it for a restore | `restoreElement` |
| `restoreElement` | `id` | brings back the removed element `id` is or sits in, where it sat | `removeElement` |
| `splitParagraph` | `paragraph`, `after` (optional), `id` | the children after `after` move into a new paragraph that copies the style; no `after` moves all of them. In a list item the new paragraph opens the next item, taking along what followed it in the item. An `id` that names a removed paragraph, a number or a created id, brings that one back instead | `mergeParagraph` |
| `mergeParagraph` | `paragraph`, `next` | takes the children of `next`, the following paragraph, and removes it. `next` may be past the end of a list item or a list, and an item or a list it leaves empty goes too | `splitParagraph` into `next` |
| `insertParagraph` | `after`, `id` | a fresh empty paragraph after the named one, copying its style | `removeElement` |
| `setTextStyle` | `id`, `from`, `style` | states the listed properties on one run; `from` holds the same keys | `setTextStyle`, swapped |
| `setParagraphStyle` | `id`, `from`, `style` | states the alignment of one paragraph | `setParagraphStyle`, swapped |
| `setParagraphList` | `id`, `from`, `list` | puts one paragraph into a list, `{type, level, style}` with `type` `ordered` or `unordered` and an optional `style`, or out of it with `null`; see [`list-editing.md`](list-editing.md) | `setParagraphList` back to the list it was in, with the style resolved |
| `setListStart` | `id`, `from`, `start` | starts the numbering again at `start` at one first-level item of a numbered list, or lets it count on with `null`; see [`list-editing.md`](list-editing.md) | `setListStart`, swapped; none where `null` makes a list continue another |
| `setListLabel` | `id`, `from`, `label` | marks the paragraph's level of its list style with `label`, `{format}` for a numbered one or `{bullet}` for a bulleted one; see [`list-editing.md`](list-editing.md) | `setListLabel`, swapped |
| `setCell` | `sheet`, `column`, `row`, `from`, `value` | see [`spreadsheet-editing.md`](spreadsheet-editing.md) | `setCell`, swapped |
| `setCellStyle`, `setRowStyle`, `setColumnStyle` | as there, `from` | see [`spreadsheet-editing.md`](spreadsheet-editing.md) | swapped |
| `insertRows`, `insertColumns` | `sheet` or `id`, `row` or `column`, `count`, `paragraphs` (with `id`) | see [`spreadsheet-editing.md`](spreadsheet-editing.md); with `id`, of a text table, `paragraphs` naming each new cell's paragraph row by row, see [`object-editing.md`](object-editing.md) | the delete |
| `deleteRows`, `deleteColumns` | `sheet` or `id`, `row` or `column`, `count` | as the insert | none yet |
| `insertSheet` | `index`, `name` (optional) | see [`structure-editing.md`](structure-editing.md) | `removeSheet` |
| `removeSheet` | `sheet` | see [`structure-editing.md`](structure-editing.md) | `restoreElement` |
| `moveSheet` | `sheet`, `index` | see [`structure-editing.md`](structure-editing.md) | `moveSheet`, swapped |
| `insertSlide` | `index`, `layout`, `id`, `frames`, `paragraphs` (optional) | see [`structure-editing.md`](structure-editing.md) | `removeSlide` |
| `removeSlide` | `page` | see [`structure-editing.md`](structure-editing.md) | `restoreElement` |
| `moveSlide` | `page`, `from`, `index` | see [`structure-editing.md`](structure-editing.md) | `moveSlide`, swapped |
| `insertTextBox` | `page`, `x`, `y`, `width`, `height`, `id`, `paragraph` (optional) | see [`structure-editing.md`](structure-editing.md) | `removeElement` |
| `setFrameBox` | `id`, `from`, `box` | puts a frame at `x` and `y` and makes it `width` by `height`, either pair or both, in lengths of a fixed unit; see [`object-editing.md`](object-editing.md) | `setFrameBox`, swapped |
| `insertImage` | `id`, `data`, `type`, `width`, `height`, and `after`, `before` or `parent`, or `page`, `x` and `y` | a picture of `type` (`image/png`, `image/jpeg`, `image/gif`) from `data`, base64 of at most 10 MiB, in the text as `insertLineBreak` places a line break or on a page; see [`object-editing.md`](object-editing.md) | `removeElement` |
| `insertAnnotation` | `id`, `after`, `before` or `parent`, `author`, `date`, `text`, `paragraph` and `run` (optional) | a comment by `author` at `date` (ISO 8601) holding one paragraph of `text`, placed as `insertLineBreak` places a line break, `paragraph` and `run` naming that paragraph and the run of its text, which empty `text` has none of; see [`object-editing.md`](object-editing.md) | `removeElement` |
| `insertTable` | `before`, `rows`, `columns`, `id`, `paragraphs` (optional) | a table of `rows` by `columns` before a paragraph of the body, `paragraphs` naming each cell's one paragraph, row by row; see [`object-editing.md`](object-editing.md) | `removeElement` |

An op without an inverse is a rollback boundary: a failure after one can
leave earlier edits applied, and the error says so. An envelope holding one
answers no inverse at all. Row/column deletions and some list-continuation
changes currently have this limitation. A failed rollback invalidates an HTML
edit session: reload the document and reconnect its participants before more
edits. The revision counts successful transactions only.

### The four reader gestures, as ops

Type over a selection spanning two runs, `a[bc` to `de]f` becoming `aXf`:

```json
[{"op": "deleteText", "id": 10, "offset": 1, "text": "bc"},
 {"op": "insertText", "id": 10, "offset": 1, "text": "X"},
 {"op": "deleteText", "id": 11, "offset": 0, "text": "de"}]
```

Enter in the middle of a run (decision 3):

```json
[{"op": "deleteText", "id": 10, "offset": 4, "text": "tail"},
 {"op": "insertRun", "after": 10, "text": "tail", "id": "0:1"},
 {"op": "splitParagraph", "paragraph": 9, "after": 10, "id": "0:2"}]
```

Backspace at the start of a paragraph:

```json
[{"op": "mergeParagraph", "paragraph": 9, "next": 12}]
```

Delete a selection spanning three paragraphs:

```json
[{"op": "deleteText", "id": 10, "offset": 4, "text": "rest"},
 {"op": "removeElement", "id": 11},
 {"op": "removeElement", "id": 20},
 {"op": "deleteText", "id": 31, "offset": 0, "text": "lead"},
 {"op": "mergeParagraph", "paragraph": 9, "next": 19},
 {"op": "mergeParagraph", "paragraph": 9, "next": 30}]
```

## The C++ side

A handle says what an element holds: `Text::set_content`, `Text::set_style`,
`Sheet::set_cell`. The document says what the tree holds: `Document::remove`,
`insert_text_before`, `insert_text_after`, `split_paragraph`,
`merge_paragraph_with_next` and `insert_paragraph_after`. An `Element` is an
immutable handle, so the tree changes through the document. Each structural
call refuses an element of another document.

The adapter hooks, all defaulting to `UnsupportedOperation` (decision 7):
`element_remove`, `text_insert`, `text_set_style`, `paragraph_split`,
`paragraph_merge_next`, `paragraph_insert_after` and `paragraph_set_style`. Each engine resolves the
id to its registry entry, splices the pugixml subtree and fixes the registry
links. Only the tag names differ: `text:p` and `text:span` against `w:p`,
`w:r`, `a:p` and `a:r`. `internal::ElementRegistry` has `unlink_child`,
`insert_sibling_after` and `insert_sibling_before` for this.

### What a split does to what is around it

`splitParagraph` names a descendant, because the caret sits in a run and the
run may sit in a span. The split walks from the run up to the paragraph and
splits every element on the way. Only a span and a link are split through;
anything else, a frame for example, refuses with `UnsupportedOperation`. A
copy carries the original's attributes and the property children the format
writes ahead of the content, `w:pPr` and `w:rPr`. A split exactly at the end
of a span leaves an empty copy of that span, which is valid in both formats.

### Which formats

| Format | Engine | State |
|---|---|---|
| `.odt`, `.odp`, `.ods`, `.odg` | `odf` | edits and saves |
| `.docx` | `ooxml/text` | edits and saves |
| `.pptx` | `ooxml/presentation` | edits and saves, over `a:p` and `a:r` |
| `.xlsx` | `ooxml/spreadsheet` | cells only; see [`spreadsheet-editing.md`](spreadsheet-editing.md) |
| `.txt` | `text` | not a document; see [`txt-editing.md`](txt-editing.md) |
| everything else | | read-only, by decision 7 |

## What the editor does with a keystroke

Every edit is one of three shapes:

- A range replaced by some text: typing, replacing a selection, every delete,
  each line of a paste. Inside one run it is a `deleteText` and an
  `insertText`. Across runs it is that on each end and a `removeElement`
  between. Across paragraphs it is that plus a `mergeParagraph`.
- A split where the caret sits: Enter, and every line break in a paste. The
  run is cut in two first (decision 3) unless the caret is at a run boundary.
- A line break where the caret sits: Shift+Enter. The run is cut as for a
  split, and `insertLineBreak` goes after the first half. A delete key next
  to a line break takes the break and no character.

Two rules the checks pin down:

- A delete whose range the browser did not state is one character in the
  direction the key names, or the paragraph boundary at the start of a
  paragraph. An Android WebView is reported to leave the range out. The word
  and line deletes are not extended this way and do nothing.
- The line box stays as a fresh render writes it: `<br>` where the last line
  of a paragraph holds nothing, `<wbr>` where it holds something. An edited
  page then looks like a re-rendered one. A line break is a `<br>` with a
  `data-odr-id`, followed by the empty `x-s` that carries its style.

`replaceRange` removes the runs between its ends. It also removes a frame that
holds no run, a picture or a plain shape. A frame that holds runs is a text
box, and the edit refuses. A picture alone in its paragraph is out of reach,
because there is no run to anchor the edit to; the edit changes nothing.

## Inline formatting

Landed: bold, italic, underline, strikethrough, highlight, colour, size, font
and position (superscript and subscript). A shadow is not written, and a delta
that sets one refuses.

| On the wire | `TextStyle` | ODF `style:text-properties` | docx `w:rPr` | pptx `a:rPr` |
|---|---|---|---|---|
| `bold` | `font_weight` | `fo:font-weight="bold"` / `"normal"` | `<w:b/>` / `<w:b w:val="0"/>` | `b="1"` / `b="0"` |
| `italic` | `font_style` | `fo:font-style="italic"` / `"normal"` | `<w:i/>` / `<w:i w:val="0"/>` | `i="1"` / `i="0"` |
| `underline` | `font_underline` | `style:text-underline-style="solid"` / `"none"` | `<w:u w:val="single"/>` / `"none"` | `u="sng"` / `u="none"` |
| `strikethrough` | `font_line_through` | `style:text-line-through-style="solid"` / `"none"` | `<w:strike/>` / `<w:strike w:val="0"/>` | `strike="sngStrike"` / `"noStrike"` |
| `highlight` | `background_color` | `fo:background-color="#rrggbb"` / `"transparent"` | `<w:highlight w:val="yellow"/>` or `<w:shd w:val="clear" w:fill="RRGGBB"/>` | `<a:highlight><a:srgbClr val="RRGGBB"/></a:highlight>` |
| `color` | `font_color` | `fo:color="#rrggbb"` | `<w:color w:val="RRGGBB"/>` | `<a:solidFill><a:srgbClr val="RRGGBB"/></a:solidFill>` |
| `size` | `font_size` | `fo:font-size="12pt"` | `<w:sz w:val="24"/>`, in half-points | `sz="1200"`, in hundredths of a point |
| `font` | `font_name` | `fo:font-family="'Liberation Sans'"`, no `style:font-name` | `<w:rFonts w:ascii="…" w:hAnsi="…"/>`, no theme fonts | `<a:latin typeface="…"/>` |
| `position` | `font_position` | `style:text-position="super 58%"` / `"sub 58%"` / `"0% 100%"` | `<w:vertAlign w:val="superscript"/>` / `"subscript"` / `"baseline"` | `baseline="30000"` / `"-25000"` / `"0"` |

Every cell is what `odf_style.cpp`, `ooxml_text_style.cpp` and
`ooxml_presentation_style.cpp` read, so a saved file renders what the editor
showed.

```json
{"op": "setTextStyle", "id": 41,
 "style": {"bold": true, "highlight": "#ffff00", "size": "14pt"}}
```

`style` holds any of the nine keys. A key not listed is untouched. The four
toggles carry `true` or `false`, `highlight` carries `#rrggbb` or `null`,
`color` carries `#rrggbb` or `null` for automatic, `size` carries a length
as `Measure` spells it, `font` a family name, and `position` one of
`normal`, `super` and `sub`. The `color` and `highlight` of `from` are what
the run states, not what a link or dark mode shows.

### 8. The wire carries a value, not a toggle

"Toggle bold" needs the run's current state, and the browser has it. Colour
and size are not on or off. So the browser resolves the gesture and the wire
carries the result, and replay stays a pure function of the log.

### 9. Off is written, never removed

`bold: false` writes `fo:font-weight="normal"`, `<w:b w:val="0"/>` or
`b="0"`. The cascade underneath may be bold, and the reader asked for not
bold. `highlight: null` writes `transparent` in ODF and `w:val="none"` in
docx. `color: null`, automatic, writes `w:color w:val="auto"` in docx and
`style:use-window-font-color="true"` in ODF, without `fo:color`, because
LibreOffice reads that flag over a colour. In a link both remove the colour
instead, so the link's shows. pptx has no word for it, so
there it is a removal too: the fill goes from the `a:rPr`. A cell takes it
too: ods writes the same flag, and an xlsx font is automatic without a
`color`.

### 10. One run per op

A gesture over twenty runs is twenty ops. Coalescing decides it: two
`setTextStyle` on one run merge into one op where the later keys win, and one
on a run a later `removeElement` removes is dropped. A list of ids would turn
both into set arithmetic.

### 11. A mark gives the run a container of its own

`data-odr-id` sits on the text element: a text node in ODF, `w:t` in docx,
`a:t` in pptx. All three take their style from the container around them and
share it with every sibling. So a mark on one run first cuts the container so
that only this run is in it. `TreeEditor::isolate` in `xml/xml_tree_edit.hpp`
is that cut, shared by the three engines: a split before the run and one after
it, each copying the container's shell. docx and pptx apply the delta to the
copy of `w:rPr` or `a:rPr`. ODF wraps a bare run in a new `text:span` and
gives the span a fresh automatic style (decision 12). Marking part of a run is
decision 5: `deleteText` and `insertRun` split it, `setTextStyle` names the
middle.

### 12. ODF reaches a mark through a fresh automatic style

An automatic style may be shared by any number of spans, so writing into one
restyles text the reader never selected. The writer adds a
`<style:style style:family="text">` to `office:automatic-styles` under an
unused name, copies the span's old properties with the delta applied, turns a
named style on the span into `style:parent-style-name`, and points the span at
it. One style per distinct result is kept for the length of a replay.

### 13. `w:rPr` is a sequence, and the writer keeps its order

Word refuses a file that breaks the schema order of `w:rPr`. The writer's
order is `w:b`, `w:i`, `w:strike`, `w:color`, `w:sz`, `w:highlight`, `w:u`,
`w:shd`. It inserts each at its position and replaces one already present.
`w:bCs`, `w:iCs` and `w:szCs` follow their sibling. In pptx `a:rPr` is
attributes for five of the seven and ordered children for `a:solidFill` and
`a:highlight`, fill first. `a:rPr` must be the first child of `a:r`, so a run
without one gets it made.

### 14. Highlight is the character background, and docx spells it two ways

The wire carries a colour, because ODF and pptx take any colour. docx
`w:highlight` takes one of sixteen names and `w:shd` takes any colour. The
writer spells one of the sixteen as `w:highlight` and anything else as
`w:shd w:val="clear" w:fill`, and the reader reads `w:shd` on a run, so a
saved highlight renders on reopen.

### 15. The editor writes the css the renderer writes

`translate_text_style` puts the style inline on the `x-s`, and the editor
sets the same declarations: `font-weight:bold`, `font-style:italic`,
`text-decoration:underline`, `text-decoration:line-through`, `color`,
`background-color`, `font-size`, `font-family`, `vertical-align`. Underline
and strikethrough on one run are one declaration,
`text-decoration:underline line-through`. The selection state a host shows
(decision 16) reads the same declarations back.

### 16. The gesture reaches the editor two ways

- The host asks: `odr.editing.format(style)` applies a partial style to the
  selection and answers false where it refused. `odr.editing.toggle(property)`
  is a chord's rule for a button: a mixed selection turns on, as Word does.
  The editor reports the computed style of the selection through
  `odr.onSelectionChange(style)`, one key per property and none where the
  covered runs differ.
- The browser asks: `formatBold`, `formatItalic`, `formatUnderline`,
  `formatStrikeThrough`, `formatSuperscript` and `formatSubscript` are on the
  whitelist. They are chords, so where a host keeps that class the editor
  cancels the browser's mark and does nothing else.

Under `paragraph`, the host may format a selection within one paragraph; a
selection spanning paragraphs and formatting chords refuse with `outOfScope`.
A collapsed caret inside a word marks the word. At a word boundary, or in a
paragraph with no run, the mark is pending: the next typed text is cut into a
run of its own and marked. A caret that moves away drops the pending mark.

Undo needs nothing new: a step holds the runs' old and new `style`
attributes. Two marks on one run fold into one op; any other op naming the
run stops the fold.

`Text::set_style(delta)` reaches `TextAdapter::text_set_style`. The delta is a
`TextStyle` whose set fields are the change. `highlight: null` is a
`background_color` with alpha 0. The bindings expose it in python, Java,
Objective-C and the npm package.

## Paragraph alignment

```json
{"op": "setParagraphStyle", "id": 9, "style": {"align": "center"}}
```

`align` is `left`, `center`, `right` or `justify`. It is the only key.

| On the wire | `ParagraphStyle` | ODF `style:paragraph-properties` | docx `w:pPr` | pptx `a:pPr` |
|---|---|---|---|---|
| `left` | `TextAlign::left` | `fo:text-align="left"` | `<w:jc w:val="left"/>` | `algn="l"` |
| `center` | `TextAlign::center` | `fo:text-align="center"` | `<w:jc w:val="center"/>` | `algn="ctr"` |
| `right` | `TextAlign::right` | `fo:text-align="right"` | `<w:jc w:val="right"/>` | `algn="r"` |
| `justify` | `TextAlign::justify` | `fo:text-align="justify"` | `<w:jc w:val="both"/>` | `algn="just"` |

`Paragraph::set_style(delta)` reaches `ParagraphAdapter::paragraph_set_style`.
It writes `text_align` only, and any other field of the delta refuses with
`UnsupportedOperation`. The C++ call also takes `start` and `end`. ODF and
docx write them as they are, and pptx refuses them, because
`ST_TextAlignType` has no value for either.

### 17. ODF aligns through a fresh automatic paragraph style

This is decision 12 for a paragraph. The writer copies the automatic style
that the paragraph shows, or makes a child of a named one, under a fresh
`P<n>`. It then sets `fo:text-align` in the copy. The same base and the same
delta give one style for the length of a replay, so a selection over twenty
paragraphs of one style adds one style.

### 18. docx and pptx write into the paragraph's own properties

`w:pPr` and `a:pPr` belong to one paragraph, so no cut is needed. The writer
makes the element as the first child where it is missing. `CT_PPr` is a
sequence, so `w:jc` goes to its rank, as the run properties of decision 13
do.

### 19. The editor aligns every paragraph that the selection reaches

`odr.editing.format({align: "center"})` sends one `setParagraphStyle` per
paragraph from the start of the selection to its end. A collapsed caret
aligns its own paragraph. A style can hold `align` and run keys together. The
paragraphs are checked first and aligned last, so a refused mark leaves no
paragraph aligned. The editor writes `text-align` on the `x-p`, which is the
declaration that `translate_paragraph_style` writes. `onSelectionChange`
reports `align` where the paragraphs agree, and it resolves `start` and `end`
against the direction of the paragraph. Two alignments of one paragraph fold
into one op, unless an op that names the paragraph lies between them.

`formatJustifyLeft`, `formatJustifyCenter`, `formatJustifyRight` and
`formatJustifyFull` are chords, as `formatBold` is. Under scope `paragraph`
the host's `format` aligns, because an alignment moves no range, but a chord
refuses, as every chord does.

## Lists

```json
{"op": "setParagraphList", "id": 9, "from": null,
 "list": {"type": "ordered", "level": 0, "style": "L1"}}
```

How a paragraph joins and leaves a list, in the core and on the page, is in
[list editing](list-editing.md).

### 20. The editor makes lists through `format`

`odr.editing.format({list})` with `ordered` or `unordered` puts every
paragraph that the selection reaches into a list of that kind, each at its own
level. On a collapsed caret in a list it switches the whole list. `null` takes
the paragraphs out of their lists. `format({level})` moves listed paragraphs
to a level, from 0. `toggle("orderedList")` and `toggle("unorderedList")` take
the paragraphs out where all of them have that kind already, and otherwise
state it. `onSelectionChange` reports `list`, `null` where no paragraph is in
one, and `level` where the paragraphs agree.

On the keyboard:
- Tab moves the listed paragraphs a level deeper and Shift+Tab a level
  higher, out of the list from the top level. Outside a list Tab stays the
  browser's.
- Enter in an empty item takes it a level higher, or out of the list from the
  top level.
- Backspace at the start of an item takes it out of its list; a second
  Backspace merges it as before.
- A space typed after `-`, `*`, `1.` or `1)` at the start of a paragraph in no
  list makes it a bulleted or numbered item and takes the marker away, as
  `format({list})` would. One undo brings the marker back as text. It is of the
  `shortcuts` class, and text a composition writes does not take it.

The editor checks a level the way the core does before anything changes, and
refuses one deeper than the item before allows with `range`.

The page mirrors the core's cuts and joins in its own DOM. It logs every move,
so an undo puts the DOM back exactly. Each top-level list states its style and
levels in `data-odr-list`, and the page counts a moved or new item from it.
Where no neighbour has a list of the kind, the page shows the core's default
levels.

`format({listStart})` restarts the numbering at the first paragraph the
selection reaches, at a number from 1, and `null` lets it count on, sending
one `setListStart`. A nested item, a bulleted level and a paragraph in no list
refuse with `range`. `onSelectionChange` reports `listStart` in a first-level
item of a numbered list: the number it starts at, or `null` where it counts
on. Every item a list starts at carries `restart` in `data-odr-count`, the
first item of a list too, and the page moves it to the item that is first next
when that one leaves or a paragraph joins in front of it, as the core does.
Counting on in a list's first item, which makes the list continue the
numbered one before it, has no inverse, in the core as on the page: a
connected page refuses to undo it with `unsupportedEdit`.

`format({listLabel})` marks the level of each paragraph the selection reaches
with `{format}` or `{bullet}`, sending one `setListLabel` per level that
changes, and `onSelectionChange` reports `listLabel` where the paragraphs share
one. A label for the other kind, a format the core does not know and a
paragraph in no list refuse with `range` or `unsupportedEdit`. The page
changes every list of the style, or of the docx `family` that
`data-odr-list` states, and each list it makes has a style of its own.

## Open items

- A mark over a text box refuses like a replace does, although a mark loses
  nothing.
- ODF percentage sizes are read as resolved lengths; whether they are ever
  written back as absolute is a question the fixtures answer.
- `text-decoration` is drawn through every descendant, so an underline taken
  off a run inside an underlined span still shows in the page and in a fresh
  render. The saved file is right.
