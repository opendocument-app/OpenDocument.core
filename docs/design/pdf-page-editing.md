# PDF page editing design

A pdf view removes, moves, turns and adds pages, as a presentation does its
slides. The page side is in `frontend/src/pdf-annotation/` beside the marks,
and the save is the one `PdfFile::annotate` writes.

## Decisions

### 1. The payload states the result, not the ops

`getAnnotations()` answers version 2 with `pages` once a page op has run:
the pages to keep, in order, each a source index or blank, with a rotation
added to the page's own. Core rebuilds the page tree from that list; it
replays nothing.

**Why:** a pdf has no edit session to replay ops into, and no identity for a
page but its index in the source. Annotations keep naming source pages, so
the order of ops and marks does not matter. Version 2 makes an older build
refuse the payload rather than drop the arrangement and save the marks alone.

### 2. One flat root, in the same incremental update

`arrange_pages` rewrites the root `/Pages` to hold the kept pages. A page
moved from under another node takes its inherited attributes as its own. A
blank page copies the box and rotation of the page before it. The marks go on
afterwards, onto the arranged pages.

Outlines, links, named destinations and page labels that name a removed or
moved page stay as they are, as a viewer's own page deletion leaves them.

### 3. The view shows the arrangement

Page ops share the marks' history, so undo, redo, `clear` and the change
count cover both. A blank page has no `data-odr-space`, so no tool marks it.
A point on a turned page is turned back before it is stored, so a mark made
before a turn still lands where it was made.

## API

`odr.annotation.getPages`, `removePage`, `movePage`, `rotatePage` and
`insertPage`. `removePage`, `movePage` and `rotatePage` also take a list of
pages, as one undo step; moved pages land together, in their order. Each op
answers whether it changed anything and throws a `RangeError` out of range;
the last page of the document's own cannot go.
The viewport re-reads the pages on `odr-pages-change`.
