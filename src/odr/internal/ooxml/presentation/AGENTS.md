# `.pptx` (PowerPoint) support — design & open work

The design of the pptx module. The feature checklist is in
[`README.md`](README.md), the shared OOXML mechanics in
[`../AGENTS.md`](../AGENTS.md).

Scope: read `ppt/presentation.xml` and each slide's shape tree into the
abstract model as positioned frames. Paragraphs, runs, tables, inline text
style. Edit runs, paragraphs and text style, and save.

## Design decisions

**Parsing follows the slide-id list.** Slide order is the document order of
`p:sldId` in `p:sldIdLst`, not filename or rId order. The `Document`
constructor loads only those: each `p:sldId`'s `r:id` resolves through the
relationships of `presentation.xml` into the `rId → xml` map. A package may
relate anything to the presentation, for example a Google Slides export
relates a protobuf blob under `ppt/metadata`, so nothing else is parsed as
xml. Parsing descends `p:cSld/p:spTree`. Dispatch: `p:sp` and
`p:graphicFrame` are frames, `p:txBody` and `a:txBody` groups, `a:p` a
paragraph, `a:r` a span, `a:t` and `a:tab` text, `a:br` a line break, `a:tbl` a
table (columns from `a:tblGrid/a:gridCol` via `append_column`, rows and cells
from `a:tr` and `a:tc`, spans from `gridSpan` and `rowSpan`, covered cells from
`hMerge` and `vMerge`).

**Styles resolve inline. There is no `StyleRegistry`.** Free functions in
`ooxml_presentation_style` read `a:rPr` and `a:pPr` where drawingml puts them,
not where wordprocessingml does: font from `a:latin/@typeface`, size in
hundredth-points, bold, italic, underline, strike, shadow, sub- and superscript
from `@baseline`, alignment from `@algn` ([ECMA-376] 20.1.10.59
`ST_TextAlignType`), `@marL` and `@marR` in EMUs, `a:lnSpc` line height,
`a:spcBef` and `a:spcAft` as top and bottom margins. `a:spcBef` and `a:spcAft`
are taken only in their absolute `a:spcPts` form, because the percent form is
of the text size and css would resolve it against the width. The parent
cascade (`get_intermediate_style`, `.override()`) is computed on demand from
the XML.

**A placeholder inherits from its layout and master.** `find_placeholder_sources`
matches a slide's `p:ph` against the layout by `idx`, else by `type`, and
against the master by kind: title (`title`, `ctrTitle`), `dt`, `ftr`,
`sldNum`, else body ([ECMA-376] 19.3.1.36). A paragraph's list-style level
(`lvl`) then reads, weakest first: `p:defaultTextStyle`, the master's
`p:titleStyle` or `p:bodyStyle`, the `a:lstStyle` of the master's, the
layout's and the shape's own text body, and last its `a:pPr` and its runs'
`a:rPr`. A placeholder without `a:xfrm` takes the layout's, else the
master's, and `a:bodyPr/@anchor` falls through the same way. The layout and
master stay parsed for this. `+mj-lt` and `+mn-lt` resolve to the theme's
major and minor latin font.

**Colour goes through the theme.** A pptx states most colour as `a:schemeClr`,
a slot name such as `tx1`, `bg1` or `accent1`. A slot resolves along slide,
layout, master, theme: the theme's `a:clrScheme` holds the colours, the
master's `p:clrMap` says which slot each name stands for, and `ColorScheme`
folds the two. A layout, its master and its theme are read once, not once per
slide. Colour transforms (`a:lumMod`, `a:lumOff`, `a:tint`, `a:shade`,
`a:alpha`, [ECMA-376] 20.1.2.3) are dropped, so a tinted slot renders at full
strength.

**A run colour lands only with its ground.** White text on a coloured master
would vanish on a white page. So `p:bg` is read from the slide, else its
layout, else its master, onto `PageLayout::background_color`, and a shape's
own `p:spPr/a:solidFill` onto the frame. A `p:bg` that is not modelled
(`p:bgRef`, `a:gradFill`, `a:blipFill`) ends that walk. Master and layout
shapes are not drawn (open work 1), so text whose only ground is such a shape
stays unreadable.

**Frames are positioned in EMUs.** `p:spPr/a:xfrm/a:off` and `a:ext` (`p:xfrm`
for `p:graphicFrame`) give x, y, width and height. The anchor type is always
`at_page`. Slide size comes from `p:presentation/p:sldSz`, with the ECMA-376
default of 10in × 7.5in when absent.

**Editing and save.** The dom half is `xml::TreeEditor`, shared with odf and
docx. `text_set_style` cuts the `a:r` around the run and writes the toggles
and the size as `a:rPr` attributes, the colour as `a:solidFill` and the
highlight as `a:highlight`, each at its place in the
`CT_TextCharacterProperties` sequence ([ECMA-376] 21.1.2.3.9).
Each `a:r` owns exactly one `a:t` ([ECMA-376] A.4.1). Tabs stay in that text;
insertion creates a sibling run with copied properties. Removing its only
text removes the run. Appending accepts paragraphs and spans.

