# Reading position: read it, and go back to it

Status: built.

Related: [`text-reading-view.md`](text-reading-view.md) and
[`single-page-layout.md`](single-page-layout.md), the layouts a reader changes
between; [`pagination.md`](pagination.md), which lays pages out as the reader
gets to them.

## Problem

A host renders a file again to change its layout, its colours or its edit
mode, or opens it again another day, and wants the reader back where they
were. It had `#page=N` and the scroll offset. The offset means nothing in
another layout, a page of a text document is another one there, and neither
works for a page the pagination has yet to lay out. The apps searched core's
markup for a paragraph and polled the height of the page until it held.

## The position

`odr.getPosition()` answers a plain object, to keep as JSON:

- **`{text, y}` in a text**: a text document, a text file or xml. `text` is
  how much of the text comes before the line at the top of the viewport,
  counted in UTF-16 code units, with a line break and a picture as one each. It
  is counted in the document's own flow, without headers, footers and what the
  layout adds, so every layout of the file has the same count. A chunk of a
  text file that has not loaded states its count in `data-odr-chunk-length`.
- **`{page, x, y}` everywhere else**: the page, slide or sheet, and the point
  of it at the top left of the viewport. A file without pages is page 0.

`x` and `y` are fractions of the box, the line or the page, so no zoom enters.
That of a sheet is its rows, without the empty grid that grows with the view.
`y` is negative where the box starts below the top of the viewport. The space
above a page that shows alone does not count where the whole page fits the
screen.

An edit before the position moves what it names. A host that renders an edited
file reads the position after the edit.

## Going there

`odr.setPosition(position, {timeout})` answers a promise of whether it got
there, and reports `odr.onPositionReached({reached})`, `positionReached` over
the message bridge.

- **It waits for the layout.** Pagination lays out up to the place, a longer
  while per frame than it takes otherwise.
- **It holds the place** until the fonts have loaded and the page has stood
  still for 30 frames, half a second at 60 Hz, and finds it anew after a
  relayout or a chunk that loads. Pictures are not waited for. Meanwhile
  `getPosition` answers the place it is going to.
- **The reader wins.** A wheel, a touch, a key, a press of the mouse, a search
  hit or `odr.setPage` ends it. So does the timeout, 30 seconds if none is given.
- **Past the end is the end**, for a file that got shorter. A place in text
  that is hidden or folded is the next that shows.
- `false` at once for what is no position, or a `text` in a view of pages.

A relayout holds the reader's place the same way, without a report: the text
size, another width, a font that arrives, a print and a search all lay the
pages out anew, over as many frames as it takes to reach the place. A page asked
for and not laid out yet goes first, and a finger that was down already takes
over once the place is reached.

`odr.setPage(N)` and `#page=N` under the continuous layout go the same way to
a page the pagination has yet to reach. They did nothing before.

## Not covered

- The zoom, the text scale and the selection, which a host states itself.
- The horizontal place in a text.
