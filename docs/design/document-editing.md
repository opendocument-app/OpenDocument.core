# Document editing design

The editor of the document view, `frontend/src/document-editor/`. Text
documents, presentations and drawings share it: it edits runs and paragraphs
wherever the format puts them. The shared mode,
addressing and op envelope are in [editing](editing.md); pictures, tables,
frames and comments are in [object editing](object-editing.md).

| Format | State |
|---|---|
| odt, odp, ods, odg | edits and saves |
| docx | edits and saves |
| pptx | edits and saves, over `a:p` and `a:r` |
| markdown | edits and saves; see [markdown editing](markdown-editing.md) |
| xlsx, csv | cells; see [spreadsheet editing](spreadsheet-editing.md) |
| txt | see [plain-text editing](txt-editing.md) |
| everything else | read-only |

## The parts

In layers, from the bottom up:

| Layer | Part | Holds |
|---|---|---|
| values | `values`, `frame-geometry` | CSS lengths and colours; the box of a dragged frame |
| | `numbering`, `coalesce`, `image-size` | the numbers of a list; what a save carries; how large a picture file is |
| model | `model`, `caret` | runs, paragraphs, pages, their ids and the places in them; the caret and the selection as such places |
| | `step-selection`, `empty-frames` | the selection undo goes back to; the marks of empty frames |
| steps | `steps`, `run-steps` | what a step is, `{ops, apply, revert}`; the steps on runs, their text and line breaks |
| | `styles`, `lists`, `paragraphs`, `tables`, `list-changes` | reading each and the steps on it |
| | `removed` | what the page took away, which a restore puts back |
| log | `history` | the log, undo and redo; `withView`, which an edit runs in |
| | `session/inverse`, `session/sending` | what takes an op back; what the session gets of the page's own edits |
| text | `edits`, `deleting` | a range replaced, a split, an object at the caret; what a delete key takes |
| | `marks`, `format`, `list-gestures` | marks on a range, and the one that waits at the caret; the style of the selection; moving in a list |
| | `composition` | what the browser writes itself |
| objects | `object-gestures`, `table-gestures` | what such gestures share; inserting and removing tables, rows and columns |
| | `frames`, `comments`, `pictures`, `slides`, `strokes` | the steps on each, and the gestures |
| input | `input`, `reverted-edit`, `keys` | typing; what the browser writes and we take back; Escape and Tab |
| | `pasting`, `clipboard-html` | a paste; reading the HTML of a clipboard |
| session | `session/remote`, `session/restore`, `session/presence` | the edits of others; putting back what the page took away; the selections of others and the page's own |
| editor | `document-editor` | owns the parts, adds the listeners and attaches to `odr.editing` |

A part uses only what is below it, by an import or through `owner`, and within
a layer only what comes before it. `frontend/test/document-editor-layers.test.ts`
has the full order and checks it. Where a part below has to call one above,
`document-editor` hands it a function, as `sending` gets `applyRemote`.

How typing works can be read without `session/`. In a part that has gestures
too, what only builds a step is named `…Step`. The layer `values` and
`session/inverse` touch no page, and `frontend/test` runs them on Node. `index`
makes no editor on a page that holds nothing to edit.

## Text

### 1. The source DOM is the model

The runs and paragraphs addressed by `data-odr-id` are the model; there is no
second tree. The editor cancels `beforeinput` and mutates the DOM itself, so
it carries undo and redo; one `beforeinput` is one undo step.

A composition cannot be cancelled, so there the browser writes inside a run.
The editor reads the run back after every `input`, not once at
`compositionend`, because an Android keyboard holds a composition open on the
word under the caret. One undo takes all of it back.

The browser needs a run to write into. A caret that stands in none gets one:
last in the paragraph, or between two objects by a `splitParagraph` there, an
`insertRun` and a `mergeParagraph`. A `setTextStyle` makes it look like the run
before it, for typed text too. What stands beside that run is read-only
and a link around it loses its `href` while composing, because at an edge the
browser writes beside the run.

Chrome before 76 lets no key be cancelled. Text it writes inside a run is read
back as composed text is. A paragraph it splits or joins names no operation, so
Enter and the delete keys are taken back at the `input`, and the editor does
them itself.

### 2. Every edit is one of three shapes

- A range replaced by text: typing, every delete, each line of pasted text.
  `deleteText`/`insertText` on the ends, `removeElement` between, and
  `mergeParagraph` across paragraphs.
- A split at the caret: Enter. The run is cut first unless the caret is at a
  run boundary.
- A line break at the caret: Shift+Enter, `insertLineBreak` after the first
  half of the cut run.

A delete whose range the browser did not state (an Android WebView) is one
character in the key's direction. A range edit removes a frame that holds no
run, a picture or a plain shape; one over part of a text box refuses.

### 3. A split point is a run boundary, so `splitParagraph` needs no offset

