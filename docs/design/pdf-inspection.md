# PDF inspection design

A caller can walk an opened document through `Document` and `Element`. A pdf
had nothing like it: `PdfFile` decrypts, reports permissions and appends
annotations, and everything it parses stayed in `internal/pdf`. This design
adds a public, read-only view of a pdf (`<odr/pdf.hpp>`): its pages,
annotations, fonts and images, the content of a page, and the raw objects
beneath them.

## The handles are not `Document`

`Document` and `Element` describe flowing content: paragraphs, spans, tables,
and edits that a save writes back. A pdf page is glyph runs, paths and images
at fixed positions. Mapping it onto `ElementType` would invent paragraphs the
file does not have, which is a second interpretation of the format. Grouping
runs into words, lines and blocks is the job of the reading-order work
([`READING_ORDER.md`](../../src/odr/internal/pdf/READING_ORDER.md)), not of
this view.

So the pdf gets its own family of handles, built the way `Document` is, with
single inheritance only, so every binding can mirror them.

## Simple types elevated, the rest shells

A type that is plain data moves into the public header, and the internal
code uses it from there, so there is one type and no copy:

- `PdfObjectReference`, at the spec's widths (`uint32` id, `uint16`
  generation, 7.3.10). `pdf::ObjectReference` is an alias of it; the object
  parser already refused anything wider.
- `PdfRect`, normalized (7.9.5). `pdf::Page` holds its media and crop box as
  one, read by `read_rect`.
- `PdfTextRenderingMode`. `pdf::TextRenderingMode` is an alias of it.

A type whose internal layout serves the renderer stays internal, and the
public one is converted at the edge: `PdfMatrix` from `Transform2D`, which
odf geometry and fonts share; `PdfPoint`, `PdfSubpath` and `PdfPathSegment`
from the graphics state's arrays; `PdfLineCap` and `PdfLineJoin` from its
integers. Colours are the public `Color`, after the conversion the renderer
does (`pdf::to_color`, CMYK as Adobe converts it).

Everything else is a shell: the parse it reads plus a pointer into it.

## Value semantics

Every handle holds a `shared_ptr` to `pdf::ParsedFile` (the `DocumentParser`,
its `Decryptor` and the `pdf::Document` element arena) and a pointer into
the arena. Unlike `Element`, which holds a bare adapter pointer, a pdf
handle keeps what it points into alive: a page outlives the `PdfFile` and
the `PdfDocument` it came from. Nothing in the view writes, so a shared
handle behaves as a copy would. `PdfPage`, `PdfAnnotation`, `PdfFont` and
`PdfImage` compare equal when they share the parse and the element.

Each `PdfFile::document()` parses again. The parser fills its caches as it
reads, so one `PdfDocument` and its handles are used from one thread at a
time; the HTML service keeps a parse of its own and never shares it.

## Objects

`pdf::Object` keeps its value in `std::variant`, with mutable accessors, and the
parser resolves references in place. So `PdfObject` holds an immutable copy
of the object it was read from, and a pointer into that copy; its entries
point into the same copy. An element's own dictionary (`object()` of a page,
annotation, font or image) is shared with the arena instead.

- `type()` is `null`, `boolean`, `integer`, `real`, `string`, `name`,
  `array`, `dictionary` or `reference`. A literal and a hex string are both
  `string`; a stream is its dictionary.
- `as_*` throws `ValueNotStated` unless the type matches; `as_real` takes an
  integer too. `get(key)` answers null for a missing key; `at(index)` throws
  `std::out_of_range` past the end.
- `resolve()` reads what a reference points to. A free or absent reference
  resolves to null, as inside the parser.
- Strings are the decrypted bytes.

## The page tree

```cpp
class PdfDocument {
  std::size_t page_count();  PdfPage page(std::size_t);  std::vector<PdfPage> pages();
  PdfObject trailer();  PdfObject catalog();  PdfObject object(PdfObjectReference);
};
class PdfPage {
  std::size_t index();  PdfObjectReference reference();
  PdfRect media_box();  PdfRect crop_box();  std::int32_t rotation();
  std::vector<PdfAnnotation> annotations();
  std::vector<PdfFont> fonts();  std::vector<PdfImage> images();
  std::vector<PdfContent> content();  PdfObject object();
};
class PdfAnnotation {
  has_reference / reference;  subtype;  has_rect / rect;
  has_contents / contents;  has_color / color;
  std::vector<PdfContent> content();  PdfObject object();
};
class PdfFont  { has_reference / reference;  subtype;  has_name / name;  is_embedded;  object; };
class PdfImage { reference;  width;  height;  data;  mime_type;  object; };
```

