# Object editing design

Create, edit and remove images, tables, frames and annotations in odt, odp,
docx and pptx, in the core, the bindings and the page. Shared rules are in
[editing](editing.md), the op envelope in
[document editing](document-editing.md), slides and text boxes in
[structure editing](structure-editing.md).

## Where we start

| | read | core write | page |
|---|---|---|---|
| images | odf, docx; not pptx (`p:pic` unparsed) | remove only; no save can add a binary part, odf never updates the manifest | a picture inside a deleted range goes; nothing selects one on its own |
| tables | odf, docx, pptx (`a:tcPr` unread) | remove only, with no fix-up of spans or the grid; text in cells untested | no `data-odr-id` on `table`/`tr`/`td`; a selection across cells refuses |
| frames | all four; pptx ignores rotation | `insert_text_box` on slides and drawing pages; no setter for position or size; remove is generic | insert a text box; no move or resize, no whole-frame select |
| annotations | none: the parsers drop `office:annotation`, `w:comment*` and `ppt/comments` | none | none |

`Document::remove` already takes an image, a frame or a table in every format
(probed on the public corpus), and ops carry no binary data.

## Phases

Each phase is one or two stacked PRs: core and bindings, then the page.

### 1. Remove, whole (landed)

- Core: `Document::remove` of a picture or a table that is all its frame
  holds removes the frame, through the groups between (a docx `w:drawing`, a
  pptx `p:graphicFrame`, an odf `draw:frame`); a restore by the inner id
  brings the frame back. A row or a cell refuses until phase 4 keeps the
  grid's spans.
- Page: a press on a picture or Escape in a slide's text box selects it
  whole, and presence reports it as `{frame}`. Delete and Backspace remove it
  with one `removeElement`; other input does nothing. `odr.editing.removeTable()`
  removes the table the caret is in. Editable tables carry `data-odr-id`.

### 2. Frames: move and resize (landed)

- Core: `Frame::move_to(x, y)` and `Frame::resize(width, height)`, in the
  bindings too, and an op `setFrameBox {id, from, box}` whose box holds `x`
  with `y` and `width` with `height`. odf writes `svg:*`; pptx `a:xfrm`,
  copying a placeholder's from its layout first; docx `wp:extent` with the
  picture's own `a:ext`, and for an anchored drawing `wp:posOffset` from the
  column and the paragraph, as the renderer places it. A frame in the text
  as a character, a rotated odf frame, a line or a connector refuses a move;
  a frame that states no box refuses both.
- Page: a frame selected whole shows handles. One the page places (a slide's,
  `position:absolute`) takes eight and a move layer over it; a picture in the
  text one corner, for its size. The frame follows the pointer; the box is
  one edit, in centimetres, on release. A press on the move layer that does
  not move puts the caret back into the text.
- Later: rotation, z-order, wrap and anchor; text boxes in odt and docx.

### 3. Images: insert

- Core: `insert_image(anchor, File, width, height)`. Text documents put an
  inline picture after a run, a slide gets a picture at a box. odf writes
  `Pictures/<hash>.<ext>` and a manifest entry, ooxml a media part, its
  relationship and content type. pptx reads `p:pic` first. A replace keeps
  the box and swaps the part.
- Op `insertImage {after | page, box, type, data, id}` with `data` in base64,
  so replay and collaborators need nothing beside the transaction. A cap on
  its size (proposed 10 MiB) refuses a bigger one.
- Page: `odr.editing.insertImage({data, type, width, height})`: the host
  picks the file; the page draws it from a data URI at once.

### 4. Tables

- Core: `insert_table(after paragraph, rows, columns)` with plain borders,
  and on `Table` `insert_rows`, `remove_rows`, `insert_columns`,
  `remove_columns`, reusing the sheet ops' names with an `id` instead of a
  `sheet`. Spans grow or shrink across an edit. pptx tables live in a frame
  on the slide.
- Text in cells: tests for split and merge in each format; Backspace at a
  cell's start and Delete at its end do nothing, as in Word.
- Page: `data-odr-id` on rows and cells, Tab moves between cells (a new row
  at the end), `odr.editing.insertTable`, `insertRow`, `removeRow` and the
  column pair. A selection across cells stays refused.
- Later: merge and split cells, cell borders and fill, column widths.

### 5. Annotations

- Read first: `ElementType::annotation`, holding paragraphs, with author,
  date and the range it marks (`office:annotation`/`-end`,
  `w:commentRangeStart`/`End` and `comments.xml`; pptx comments sit on a
  slide at a point). The renderer draws a marker in the text and the comment
  in the margin; an edit that crosses a range keeps both ends.
- Write: `insert_annotation(range, author, text)`, its text edited like any
  paragraph, `remove`. Author and date come from the host, as presence
  names come today.
- Later: replies and resolved state (`w15:commentsEx`, `office:annotation`
  with `loext:resolved`), pptx modern comments.

## Decisions

1. Image bytes travel in the op as base64, capped in size.
2. Frames first move and resize on slides and pictures; text boxes in odt
   and docx come later.
3. Annotations start as plain comments in odt and docx; replies, resolved
   state and pptx after.
4. The stack goes 1 → 2 → 3 → 4 → 5.
