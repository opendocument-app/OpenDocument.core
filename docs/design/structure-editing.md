# Structure editing design

Sheets and slides inserted, removed and moved, slides made from a layout,
and text boxes on slides and drawing pages. The op envelope is in
[editing](editing.md); new files are in
[document creation](document-creation.md).

## Sheets

- Names follow Excel: unique ignoring ASCII case, none of `[]*?:/\`, no
  leading or trailing apostrophe, at most 31 characters. An empty name takes
  the first free `SheetN`.
- A workbook keeps one sheet, as Excel and LibreOffice do.
- Formulas name sheets, so an insert or a move rewrites none; a 3D range
  spans whatever lies between its ends. A removal turns references to the
  sheet into `#REF!` by deleting all its rows and columns, so it follows the
  row-delete rewrite; an endpoint of a 3D range moves toward the other one.
  Every sheet edit drops the dependency graph.
- xlsx sheet-index state (`localSheetId`, `activeTab`, `firstSheet`)
  follows the positions. A sheet holding a table or a pivot table, or one a
  pivot cache reads, refuses removal: what names them is not rewritten.
- Ops name a sheet by its position at that time.

## Slides and layouts

- A layout is the empty slide `insert_slide` copies, built when the document
  opens and held outside the root. The page carries one `<template>` per
  layout rendered from that same copy, so it needs no second model and draws
  exactly what replay makes. A text placeholder holds one empty paragraph
  for the caret; graphic, date, footer and number placeholders are left out.
- pptx layouts are every master's, in order; a placeholder is a `p:sp` with
  its `p:ph` and an empty `p:spPr`, so position and style inherit. odp
  layouts are the file's `presentation-page-layout`s plus the built-ins not
  taken; a new slide takes the master of the slide before it.
- The usual layout, a title over a content, is found by its kind, as a name is
  in the language of the file: `type="obj"` in a pptx, the placeholders in an
  odp. Its template has `data-odr-usual`.
- `insertSlide` and `insertTextBox` name the frames and paragraphs they
  create (editing decision 16), so later ops can type into them; a count that
  differs from the layout's placeholders throws, because the page drew a
  different slide.
- A slide carries its id as `data-odr-page`, not `data-odr-id`, so a range
  cannot select a slide and remove it.
- A text box draws no fill and no outline. odf gives it its own graphic
  style, because LibreOffice's default one paints the frame.
- pptx removal drops the slide's part, relationship, content type, notes,
  custom-show and section entries, slide-jump links and outline view
  entries. A moved pptx slide joins the section of the slide it now follows,
  because PowerPoint repairs sections that are out of order.

## The page

Gestures: `slideLayouts`, `usualSlideLayout`, `insertSlide`, `insertTextBox`, `removeSlide`,
`moveSlide` and `currentSlide` on a presentation or drawing view;
`sheetNames`, `insertSheet`, `removeSheet` and `moveSheet` on a workbook
view. A call without a target takes the selected or current slide or sheet,
and one call is one undo step. `removeSlide` and `moveSlide` also take a
list of slides, sent as one op each. Scope `paragraph` refuses them all. A view of
one slide or one sheet carries no templates and refuses them.

## Undo and identity

A removed sheet or slide comes back with `restoreElement` in every format.
What names it stays as written in the document; the save writes the package
without it on copies of the parts, so a restore finds them as they were.
`moveSlide` states the index it leaves (`from`) as its inverse. While
connected, a sheet removal has no undo, as a deleted row has none.

## Open work

- Rename, duplicate and hide a sheet. The removal rewrite already finds the
  references a rename must rewrite.
- In the page, a formula that reads a removed sheet keeps its result, and an
  inserted sheet shows a new workbook's default cell style, until the next
  render.
- xlsx: parts only a removed sheet refers to, such as its drawing, stay
  unreferenced.
- odp with several masters: a slide inserted after one on another master
  shows the first master until the next render.
- A deck with hundreds of layouts carries hundreds of templates of about
  2 KB; they could load on demand.
- Edited xlsx and pptx are not yet opened in Excel and PowerPoint or run
  through `OpenXmlValidator`; LibreOffice and Keynote are the readers checked.
