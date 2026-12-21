# Document types design

`Document` holds what every document type shares. What only some types
answer lives on one handle per type: `TextDocument`, `Spreadsheet`
(sheets, formulas), `Presentation` (slides, layouts, text boxes, images) and
`Drawing` (text boxes, images). `Document::as_*` returns one and throws
`WrongDocumentType` when `document_type()` differs. There is no `is_*`;
`document_type()` answers that.

Before, these methods sat on `Document`, and a caller learned that one did
not fit its document only when it threw `UnsupportedOperation`.

## Decisions

- **Subclasses, not sibling handles.** A `Spreadsheet` is passed wherever a
  `Document` is taken, with no unwrapping to save it or walk its elements.
- **Single inheritance, one level deep.** `Presentation : Drawing` would
  claim that a presentation has drawing pages, and a shared mixin base makes a
  diamond over the one `m_impl`. A flat hierarchy maps one to one onto JNI,
  Swift and embind, which mirror a single chain easily and multiple
  inheritance badly. A method two types share is declared on both, over one
  implementation.
- **A handle adds no state.** Copying one into a `Document` slices nothing,
  and every handle shares the one document.
- **Text and paragraph methods stay on `Document`.** A cell, a slide and a
  frame hold paragraphs too. `TextDocument` exists so that every
  `DocumentType` has a handle; it gets methods when a text-only one appears
  (page setup, sections).

## The internal side

`internal::abstract::Document` gives a nullable view per type
(`SpreadsheetView`, `PresentationView`, `DrawingView`), as
`ElementView` gives one per element kind, and an editor beside each
where the engine edits.

- An adapter is null for another type, and for an engine that models none of
  it (`.xls`, `.csv`, `.numbers`, `.ppt`, `.key`). The public handle
  reads null as nothing to answer, and a write as `UnsupportedOperation`.
- `common::Document::set_adapters_` keeps only the adapter that matches the
  document type, so no engine repeats that check.
- An internal hook sits where its public method sits: a method of a handle
  goes to that type's adapter, a method of `Document` to the element
  adapters. An insert names only an index, so it is the document adapter's.
  A removal names an element, so it stays `element_remove` for every kind,
  and the engine branches on the kind (a sheet's references become `#REF!`,
  a pptx slide takes its notes along).
- What a recalculation reads off the edits (`SheetEdits`) is owned by the
  spreadsheet adapter, so `common::Document` keeps no spreadsheet state.
- No `TextDocumentAdapter` until a text-only method needs one.

## Compatibility

The formula methods (`dependents`, `unresolved_formulas`, `recalculate`)
shipped on `Document` before the handles. They stay there `[[deprecated]]`
and forward without the type check. Every binding keeps `recalculate` on its
`Document`, and npm keeps its sheet-index methods (`insertRows`,
`setCellStyle`, ...) there.

## Open work

- Next major: delete the deprecated formula methods from `Document`, and
  move `recalculate` and npm's sheet-index methods onto every binding's
  `Spreadsheet`.
- Typed traversal on the handles, such as `Spreadsheet::sheets()`, in place
  of a walk of `root_element()`.
