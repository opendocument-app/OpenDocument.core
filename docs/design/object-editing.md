# Object editing design

Create, edit and remove images, tables, frames and annotations in odt, odp,
docx and pptx, in the core, the bindings and the page. Shared rules are in
[editing](editing.md), the op envelope in
[document editing](document-editing.md), slides and text boxes in
[structure editing](structure-editing.md).

## Before these phases

| | read | core write | page |
|---|---|---|---|
| images | odf, docx; not pptx (`p:pic` unparsed) | remove only; no save can add a binary part, odf never updates the manifest | a picture inside a deleted range goes; nothing selects one on its own |
| tables | odf, docx, pptx (`a:tcPr` unread) | remove only, with no fix-up of spans or the grid; text in cells untested | no `data-odr-id` on `table`/`tr`/`td`; a selection across cells refuses |
| frames | all four; pptx ignores rotation | `insert_text_box` on slides and drawing pages; no setter for position or size; remove is generic | insert a text box; no move or resize, no whole-frame select |
| annotations | none: the parsers drop `office:annotation`, `w:comment*` and `ppt/comments` | none | none |

`Document::remove` already took an image, a frame or a table in every format
(probed on the public corpus), and ops carried no binary data.

## Phases

Each phase is one or two stacked PRs: core and bindings, then the page.

### 1. Remove, whole (landed)

- Core: `Document::remove` of a picture or a table that is all its frame
  holds removes the frame, through the groups between (a docx `w:drawing`, a
  pptx `p:graphicFrame`, an odf `draw:frame`); a restore by the inner id
  brings the frame back. Removing an individual row or cell refuses; phase 4 adds table operations
  that maintain the grid and spans.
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

### 3. Images: insert (landed)

- pptx reads `p:pic` as a frame holding its image, the `a:blip` resolved
  through the slide's relationships.
- Core: `insert_image_before`/`insert_image_after` a run and `append_image`
  to a paragraph put a picture in the text as a character;
  `Presentation::insert_image` and `Drawing::insert_image` put one on a page
  at `x` and `y`. PNG, JPEG and GIF. odf writes `Pictures/odrImageN.<ext>`
  and its manifest entry, a flat document `office:binary-data`; docx
  `word/media/` with a relationship of `document.xml`, pptx `ppt/media/` with
  one of the slide, both with a `Default` content type for the extension.
  The new part is readable before the save (`Document::as_filesystem`).
- Op `insertImage {id, data, type, width, height}` with `after`, `before` or
  `parent` as `insertLineBreak` takes them, or `page`, `x` and `y`. `data` is
  base64 of at most 10 MiB; the inverse is `removeElement`.
- Page: `odr.editing.insertImage({data, type, width, height})` puts the
  picture at the caret, cutting the run there, or in a document of pages on
  the `page`-th or the selected one, at `x` and `y` or in its middle, selected
  whole. It draws from a data URI, as the renderer does.
- Later: replacing a picture's part, cropping, and dropping a part a removed
  picture leaves behind.

### 4. Tables

- Insert (landed): `Document::insert_table_before(paragraph, rows, columns)`,
  in the bindings too, puts a table before a paragraph of the body, as wide
  as the page's text, in columns of one width, with plain borders and an
  empty paragraph in each cell: odf `table:table` with automatic table,
  column and cell styles, docx `w:tbl` with `w:tblBorders` and a
  `w:tblGrid`. A paragraph in a list, a table or a frame refuses. The op
  `insertTable {before, rows, columns, id, paragraphs}` names each cell's
  paragraph, row by row. `odr.editing.insertTable({rows, columns})` puts one
  where Word does: before the paragraph the caret opens, else before the
  half a split at the caret leaves; the caret goes into the first cell.
- Rows and columns (landed): `Table::insert_rows`, `delete_rows`,
  `insert_columns` and `delete_columns`, in the bindings too, in odt and
  docx. A new row copies the row at its place (the last, at the end) and a
  new column the column, with an empty paragraph per new cell; a merge the
  new ones fall into grows over them, one a delete cuts into from before
  shrinks, and one that starts in the deleted range and reaches past it
  refuses. A new column is as wide as the one it copies, so the table
  widens. A table with repeated rows or cells, or a docx row with
  `w:gridBefore`, a content control or a width other than the grid's,
  refuses. The ops are the sheet ops with an `id` for the table and, on an
  insert, `paragraphs` naming each new cell's paragraph row by row; a delete
  has no inverse, so a connected page refuses to undo one and to redo an
  insert it undid. `odr.editing.insertTableRow({after, count})`,
  `removeTableRow()` and the column pair work on the caret's cell; removing
  takes the rows or columns that cell spans.
- Text in cells (landed): a paragraph splits and merges within its cell in
  odt and docx, and the last one of a cell does not merge out of it, so
  Backspace at a cell's start and Delete at its end do nothing, as in Word.
  Tab moves the caret to the next cell and Shift+Tab back; past the last
  cell Tab adds a row. In a list item Tab still changes the level. A
  selection across cells stays refused.
- Later: tables on slides (a pptx `a:tbl` in a frame), merge and split
  cells, cell borders and fill, column widths.

### 5. Annotations

- Read (landed): `ElementType::annotation`, an `Annotation` with
  `author()` and `date()` holding its paragraphs, where the comment sits in
  the text: odf `office:annotation` in a paragraph, heading, span or link (a
  cell's or slide's is not read), docx `w:commentReference` with its
  `w:comment` from `comments.xml`. The renderer draws a marker and, while it
  is hovered or focused, a popover with author, date and text; the popover
  keeps layout as it is, where a margin note has no room in a flow view.
  The range a comment marks (`office:annotation-end`,
  `w:commentRangeStart`/`End`) is not read.
- Insert and remove (landed): `insert_annotation_before`/`_after` a run and
  `append_annotation` put a comment of one paragraph at a point, with
  author and ISO 8601 date; `remove` takes it away. odf writes
  `office:annotation` with `dc:creator`/`dc:date`; docx a
  `w:commentReference` in the run and a `w:comment` in `comments.xml`, with
  the part, its relationship and content type where there is none. A
  removed comment's `w:comment` is left out of the saved copy and kept in
  memory for undo, including after a save. Op `insertAnnotation`; the page's
  `insertComment({text, author})` puts one at the caret or after what is
  selected, dated now, and the marker carries the comment's address, so a
  selection or Backspace takes it away whole.
- Text in place (landed): the popover is an editing host of its own and
  its paragraphs and runs carry addresses, so a comment's text edits, splits
  and merges like any other, never out of the comment. `insertAnnotation`
  takes `paragraph` and `run` to name the new comment's paragraph and run,
  so the page edits it at once.
- Next: the range a comment marks.
- Later: replies and resolved state (`w15:commentsEx`, `office:annotation`
  with `loext:resolved`), pptx modern comments.

## Decisions

1. Image bytes travel in the op as base64, capped in size.
2. Frames first move and resize on slides and pictures; text boxes in odt
   and docx come later.
3. Annotations start as plain comments in odt and docx; replies, resolved
   state and pptx after.
4. The stack goes 1 → 2 → 3 → 4 → 5.
