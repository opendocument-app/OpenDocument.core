# Native rendering

Status: proposed as an experiment, not implemented. HTML stays the output of
every format until a later decision says otherwise.

Core lays a page out and writes it as a display list. The platform draws the
list with its own 2D API. PDF comes first, because its positions are already
decided. If the experiment holds, the same path can take one format after
another, up to replacing HTML.

Related: [`font-sources.md`](font-sources.md), [`pagination.md`](pagination.md),
[`lazy-loading.md`](lazy-loading.md), [`pdf-inspection.md`](pdf-inspection.md).

## Why

- The browser lays out and holds a DOM for everything it shows.
  [Lazy loading](lazy-loading.md) exists to work around that.
- Old WebViews and WebKit need a steady stream of workarounds.
- Automatic page breaks depend on the browser's font metrics, so core cannot
  know them.
- Thumbnails, image export and printing need a browser today.

What the browser gives for free is the cost: text layout, selection, input
methods, accessibility, and an editor of about 34,000 lines that works on the
DOM. Until HTML is gone for a format, that format has two renderers.

## Shape

```
pdf page ──────────────────────────▶ Layout ─▶ DisplayList ─▶ CoreGraphics
document + width + fonts ─▶ reflow ─▶   │                  ├▶ Android Canvas
                            (later)     │                  └▶ core rasterizer
                                        └─▶ hit test, selection, text
```

## Decisions

### 1. Core decides every position

The list says "these glyphs of this font at these points", never "this string
in this box". A backend that broke lines itself would give each platform its
own pagination. The model is PDF's: a few drawing operators, all placed.

### 2. The contract is data, not a canvas interface

```cpp
class DisplayList final { // immutable, one per page
public:
  std::span<const Command> commands() const noexcept; // small, fixed size
  std::span<const Glyph> glyphs() const noexcept;     // id and position
  std::span<const PathSegment> segments() const noexcept;
  std::span<const Paint> paints() const noexcept;
};
```

- Commands: fill path, stroke path, glyph run, image, clip, transform, group
  (opacity, blend mode, soft mask). A command refers to the arrays by range,
  for example glyphs 120 to 164 in font 3 and paint 7.
- A virtual call per command would be cheap. A JNI call per command would not.
  A flat list crosses once, as a direct `ByteBuffer`.
- It is recorded once and drawn for every tile and zoom, from any thread, and
  a test compares it without pixels.
- Each command has bounds, so a tile skips what it does not show. A group has
  the bounds of its content and the index of its end.
- Fonts and images are ids. The platform fetches the bytes once and caches
  what it makes of them across pages.
- The list names no PDF type, so other formats can write it.
- The layout is not stable. Core and its bindings ship together.

### 3. Groups are scopes when writing

`DisplayListBuilder` is the one writer. `group(...)`, `clip(...)` and
`transform(...)` return a move-only, `[[nodiscard]]` guard whose destructor
writes the end command. `GroupElement` holds its children, so the PDF walk
nests the same way.

### 4. Backends stay simple

Each is one loop: `draw(list, visible_rect)`. What a platform cannot draw,
core lowers before it writes the list: to simpler commands, or to an image
from the rasterizer. Pixels differ between platforms, in antialiasing and text
weight. Positions do not.

### 5. A basic rasterizer in core

It fills antialiased paths, turns strokes into fills, draws images and
composites groups, on the CPU.

- It is the reference for tests, the headless output (thumbnails, CLI,
  Python), and the fallback of decision 4.
- It favours correctness over speed: no GPU, no JIT, no hinting. If it needs
  those, a library takes its place behind the same list.
- It needs glyph outlines. `abstract::Font` does not expose them, so `glyf`
  and CFF charstrings need an interpreter, or FreeType becomes a dependency.

### 6. The platform owns gestures, core answers questions

```cpp
class Layout final { // immutable, versioned
public:
  Size size() const noexcept;
  DisplayList display_list(std::uint32_t page) const;
  Hit hit_test(Point point) const; // text position, link or image
  std::vector<Rect> selection_rects(TextRange range) const;
  std::string text(TextRange range) const;
};
```

