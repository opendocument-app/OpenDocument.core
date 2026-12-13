# List editing design

Status: phases 1 and 2 landed (items behave, and lists are made, switched,
leveled and left, in odt and docx, core, page and bindings); phases 3–4 are a
plan.
Shared rules are in [editing](editing.md) and
[document editing](document-editing.md).

## Where we stood

Before phase 1:

| | odt / odp | docx | pptx |
|---|---|---|---|
| model | `text:list` > `text:list-item` > `text:p`, a real tree | flat `w:p` with `w:numPr`; the parser builds list and list-item wrappers that share the paragraph's node | `a:buChar` / `a:buAutoNum` are not read; no list in the tree |
| type into an item | works | works | n/a |
| Enter in an item | a second paragraph in the same item, no new marker | refused: `TreeEditor::require_owned_node_` throws on the shared node | n/a |
| Backspace at item start | nothing: `runBefore` only looks at a sibling `x-p` | nothing | n/a |
| delete across items | refused: `mergeParagraph` needs a sibling | refused | n/a |
| make / unmake / retype a list | no op | no op | no op |

The page draws markers as resolved text (`x-s.odr-list-marker`), computed in
core (`common/list_numbering.*`). Any edit that adds, removes or moves an item
changes the markers of the items after it, and the page has to redraw them.

## Gestures to support

1. Make the selected paragraphs a bulleted or numbered list.
2. Switch a list between bullets and numbers.
3. Take paragraphs out of a list.
4. Enter in an item: a new item. Enter in an empty item: leave the list (at
   level > 0: outdent first), as Word, LibreOffice and Docs do.
5. Backspace at the start of an item: remove the marker. A second Backspace
   merges into the paragraph before.
6. Tab / Shift+Tab in an item: indent / outdent (change level).
7. Delete or type over a selection that spans items.
8. Report `list: "bullet" | "number"` and `level` in `onSelectionChange`, so
   a host can light its toolbar buttons.

Later: restart or continue numbering, choose a number format (1. / a. / i.)
or a bullet glyph, set the start value, and the markdown shortcuts ("- " and
"1. " at a paragraph start). All of these are done.

## Decisions to make

### 1. One paragraph-centric op

```json
{"op": "setParagraphList", "id": 9,
 "from": null,
 "list": {"kind": "number", "level": 0}}
```

`list` is `null` (not in a list) or `{kind, level, style?}`. `from` has the
same shape, which makes the op its own inverse. That covers gestures 1–3, 5
and 6, one paragraph per op ([document editing](document-editing.md)
decision 10). docx and pptx store a list on the paragraph, so for them this is
a write to `w:pPr` / `a:pPr`. ODF restructures the tree behind the op: wrap,
unwrap, nest, unnest, and join the list next to it.

**Why not tree ops:** two of the three formats have no list element to name.
List and list-item wrappers carry no `data-odr-id` today, and they should keep
having none. Then the page can rebuild them freely, and replay is a pure
function of paragraph plus target state.

### 2. Which list a paragraph joins

A paragraph that becomes a list item joins the list right before it if the
kind and level match, else the list right after it, else it starts a new list.
`style` carries the list's identity (ODF list style name, docx `numId`). The
page reads it from `data-odr-list-style` on the list `div`, so undo puts a
paragraph back into exactly the list it left, custom style included. A new
list with no `style` uses one default bullet style and one default number
style per document, made on first use and then reused.

Collapsed caret plus the toolbar button switches the whole list. A range
switches only the paragraphs it touches, as Word does. Each switched paragraph
is still its own op.

### 3. Leaving the middle of a list keeps the numbering going

Take item 3 out of 1–5, and the rest stay 4, 5. That is what Word and
LibreOffice show. docx gets it for free (`numId` counters run across). ODF
splits the list, so the second half needs `text:continue-list` pointing at the
first half's `xml:id`. Check this against LibreOffice before writing it.

### 4. `splitParagraph` and `mergeParagraph` learn list items

- Splitting an item's paragraph also splits the item, so the new paragraph
  gets a marker. docx gets this once the shared-node refusal is lifted
  (`w:pPr` is copied, `w:numPr` included). ODF splits the `text:list-item`
  shell after the paragraph, using the same walk as span splitting.
- `mergeParagraph` accepts the first paragraph of the next item (or of the
  first item after a list) as `next`. The emptied item goes away, and so does
  a list that leaves empty. An item that still holds a nested list stays, with
  no paragraph and so no number: it looks the same as the nested list moved up
  into the item before, and undo stays a plain restore. Same inverse as today.