The constructor builds a detached `p:sld` per layout
(`write_placeholder_slide`) and one holding a text box, outside the package
and outside the root. `Document::insert_slide` copies a layout into a new
slide part, with its relationships part, an entry in the presentation's
relationships, the content types and `p:sldIdLst`. `save`
writes the slides, every part in `m_written_parts`, and `presentation.xml`
once an edit changed it, and byte-copies the rest. The `p:sld` dispatch walks
`parse_slide_children`, so a new slide parses on its own.

`Document::remove_slide` drops the `p:sldId`, the slide's `p:sldLst` entries
in custom shows and its `p14:sldId` in sections, the presentation
relationship, and the part, its relationships part and its notes slide with
their content types (`m_dropped_parts`). The dom stays, because the registry
holds nodes in it. `Document::move_slide` reorders `p:sldIdLst` and moves the
slide's `p14:sldId` after the one of the slide it now follows, or to the front
of the first section: PowerPoint repairs sections out of slide order.
Removal cleans up surviving parts one at a time.
Click and mouse-over hyperlinks (`a:hlinkClick`, `a:hlinkMouseOver`,
[ECMA-376] 21.1.2.3.5–6) lose their action but keep their text or shape;
`viewProps.xml` outline entries (`p:outlineViewPr/p:sldLst/p:sld`) are removed.
Their relationships go too unless an unrecognised element also uses them.
Loaded slides are edited in their live DOM, so existing element handles and
earlier edits survive. Deletion proceeds with unrecognised incoming references
to the slide or its notes: those references stay unchanged and may dangle.
Unsupported and unreadable parts stay untouched. External links and parts
already removed do not block deletion.

**Bullets are lists.** A paragraph's bullet resolves along the same `lvl`
cascade as its other properties: the last of `a:buNone`, `a:buChar`,
`a:buBlip` and `a:buAutoNum` wins, and the last `a:buFont` separately. After
parsing, and for a slide or text box made later, `link_lists` wraps each run
of bulleted paragraphs of a text body in lists with the shared
`ooxml::link_list`, nested by `lvl`, the wrappers sharing the `a:p` node as in
docx. A split or merge in an item moves items as docx does. Markers are
counted on demand, as LibreOffice counts them: an autonumber goes on from the
paragraph before at its level in the same scheme and start, and starts again
after a bullet or a level above. A paragraph with `a:buNone` or no text counts
nothing and starts nothing, and shows no marker. `paragraph_set_list` writes
`lvl`, a bullet only where the list styles do not mark the level in the kind,
and PowerPoint's text box hang where the paragraph has none (and takes that
hang away with the list), then `relist` builds the text body's lists again. A
first-level item of the other kind opens a list of its own. A label rewrites
every item of the body at the level and of its kind. `indent` is read as the text
indent, so a marker sits in the hang between it and `marL`.

`Document::insert_text_box` writes a `p:sp` text box (`txBox="1"`,
`write_text_box`) into the slide's shape tree.

`paragraph_set_style` writes `algn` on the `a:pPr` of the paragraph and
refuses `start` and `end`, which `ST_TextAlignType` does not name. The
slides are held by `r:id`, so `save` keeps the path to `r:id` map to know
which part it writes.

## Module layout

| File (`presentation/`) | Role |
|---|---|
| `ooxml_presentation_document.{hpp,cpp}` | `Document` (loads the XML and relationships), the `ElementAdapter`, editing and save |
| `ooxml_presentation_style.{hpp,cpp}` | `ColorScheme` (theme × `p:clrMap`), the layout and master walk, the `a:rPr` and `a:pPr` readers |
| `ooxml_presentation_parser.{hpp,cpp}` | `ParseContext` (slides map) and tag dispatch |
| `ooxml_presentation_element_registry.{hpp,cpp}` | Element store plus the table and text side maps |

## Open work

1. The shapes a master or layout draws are not rendered: `slide_master_page`
   returns null. `p:otherStyle` is not read.
   `a:custGeom` and `a:gradFill` are not modelled.
2. A picture is a frame holding one image, its `p:blipFill`, whose `a:blip`
   names its part by a relationship of the slide (`slide_related_part`). Its
   crop (`a:srcRect`) and tiling are not read, nor a picture a layout or
   master draws.
3. Table cell styles: `a:tcPr` (fills, borders, margins) is not translated.
4. A shape moves and resizes through its own `a:xfrm`, which a placeholder
   that states none gets as a copy of its layout's. Groups are not parsed,
   so their shapes are not edited. No table structure edits yet
   ([`object-editing.md`](../../../../../docs/design/object-editing.md)).
5. Comments are not modelled. A bullet's `a:buSzPct` and `a:buClr` are not
   read. A restart and `decimal_zero` refuse.
