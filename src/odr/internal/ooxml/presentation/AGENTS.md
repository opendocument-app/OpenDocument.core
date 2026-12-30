# `.pptx` (PowerPoint)

Reads `ppt/presentation.xml` and each slide's shape tree into the element
model as positioned frames, edits and saves. Shared OOXML mechanics are in
[`../AGENTS.md`](../AGENTS.md).

## Decisions and quirks

**Only the slides in `p:sldIdLst` are parsed**, in that order, not by file
name or rId. A package may relate anything to the presentation (a Google
Slides export relates a protobuf blob under `ppt/metadata`), so nothing else
is parsed as XML.

**No style registry.** drawingml puts run and paragraph properties in
`a:rPr`/`a:pPr`, and the cascade is computed on demand from the XML.
`a:spcBef`/`a:spcAft` are read only as `a:spcPts`: the percent form is of the
text size, and css would resolve it against the width.

**Placeholders inherit from layout and master.** A slide's `p:ph` matches the
layout by `idx`, else `type`, and the master by kind: title (`title`,
`ctrTitle`), `dt`, `ftr`, `sldNum`, else body ([ECMA-376] 19.3.1.36). A
level's properties read, weakest first: `p:defaultTextStyle`, the master's
`p:titleStyle`/`p:bodyStyle`, the `a:lstStyle` of master, layout and shape,
then the paragraph and runs. `a:xfrm` and `a:bodyPr/@anchor` fall through the
same way. `+mj-lt`/`+mn-lt` are the theme's major and minor Latin fonts.

**Colour goes through the theme.** `a:schemeClr` resolves through the master's
`p:clrMap` into the theme's `a:clrScheme`, read once per layout/master/theme.

**A run colour lands only with its ground.** White text on a coloured master
would vanish on a white page, so `p:bg` (slide, else layout, else master) and
a shape's own `a:solidFill` are read. An unmodelled `p:bg` (`p:bgRef`,
gradient, picture) ends that walk.

**Frames are `at_page`, in EMUs.** Slide size is `p:sldSz`, defaulting to
10in × 7.5in.

**Text writing**: each `a:r` owns exactly one `a:t` ([ECMA-376] A.4.1); tabs
stay in that text, an insertion creates a sibling run with copied properties,
and removing its only text removes the run. Written properties take their
place in the `CT_TextCharacterProperties` sequence ([ECMA-376] 21.1.2.3.9).
`paragraph_set_style` refuses `start` and `end`, which `ST_TextAlignType`
(20.1.10.59) does not name.

**Bullets are lists.** The bullet resolves along the same level cascade (last
of `a:buNone`, `a:buChar`, `a:buBlip`, `a:buAutoNum` wins). Bulleted
paragraphs are wrapped in lists with the shared `link_list`, nested by `lvl`.
Markers count as LibreOffice counts them: an autonumber continues from the
previous paragraph at its level with the same scheme and start, and restarts
after a bullet or a higher level; an empty or `a:buNone` paragraph counts
nothing. `paragraph_set_list` writes a bullet only where the list styles do
not already mark the level, and adds PowerPoint's text-box hang where the
paragraph has none. `indent` is the text indent, so a marker sits in the hang
before `marL`.

**Slide insert, remove and move.** Layouts are pre-built as detached `p:sld`s
outside the package, and an insert copies one into a new part. A removed slide
stays parsed for restore; its references are cleaned only in the saved copies
(custom shows, sections, relationships, notes, content types, view outlines,
hyperlink actions), never in the live DOM. Unrecognised references may dangle.
A move reorders `p:sldIdLst` and section entries together, because PowerPoint
repairs sections that are out of slide order.

## Features

- [x] slides: shapes and text bodies, size, names, hidden slides
- [x] transitions (fade, push, wipe, cover, pull, split, zoom, circle,
  diamond, wheel, wedge; others fade)
- [x] builds (`p:timing` main sequence: entrance and exit of shapes and
  paragraphs; emphasis and motion paths play as nothing)
- [x] background (`p:bg`, inherited) and shape fill (`a:solidFill`)
- [x] paragraphs, runs, line breaks, tables (grid widths, row heights, merged
  cells), images (`p:pic`)
- [x] lists: bullets and autonumbering
- [x] text style: `a:latin`, embedded fonts (`.fntdata` not MicroType
  compressed), size, bold, italic, underline, strike, colour, theme colours,
  highlight, shadow, `@baseline`
- [x] paragraph style: `@algn`, `@rtl`, `@marL`/`@marR`, `a:lnSpc`,
  spacing in points
- [x] text anchor (`a:bodyPr/@anchor`); WordArt (`a:prstTxWarp`: warps fill
  the box, path presets keep their height, text on a curve is laid out
  straight)
- [x] edit: text, text and paragraph style, paragraph structure, lists,
  slides, text boxes, images, frame position and size
- [x] save, with or without a password

## Open work

- Master and layout shapes are not drawn (`slide_master_page` returns none),
  so text whose only ground is such a shape stays unreadable. `p:otherStyle`
  is not read.
- Colour transforms (`a:lumMod`, `a:lumOff`, `a:tint`, `a:shade`,
  `a:alpha`) are dropped; a tinted slot renders at full strength.
- `a:custGeom` with guides, `arcTo` or a path's own fill, `a:prstGeom`,
  `a:gradFill`, line dashes and ends, `p:style`.
- Pictures: crop (`a:srcRect`), tiling, pictures on a layout or master.
- Table cell styles (`a:tcPr`) and table structure edits
  ([`object-editing.md`](../../../../../docs/design/object-editing.md)).
- Groups (`p:grpSp`) are not parsed.
- Comments.
- Bullets: `a:buSzPct`, `a:buClr`; a restart and `decimal_zero` refuse.
