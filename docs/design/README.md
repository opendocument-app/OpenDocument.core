# Design

## Principles

- One API for every format. The format specifics stay behind it.
- Public handles share document state; edits are visible through every handle.
- Element IDs are stable. Removed elements and their descendants reject access;
  traversal does not provide a snapshot across edits.
- Saving depends on the recorded changes, not on the internal representation
  of the document.
- Sparse tables are not stored densely in memory.

## API

- [Document types](document-types.md): one public handle per document type
  (`Spreadsheet`, `Presentation`, `Drawing`, `TextDocument`), holding the
  methods only that type answers; the formula methods on `Document`
  deprecated until the next major.
- [Document creation](document-creation.md): a new odt, ods, odp, odg, docx,
  xlsx or pptx, generated in code and opened through the read path.
- [PDF inspection](pdf-inspection.md): a public, read-only view of a pdf's
  pages, annotations, fonts, images, page content and raw objects, built on
  the parser's own types.
- [Conversion](conversion.md) (proposed, not implemented): a document turned
  into another file type of its document type, read through the model and
  written only through the edit API.

## Editing

- [Editing](editing.md): the editing mode every view shares. The browser
  records an op log, C++ replays it; elements are addressed by stable ids. The
  op envelope and its op list.
- [Document editing](document-editing.md): the editor of the document view:
  runs, paragraphs, inline formatting, alignment, lists, and editing through
  paginated fragments.
- [Object editing](object-editing.md): pictures, tables, frames and comments
  inserted, moved, resized and removed.
- [Structure editing](structure-editing.md): sheets and slides inserted,
  removed and moved, slides from a layout, and text boxes.
- [Spreadsheet editing](spreadsheet-editing.md): cells edited and formatted by
  position, formulas computed in the page by an evaluator built without
  exceptions, every sheet of a workbook live, and the grid past the content.
- [Plain-text editing](txt-editing.md): the editor of the plain-text view. One
  `setContent` op.
- [Markdown editing](markdown-editing.md): a markdown file edits like an odt
  and saves back, rewriting only the blocks an edit touched.
- [PDF page editing](pdf-page-editing.md): a pdf view removes, moves, turns
  and adds pages, and the annotation save writes the arrangement.
- [Collaborative editing](collaborative-editing.md): an edit session that the
  HTML service hands out, operations streamed both ways and transformed by
  one op algebra, and the other participants' presence.

## Viewing

- [Page lifecycle](page-lifecycle.md) (in progress): a document
  in a DOM created and destroyed as an object, several of them in one DOM, and
  `window.odr` as the shorthand for the page's own.
- [Pagination](pagination.md): a text document laid out as pages in the
  browser from core's page and master markup, one page at a time, and its text
  larger or smaller with the lines wrapped anew.
- [Single-page layout](single-page-layout.md): a view that shows one sheet or
  page at a time, a script API to turn pages, and `#page=N` in the URL.
- [Lazy loading](lazy-loading.md): a large file as chunks that the browser
  lays out only near the viewport and core renders on demand; search over the
  chunks that have not loaded, and images that load near the viewport.
- [Reading position](reading-position.md): where the reader is, read in one
  render of a file and gone to in another, whatever its layout.
- [Presentation mode](presentation-mode.md): slides one by one, fitted to the
  window, playing what the author animated.
- [Font sources](font-sources.md): the fonts of a view come from the document,
  the host's files and urls, and the system, in the host's order, with
  metric-compatible stand-ins.
- [Read-aloud](read-aloud.md): the page picks the blocks to read and
  highlights the spoken word; the host's native voice speaks them.
- [Native rendering](native-rendering.md) (proposed, an experiment): core
  writes a page as a display list and the platform draws it without HTML, pdf
  first.

## Diagrams

- [PDF CJK text: the `code → CID → Unicode` path](pdf-cjk-code-cid-unicode.html):
  why a composite (Type0) font needs the legacy CMap tables, and how the
  `pdf_cid_data` lookup works. Open it in a browser.
