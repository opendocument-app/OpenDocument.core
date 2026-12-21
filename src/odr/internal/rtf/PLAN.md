# RTF plan

The open work, in order. None of it is started. The rules of the module are
in [`AGENTS.md`](AGENTS.md).

Each stage arrives through the abstract document model, so no stage needs
binding work. The capabilities in the `file_type_table.cpp` row move with the
stages. There is no writer, in any stage.

## Stage 2: character formatting

- Parse `{\fonttbl}` and `{\colortbl}` into a style registry, as
  `oldms/text` does. Entry 0 of the colour table is the empty "auto" colour.
- `\b \i \ul \strike \scaps \caps \sub \super`, `\fN`, `\fsN` (half-points),
  `\cfN`, `\cbN`, `\highlightN` and `\plain` (reset) become a `TextStyle`.
  Equal property sets share one resolved style, and adjacent equal-style runs
  merge.
- The encoding chain per run: `\ansi`/`\mac`/`\pc`/`\pca` set the document
  default, `\ansicpgN` overrides it, a font's `\fcharsetN` or `\cpgN` sets it
  per font, and `\fN` selects the font. The CJK charsets (128, 129, 134, 136)
  stay undecodable until `internal/encoding` has a multibyte tier; writers
  that emit CJK usually emit `\uN` too, which decodes regardless.

## Stage 3: paragraph, section, page

- `\pard` (reset), `\ql \qc \qr \qj`, `\liN \riN \fiN`, `\sbN \saN \slN`
  become a `ParagraphStyle`, in twips.
- `\paperwN \paperhN \marg*N \lndscpsxn` become the `PageLayout`.
- There is one page layout, so a section break is a page break and the first
  section's geometry wins.
- `{\listtext}` and `{\pntext}` carry the rendered bullet or number; emit
  them as literal text. Real list items need `{\*\listtable}` and
  `\lsN\ilvlN` resolution, which is deferred.

## Stage 4: tables

*Table Definitions*: there is no table group. A row is a run of `\intbl`
paragraphs, cells end with `\cell`, the row with `\row`, and the geometry is
a `<tbldef>`: `\trowd` plus one `\cellxN` per cell, N being the cell's
cumulative right edge.

- Buffer the row. Word 97 writes `<tbldef>` before the cells, Word 2002 to
  2007 after and repeated before. Apply the last one seen at `\row`. A
  repeated identical `\trowd` is not a second row.
- `\clmgf`/`\clmrg` and `\clvmgf`/`\clvmrg` become span plus covered cells.
  The span is known only when the row (or the vertical run) ends.
- Consecutive rows with the same `<tbldef>` are one table. Do depth 0 first
  and treat nested rows (`\itapN`, `\nestrow`) as their own table.
- Borders and shading last.

## Stage 5: images

- `{\pict}` carries hex by default or `\binN` bytes. The image is internal.
- `\pngblip` and `\jpegblip` render. The metafile and bitmap formats have no
  decoder, so drop the frame rather than emit a broken `<img>`.
- `\nonshppict` stays discarded.
- `\picwgoalN`/`\pichgoalN` are the display size, `\picwN`/`\pichN` the
  fallback, `\picscalexN`/`\picscaleyN` percentages on top.
- Shapes and embedded OLE stay out of scope.
- A render test needs a real fixture, because a picture cannot be written
  inline.

## Deferred

- Headers, footers, footnotes, endnotes and comments: the element model has
  nowhere to put them, as for `.doc`.
- The style sheet and `\sN`/`\csN` inheritance. Worth more here than in
  `.doc`, because rtf writers use styles for heading fonts.
- Math, drawing objects, bidi, revision marks, East Asian composite fonts.
- `\cellxN` outside a table: ignore it.
