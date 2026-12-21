# Reading position

Status: built.

Related: [`pagination.md`](pagination.md) and
[`single-page-layout.md`](single-page-layout.md), the layouts a reader
changes between.

## Problem

A host renders a file again to change its layout, colours or edit mode, or
reopens it another day, and wants the reader back where they were. A scroll
offset means nothing in another layout, a text page is a different page
there, and neither reaches a page pagination has not laid out yet.

## The position

`odr.getPosition()` returns a plain object to keep as JSON:

- **`{text, y}` in a text** (text document, text file, xml): `text` counts
  the UTF-16 units before the line at the top of the viewport, a line break
  and a picture as one each. It counts the document's own flow, without
  headers, footers or what the layout adds, so every layout of the file
  agrees. An unloaded text-file chunk states its count in
  `data-odr-chunk-length`.
- **`{page, x, y}` elsewhere**: the page, slide or sheet and the point of it
  at the top left of the viewport. A file without pages is page 0.

`x` and `y` are fractions of the line or page, so zoom does not enter. A
sheet's box is its rows, not the empty grid. The centring space above a page
shown alone does not count.

An edit before the position moves what it names; read it after the edit.

## Going there

`odr.setPosition(position, {timeout})` returns a promise of whether it got
there, and reports `odr.onPositionReached({reached})` (`positionReached`).

- It waits for pagination to lay out up to the place.
- It holds the place until fonts have loaded and the page has stood still
  for 30 frames, finding it again after a relayout or a chunk load. Pictures
  are not waited for. Meanwhile `getPosition` answers the target.
- The reader wins: a wheel, touch, key, mouse press, search hit or
  `odr.setPage` ends it, as does the timeout (30 s by default).
- Past the end is the end; a hidden or folded place is the next that shows.
- `false` at once for an invalid position, or a `text` position in a view
  of pages.

Relayouts (text size, width, a late font, print, search) hold the reader's
place the same way, without a report. `odr.setPage` and `#page=N` go the
same way to a page not laid out yet.

## Not covered

- Zoom, text scale and selection, which a host states itself.
- The horizontal place in a text.
