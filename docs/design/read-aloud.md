# Read-aloud design

Status: the page side landed (steps 1, 2 and 5 below); the hosts (steps 3
and 4) have not. Related: [lazy loading](lazy-loading.md),
[editing](editing.md) decision 2 (the host bridge),
[presence](presence.md).

## Today

The Android app reads a document aloud from Kotlin
(`TtsActionModeCallback`, `PageView.getParagraph`):

- Kotlin injects a script that takes the `index`th child of `body`, or of
  the pdf pages, and returns its `innerText`. Every next paragraph is another
  injected script.
- A "paragraph" is a top-level DOM child. A table, a list or a text box is
  one utterance, a sheet is one huge one, and a slide is whatever its first
  child is.
- Nothing shows where the voice is. Paginated views, chunks that have not
  loaded and edits made in between are handled by hand or not at all.
- iOS has no read-aloud.

## Decisions

### 1. The page owns what is read and shows where; the host owns the voice

Android WebView has no `speechSynthesis`, and the platform voices are better
than what a WebView offers anyway. The audio stays native. Everything that
depends on the view moves into the page as `odr.readAloud`:

```js
odr.readAloud.start(from, options)      // from: "selection" | "view" | "start"; options: {continuous}
odr.readAloud.next() / previous()
odr.readAloud.stop()
odr.readAloud.progress(id, begin, end)   // the host: the voice is at [begin, end) of utterance id
odr.readAloud.done(id)                   // the host: utterance id finished
odr.readAloud.current()                  // {id, text} of what is spoken, or null
```

The page answers with `onReadAloud` messages over the host bridge:

```text
page -> host  {type: "readAloud", detail: {id, text, lang, flush}}  // speak this next
              {type: "readAloud", detail: null}                    // nothing more until next() or start()
```

- `flush: true` replaces what the host has queued: the first utterance of
  `start`, `next` and `previous`. Every other utterance is queued after the
  one before.
- `null` comes at the end, and at the end of a slide when the reading is
  not `continuous` (decision 3). `next()` then goes on with the next slide.
- `selection` starts at the block the selection starts in, or a sheet's
  pinned cell. Without either it starts from the view: the first text in
  reading order that shows, the page a single-page layout shows, or the first
  text after the view.
- One utterance is one block: a paragraph, a heading, a list item, a table
  cell, a slide's text box. Blocks come from the walk search uses, which
  skips hidden glyph layers, sheet headers and scripts: `odr.blocks` in
  `blocks.js`, which keeps a block's text as written and the node each
  piece came from. Search folds that text for its matching.
- A line of a pdf or of a plain-text file is no paragraph. The lines that
  follow one another in the same box are read as one utterance up to the end
  of a sentence; an empty line, another page or another chunk ends it.
- A block longer than 1000 UTF-16 units goes in parts, cut at the end of the
  last sentence that fits (`Intl.Segmenter`), else of the last word. That is
  under any engine's limit (Android takes 4000 at once), so the host never
  splits one, and the offsets it reports count into what the page sent.
- Left out: headers and footers, and list markers. A voice spells a bullet's
  glyph and runs a number into the item's first word.
- A picture is read by its description, the `alt` of its `img`, where the
  document has one. The renderer writes no description yet, so `alt` is
  empty, and only a picture that fails to load gets a placeholder, which is
  not read.
- A table is read row by row, a cell at a time, with no announcement.
- `lang` is the document's language, which the host knows today; a host
  that lacks the voice keeps its own. Per-span languages would need core to
  write `lang` attributes, which it does not yet.
- The page sends the next utterance as soon as the current one starts, so
  the host can queue it and there is no gap between blocks.
- An utterance id is page-local. A host never parses it.
- A host offers reading aloud where `DecodedFile::capabilities()` has
  `translate_text`, and checks that the loaded page has `odr.readAloud`.
  `capabilities_by_file_type` answers for the format alone: it does not know
  that a file is still encrypted or in an encoding nothing decodes. A json
  page has `odr.readAloud` too, but its type writes no text.

