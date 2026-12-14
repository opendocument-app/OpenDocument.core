# Font sources design

Status: steps 1 to 3 built; 4 planned.

## Problem

A rendered document names its fonts (`font-family:'Calibri',sans-serif`)
and the browser takes them from the system, or else the generic family.
Three things are lost:

- **The fonts the document carries.** odf (`svg:font-face-uri`), docx
  (`w:embedRegular`, obfuscated `.odttf`) and pptx (`p:embeddedFont`,
  Embedded OpenType `.fntdata`) embed fonts so a reader without them sees
  the text as written. The view ignores them.
- **Fonts the host has.** An app can ship fonts (Carlito, Caladea, the
  Liberation family) or download them on demand, but has no way to hand them
  to the view.
- **Near matches.** A document in Calibri on a system with Carlito, which
  has the same metrics, falls back to a generic sans and reflows.

## Decisions

### 1. An ordered list of sources in `HtmlConfig`

```cpp
/// Where the fonts a document names come from.
class HtmlFontSource final {
public:
  /// The fonts the document embeds.
  static HtmlFontSource document();
  /// Font files in @p path, read for their family, weight and style.
  static HtmlFontSource directory(std::string path);
  /// Faces the host lists: a file path or a url each, with the family,
  /// weight and style it serves. A url is fetched by the browser, and only
  /// if the page uses the face.
  static HtmlFontSource faces(std::vector<HtmlFontFace> faces);
  /// The fonts installed where the page is shown.
  static HtmlFontSource system();
};

struct HtmlConfig {
  std::vector<HtmlFontSource> font_sources{HtmlFontSource::document(),
                                           HtmlFontSource::system()};
};
```

- **Blending is the order.** A host that ships fonts and downloads more
  lists `document(), directory(shipped), faces(downloadable), system()`,
  or puts `system()` before its own fonts to prefer what is installed.
- **`faces` is the download source.** A catalog of urls costs nothing: a
  browser fetches a `@font-face` only for text that uses it. A host that
  would rather download itself fills a `directory` and renders again.
- **The default changes one thing:** the document's own fonts now show.
- **`system()` is a place in the order**, not a switch: where it stands,
  installed fonts are tried. Left out, a family some file serves is taken
  from the files alone; a family none serves is still asked of the system by
  name, as css does.

### 2. The stack names the font and its stand-ins; `src` asks the sources

For a family the document names, the stack is the name, its
metric-compatible stand-ins, and the generic family:

```css
font-family:'Calibri','Carlito',sans-serif
```

The stand-ins are fonts made to the same metrics: Calibri and Carlito;
Cambria and Caladea; Arial, Helvetica, Liberation Sans and Arimo; Times New
Roman, Times, Liberation Serif and Tinos; Courier New, Courier, Liberation
Mono and Cousine; Arial Narrow and Liberation Sans Narrow. An author's own
list of families is left as written.

For each family a file source offers, the head gets an `@font-face` per face
(weight and style) a file serves, named as the family itself. Its `src` lists
the sources in their order: a file source's file as `url(...)`, `system()` as
the `local(...)` names the face has on Windows, macOS and fontconfig.

```css
@font-face{font-family:'Carlito';font-weight:bold;font-style:normal;
  src:url('fonts/1/Carlito-Bold.ttf'),local('Carlito Bold'),local('Carlito-Bold')}
```

- **The order is the browser's, in `src`.** It takes the first that loads,
  so a source ahead of the system wins over an installed copy, and one after
  it only fills in.
- **The exact font wins over a stand-in, wherever it is**, because the stack
  names it first: Calibri on the system beats a shipped Carlito, and a
  shipped Carlito beats a generic sans.
- **Nothing is fetched that is not used.** A browser loads a face only for
  text that uses it, so a directory of fonts or a catalog of urls costs a
  rule each, not a download.
- **The stack does not depend on the sources**, so a chunk rendered later,
  which has no head, writes the same `font-family` as the first page.
- **A face no file serves gets no rule.** The browser then makes it from a
  face of the family it has, as it does for any font.
- **Fonts are resources.** A file face is an `HtmlResource` of type `font`
  at `fonts/<source>/<file>`, linked by the standard locator and embedded as
  a data url where a locator gives no place; a url is written as it is.

### 3. Embedded fonts, read as they are stored

- **odf:** `style:font-face/svg:font-face-src/svg:font-face-uri` names a
  package file, served as it is. LibreOffice states each file's face in
  `loext:font-weight` and `loext:font-style`; without them the file's own
  `OS/2` table says it.
- **docx:** `w:embedRegular`, `w:embedBold`, `w:embedItalic`,
  `w:embedBoldItalic` name an `.odttf`, whose first 32 bytes are XORed with
  the `w:fontKey` GUID. Core undoes that.
- **pptx:** `p:embeddedFont` names `.fntdata` files, Embedded OpenType. Core
  serves the font inside one stored plainly or XORed. One compressed with
  MicroType Express is skipped, and the next source is asked; so is a file
  that is neither EOT nor a plain font.
- **Linked, not inlined, by default.** An embedded font can be tens of
  megabytes (LibreOffice embeds whole CJK fonts), and only the faces the
  text uses are fetched.

### 4. The page says what is missing, and takes fonts late

- The view writes, on `<body>`, the families no source resolved:
  `data-odr-fonts-missing`. A host can download those and render again.
- `odr.fonts.add(family, source, descriptors)` loads a face into the open
  page through the `FontFace` api, so text in that family redraws without a
  render. A text document's pages are laid out again, as after
  `setTextScale`.

## Steps

1. Stand-ins and `system()`: the stack, nothing loaded.
2. `HtmlFontSource` with `directory` and `faces`: `@font-face` from files.
3. `document()`: odf, docx and pptx embedded fonts.
4. `data-odr-fonts-missing` and `odr.fonts.add`.