Enter in the middle of a run is `deleteText` of the tail, `insertRun` of it
after the run, and `splitParagraph` after the first run. ODF and OOXML store a
styled stretch as its own run, so the split is a move of whole children. The
split walks up from the run and cuts every span and link on the way; anything
else, a frame for example, refuses.

### 4. An edited page looks like a re-rendered one

The line box stays as a fresh render writes it (`<br>` where the last line
is empty, `<wbr>` where it is not), and the editor writes the same CSS
declarations the renderer writes for a style. Selection state reads them back.

## Formatting

### 5. One `setTextStyle` per run, carrying values

`setTextStyle` states keys on one run: `bold`, `italic`, `underline`,
`strikethrough`, `highlight`, `color`, `size`, `font` and `position`.
Unlisted keys are untouched; `from` holds the old values. Formatting part of
a run is decision 3's cut, then `setTextStyle` on the middle. A shadow is not
written.

**Why values:** "toggle bold" needs the run's current state, which the browser
has, and colour and size are not on or off. Replay stays a pure function of
the log. **Why one run per op:** coalescing merges two marks on one run and
drops one on a run removed later; a list of ids would make that set
arithmetic.

### 6. Off is written, never removed

`bold: false` writes `normal` / `w:val="0"` / `b="0"`, because the cascade
underneath may be bold. Automatic colour writes `w:color w:val="auto"` and
ODF `style:use-window-font-color` (LibreOffice reads the flag over a colour).
In a link, and in pptx, which has no word for it, automatic colour removes the
colour instead.

### 7. A mark gives the run a container of its own

All three formats take a run's style from its container, shared with its
siblings. So a mark first cuts the container so only this run is in it
(`TreeEditor::isolate`). ODF then points the span at a fresh automatic style
(copying the old properties, the named style as parent), because an automatic
style may be shared by text the reader never selected. One style per distinct
result is reused within a replay.

### 8. OOXML order and spellings

`w:rPr` and `w:pPr` are schema sequences, and Word refuses a file that
breaks the order, so the writer inserts each child at its rank. docx
`w:highlight` takes sixteen names, so any other colour is written as
`w:shd`, which the reader reads too.

### 9. The gesture reaches the editor two ways

The host calls `odr.editing.format(style)` or `toggle(property)` (a mixed
selection turns on, as Word does), and reads the selection's style from
`onSelectionChange`, one key per property where the runs agree. The
browser's `formatBold` and friends are chords, refused where the host keeps
that class. A collapsed caret marks the word; at a word boundary the mark is
pending for the next typed text.

### 10. Alignment and indent are paragraph properties

`setParagraphStyle` carries `align` (`left`, `center`, `right`,
`justify`), `indent` (the left margin, a length) and `firstLine` (what the
first line adds to it), one op per paragraph the selection reaches. `null` for
either indent takes the paragraph's own away. ODF writes a fresh automatic paragraph style
(decision 7); docx and pptx write into the paragraph's own properties.
`start` and `end` are taken by ODF and docx and refused by pptx, whose
`ST_TextAlignType` has neither. Under scope `paragraph` the host may align,
because an alignment moves no range.

`shiftIndent` steps the indent by half an inch, and an item of a list by a
level, since the level is what indents it. `format` refuses `indent` in a
list. A first line's own indent stays.

## Lists

### 11. One paragraph-centric op

`setParagraphList` puts one paragraph into a list (`{type, level, style, indent}`)
or out of it (`null`); `from` has the same shape, so the op is its own
inverse. docx and pptx store a list on the paragraph; ODF restructures the
tree behind the op.

**Why not tree ops:** two of the three formats have no list element to name.
List and item wrappers carry no `data-odr-id`, so the page can rebuild them
freely.

**Indents:** a paragraph's own left and first-line indent win over the level's
in a text document, so the gesture that makes it an item first takes them away
with a `setParagraphStyle` of its own. Leaving the list does not bring them
back. As in LibreOffice, a new list stands where the paragraph stood: `indent`
moves every level in, and means nothing where a list is joined. A list made by a
change of kind takes the shift of the one before it. Unlike LibreOffice we keep
the right indent. The HTML shows only this shift (`indent` of `data-odr-list`,
told by the names `odrNumbers` and `odrBullets`), not the indents other lists
state. Nor does it show a docx first-line indent: `data-odr-first-line` states
it for the ops alone, so that taking a list change back restores it. On a slide
`setParagraphList` writes the indents itself, so it conflicts with a change of
them.

**Joined text:** as in LibreOffice, text that joins another paragraph takes the
look of that one's named style and keeps what its own paragraph states itself.
An odt paragraph states that in its automatic style, so a merge of two that
differ first moves it to a span around the text of each. The page tells the two
parts apart by `data-odr-text-style`, an index into `template.odr-text-styles`,
and swaps that part. Text of the file that states the same value as its named
style loses it on the page until the file is opened again.

### 12. Core and page build one shape