**Why not `odr::text::translate`** (#1400), which writes a file's text in
reading order for exactly such consumers: it has no positions in the view,
so it cannot show where the voice is, and it does not see edits.

**Why:** the Kotlin script repeats what the page already knows (blocks,
chunks, pdf layers) with less of it, and iOS would repeat it again. One page
implementation serves Android, iOS (`AVSpeechSynthesizer`) and the browser
(`speechSynthesis`, through a small host script in OpenDocument.web).

### 2. Where the voice is shows as a highlight that follows

- Android reports `UtteranceProgressListener.onRangeStart` (API 26, the
  app's minSdk), iOS `willSpeakRangeOfSpeechString`, the browser a
  `boundary` event. Each is an offset range in the utterance's text; the host
  passes it to `progress` as is.
- The page keeps, per utterance, the node and offset each piece came from,
  and maps the range back to DOM ranges, one per node, so what lies between
  two of them is not painted.
- The block and the word are painted with the CSS Custom Highlight API
  (`CSS.highlights`, `::highlight(odr-read-block)`,
  `::highlight(odr-read-word)`). It does not touch the DOM, so the editor,
  search marks and remote cursors are undisturbed. Where it is missing, the
  block alone is painted with boxes from `Range.getClientRects()` on a
  fixed layer outside `<body>`. A sheet's cell is outlined there too.
  `read-aloud.js` draws its own: it is on read-only pages, which do not
  carry `highlight.js`.
- The page scrolls the block, and the word as it moves on, into view unless
  the reader scrolled away (wheel, touch, a scrolling key) in the last five
  seconds. A block in view stays where it is. Under a single-page layout it
  turns the page.
- Offsets are UTF-16 on every host: Java, Swift's `NSRange` and JS all
  count in UTF-16, so no conversion is needed.

### 3. The reading order is the view's, chunks load ahead

- Reading walks the view in DOM order. That is the order core writes the
  view in; where it differs from reading order (text frames placed by
  position), the view's order should be fixed, not read-aloud's.
- When the next block is in a chunk that has not loaded, the page loads it
  (`odr.chunks.load`) before it sends that utterance, and waits up to ten
  seconds. A chunk that does not load is passed over.
- A paginated view is read from its source, which holds all the text and
  stays put while the pages are laid out again. The highlight is mapped onto
  the pages through `odr.documentView`; a block not yet on a page has none.
- A sheet is read cell by cell, row by row, the empty cells passed over; the
  cell read is outlined. Only the sheet shown is read: reading a whole
  workbook aloud is not a goal. `selection` starts at the pinned cell.
- A presentation reads one slide, then waits on `next()` or moves on,
  depending on a `continuous` flag of `start`.

### 4. Edits and reading

- Reading while editing is allowed. An edit inside the block being read
  stops the word highlight for that block; the next block is computed
  afresh from the DOM, so edits ahead are read as they now are, and
  `previous` reads a block as it is now. The one utterance sent ahead is
  read as it was sent.
- Positions are DOM positions, not `data-odr-id` addresses: a read-only view
  writes no ids, and read-aloud must work there.

## Steps

1. Done: `blocks()` moved out of `search.js` into `blocks.js`; search
   works unchanged.
2. Done: `odr.readAloud` with utterances and highlights, checked by
   `test/browser/read-aloud/` with a host the checks play.
3. Android: `TtsActionModeCallback` speaks what the page sends and reports
   `onRangeStart`; `PageView.getParagraph` and its injected script go. A
   droid PR, drafted, referencing this design.
4. iOS with `AVSpeechSynthesizer`; the web viewer with `speechSynthesis`.
5. Done: sheets and slides as in decision 3.

## Settled choices

- Tables are read row by row, with no announcement. So is a picture: its
  description, or nothing.
- Headers and footers are not read. Footnotes are read where the view puts
  them.
- Speed and voice settings live in the host; the page sends one utterance
  ahead whatever the speed.

## Open choices

- Announcing tables ("table, 3 columns") and pictures.
- Reading headers, footers and the list numbering.
- The descriptions of pictures: the renderer writes none yet.