- Existing ODF items with several paragraphs stay as they are. An op on a
  continuation paragraph makes it an item of its own.

### 5. The page computes markers itself

The page needs per-level formats to renumber after an edit. Each item `div`
carries how the core counted it (`data-odr-count`: counter, level, format,
label template, start, a restart, and the levels above it opens), and
`ListCounter` from `common/list_numbering.*` has a small JS port. The core's
resolvers fill that record when they number, and the renderer reads it through
the public `ListItem::count()`, a `ListCount`. Alternative: the wasm page
module, which only some builds embed, so not that.

### 6. docx: the shared node goes away for edits

A docx list wrapper shares `w:p` with its paragraph. `TreeEditor` splits and
removes such an item in the registry alone, and a split or merge of the
paragraph in it moves only `w:p` nodes. Phase 2 changes `w:numPr` and rebuilds
the wrappers of the affected block. A docx with no `word/numbering.xml` needs
the part, its content type and its relationship.

### 7. Things that refuse

Headings in an ODF outline list, an item holding a table or a frame where the
op would have to move it, `text:list-header`, a pptx restart (decision 12)
and a pptx `decimal_zero`, which no `a:buAutoNum` scheme writes. They refuse
with `unsupportedEdit`.

## Phase 2 decisions

### 8. One shape, made the same way by the core and the page

Both build the same tree, so an op replays to what the page shows:

- one paragraph per item;
- an item of level n+1 sits in a list at the end of the level-n item before
  it, so a paragraph goes at most one level deeper than the item before it,
  and a deeper target refuses;
- the top-level items of one style next to each other share a list;
- the paragraph that leaves the middle of a list splits it, and the part after
  it continues the numbering (ODF `text:continue-numbering`);
- where an edit brings two parts of one style together they join again, and an
  item left with no paragraph joins the item before it.

`setParagraphList` is a leave followed by a join: Tab is a leave and a join one
level deeper, and switching a list is each paragraph leaving and joining the
new one, in order. docx writes `w:numPr` and builds the lists around the
paragraph again as its parser does, which breaks a list where a level-0 item
has another `w:numId`.

The inverse states the list the paragraph was in, with the style the change
resolved, so an undo puts the paragraph back into the same list at the same
level. It does not bring back the items and lists the change cut or joined
under their old ids, so the undo of a merge made before a list change, once
that change is taken back, can refuse.

### 9. Styles on the wire

`style` is the ODF list style's name or the docx `w:numId`. A join without one
takes the neighbour's style where its kind matches, else the document's
default for the kind, written on first use: bullets `•`, `◦`, `▪` by level,
numbers `1.`, `a.`, `i.` by level. The list `div` carries its style and every
level's format (`data-odr-list`), so the page can mark an item at a level no
item showed yet.

## Phase 3 decisions

### 10. A restart is the number an item starts at

```json
{"op": "setListStart", "id": 9, "from": null, "start": 5}
```

`start` is the number a first-level item of a numbered list counts from, the
numbering starting again there, or `null` where it counts on from the item
before. "Restart at 1" is `1`, "set numbering value" is any other number, and
"continue numbering" is `null`. The op is its own inverse with `from` and
`start` swapped, except where `null` makes a list continue another: it took
that list's style and may have joined it, which no op splits off again, so it
has no inverse. A nested item, a bulleted level and a paragraph in no list
refuse with `unsupportedEdit`; their numbers follow the item above.

An item reads as starting where its counter starts there: the first item of a
list that does not continue another one, and an item with a start value.

- **ODF** writes `text:start-value` on the item and takes it away for `null`.
  On the first item of a list, `null` makes the list continue the nearest
  numbered list before it: it takes that list's style and
  `text:continue-numbering`, and joins it where the two are next to each other.
  The lists after it that continued its old style take the new one too. With
  no numbered list before it, nothing changes.
- **docx** gives the item, and every paragraph after it with its `w:numId`, a
  new `w:num`: a copy of its own with a `w:startOverride` on the first level.
  `null` gives them the `w:numId` of the nearest numbered first-level paragraph
  before them, so they continue it.
- A docx list goes on where a first-level item's `w:numId` shares its
  `w:abstractNum` with the one before, as Word shows it. So a restart splits
  no list, and a `w:numId` named on the wire stands for the numbering it shares
  an `w:abstractNum` with: an item keeps its own, and a paragraph next to the
  list takes the neighbour's.
- A restart stays with the numbering: where the item that starts it leaves
  its list, or a paragraph joins in front of it, the item that is now first
  starts at that number.

