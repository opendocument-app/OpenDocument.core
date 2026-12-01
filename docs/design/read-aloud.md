# Read-aloud design

Status: plan, not implemented. Related: [lazy loading](lazy-loading.md),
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
odr.readAloud.start(from)        // from: "selection" | "view" | "start"
odr.readAloud.next() / previous()
odr.readAloud.stop()
odr.readAloud.progress(id, begin, end)   // the host: the voice is at [begin, end) of utterance id
odr.readAloud.done(id)                    // the host: utterance id finished
```

The page answers with `onReadAloud` messages over the host bridge:

```text
page -> host  {type: "readAloud", detail: {id, text, lang}}  // speak this next
              {type: "readAloud", detail: null}             // nothing left
```

- One utterance is one block: a paragraph, a heading, a list item, a table
  cell, a slide's text box, a pdf line group. Blocks come from the same walk
  search uses (`blocks()` in `search.js`), which already skips hidden glyph
  layers, sheet headers and scripts. The walker moves to a shared module.
- `lang` is the document's language, which the host knows today; a host
  that lacks the voice keeps its own. Per-span languages would need core to
  write `lang` attributes, which it does not yet.
- The page sends the next utterance as soon as the current one starts, so
  the host can queue it and there is no gap between blocks.
- An utterance id is page-local. A host never parses it.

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
- The page keeps, per utterance, the text node and offset each piece came
  from (search's `pieces`), and maps the range back to a DOM `Range`.
- The block and the word are painted with the CSS Custom Highlight API
  (`CSS.highlights`, `::highlight(odr-read-block)`,
  `::highlight(odr-read-word)`). It does not touch the DOM, so the editor,
  search marks and remote cursors are undisturbed. Where it is missing, the
  block alone is outlined with an overlay from `Range.getClientRects()`.
- The page scrolls the block into view unless the reader scrolled away in the
  last few seconds. In a paginated view it turns the page.
- Offsets are UTF-16 on every host: Java, Swift's `NSRange` and JS all
  count in UTF-16, so no conversion is needed.

### 3. The reading order is the view's, chunks load ahead

- Reading walks the view in DOM order. That is the order core writes the
  view in; where it differs from reading order (text frames placed by
  position), the view's order should be fixed, not read-aloud's.
- When the next block is in a chunk that has not loaded, the page loads it
  (`odr.chunks.show`) before it sends that utterance, and waits up to the
  same timeout the app uses today.
- A sheet is read cell by cell, row by row, within its used area; the active
  cell is highlighted the way a selection is. Reading a whole workbook aloud
  is not a goal: start reads from the selected cell.
- A presentation reads one slide, then waits on `next()` or moves on,
  depending on a `continuous` flag of `start`.

### 4. Edits and reading

- Reading while editing is allowed. An edit inside the block being read
  stops the word highlight for that block; the next block is computed
  afresh from the DOM, so edits ahead are read as they now are.
- Positions are DOM positions, not `data-odr-id` addresses: a read-only view
  writes no ids, and read-aloud must work there.

## Steps

1. Move `blocks()` out of `search.js` into a shared walker; search keeps
   working unchanged (its tests are the check).
2. `odr.readAloud` with utterances and highlights, and a browser test page
   that drives it with a fake host reporting progress on a timer.
3. Android: `TtsActionModeCallback` speaks what the page sends and reports
   `onRangeStart`; `PageView.getParagraph` and its injected script go. A
   droid PR, drafted, referencing this design.
4. iOS with `AVSpeechSynthesizer`; the web viewer with `speechSynthesis`.
5. Sheets and slides as in decision 3.

## Open choices

- Reading tables row by row, or announcing them ("table, 3 columns").
- Whether skipped content (images with alt text, footnotes, headers and
  footers) is read, and where.
- Speed and voice settings live in the host; whether the page needs to know
  them (to pre-fetch further ahead) is open.
