# Object editing design

Pictures, tables, frames and comments in odt, odp, docx and pptx: created,
edited and removed in core, the bindings and the page. The op envelope is in
[editing](editing.md); slides and text boxes are in
[structure editing](structure-editing.md).

## Decisions

### 1. An object is removed whole, with its frame

`Document::remove` of a picture or a table that is all its frame holds
removes the frame and the groups between (a docx `w:drawing`, a pptx
`p:graphicFrame`, an odf `draw:frame`); a restore by the inner id brings it
back. On the page a press on a picture, or Escape in a slide's text box or a
press on its border, selects it whole, and Delete removes it with one
`removeElement`.

### 2. A frame's box is one op

`setFrameBox {id, from, box}` carries `x`/`y`, `width`/`height`, or both,
in a fixed unit (`Frame::move_to`, `Frame::resize`). The page drags handles
and sends one op on release. A picture has them once selected, a slide's text
box also while the caret is in it, because a phone has no Escape. A
placeholder that states no `a:xfrm` gets a copy of its layout's first; a docx
anchored drawing is placed as the renderer places it. A frame in the text as a
character, a rotated odf frame, a line or a connector cannot move; a frame that
states no box refuses both.

### 3. Picture bytes travel in the op

`insertImage` carries base64 PNG, JPEG or GIF, capped at 10 MiB, at a point
in the text or on a page at `x`/`y`. Each format gets a new part with its
manifest entry or relationship and content type; a flat ODF document embeds
it. The new part is readable before the save.

### 4. Tables keep their grid

`insertTable` puts a table before a body paragraph, as wide as the text, in
equal columns with plain borders and one empty paragraph per cell, which the
op names. Rows and columns insert and delete in odt and docx
(`insertRows`... with a table `id`): a new row or column copies its
neighbour, and merged cells grow or shrink with the edit; one a delete would
cut through from inside refuses. Repeated rows or cells, and docx rows with
`w:gridBefore`, content controls or a width off the grid, refuse.

A paragraph splits and merges only within its cell, so Backspace at a cell's
start does nothing, as in Word. Tab moves between cells and adds a row past
the last. A selection across cells refuses.

### 5. Comments are plain comments at a point

An `Annotation` element (author, date, paragraphs) sits where the comment is
anchored: odf `office:annotation`, docx `w:commentReference` with its
`w:comment`. The page draws a marker and a popover rather than a margin
note, which a flow view has no room for. The popover is an editing host of
its own, so a comment's text edits like any other and never out of the
comment. `insertAnnotation` names the new comment's paragraph and run so the
page can type into it at once. A removed docx comment is left out of the
saved `comments.xml` but kept in memory for undo.

### 6. A pen stroke is one shape and one op

`insertStroke {id, page, points, color, width}` draws on a slide or a drawing
page, and with `sheet` for `page` on a sheet: `points` is `[x0, y0, x1, y1,
...]` in points from the corner of the page or of A1. It becomes an odf
`draw:path` or a pptx or xlsx `a:custGeom` freeform with round caps. On a sheet
it is anchored to the sheet (`table:shapes`, `xdr:absoluteAnchor`), so it stays
where it is as rows and columns come and go, on the page as in the file.

In a text `paragraph` stands for `page`: the page takes the paragraph nearest
to where the line starts, and the points count from the corner of its text. The
line stands ahead of the paragraph's text, after the drawings already there and
so over them; a split leaves it on the first half, and it moves and goes with
the paragraph. On a paginated page the line shows with the paragraph's first
part and takes no room, so page breaks stay; a page on which no paragraph starts
takes none. The files count from elsewhere:
- odt: `paragraph-content`, which LibreOffice starts at a hanging first line.
- docx: `column`, so the paragraph's or its list level's indent is added, and
  `line`, as `paragraph` would count the space above it. The `wps:wsp` stands in
  `mc:AlternateContent`, as Word writes it.
The page sends it when the pointer lifts; a tap writes the shortest line, which
draws a dot. The eraser takes each stroke it touches whole with
`removeElement`, so it also takes an open line another program drew, and never
a closed shape, a picture or text. One pass is one undo step.

## The page

Gestures: `insertImage` on every page; `setTool` ("pen", "eraser") and
`setPen` on every page but Markdown's; `insertTable`, `insertTableRow`,
`removeTableRow`, `insertTableColumn`, `removeTableColumn`, `removeTable` and
`insertComment` on a text page, each at the caret. `data-odr-inserts` says
which the file can take.

## Open work

- Comments: the range a comment marks (`office:annotation-end`,
  `w:commentRangeStart`/`End`); a cell's or slide's comment; replies and
  resolved state; pptx comments.
- Pictures: replacing a picture's part, cropping, dropping the part a
  removed picture leaves behind.
- A line in a text keeps its place from the paragraph's corner. Where the page
  wraps the text differently from the paper, one beside a later line of a
  paragraph lies beside other words in the file. docx first-line indents are
  not rendered, which shifts a line beside the first one.
- Lines anchored to a cell, as LibreOffice draws them: the eraser reaches only
  those anchored to the sheet.
- xlsx shapes other than pictures and freeforms, their text and theme colours.
- Frames: rotation, z-order, wrap and anchor; text boxes in odt and docx;
  pptx groups.
- Tables: tables on slides (pptx `a:tbl`), merging and splitting cells,
  borders, fill and column widths; deleting rows or columns has no inverse.
