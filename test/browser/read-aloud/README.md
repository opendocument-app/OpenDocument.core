# read-aloud checks

What `odr.readAloud` reads, in what order, and what it highlights. See
[`read-aloud.md`](../../../docs/design/read-aloud.md). Run with
`test/browser/read-aloud/serve` (see [`../README.md`](../README.md)).

Each page plays the host (`host.js`): it keeps what the page sends through
`odr.onReadAloud` and speaks only when a check calls `done` or `progress`.
The report sits under `aria-hidden`, which keeps it from being read.

- `document.html`: a text document without pagination. The order of blocks,
  table cells, a picture's description, the parts of a long paragraph, the
  highlights, `next`, `previous`, `stop`, an edit while reading, and where a
  start starts.
- `chunks.html`: a chunk loaded before it is read, one that fails passed over.
- `lines.html`: a pdf's text layer and a plain-text file, whose lines are read
  on to the end of a sentence.
- `slides.html`: a presentation under a single-page layout, which waits at the
  end of a slide unless `continuous`.
- `sheet.html`: a workbook, read cell by cell within the sheet shown.
- `paginated.html`: a document the page lays out into pages, read from its
  source and highlighted on the pages.