- one paragraph per item; an item of level n+1 sits in a list at the end of
  the level-n item before it, so a target deeper than that refuses;
- a paragraph joins the list before it if kind and level match, else the one
  after, else a new list with a default style of its own; in Markdown the lists
  above its level may be of either kind;
- leaving the middle of a list splits it, and the rest continues the
  numbering (ODF `text:continue-numbering`, docx a shared abstract
  numbering); parts of one style that meet again join.

`style` is the ODF list style name or the docx `w:numId`, read from
`data-odr-list`, so an undo puts a paragraph back into exactly the list it
left. Each item states how core counted it (`data-odr-count`, from
`ListItem::count()`), and the page renumbers with a port of
`ListCounter`. **Why not the wasm module:** only some builds embed it.

`splitParagraph` in an item opens the next item; `mergeParagraph` may reach
into the next item or list, past items that hold nothing, and removes what it
empties.

### 13. Numbering

- `setListStart` sets the number a first-level item of a numbered list
  starts at, or `null` to count on. ODF writes `text:start-value`; docx
  gives the item and the rest of its list a new `w:num` with a
  `w:startOverride`. `null` on a list's first item makes it continue the
  numbered list before it, which has no inverse.
- `setListLabel` sets a level's number format or bullet glyph in the list
  style, so every list of that style shows it. docx changes the
  `w:abstractNum` and the overrides of it.

### 14. pptx bullets are lists

The reader wraps runs of bulleted pptx paragraphs in lists nested by `lvl`,
so every format shows the editor one shape. Counting follows LibreOffice.
`setParagraphList` writes `lvl` and an `a:buAutoNum` or `a:buChar` where
the list styles do not mark the level. A drawingml list has no style, so the
text body is the list's `style`. A restart and `decimal_zero` refuse:
LibreOffice counts on whatever `startAt` says.

### 15. Gestures

`format({list})`, `format({level})`, `format({listStart})`,
`format({listLabel})` and `toggle("orderedList" | "unorderedList")`; Tab and
Shift+Tab change the level, and outside a list and a table Tab types a tab; Enter in an empty item and Backspace at an
item's start leave the list; `- `, `* `, `1. `, `1) ` at a paragraph's start
make a list (a `shortcuts` key class).

Refused: headings in an ODF outline list, an item holding a table or frame the
op would move, `text:list-header`.

## Pasting

### 16. Pasted HTML is read as paragraphs, then typed

A paste takes the clipboard's HTML where there is any, and its text with Shift
held, in scope `paragraph`, in a comment, or beside a field it would have to
split. `clipboard-html` reads the HTML into paragraphs and tables, `pasting`
writes those with the steps of the gestures above, so no op is new.

A copy of the HTML, of known elements, attributes and properties only, is laid
out in a closed shadow root and read through `getComputedStyle`: Word and
LibreOffice state much of the style in a sheet. What could load a file is taken
out of the sheets first, and nothing in it runs. Values no source states mark
what is unstated, which keeps the style of the place.

- Bold, italic, underline, strike-out, position and highlight follow the
  source, on or off. Size, font and colour do where the source states them.
- The first paragraph joins the one of the caret, and what followed the caret
  joins the last; each keeps its own alignment and list there.
- A paragraph becomes an item by its `li`, Word's `mso-list` or our own
  `odr-list-item`. Further paragraphs of one item are lines of it.
- A merged cell fills its first cell. Where no table can go, a row is a
  paragraph with tabs. Borders, widths and cell colours are dropped.
- The fill of a block or a cell is dropped too, but light text on a dark one
  takes it as its highlight: code of a dark editor could not be read without.
  So does text that contrasts more with its fill than with a white page. A
  translucent fill counts as what it shows.
- A link is its text. A picture has to be in the clipboard, as a `data:` address.
  A slide takes none in its text.

**Why not let the browser insert it:** see [editing](editing.md) decision 8.

## Editing through projected fragments

A paginated or reflowed renderer shows fragments of the source, which stays
connected in `.odr-pagination-original` and remains the model.
`fragments.ts` maps between them, for the other bundles; it is inactive
until a renderer connects.

- A logical point is a source run or paragraph, a UTF-16 offset and an
  affinity, which tells the end of one fragment from the start of its
  continuation. Fragments carry private mappings, never editing ids.
- An edit maps the input range into the source, runs the same command, and
  the renderer refreshes and restores the selection. Undo names source nodes.
  A visual split emits no op.
- A composition pins its fragment and mirrors each native input into the
  whole source run; layout resumes after it.

## Open work

- Formatting over a text box refuses as a replace does, although it loses
  nothing.
- pptx: an item the page opens with Enter shows a marker until it holds text,
  and a list made after an `a:buNone` paragraph starts at 1 where core counts
  on.
- Projected editing: real Safari/WebKit composition and physical mobile
  keyboards are not validated.
- Hyperlink insert and edit, paragraph styles (headings), first-line indent
  and spacing.
