# Text reading view: one page at a time, and text size

Status: built.

Related: [`single-page-layout.md`](single-page-layout.md) shows one sheet, slide
or pdf page at a time; [`pagination.md`](pagination.md) lays a text document
out as pages.

## Problem

A paginated text document (odt, docx, doc, rtf, …) is always a column of
pages, so it is the one paged view that `HtmlPageLayout::single` leaves alone.
And the only zoom there is, `odr.setZoom`, scales the page with its text: on a
phone, larger text means a wider page to scroll across.

## 1. One page at a time

`page_layout = single` applies to a text document too. Without pagination it
has no pages and nothing changes; with page boxes (`text_document_margin`) or
pagination, one page shows at a time, as for slides.

- **The pages stay measurable.** Pagination fills its newest page while it
  measures it, so a page it lays out cannot be `display:none`. Under `single`
  the pages that are not current are taken out of the flow and hidden, and
  the unformatted flow below them is not shown.
- **Pagination works ahead of the current page**, not ahead of the viewport:
  it keeps two pages after the current one formatted, so the next page is
  there to turn to. `odr.setPage` past the pages formatted so far, `End` and
  `#page=N` at load ask for more; the page turns once it is there, and not at
  all if the document ends first.
- **The current page follows the caret.** Typing that pushes the caret onto
  the next page, a search hit there, or an undo makes that page current. A
  relayout that replaces the current page keeps its index.
- **Keys** are those of `single`: the arrows, PageUp, PageDown, Home and End
  turn pages while the focus is not in an edit.

## 2. Text size

`odr.setTextScale(f)` makes the text of a text document `f` times its size,
and the lines wrap anew; pages keep their size, so a paginated document gets
more pages. It is independent of `odr.setZoom`, and only text documents have
it.

- **How.** `--odr-text-scale` on the view's root scales the text's default
  size, and the page writes each absolute `font-size` and `line-height` of the
  text as `calc(<size> * var(--odr-text-scale, 1))`: core writes them inline,
  in pt. The page rewrites them once, at the first scale other than 1, and
  from then on whatever an edit, an undo or another participant puts in.
  Margins, indents, page sizes and images keep their size.
- **The editor reports sizes unscaled:** the size a toolbar shows and an op
  carries divides the scale out.
- **The reader keeps their place:** the text at the top of the viewport stays
  there, in the flow and in pages; one page at a time turns to the page it is
  on now. `odr.pagination.restyle(change)` lays the pages out anew around a
  change of style, laying out up to that text at once however far it moved.
- `odr.getTextScale()`, and `odr.onTextScaleChange(scale)` after a change,
  forwarded by the host bridge as `textScaleChange`.
- `HtmlConfig::text_scale` opens the view at a scale, so a host that keeps the
  reader's choice does not render twice: core states it as `--odr-text-scale`
  on the view's root, and the page rewrites the sizes before the first layout.

## Stack

1. Single-page layout for text documents.
2. `odr.setTextScale`.
3. `HtmlConfig::text_scale` and the bindings.
