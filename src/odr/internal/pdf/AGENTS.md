# In-house PDF support (`pdf/`)

Rules, non-obvious invariants, open work, and where things live.

**Scope.** Parse the file structure (xref tables and streams, object streams,
hybrid files, forward-scan recovery), decrypt (RC4, AES-128, AES-256), build
the page tree, execute content streams, and emit HTML: text spans placed by the
full text transform, vector graphics, images, shadings, patterns and
transparency as inline SVG per page, embedded fonts via `@font-face`,
non-embedded fonts substituted to CSS stacks. Incremental updates (7.5.6) add
markup and ink annotations and arrange pages. Pages can be written as a new
file. There is no native renderer and no raster output.

## Design decisions

- **The browser renders. Display and text are decoupled.** Glyphs render
  through the embedded font, re-encoded to the Private Use Area
  (`U+E000 + glyph index`); vector content renders as SVG. The extracted
  Unicode drives selection and search separately. A run with no recoverable
  Unicode is non-extractable (`user-select:none`, `aria-hidden`). So a
  text-extraction gap degrades selection, never display.
- **SVG, not rasterization.** A raster fallback would bring back the renderer
  dependency the engine exists to avoid. Fidelity is bounded by operator
  coverage, and the reference-output snapshot test is the graphics oracle:
  each change regenerates it and the diff is reviewed.
- **Font handling is in-house.** `abstract::Font` exposes facts; glyph
  outlines pass through byte for byte. Every embedded flavour feeds one path:
  SFNT, bare CFF, and Type1 converted to CFF.
- **Code to Unicode is a fallback chain:** `/ToUnicode`; simple-font
  `/Encoding` (base, `/Differences`, AGL); predefined composite CMaps
  (`Uni*` directly, legacy CJK via code → CID → Unicode); `/CIDSystemInfo`;
  the embedded font's reverse map. A code no link maps yields no Unicode, never
  byte garbage.
  - A simple font's codes are one byte (9.10.3) whatever the `/ToUnicode`
    codespace says, because producers write `<0000> <FFFF>` there. A one-byte
    code is also looked up zero-padded. Identity-H/V codes are two bytes;
    other composite codes split by the codespace.
- **`std::variant` object model, not `std::any`.** `std::any` compares
  `type_info`, which fails on Apple arm64 for a public type a consumer built
  with hidden visibility also names. `Array` and `Dictionary` are
  `util::Boxed`. Copies are easy to make by accident; a moved-from array or
  dictionary must not be read.
- **References are recognized by lookahead, without rewind.** `n g R` reads
  as integers until `R`; the enclosing array, dictionary or object body folds
  them into a reference.
- **The element tree is an arena.** `Document` owns every element; elements
  hold non-owning pointers plus their original dictionary, so an unmodelled
  key stays inspectable.
- **Stream-based, lazy objects.** An object parses when referenced and is
  cached. Positions are `std::uint32_t`: files of 4 GiB or more are out of
  scope. Parsers live for one render. File indices are range-checked before
  narrowing, and decoded sizes bound counts before allocation. An image
  XObject decodes when it is first painted, through the parser, which has to
  outlive the `Document`; text extraction decodes none.
- **Recover producer errors, keep diagnostics.** Missing `endobj`, wrong
  stream lengths, untyped page-tree nodes, undecodable images or content
  streams, unknown operators and dangling references are accepted with a
  warning through `Logger`. Unrecoverable structure throws. A broken
  cross-reference layer triggers a forward scan that rebuilds a synthetic xref
  (the last definition of an id wins; direct definitions beat compressed
  copies); a missing `/Root` takes the first catalog in id order. The
  incremental writer refuses recovered and encrypted files; `export_pages`
  reads both. So a scan for annotations that do not read is dropped again
  unless it finds some and every page keeps what it had.
- **The derived key is never retained.** The empty password is tried first
  (user, then owner), so an owner-locked file opens transparently. After
  authentication the key lives only in the `Decryptor`, which `PdfFile`
  carries from the encryption probe to the render parse. `/P` permissions
  are enforced only under `HtmlConfig::pdf_enforce_permissions`, as pdf.js
  does.

### Baseline placement

PDF's text origin is the baseline; a CSS box anchors its top. So each run is
raised by one font ascent, and `line-height:1` removes the half-leading so box
top to baseline is exactly the ascent. That only holds if the browser's ascent
is ours:

- Embedded fonts: the re-encode synthesizes `OS/2` and `hhea`.
- Non-embedded substitutes: each goes through a generated `@font-face` with
  `src: local(...)` and `ascent-override` / `descent-override` /
  `line-gap-override:0`.
- The ascent is the FontDescriptor `/Ascent`, else the embedded bbox, else
  0.8 em, clamped to [0.5, 1.0]. Open: `/Ascent` wins over the embedded
  `OS/2` when they disagree, and the value is per font, not per CID.

## Non-obvious facts

- `is_decodable()` is false while a PDF is encrypted. Page parsing is lazy,
  on the HTML request. `file_meta()` (page count, `/Info`) is read once at
  construction, all or nothing. XMP is not parsed.
- Inherited page attributes (Table 30) are resolved by an accumulator threaded
  down the `Pages` recursion, not a `Parent` walk.
- Form XObjects are memoized by reference; a cyclic invocation (forbidden by
  8.10.1, present in real files) is cut at render time.
- `DCTDecode` and `JPXDecode` come back from the filter chain still encoded.
  Only a grey or RGB JPEG with the default `/Decode` passes through: a
  browser reads every CMYK JPEG as inverted Adobe CMYK. Everything else is
  decoded and re-encoded. CCITT and JBIG2 are in-house; JBIG2 MMR, Huffman,
  refinement and halftone fail the image, not the page.
