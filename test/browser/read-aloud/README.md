# read-aloud checks

What `odr.readAloud` reads, in what order, and what it highlights is visible
only in a browser, so these checks run by hand and not in `odr_test`. See
[`read-aloud.md`](../../../docs/design/read-aloud.md).

```bash
test/browser/read-aloud/serve          # serves on :8738
open http://localhost:8738/document.html
```

Each page plays the host (`host.js`): it keeps what the page sends through
`odr.onReadAloud` and speaks only when a check calls `done` or `progress`.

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

`serve` serves `blocks.js`, `read-aloud.js` and the rest out of
`src/odr/internal/html/frontend/`, so the checks run the file the library
embeds. The report sits under `aria-hidden`, which keeps it from being read.
