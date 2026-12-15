# Design

## Principles

- One API for every format. The format specifics stay behind it.
- Public handles share document state; edits are visible through every handle.
- Element IDs are stable. Removed elements and their descendants reject access;
  traversal does not provide a snapshot across edits.
- Saving depends on the recorded changes, not on the internal representation
  of the document.
- Sparse tables are not stored densely in memory.

## Documents

- [Editing design](editing.md): in-browser editing. The browser records an op
  log, and C++ replays it on save. Elements are addressed by stable ids.
- [Document editing design](document-editing.md): the editor of the document
  view. Runs, paragraphs and inline formatting.
- [Collaborative editing design](collaborative-editing.md): an edit session
  that the HTML service hands out, operations streamed both ways and made
  invertible, one shared op algebra, checkpoints, mixed versions and
  implementation gates.
- [Presence design](presence.md): the other participants' carets, selected
  ranges, frames and cells, in their colors with a label, moved by the edits
  after them and gliding while their owner types.
- [Read-aloud design](read-aloud.md): the page picks the blocks to read and
  highlights the spoken word; the host's native voice speaks them.
- [Spreadsheet editing design](spreadsheet-editing.md): cells edited and
  formatted by position, and formulas computed in the page.
- [Plain-text editing design](txt-editing.md): the editor of the plain-text
  view. One `setContent` op.
- [PDF page editing design](pdf-page-editing.md): a pdf view removes, moves,
  turns and adds pages, and the annotation save writes the arrangement.
- [Markdown editing design](markdown-editing.md): a markdown file edits like
  an odt and saves back, rewriting only the blocks an edit touched.
- [Font sources design](font-sources.md): the fonts of a view come from
  the document, the host's files and urls, and the system, in the host's
  order, with metric-compatible stand-ins.
- [Presentation mode design](presentation-mode.md): a presentation view
  shows its slides one by one, fitted to the window, and plays what the
  author animated.
- [Lazy loading design](lazy-loading.md): a large file as chunks that the
  browser lays out only near the viewport, and that core renders on demand;
  a search over the chunks that have not loaded, and images that load near
  the viewport.
- [Single-page layout design](single-page-layout.md): a workbook,
  presentation, drawing or pdf view that shows one sheet or page at a time, a
  script API to turn pages, and `#page=N` in the URL to open at one.
- [Text reading view design](text-reading-view.md): a paginated text
  document one page at a time, and its text larger or smaller with the lines
  wrapped anew.
- [Reading position design](reading-position.md): where the reader is, read
  in one render of a file and gone to in another, whatever its layout.
- [Sheet scripts design](sheet-scripts.md): every sheet of a workbook's
  page bound by the sheet scripts, `odr.sheet` answering for the one the
  reader is in, and one history for all of them.
- [Sheet grid design](sheet-grid.md): the grid past a sheet's content,
  drawn by the page up to the format's last row and column, selected there,
  and edited there in a second step.
- [The formula evaluator without exceptions](formula-without-exceptions.md):
  stops as `std::expected` values, so the page module builds with
  `-fno-exceptions` and loads in any WebView.
- [Document types design](document-types.md): one public handle per document
  type (`Spreadsheet`, `Presentation`, `Drawing`, `TextDocument`), holding
  the methods only that type answers; the old ones on `Document` deprecated.
- [Document creation design](document-creation.md): a new odt, ods, odp, odg,
  docx, xlsx or pptx, generated in code and opened through the read path.
- [Structure editing design](structure-editing.md): sheets and slides
  inserted, removed and moved, slides from a layout, and text boxes.
- [Conversion design](conversion.md): a document turned into another file
  type of its document type, read through the model and written only through
  the edit API.
- [PDF inspection design](pdf-inspection.md): a public, read-only view of a
  pdf's pages, annotations, fonts, images, page content and raw objects,
  wrapping the parser's own structs.

## Diagrams

- [PDF CJK text: the `code → CID → Unicode` path](pdf-cjk-code-cid-unicode.html):
  why a composite (Type0) font needs the legacy CMap tables, and how the
  `pdf_cid_data` lookup works. Open it in a browser.
