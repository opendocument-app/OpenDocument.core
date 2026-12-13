# PDF page editing design

A pdf view removes, moves, turns and adds pages, as a presentation does its
slides. The page side is in `frontend/pdf-annotation.js`, beside the marks,
and the save is the one `PdfFile::annotate` already writes.

## Decisions

### 1. The payload states the result, not the ops

`getAnnotations()` says version 2 and adds `pages` once a page op has run:
the pages to keep, in order, each `{"page": index}` or `{"blank": true}`,
with `rotate` in degrees clockwise added to the page's own. Core rebuilds the
tree from that list; it replays nothing.

**Why:** a pdf has no edit session to replay ops into, and no identity for a
page but its index in the source. A list of source indices is that identity.
Annotations keep naming source pages, so the order the ops and marks came in
does not matter. Version 2 makes an older build refuse the payload rather
than drop the arrangement and save the marks alone.

### 2. One flat root, in the same incremental update

`arrange_pages` rewrites the root `/Pages` node to hold the kept pages, and
nothing else. A page from under another node gets `/Parent` the root and its
inherited `/MediaBox`, `/CropBox`, `/Resources` and `/Rotate` as its own. A
page straight under the root is rewritten only if it turns. A blank page is
a new `/Page` with no content, the crop box and rotation of the page before
it, or of the first kept page. The marks go on afterwards, onto the pages as
arranged (`IncrementalWriter::written`).

The source keeps the nodes left out; nothing reaches them. Outlines, links,
named destinations and page labels that name a removed or moved page stay as
they are, as a viewer's own page deletion leaves them.

### 3. The view shows the arrangement

The page ops record entries in the same list as the marks, so undo, redo,
`clear` and the change count cover both. After each change the page lays out
the arrangement: a removed page leaves the document, so the viewport counts
it out. A blank page is a `.odr-page` with no `data-odr-space`, so no tool
marks it. A turned page turns its `.pc` frame and swaps its sides.

A point on a turned page is turned back before it is stored. Marks stay in
the page's own box, so the overlays sit in the frame and turn with it. A
stamp is placed upright as the page is shown.

**Why:** a mark made before a turn must still land where it was made, and
the payload converts through the page's own `data-odr-space`.

## API

| `odr.annotation.` | |
|---|---|
| `getPages()` | `[{page, rotate}]` or `{blank: true, rotate}`, in order |
| `removePage(index)` | not the last page of the document's own |
| `movePage(index, to)` | `to` is the index it ends at |
| `rotatePage(index, degrees)` | a multiple of 90; 90 when unstated |
| `insertPage(index)` | a blank page, the shape of the one before it |

Each answers whether it changed anything, and throws a `RangeError` for an
index or a turn out of range. The viewport re-reads the pages on
`odr-pages-change`.
