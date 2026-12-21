# iWork plan

Open work for `iwork/`. Every item stays behind the fail-soft rule and the
`Budget`, and a byte layout counts as fact only once a fixture in the repo
pins it.

## Styles

- `Index/DocumentStylesheet.iwa`: sparse property sets with a parent
  reference, resolved by an inheritance walk ending at the theme default.
  Cache resolved styles by identifier; equal property sets share one style, as
  in `.doc`.
- Map to `TextStyle` and `ParagraphStyle`; merge adjacent equal runs.
- Page geometry feeds `text_root_page_layout`, empty today.

## Drawables, images, frames

- A drawable carries geometry and a content reference; it becomes a `Frame`
  with its `ShapeType`, plus `Image` where it maps. Media under `Data/` are
  plain zip entries and need no decoder.
- Keynote: images and shapes (text-box geometry is read already).
- Pages: anchored objects other than tables (`parse_attachment` skips them).
  Page-layout mode is drawables on pages with no body flow: a different root
  assembly, same `FileType`.
- Numbers: non-table sheet drawables (`sheet_first_shape`).
- Keynote masters (`Index/TemplateSlide-*.iwa`) give `slide_master_page`,
  null today.

## Deferred, by decision

- iWork '05 to '09: gzipped XML, a different format needing its own engine,
  for files no app has written since 2013. If ever, it lives at
  `iwork/legacy/` behind the same `FileType`s, which is why those are named
  for the app and not the era.
- Password-protected packages in directory form or from apps older than
  15.3.1 (untested).
- The directory (package) form: nothing in the public API opens a directory.
- Templates and iBooks Author (`.template`, `.kth`, `.nmbtemplate`, `.iba`):
  same container, add the extensions.
- Charts, comments, footnotes, change tracking, formulas, number formats,
  merged cells, `ViewState.iwa`, Keynote builds and presenter notes.
- Writing and editing.
- A preview-image fallback: odf and ooxml embed thumbnails too, so it is a
  library-wide mechanism, not an iWork feature.
