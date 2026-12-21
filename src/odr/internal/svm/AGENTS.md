# AGENTS.md — `internal/svm`

Read the root [`AGENTS.md`](../../../../AGENTS.md) first. This file covers what
svm does differently, and why, what it draws, and the references.

## What it is

A StarView Metafile is the vector format StarOffice, OpenOffice and
LibreOffice write replacement images in: the picture of a chart or an OLE
object inside an odf or ooxml package. An `.svm` rarely arrives on its own.

A signature (`VCLMTF`), a header, and a flat list of actions replayed against
a graphics state, in the shape of a Windows metafile. `svm_format.*` reads the
binary format; every record starts with a `VersionCompat` whose length lets
the translator skip what it does not implement. `svm_to_svg.*` replays the
actions and writes svg through `svg::SvgWriter`. `SvmFile` is an image file;
`html/image_file.cpp` embeds the svg as a data url.

There is no spec; see [References](#references).

## Conventions

- An unimplemented action is skipped by its length, never guessed at. If the
  reader stops short, the rest is ignored and logged. If it reads past the
  end, the file is malformed and we throw.
- A `POP` restores only what its `PUSH` named. Half the pushes in the corpus
  save a subset of `PushFlags`.
- Everything unhandled is logged; every `default:` says so. A metafile we
  cannot draw looks exactly like one we drew correctly.
- The markup goes through `svg::SvgWriter` (see
  [`svg/AGENTS.md`](../svg/AGENTS.md)).
- A byte string is decoded by the charset the last `FONT` action named.
  Passing bytes through emits invalid utf-8, which an xml parser refuses. An
  encoding we cannot decode is taken for `MS_1252`.

## The corpus barely exercises it

Over 1125 metafiles from the `odt` and `ods` fixtures, and two thirds of
every action is text (`PUSH`/`POP`, `TEXTALIGN`, `STRETCHTEXT`,
`ISECTRECTCLIPREGION`, then `RECT`, `TEXTARRAY`, `POLYLINE`,
`POLYPOLYGON`). Ellipses, arcs, gradients, hatches, transparency, `EPS`,
polygon flags and complex poly-polygons occur nowhere; the one bitmap is in
`odr-private/svm/Vyplaty.svm`. So a change here is proved by `svm_test.cpp`
and by LibreOffice, not by the reference output.

## Bitmaps do not go through a decoder

A dib in a metafile carries its own `BITMAPFILEHEADER`, so it is a `.bmp`.
Its length comes from `biSizeImage`, not `bfSize`, which is written from the
uncompressed size. Plain pixels are re-packed as a png, far smaller for a
chart; a compressed dib goes out as the bmp it is.

A `BMPEX` transparency mask is white where the bitmap does not show; an svg
`<mask>` keeps what is white, so the mask goes through an inverting
`feColorMatrix` written once per document.

`FLOATTRANSPARENT` nests a whole metafile. Not implemented; the shape is a
nested translation into a `<g>` with the gradient as its `mask`.

## Testing

`svm_test.cpp` builds its input as bytes inline through `SvmBuilder`, so an
action is testable without a fixture. The fixtures under `svm/` and the
`odt`/`ods` files named `*svm*` are the end-to-end check.

LibreOffice is the oracle for the drawing:

```sh
/Applications/LibreOffice.app/Contents/MacOS/soffice --headless \
  --convert-to svg --outdir /tmp test/data/input/odr-public/svm/chart-1.svm
```

Its player is the oracle, not that export, which drops and misplaces actions
on a metafile that switches to twips and then to a relative map mode. Where
the two disagree, follow the vcl source.

## Features

38 of the 54 named action types are drawn: shapes (rect, rounded rect,
polyline, polygon, poly-polygon with its fill rule, pixel, point, line,
ellipse, arc, pie, chord, béziers), line, fill and text colour, `LineInfo`,
fonts (family, size, style, rotation), `TEXT`, `TEXTARRAY`, `STRETCHTEXT`
with their dx array and width, non-`UCS2` encodings, map modes (relative
included), `BMP`/`BMPEX` with masks, `GRADIENT`, `GRADIENTEX`, `HATCH`,
`TRANSPARENT`, the clip regions, and `PUSH`/`POP`. `TextAlign` is vertical
only; a run always starts at its point.

Not drawn, each skipped by its length and logged (none occurs in the corpus):

- [ ] text fill and overline colour (read into the state only)
- [ ] `TEXTRECT`, `TEXTLINE` (read, not drawn)
- [ ] the `MASK` family; `ZCOMPRESS`ed dibs
- [ ] `WALLPAPER`, `FLOATTRANSPARENT`, `MOVECLIPREGION` (would have to move
  path data already written), `EPS`
- [ ] version 1 (pre-`VCLMTF`) files, see `SvmConverter.cxx`

Approximations: a `SQUARE` or `RECT` gradient comes out as the closest
ellipse; a triple hatch's third set runs corner to corner of the tile, so
those lines sit `distance / √2` apart.

## References

- LibreOffice [`SvmReader.cxx`](https://github.com/LibreOffice/core/blob/master/vcl/source/filter/svm/SvmReader.cxx):
  the binary layout per action and version. The authority when a field is in
  doubt.
- [`svgwriter.cxx`](https://github.com/LibreOffice/core/blob/master/filter/source/svg/svgwriter.cxx):
  LibreOffice's metafile to svg export, the reference for mapping decisions.
- [`metaact.hxx`](https://github.com/LibreOffice/core/blob/master/include/vcl/metaact.hxx):
  what each action means.
- [`SvmConverter.cxx`](https://github.com/LibreOffice/core/blob/master/vcl/source/filter/svm/SvmConverter.cxx):
  the version 1 format.
- [`textenc.h`](https://github.com/LibreOffice/core/blob/master/include/rtl/textenc.h):
  the `rtl_TextEncoding` numbers of a font's charset.
- ONLYOFFICE's [`SPEC`](https://github.com/ONLYOFFICE/core/blob/master/DesktopEditor/raster/Metafile/StarView/SPEC):
  prose modelled on [MS-WMF]; `Color` and the polygon flags are unfinished.
- Related: [svmconv](https://github.com/SoftarexTechnologies/svmconv).
