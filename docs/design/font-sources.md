# Font sources

Status: built.

## Problem

A rendered document names its fonts, and the browser took them only from
the system, else the generic family. That lost the fonts the document
embeds (odf, docx, pptx), the fonts a host ships or downloads, and
metric-compatible near matches (Calibri on a system with Carlito reflowed
in a generic sans).

## Boundaries

`FontFace` and `FontSource` (`odr/font.hpp`) describe font inputs without
generating HTML or fetching URLs. Document engines expose deobfuscated
embedded font bytes through the abstract document; SFNT parsing and font
conversion stay in `internal/font/`. HTML owns family stacks, `@font-face`,
resource locations and browser loading. `system()` means the fonts of the
machine that shows the page, not the one that renders it. Directory
scanning happens during HTML rendering; a second renderer could justify a
shared, cached font catalog, but not in the document parser.

## Decisions

### 1. An ordered list of sources

`HtmlConfig::font_sources` lists `FontSource::document()`,
`directory(path)`, `faces(list)` and `system()`; the default is
`document(), system()`.

- **Blending is the order.** A host lists, for example,
  `document(), directory(shipped), faces(downloadable), system()`, or puts
  `system()` first to prefer installed fonts.
- **`faces` is the download source.** A catalog of urls costs nothing: the
  browser fetches a face only for text that uses it. A host that would
  rather download itself fills a `directory` and renders again.
- **`system()` is a place in the order, not a switch.** Left out, a family
  some file serves comes from the files alone; a family none serves is still
  asked of the system by name, as CSS does.

### 2. The stack names the font and its stand-ins; `src` asks the sources

A named family's stack is the name, its metric-compatible stand-ins and the
generic family (`'Calibri','Carlito',sans-serif`). An author's own list of
families is left as written.

For each face a file source serves, the head gets an `@font-face` named as
the family, whose `src` lists the sources in order: a file as `url(...)`,
`system()` as the face's `local(...)` names on Windows, macOS and fontconfig.

- **The browser applies the order**, taking the first `src` that loads, so a
  source before `system()` wins over an installed copy and one after it only
  fills in.
- **The exact font beats a stand-in wherever it is**, because the stack
  names it first.
- **The stack does not depend on the sources**, so a chunk rendered later,
  without a head, writes the same `font-family`.
- **A face no file serves gets no rule**; the browser synthesizes it.
- **Fonts are resources** (type `font`), linked by the locator or embedded
  as data URLs under `HtmlConfig::embed_fonts`; a `faces` url is written
  as it is.

### 3. Embedded fonts, read as stored

- **odf**: `svg:font-face-uri` names a package file. LibreOffice's
  `loext:font-weight`/`loext:font-style` give the face; otherwise the font's
  `OS/2` table does.
- **docx**: `w:embedRegular` and siblings name an `.odttf` whose first 32
  bytes are XORed with the `w:fontKey` GUID; core undoes it.
- **pptx**: `p:embeddedFont` names Embedded OpenType `.fntdata`. Core
  serves the font inside one stored plainly or XORed; MicroType Express
  compression and anything else unrecognized is skipped for the next source.
- **Linked, not inlined, by default**: an embedded font can be tens of
  megabytes (LibreOffice embeds whole CJK fonts) and only used faces are
  fetched. The npm package embeds by default, because its pages go into
  frames without an origin, which cannot load a linked font.

### 4. The page says what is missing and takes fonts late

`fonts.js` in every document view: `odr.fonts.missing()` resolves the
families a view names first that no font draws, once the offered faces have
loaded or failed; `odr.fonts.add(family, source, descriptors)` loads a url
or bytes through the `FontFace` API.

- **Only the browser knows** whether a name is installed. It tells by
  comparing sample text widths against generic fallbacks: a heuristic, not
  a glyph-coverage check.
- A host asks `missing()`, fetches what it can and calls `add()`, or puts
  the files in a `directory` for the next render. A paginated text lays out
  again when a font loads.