The page only marks the item, as both formats count the same from there.
Merging away an item that restarts keeps the restart in docx, on the item
after it, and drops it in ODF and the page.

### 11. A label is a level's number format or bullet glyph

```json
{"op": "setListLabel", "id": 9, "from": {"format": "decimal"},
 "label": {"format": "roman_lower"}}
```

`label` is `{"format": f}` for a numbered level, `f` one of `decimal`,
`decimal_zero`, `letter_lower`, `letter_upper`, `roman_lower` and
`roman_upper`, or `{"bullet": g}` for a bulleted one. It changes the level of
the paragraph in its list style, so every list of that style shows it, and
the op is its own inverse with `from` and `label` swapped. Switching between
numbered and bulleted is `setParagraphList`'s and refuses, as a paragraph in
no list does.

- **ODF** sets `style:num-format` or `text:bullet-char` on the level style,
  writing one for the level where the style only had a shallower one.
- **docx** sets `w:numFmt` or `w:lvlText` on the level of the
  `w:abstractNum`, and of every `w:lvlOverride` that redefines it, so all
  the `w:numId`s of it show the change. `data-odr-list` states that
  abstract numbering as `family` for the page to change the same lists.
- A new bullet is a Unicode glyph, so the symbol font of the old one goes.
- A list made afresh gets a style of its own in both formats, so a label
  changes the list it is asked of and not every list the editor made.

The prefix and suffix around the number (`1.` or `1)`) stay as they are.

## Phase 4 decisions

### 12. pptx bullets read as lists

A pptx bullet is a paragraph property, so the reader wraps each run of
bulleted paragraphs of a text body in lists nested by `lvl`, as docx does with
`w:numPr`, and the page and the edits see the same shape in every format. The
markers follow LibreOffice, the semantics oracle here:

- An `a:buAutoNum` goes on from the paragraph before at its level where that
  numbers in the same scheme and start, and starts again after any other.
- A bullet, or a paragraph at a level above, starts the deeper levels again.
- `a:buNone` and a paragraph with no text count nothing and start nothing,
  and show no marker.

pptx places a marker in the hang between `marL + indent` and `marL`. Any
list item whose paragraph hangs, in any format, now draws its marker there,
without the item's own indent.

Writing follows from that:

- `setParagraphList` writes `lvl` and, where the list styles do not mark the
  level in the kind asked for, an `a:buAutoNum type="arabicPeriod"` or an
  `a:buChar char="•"`. A paragraph without a hang gets PowerPoint's text box
  one, which goes again with the list. Out of a list, a paragraph gets
  `a:buNone` where the list styles would mark it. The lists of the text body
  are then built again, and a first-level item of the other kind opens a list
  of its own, as it does on the page.
- A drawingml list has no style. `data-odr-list` names the text body as its
  `style`, so a label reaches every item of the body at the level and of the
  kind, and its levels are the list styles' or the editor's.
- A restart refuses (`"restarts": false` on the page): within one scheme,
  LibreOffice counts on whatever `startAt` says, so drawingml cannot start a
  numbering again where it would go on.

Known differences between the page and the core in pptx: an item the page
opens with Enter shows a marker until it holds text, and a list the page makes
after a paragraph with `a:buNone` starts at 1 where the core counts on.

## Phases

1. **Items behave**: Enter, Backspace and cross-item deletes in existing lists,
   for odf and docx. Includes decision 4, decision 6's shared-node work, and
   decision 5's marker redraw in the page. No new op yet. Closes the open item
   in document-editing.md.
2. **`setParagraphList`**: make, unmake and switch lists, plus Tab /
   Shift+Tab levels, in core, page `applyView`, `odr.editing.format({list})` /
   `toggle("list")`, `supports`, and `onSelectionChange`. Public C++
   `Paragraph::list()`, `set_list(ParagraphList)` and `remove_list()`, then
   the bindings.
3. **Numbering control**: restart / continue and the start value (decision
   10), then the number format and bullet glyph (decision 11).
4. **pptx**: read bullets first (`a:buChar`, `a:buAutoNum`, `a:buNone`
   through the `lvl` cascade, decision 12). That changes the rendering of most
   decks, so the reference outputs need regenerating. Then write `a:pPr`
   bullets.

Each phase: gtests per format, LibreOffice round trip of the saved package, a
browser check page under `test/browser/`, and the collaborative conformance
check `project(applyCore(D, T)) == applyView(project(D), T)` for the new op.

## Other edits

Worth doing after lists: insert, edit and remove a hyperlink, paragraph
styles (Heading 1–3 / Normal), and paragraph indent and spacing.
