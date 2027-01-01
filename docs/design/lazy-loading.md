# Lazy loading

Status: levels 1 and 3 are built for text files, sheets and pdf, level 1 for
presentations and drawings, with search over unloaded chunks and images that
load near the viewport. Issue #764.

Related: [`editing.md`](editing.md) (the editing mode, which a page that
drops content must keep working), [`txt-editing.md`](txt-editing.md).

## Problem

A large file fails in the browser first: layout and memory for content the
reader never sees (a one-million-line text file took 154 s to its first
frame). Core holds the whole decode too (`efficiency-big-1.ods` peaks at
697 MB in `translate`).

Layout is the cost, not the DOM alone. Chunks that stay
`content-visibility: hidden` until a script marks them near paint that file
in under a second with every node kept. `content-visibility: auto` is not
enough: Chrome lays out each `auto` chunk once on the first frame to learn
whether it is near.

## Decisions

### 1. Three levels, each working without the next

| level | what it does | switch |
|---|---|---|
| 1. Containment | content in chunks, `hidden` until `viewport.js` marks one `odr-chunk-near` | `HtmlConfig::lazy_layout`, on |
| 2. A window | far chunks kept as strings, not DOM | not built: 1 and 3 were enough |
| 3. On demand | a chunk after the first is a script the page loads when near; core renders only that chunk | `HtmlConfig::lazy_loading`, off |

- Every level works offline: `bring_offline` writes the scripts beside the
  page; `HttpServer` serves them through the service, with no route of its
  own.
- The first chunk is near in the markup, so the first frame needs no
  script; a `<noscript>` rule gives the chunks `auto`. A browser without
  `content-visibility` lays out everything, as before.
- An editable render and a non-UTF-8 page stay at level 1: the edit log
  states the whole content, and a script is UTF-8.

### 2. A chunk is a script, rendered on demand

A chunk names its script in `data-odr-chunk-src`, and the script calls
`odr.chunks.fill(n, html)`.

- A script loads from `file://` and over HTTP alike, where `fetch` of a
  `file://` URL is blocked, so one page works in both.
- Until it fills, a chunk holds its estimated height, so the page does not
  move. Events: `odr-chunk-near`, `odr-chunk-filled`.
- Each script is an `HtmlResource` rendered when written; the service keeps
  the decode between requests. A chunk resource holds a bare pointer to its
  service and must not outlive it.

### 3. What a chunk is in each view

| view | chunk | level 3 |
|---|---|---|
| text file | 256 lines; line numbers are a CSS counter reset per chunk, since a chunk has style containment | built |
| sheet | a table of about 4096 cells, ending only where no rowspan is open, because `content-visibility` does nothing on a `tr` or `tbody`; every table states the same column widths | built; the render still walks later rows to find chunk ends, and such a sheet has no sort control |
| pdf | a page | built; a page script suffixes its classes and ids and outranks a single class (`Rank::replaces_inline`); the dual layer shares each font once as a file, the single layer keeps every page in the document |
| presentation, drawing | a slide or page of the whole-document view | not built: decks are small once images are files |
| text document | none (decision 6) | none |

### 4. Search finds unloaded chunks

Loading every chunk for a search would bring the cost back, so core writes
a text index beside the chunks (`odr.chunks.text`), and the page loads a
hit's chunk when the reader steps to it.

- The indexed text of a chunk is what `search.js` reads from its DOM, one
  `\n` between blocks (a search never matches across one). Core takes it
  from the model, not the html. Where the DOM count of a loaded chunk
  differs from the index, the DOM wins.
- Only the first chunk of a group names its index script; an attribute on
  every chunk made a page a third larger.
- `odr.onSearchChange({count, current, complete})` (`searchChange`) and
  `odr.searchDone()`: a callback, because Android's `evaluateJavascript`
  does not wait for a promise.
- Sheet row numbers and column letters are never found.

### 5. An image is a file that loads near the viewport

Large office outputs are mostly data URLs, so chunks gain little there.
With `embed_images` off, which the apps set, an `<img>` is
`loading="lazy"` and `decoding="async"`, and a linked image carries what
its data URL would (an SVM as SVG, a media type).

### 6. A text document waits for a measurement

Only when a file's DOM, not its images, makes the first frame slow; no file
in the corpus does (the largest has 37 K elements). Paged, a page box would
be a chunk; reflowed, a run of blocks with an estimated height. Level 3
would need each anchor's chunk and would only make the browser cheaper,
since the decode reads the whole XML anyway.

### 7. Print and load-all at level 3

`beforeprint` cannot wait, so a host awaits `odr.preparePrint({timeout})`,
which loads every chunk, font and image (with `page`, those of the one page the
print then shows) and answers `{complete}` (also
`onPrintReady`/`printReady`). An Android web view renders again for each paper
chosen and fires `afterprint` after every one, so a host there passes `keep`,
and the page stays the only one until the next call. `odr.chunks.loadAll()` loads the chunks
alone and reports `onChunksLoaded`/`chunksLoaded`.

## Open work

- **Search on the server.** Over HTTP, the first search of a large pdf waits
  seconds for its index. The server could answer per-keyword hit counts
  from the index it keeps, with a C++ fold generated to match `search.js`,
  falling back to the index scripts.
- **Core at level 3 for ods** (#781). The decode keeps `content.xml` and its
  DOM for editing; rendering on demand without them is its own decision.
- **Text documents** (decision 6), once a measured file asks for it.
- **Not verified in WebKit**: print of a lazy image or a far chunk, and the
  zoom probe. The droid app's WebView find does not reach hidden chunks
  (opendocument-app/OpenDocument.droid#732).

## Known limits

- A merge open over a whole sheet ends no chunk, so that sheet is one chunk.
  Copying a whole column copies only loaded rows.
- The index and the DOM differ on a list marker in a sheet cell and on a
  U+0000 in a text file.
- pdf page scripts carry images inline (no cache across pages) and restate
  their font faces; a font used only by a pattern, a soft mask, a Type 3
  font or an annotation has no shared file. Shared font numbers follow an
  `unordered_map` order and may differ between standard libraries.

## Open questions

- **A pdf in the single layer at level 3.** Each page script would carry
  fonts re-encoded for its own runs (about 300 KB a page, as the dual layer,
  since neither subsets). Naming fonts by a digest of their bytes, or
  subsetting per page, would cut it.
- **Eviction at level 3**: drop a far chunk and refetch, or keep its string.
- **The browser's find**: `hidden="until-found"` reaches a hidden chunk,
  but a browser without it hides the chunk for good.
- **Fragments over HTTP** for `fetch`, with the script as fallback.
- **Chunk size**: 256 lines is a guess.