- Decoder and function limits (JBIG2 pixel and symbol caps, the type 4
  calculator's token, stack and call bounds, colour-space nesting) exist
  because the inputs are hostile. The calculator's stack bound is larger than
  the 100 entries 7.10.5 requires, for ordinary tint transforms.
- Space inference inserts one space for a gap over 0.2 em along the line or
  0.5 em across it. It changes the text only, never placement.
- `/ActualText` replaces the per-glyph Unicode of the shows it encloses.
- Type3 glyphs paint as paths and images and stay selectable as invisible
  text. Recursion is cut at depth 8.
- Link annotations resolve in the HTML layer; every `href` goes through
  `html::uri_kind`.
- Annotation appearances (`/AP /N`) paint after the page content (12.5.5) as
  ordinary content. The appearance is never regenerated from `/V` and `/DA`.
- Text clips (`Tr` 4 to 7) are drawn as SVG `<text>` in the glyph layer's
  font, one `x` per glyph so white-space handling moves nothing.
- Colour: non-device spaces resolve to sRGB at emission by sampling the tint
  function. ICC profiles are not evaluated (the alternate is used). CMYK uses
  a polynomial approximation; overprint is ignored.

## Where to look

- `pdf_object*`, `pdf_file_*`: tokenizer, objects, file structure,
  recovery. `pdf_document_parser`: xref chain, page tree, resources, fonts,
  annotation appearances. `pdf_encryption`: the standard security handler.
- `pdf_filter`, `pdf_ccitt`, `pdf_jbig2`, `pdf_jpeg`, `pdf_jpx`,
  `pdf_image`: decoders and image output.
- `pdf_cmap*`, `pdf_encoding*`, `pdf_cid*`, `pdf_afm*`: code to Unicode and
  metrics. The `*_data` files are generated by [`tools/pdf`](../../../../tools/pdf/README.md).
- `pdf_graphics_*`, `pdf_page_extractor`, `pdf_color`, `pdf_function`,
  `pdf_shading`: content-stream execution into placed elements.
- `pdf_text`: plain text of a page. `pdf_writer`, `pdf_annotation`,
  `pdf_pages`: incremental save, annotations, page arrangement.
  `pdf_page_copier`: pages into another file.
- Outside the module: `html/pdf_file.cpp` (the HTML service, font
  re-encode, dual glyph and selection layers) and `odr/pdf.cpp` (the public
  handles, see [`pdf-inspection.md`](../../../../docs/design/pdf-inspection.md)).
- Tests: `test/src/internal/pdf/`, one file per module file, built from
  inline mini-PDFs (`pdf_test_file_builder`). Span emission and CSS
  transforms have no assertion test; the snapshot test guards them.

## References

Specs are offline under `offline/documentation/PDF/`: ISO 32000-2,
PDF 32000-1:2008 and the Adobe PDF Reference 1.7, each with a markdown
conversion. Related projects: [qpdf](https://github.com/qpdf/qpdf),
[caradoc](https://github.com/caradoc-org/caradoc). Hostile test files:
[PDF101](https://github.com/angea/PDF101).

# Open work

Each item gets its own design before implementation, and grows the corpus.

## Selection-layer reading order

The selection layer emits one positioned line block per text line, in
content-stream order. Geometry places the blocks, so DOM order affects only
copy-paste and find-in-page, and it is wrong wherever paint order is not
reading order. No scalar sort fixes it: sorting by baseline y fixes an
out-of-order single column but interleaves a multi-column page, which the
stream usually keeps contiguous.

Proposed: recursive X-Y cut over the run boxes, as `pdftotext` and pdf.js
do. Cut at the widest vertical gutter first (columns, ordered left to right),
else at the widest horizontal gap (top to bottom), and recurse. A lighter
first step is one pass of column detection. Writing direction only changes
the child order (RTL reverses X; vertical CJK swaps the axes). X-Y cut fails on
non-Manhattan layouts; bottom-up clustering of runs into blocks, with
thresholds relative to font size, can reduce the input first. Intra-line
ordering and spacing are already correct and stay as they are.
`PdfPage::text()` waits on this.

## Interaction and navigation

- Remote and launch actions (`/GoToR`, `/Launch`). Internal links use only
  the target page, not its position and zoom.
- Document outline (`/Outlines`).
- Optional content groups: honour default visibility, no toggle UI.

## Known gaps

- Soft masks and clips do not apply to text (it lives in the HTML layer). A
  text clip whose font has no `@font-face` (Type3, not embedded) is dropped.
  Isolated and knockout groups are not distinguished. A soft mask's group has a
  black backdrop unless `/BC` is a device colour.
- Mesh and function-based shadings (types 1, 4 to 7) are not emitted.
  `/Extend`, `/Background` and `/BBox` on a shading are parsed but not
  honoured; SVG `pad` always applies.
- An overlapping tiling lattice (step smaller than `/BBox`) has no single
  `<pattern>` equivalent and is lost. Nested content inside a tile is skipped.
- No perceptual-diff oracle; only the snapshot test gates graphics.
- Encryption: per-stream `/Crypt` overrides and `Perms` (Algorithm 13)
  validation. The public-key handler and revision 5 are out of scope.
- Recovery of an encrypted broken file cannot decode object streams: the scan
  runs before a decryptor exists.
- Linearized files get no special handling.
- Bidi and vertical writing (`Identity-V`, `/W2`, `/DW2`): text extraction
  and space inference assume horizontal text.
- CCITT uncompressed mode; JBIG2 MMR, Huffman, refinement and halftone.
- The predefined Expert encoding of a CFF program reads as StandardEncoding.
- XMP metadata.