- The platform shows a scroll view of the whole size and fills only the tiles
  near the viewport. Scroll, fling and pinch are its own. During a pinch it
  scales the old tiles, then draws sharp ones.
- It turns a touch into a point of the document and asks the layout.
- Selection, handles and search hits are an overlay, so dragging a handle
  draws no tile again.
- Accessibility reads the text and its rectangles from the layout.

### 7. No loop in core

The platform has one. When the text, the width or the text scale changes, core
builds a new `Layout` off the UI thread. The platform swaps it in and redraws
the tiles that changed, showing the old ones until then. A `Layout` never
changes, so drawing and hit testing always agree. Scrolling and zooming need
no new layout, and neither does reading a pdf.

## PDF first

`pdf_page_element.hpp` is close to the list already: `PageElement` is a
variant of text, path, image, shading and group, with transforms resolved.
What differs from the HTML path:

- Glyphs are drawn by id. The re-encoding to the Private Use Area and the
  ascent overrides are not needed, except perhaps before Android API 31, which
  has no `Canvas.drawGlyphs`. There the choice is the re-encoded font with
  `drawText`, or outlines as paths.
- A font that is not embedded needs a real file, where the HTML names a CSS
  stack.
- `ImageElement` holds browser-ready bytes. The platforms decode those; the
  rasterizer would rather have the samples than a png made from them.
- Tiling patterns and luminosity masks are the likely cases for lowering.

`pdf/AGENTS.md` rules out a native renderer and raster output. The first step
that merges changes that rule to cover the HTML path only.

## Experiment

Behind a CMake option that is off by default, with no public API.

1. **List and builder.** The PDF walk writes it, with tests on the list.
2. **Rasterizer.** A page to PNG, compared with Ghostscript over the corpus.
3. **Android viewer.** Replay, tiles, scroll and pinch on a mid-range phone.
   No selection.
4. **Decide**, against the WebView on the same files, including path-heavy
   ones such as maps and drawings:
   - time to the first page, memory, and dropped frames while scrolling
   - fidelity, as pages that are worse than the HTML
   - added binary size

If Android does not feel clearly better, the viewer stops there. The list and
the rasterizer can still earn their place with thumbnails and export.

## Towards replacing HTML

Each step is its own decision and design, and the earlier ones are useful
without the later.

1. **PDF reading in the apps**: the CoreGraphics backend, selection, search,
   links and accessibility.
2. **Slides**: fixed boxes, but real text layout inside them. This needs
   shaping, bidi, line breaking and font fallback in core, and shows what they
   cost.
3. **Sheets, read-only**: a grid is simple to lay out, and large ones hurt the
   DOM most.
4. **Text documents**: tables, floats, lists and pages.
5. **Editing**: caret, input methods and clipboard per platform, and layout
   fast enough to follow typing. The [ops](editing.md) stay: they
   address elements by id, and C++ replays them.

HTML can go for a format once its native view does everything the page does,
on every platform that ships it. A browser still needs something: HTML, or a
canvas backend for wasm. Hosts that embed a page would lose it, so removing
HTML is a breaking change.

## Alternatives

- **Skia.** Runs everywhere and does all of this, at the price of a large
  binary and a hard build. Android's Canvas is already built on it. It stays
  possible as another backend.
- **Our own GPU renderer** on OpenGL, Vulkan or WebGPU. Antialiased paths,
  text and blending are the bulk of Skia, and we would write them again.
  The platform APIs use the GPU where it helps.
- **A smaller CPU library** (Blend2D, ThorVG, AGG). A candidate if the basic
  rasterizer is not enough.

## Open questions

- **Font identity.** Core can only place glyphs it has measured, so core and
  the platform must use the same file. `FontSource::system()` names fonts that
  only the browser resolves. Either the platform hands core the file, or core
  ships fallback fonts. This matters little for pdf and a lot for the rest.
- **Long documents.** Their height is an estimate until layout finishes, as
  in [pagination](pagination.md).
- **Printing.** Replaying the list into the platform's print canvas should
  work, but is untested.