- **Every handle has `object()`.** The arena keeps each element's original
  dictionary "so an unmodelled key stays inspectable", and `object()` carries
  that rule into the public API. A getter of its own is added only when
  someone needs that key.
- **The getters read what the parser already resolved.** The boxes and the
  rotation are the inherited values `pdf::Page` holds; the annotation's
  entries are dictionary lookups, its contents a text string decoded to
  UTF-8 (7.9.2.2). None interprets anything the renderer does not.
- What a file need not state is a `has_*` and a getter that throws
  `ValueNotStated`: the reference of an annotation or font written
  directly, a font's `/BaseFont`, an annotation's `/Rect`, `/Contents` and
  `/C`. A colour of no components is transparent, so it has none.
- `fonts()` and `images()` are the page's own resources, by resource name,
  each once. A form's resources are not walked.

## Page content

`TextElement`, `PathElement`, `ImageElement`, `ShadingElement` and
`GroupElement` are resolved snapshots in user space, in paint order, but they
hold raw pointers into the arena, internal types, and fields that exist only
for the HTML renderer. The public `PdfText`, `PdfPath`, `PdfImageDraw`,
`PdfShadingFill` and `PdfGroup` are immutable classes built from them, in one
`std::variant`, `PdfContent`. A field is public only if a caller can use it
without knowing how the renderer draws:

- `PdfText`: the transform without the size, the font as a `PdfFont`, the
  size, the Unicode text, the width, the rendering mode, colours and alphas.
  Not the codes, advances, spacing or the renderer's flags.
- `PdfPath`: subpaths, fill, stroke, the fill rule, colours and alphas, line
  width, cap, join, miter limit and dash. A pattern fill only says that it is
  one (`has_fill_pattern`). Not the clip or a soft mask.
- `PdfImageDraw`: the transform, the alpha, the browser-ready bytes, and the
  `PdfImage` for an XObject (none for an inline image or a stencil).
- `PdfShadingFill`: the transform and the alpha.
- `PdfGroup`: its content and alpha.

`PdfPage::content()` executes the content stream on each call, as one render
does; annotations are apart, in `PdfAnnotation::content()`.

## Kept internal

- The content-stream operators. `content()` is the operators already
  executed.
- The encryption key and the `Decryptor`.
- Grouping runs into words, lines or blocks.

## Tests

`test/src/pdf_document_test.cpp` builds its pdfs inline. A corpus test opens
every pdf in `test/data/input`, lists every page's content, fonts, images and
annotations, and checks the page count against `/Count` where the file
meta has one.

## Bindings

pyodr, Java, Swift and npm bind the view with the same rules, so a test on
one reads like a test on the others.

| C++ | pyodr | Java | Swift | npm |
|-----|-------|------|-------|-----|
| `PdfFile::document()` | `document()` | `document()` | `document()` | `pdfDocument()` |
| handle | class over the C++ handle | `NativeResource` | class over the C++ handle | class addressing the session |
| struct (`PdfRect`, ...) | read-only attributes | final fields | C struct | plain object |
| content item | class, getters | final class, getters | read-only properties | plain object |
| `has_x()` and `x()` | `x()` or `None` | `x()` or `null` | `x` or `nil` | `x` or `null` |
| `PdfContent` | one of five classes | `PdfContent`, five classes | `PdfContent`, five classes | `{kind: 'text' \| 'path' \| 'image' \| 'shading' \| 'group', ...}` |
| a pdf string, image bytes | `bytes` | `byte[]` | `Data` | `Uint8Array` |
| enum | enum | enum | enum | ordinal, as every enum |

- A handle shares the parse in each binding as it does in C++, so a page
  needs no owner chain: closing a Java `PdfDocument` frees that wrapper only.
- What C++ throws, every binding throws: `ValueNotStated` from `as_*`,
  `std::out_of_range` from `page()` and `at()`.
- `PdfObjectReference.id` is `objectId` in Swift, where `id` is taken.
- npm cannot hand out a handle (`wasm/AGENTS.md`), so its `PdfDocument`,
  `PdfPage` and `PdfAnnotation` are JavaScript classes that address the
  session's one parse by page and annotation index. Its fonts and images are
  plain objects, and an object is a plain tree, `{type, value}`, whose
  references stay unresolved; `object(reference)` reads one.
- npm represents PDF integers as JavaScript numbers, so integers outside
  the safe integer range lose precision. The native bindings retain the
  core's signed 64-bit integer values.

## Open work

- The decoded bytes of a stream object.
- The document outline (`/Outlines`) and XMP metadata. The parser reads
  neither yet; both are on the pdf roadmap.
- `PdfPage::text()`, once the reading-order work lands.
