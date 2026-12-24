# Read-aloud

Status: the page side is built (`read-aloud.js`, `search/blocks.js`). The hosts
are open: Android still reads through its own injected script, and iOS and
the web viewer have no read-aloud.

Related: [lazy loading](lazy-loading.md), [editing](editing.md) decision 2
(the host bridge), [presence](collaborative-editing.md#presence).

## Decisions

### 1. The page owns what is read and shows where; the host owns the voice

Android WebView has no `speechSynthesis`, and platform voices are better
anyway, so audio stays native. Everything that depends on the view is in
the page as `odr.readAloud` (`start(from, {continuous})` with `from` one of
`selection`, `view`, `start`; `next`, `previous`, `stop`, `current`;
and from the host `progress(id, begin, end)` and `done(id)`). The page
sends utterances over the host bridge:

```text
page -> host  {type: "readAloud", detail: {id, text, lang, flush}}  // speak this next
              {type: "readAloud", detail: null}                    // nothing more until next() or start()
```

- `flush` replaces what the host has queued (the first utterance of
  `start`, `next`, `previous`); others queue. The page sends the next
  utterance as soon as the current one starts, so there is no gap.
- An utterance id is page-local; a host never parses it.
- One utterance is one block (paragraph, heading, list item, table cell,
  text box) from `search/blocks.ts`, the walk search uses too. Lines of a pdf
  or a text file are joined up to the end of a sentence; an empty line, page or
  chunk ends the run.
- A block over 1000 UTF-16 units is cut at a sentence (`Intl.Segmenter`),
  else a word: under every engine's limit, so the host never splits and its
  offsets count into what the page sent.
- Headers, footers and list markers are not read (a voice spells a bullet
  and runs a number into the text). A table is read row by row without
  announcement; a picture by its `alt`, else not at all.
- `lang` is the nearest `lang` attribute; core writes only the document's,
  on `<html>`.
- A host offers read-aloud where `DecodedFile::capabilities()` has
  `translate_text` and the loaded page has `odr.readAloud`.
  `capabilities_by_file_type` cannot tell that a file is still encrypted.

**Why not `odr::text::translate`**: it has no positions in the view, so it
cannot show where the voice is, and it does not see edits. **Why not the
host**: the Android script repeated, with less, what the page already knows
(blocks, chunks, pdf layers), and iOS would repeat it again.

### 2. A highlight follows the voice

- Android `onRangeStart`, iOS `willSpeakRangeOfSpeechString` and the
  browser's `boundary` event each give a UTF-16 range in the utterance; the
  host passes it to `progress` as is. Java, Swift `NSRange` and JS all count
  UTF-16.
- The page maps the range back to DOM ranges, one per source node.
- Block and word are painted with the CSS Custom Highlight API
  (`odr-read-block`, `odr-read-word`), which does not touch the DOM, so
  editing, search marks and remote cursors are undisturbed. Without it the
  block alone is boxed on a fixed layer outside `<body>`. `read-aloud.js`
  paints itself because read-only pages lack `editing/highlight.js`.
- The block and word scroll into view unless the reader scrolled in the last
  five seconds; under `single` the page turns.

### 3. Reading order is the view's; chunks load ahead

- DOM order. Where it is not reading order (positioned frames), the view's
  order is what should be fixed.
- A block in an unloaded chunk loads it first (up to ten seconds); a chunk
  that fails is skipped.
- A paginated view is read from its source, which stays put while pages
  relayout; the highlight maps onto pages through `document-view.ts`.
- A sheet: only the shown sheet, cell by cell, row by row, skipping empty
  cells, the cell outlined; `selection` starts at the pinned cell.
- A presentation reads one slide, then waits for `next()` unless
  `continuous`.

### 4. Edits and reading

- Reading while editing is allowed. An edit in the block being read stops
  its word highlight; the next block is computed afresh from the DOM. The
  one utterance sent ahead is read as sent.
- Positions are DOM positions, not `data-odr-id` addresses, because a
  read-only view writes no ids.

## Open work

- Android: `TtsActionModeCallback` speaks what the page sends and reports
  `onRangeStart`; the injected `PageView.getParagraph` script goes.
- iOS with `AVSpeechSynthesizer`; the web viewer with `speechSynthesis`.
- Per-span `lang`, which needs core to write it.
- Announcing tables and pictures; reading headers, footers and list numbers.
