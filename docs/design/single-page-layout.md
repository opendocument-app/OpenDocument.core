# Single-page layout

Status: built.

Related: [`pagination.md`](pagination.md) lays a text document out as
pages and covers `single` for it; [`reading-position.md`](reading-position.md)
goes to a page not laid out yet.

## Problem

A workbook, a presentation, a drawing or a pdf is written as one column of
pages, but is often read one sheet, slide or page at a time. One view per
page (`page0.html`, ...) loses the edit log, undo, search, selection and
zoom on every switch; scrolling the column makes every host find the pages
in the markup itself. And no link could open the third slide.

## Decisions

### 1. A layout in `HtmlConfig`

`HtmlConfig::page_layout` is `HtmlPageLayout::continuous` (default) or
`single`.

- An enum, not a `bool`: a two-page spread would be the next value. New
  values go at the end, because the bindings map the enum by ordinal.
- It applies to sheets, slides, drawing pages, pdf pages and the pages of a
  paginated text. A view with one page or none is unchanged.

### 2. The markup stays the same

Every page is written as in `continuous`, and each kind of page also gets
the class `odr-page` in both layouts: the one hook the CSS and the script
need. Under `single`, `<body>` carries `data-odr-page-layout="single"`
and one screen-only rule hides every `.odr-page` but `.odr-page-current`
once `viewport.js` has set `data-odr-page-current`.

- Without the script every page shows, and the view reads as
  `continuous`. The first page is on top anyway, so no `<noscript>` rule
  and no current page in the markup are needed.
- Print shows every page.
- A page shown alone (the current page, or the only page of a document)
  stands in the middle of the screen where it is smaller:
  `data-odr-page-alone` and `--odr-view-height`. A sheet stays at the top.
- Lazy loading keeps working: the current page and its neighbours are
  near, and at level 3 a page's chunk loads when it becomes current.

### 3. The script API

`odr.getPageCount()`, `odr.getPage()`, `odr.setPage(index)` and
`odr.onPageChange({page, count})` (forwarded as `pageChange`), in both
layouts, so a host builds its own controls.

- The index is 0-based and is the position among the `.odr-page` elements.
  It equals a pdf page's `data-odr-page` and a sheet's `data-odr-sheet`,
  but not a slide's `data-odr-page`, which is an element id.
- In `continuous`, the current page is the one at the top of the screen, or
  the next once less than half of the top one shows, as pdf viewers report it.
  Under a pinch zoom, that is the part of the window zoomed in on.
  An edit of "the current slide" then never takes one that is all but scrolled
  away. `getPosition()` still counts from the top page.
- In `single`, arrows, PageUp/PageDown and Home/End turn pages unless the
  focus is in an edit or a form field.

### 4. The URL states the page

The page reads `#page=N` at load and on `hashchange`, and keeps it current.

- 1-based, as the browsers' pdf viewers read `#page=`.
- Not the pdf view's `#pN` anchors: they only scroll, and a hidden page
  cannot be scrolled to.
- A fragment, not a query: it never reaches a server, works under `file:`,
  `blob:` and `HttpServer`, and the cached page is the same for every page.
- Written with `history.replaceState`, so turning pages does not fill the
  back stack; a host that wants history pushes on `onPageChange`.
- An invalid number opens the first page and leaves the fragment alone.
- No `HtmlConfig` field names a first page: a host that renders once for
  every reader cannot know it.

### 5. What follows the current page

- A search hit on another page turns to it (through `show` of `Chunks`).
- A selection cannot span a hidden page.
- An inserted slide becomes current; removing the current one makes the
  next (else the previous) current; a moved one stays current. The current
  page is held as an element, so undo and redo land the same way.
- `fit_width_by_view` measures the current page, so a page of another size
  refits.

## Open questions

- A two-page spread.
- Whether `single` animates the switch; a host can through `onPageChange`.
