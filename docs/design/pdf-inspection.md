# PDF inspection design

`<odr/pdf.hpp>` is a public, read-only view of a pdf, whose pages `write_pdf`
puts into a new one ([page editing](pdf-page-editing.md)): `PdfFile::document()`
gives a `PdfDocument` with its pages, annotations, fonts and images, the
executed content of a page, and the raw objects beneath them. The header and
its API reference say what each getter returns.

## Decisions

- **The handles are not `Document`.** `Document` and `Element` describe
  flowing content and edits that a save writes back. A pdf page is glyph
  runs, paths and images at fixed positions. Mapping it onto `ElementType`
  would invent paragraphs the file does not have. Grouping runs into words,
  lines and blocks is the job of the reading-order work
  ([pdf `AGENTS.md`](../../src/odr/internal/pdf/AGENTS.md#selection-layer-reading-order)),
  not of this view. The pdf handles use single inheritance only, so every
  binding can mirror them.
- **Plain data is one type.** A type that is plain data lives in the public
  header and the parser uses it from there (`PdfObjectReference`, at the
  spec's widths, 7.3.10; `PdfRect`, normalized, 7.9.5;
  `PdfTextRenderingMode`). A type whose internal layout serves the renderer
  stays internal and is converted at the edge (`PdfMatrix`, paths, line cap
  and join, colours as the public `Color`). Everything else is a shell: the
  parse plus a pointer into it.
- **A handle keeps its parse alive.** Every handle holds a `shared_ptr` to
  the parse (parser, decryptor, element arena). Unlike `Element`, a page
  outlives the `PdfFile` and `PdfDocument` it came from. Nothing writes, so
  a shared handle behaves as a copy would. Handles compare equal when they
  share the parse and the element.
- **One thread per parse.** The parser fills its caches as it reads, so a
  `PdfDocument` and its handles are used from one thread at a time. Each
  `PdfFile::document()` parses again; the HTML service keeps a parse of its
  own.
- **Every handle has `object()`.** The arena keeps each element's original
  dictionary so an unmodelled key stays inspectable. A getter of its own is
  added only when someone needs that key. `PdfObject` holds an immutable
  copy of what it was read from, as the parser's objects are mutable and
  resolve references in place.
- **The getters read what the parser already resolved.** None interprets
  anything the renderer does not. What a file need not state is a `has_*`
  and a getter that throws `ValueNotStated`.
- **Content is the renderer's operators, already executed.** The public
  content items (`PdfText`, `PdfPath`, `PdfImageDraw`, `PdfShadingFill`,
  `PdfGroup`, one `PdfContent` variant) are immutable snapshots in user
  space, in paint order. A field is public only if a caller can use it
  without knowing how the renderer draws: no glyph codes, advances, clip or
  soft mask. `PdfPage::content()` executes the stream on each call;
  annotations are apart.
- **Kept internal:** the content-stream operators, the encryption key and
  the decryptor.

## Bindings

pyodr, Java, Swift and npm bind the view with the same rules, so a test on
one reads like a test on the others.

- A handle shares the parse in each binding as in C++, so a page needs no
  owner chain: closing a Java `PdfDocument` frees that wrapper only.
- `has_x()` and `x()` become one optional getter (`None`, `null`, `nil`).
  What C++ throws, every binding throws.
- `PdfObjectReference.id` is `objectId` in Swift, where `id` is taken.
- npm cannot hand out a handle (`wasm/AGENTS.md`), so its `PdfDocument`,
  `PdfPage` and `PdfAnnotation` address the session's one parse by page
  and annotation index. Fonts, images and content are plain objects; an
  object is a plain tree whose references stay unresolved. Its integers are
  JavaScript numbers and lose precision outside the safe range.

## Open work

- The decoded bytes of a stream object.
- The document outline (`/Outlines`) and XMP metadata. The parser reads
  neither yet.
- `PdfPage::text()`, once the reading-order work lands.
