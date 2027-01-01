# Text pagination and the reading view

Status: built. `pagination.js` lays a text document out as pages in the
browser, projecting the source through `document-view.js`; slides, sheets and
pdf pages have physical boundaries already. The editor and the viewport stay
separate scripts.

Related: [`single-page-layout.md`](single-page-layout.md) (pages one at a
time, `#page=N`), [`reading-position.md`](reading-position.md) (going to a
page or a place not laid out yet),
[`document-editing.md`](document-editing.md#editing-through-projected-fragments) (editing through the pages).

## Core states the layout; the browser breaks the pages

Core exposes its existing page/master model and decides no automatic page
boundary: the browser's font metrics do. Core adds no format-parser support
for this.

- The source flow stays in `.odr-pagination-original`, which is also what
  shows without the script, while disabled, in search and in print.
- `template[data-odr-page-template]` describes the root layout and each
  reachable master page (key `root`, a master id, or `<id>-first`);
  `data-odr-next-layout` follows the master graph. A master missing a width
  or height inherits it from the root; without any, the page is A4. The model
  is unchanged.
- Headers and footers are `template[data-odr-marginal-template]`, rendered
  once and without editing addresses, so they stay outside the editable
  projection. They take space inside the margins.
- Authored transitions are `data-odr-master-page` on a paragraph; explicit
  breaks are `data-odr-page-break` or `break-before`/`break-after`.
  Disabling explicit breaks does not suppress a master change.
- The templates and the script are written even when pagination starts
  disabled, so a host can enable it without rendering again.

`HtmlConfig`: `text_document_pagination` (off by default),
`text_document_page_breaks`, `text_document_page_borders`,
`text_document_page_animation`. The page API is `odr.pagination`
(`setOptions`, `getState`, `getPages`, `refresh`, `restyle`) and
`odr.onPaginationChange`, forwarded as `paginationChange`. The viewport's
page API sees pages as they appear.

## Decisions

- **Progressive, near the viewport.** Each frame works for a short budget
  and stops two viewport heights below the view; scrolling moves the
  frontier. The rest stays an estimated flow, so the scrollbar and the page
  count are provisional until `complete`. The flow is grouped into chunks
  with `content-visibility: auto` so measuring a page does not lay out the
  rest; chunks, not blocks, carry it because Chrome visits every such
  element on each style update. Measured pages stay in the DOM: this is not
  a sliding window.
- **Split at rendered lines.** A paragraph is measured with a growing prefix
  and split at a line boundary with DOM ranges, so a long paragraph need not
  be laid out whole for its first page.
- **The source is never split.** Pages hold clones with a private
  source-offset mapping and no editing ids; toggling pagination restores the
  original nodes rather than merging clones. Selection maps between source
  and fragments, copy rebuilds logical paragraphs, and layout never produces
  editing operations.
- **Stable while it grows.** Between edits a batch only appends at the
  frontier, so the text above does not move. A relayout keeps the text at
  the top of the viewport, not the scroll offset, since removing page boxes
  can clamp it. An unformatted remainder is never an anchor.
- **Restarts.** Font loads, image loads and width changes are coalesced into
  one restart from the source; a height-only resize (a soft keyboard) keeps
  the pages.
- **Edits** invalidate from the affected page onward, with one page of
  lookbehind; replacement pages do not animate. Composition pins its run
  and defers layout until it ends.
- **Search and print** suspend pagination and use the source; print uses
  native fragmentation, then screen pagination resumes. A print of one page
  (`odr.preparePrint({page})`) keeps the pages, fills that one first and shows
  its box at the text scale it was laid out at. The box leaves out its foot
  margin, which took a second, empty sheet on Letter for an A4 page.
- **An indivisible block taller than the body grows its page** rather than
  clipping; `oversizedPages` and each page's `oversized` flag say so.
- **Opening.** Until the first pass fills the viewport the root is hidden,
  so neither the source nor an unfitted page is painted. A pass that throws
  shows it at once; a CSS animation shows it after five seconds without a
  script. `aria-busy="true"` marks queued layout; screenshot tests wait for
  it to clear. `getState()` tells a host both, as `shown` and `busy`.
- **Fitting.** Automatic fitting in an iframe recalculates as pages appear.
  At the top level, `fit_width_by_view` is needed for the script to manage
  fitting.

## One page at a time

`HtmlPageLayout::single` applies to a paginated text too (or to page boxes
from `text_document_margin`); without pages it changes nothing.

- The pages that are not current are taken out of the flow and hidden, not
  `display:none`, because pagination measures the page it fills.
- Pagination works two pages ahead of the current page, not of the
  viewport. `setPage`, `End` or `#page=N` past the formatted pages ask
  for more; the page turns once it exists.
- The current page follows the caret: typing, a search hit or an undo that
  lands on another page makes it current. A relayout keeps the current index.

## Text size

`odr.setTextScale(f)` (0.5 to 4) scales the text of a text document and
rewraps it; pages keep their size, so a paginated document gets more pages.
It is independent of `odr.setZoom`, which scales the page with its text and
makes a phone scroll sideways.

- `--odr-text-scale` on the root scales the default size, and every absolute
  `font-size` and `line-height` becomes `calc(<size> * var(--odr-text-scale, 1))`.
  The page rewrites them at the first scale other than 1, and then whatever
  an edit, an undo or a peer adds. Margins, indents, page sizes and images
  keep their size.
- The editor reports sizes unscaled: toolbars and ops divide the scale out.
- The reader keeps their place through `odr.pagination.restyle`.
- `HtmlConfig::text_scale` opens the view at a scale, so a host that keeps
  the reader's choice does not render twice.
- `odr.getTextScale`, `odr.onTextScaleChange` (forwarded as
  `textScaleChange`).

## Open work

- Split tables at row boundaries, with repeated heading rows.
- Split paragraphs holding inline drawings, protected fields or bookmark
  targets; these, tables and other compound blocks stay whole now.
- Widows/orphans, keep-with-next, keep-together, multi-column layout and
  left/right break parity. A forced break starts the next page.
- Deliberate blank pages from consecutive breaks; the renderer coalesces
  them now.
- Page-number fields, anchored drawings, format-specific section rules and a
  print that matches the screen pages.
- Reuse unchanged downstream pages once a reflow converges; narrow font and
  image invalidation instead of restarting.
- Top-level automatic fitting after runtime activation on mobile browsers.
- Composition on Safari/WebKit and physical mobile keyboards.
