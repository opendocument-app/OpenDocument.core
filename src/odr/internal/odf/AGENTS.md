# OpenDocument (`odf/`) — design & open work

Rules, design decisions, features and open work for this module. The shared
architecture is in the top-level [`AGENTS.md`](../../../../AGENTS.md). Read it
first.

**Scope.** Reads all four ODF document types (`.odt`, `.odp`, `.ods`, `.odg`),
their template, flat-xml and legacy StarOffice variants. Reader, style
resolver, editor and writer. Relies on [ZIP](../zip/) (container),
[XML](../xml/) (recognises a flat document) and [SVM](../svm/) (embedded
images).

## The registry is an index over the pugixml DOM

The `Document` keeps the parsed `content.xml` and `styles.xml` resident.
Every registry element stores a live `pugi::xml_node` beside its tree ids,
and every style, content or attribute read goes back to the node. This is why
pugixml is built in compact mode, and why an edit is a DOM splice and `save`
re-serialises the tree. Ids are stored as 32 bits and widened to the public
64-bit `ElementIdentifier` at every boundary.

## Parsing

**A name-keyed dispatch table.** An unknown tag is skipped, and the recursion
continues into its children. Many tags collapse onto a generic type: `text:h`
is a paragraph, sections, indices and fields are a `group`, `draw:g` is a
frame. Master-page placeholders (`presentation:class`) are left out, as
LibreOffice draws none of them on a slide.

**A field shows the text its producer saved**, read-only, as LibreOffice
shows it until it updates the field. A field that shows nothing still keeps an
element without children, so an edit moves it with its paragraph. A ruby shows
its base text, read-only like a field: a split cannot pass through it.

**Every `draw:*` shape is a `frame`**, its kind recorded beside it (`rect`,
`line`, `ellipse`, else `custom` for drawn geometry).

**Text runs are coalesced.** A maximal run of text nodes (`node_pcdata`,
`text:s`, `text:tab`) is one `text` element. `text:line-break` is its own
element and ends the run.

**White space between inline elements is text, any other is layout.**
`parse_xml` keeps one space between two inline elements of a paragraph and
collapses a run across elements, with the ends of a run where LibreOffice puts
them ([OpenDocument] 6.1.2). A space at the end stays, as LibreOffice keeps it,
but not a line break. White space inside a text node stays as it is.

## Sheets

**Modelled sparsely, off-tree.** A repeated column, row or cell is stored
once, at the end of the range it repeats over, and resolved with an upper
bound. Expanding a repeat per position would let a 400-byte document ask for a
`1048576 × 1024` grid, because both counts are legal repeats. Only a
non-empty cell gets a `sheet_cell` element. The containers are sorted vectors
filled in document order, so a row must be registered before its cells.

**A repeated cell is addressed by position, not by index.** One element stands
for many positions, so a repeat hands out a positional id
(`tag | ordinal | column | row`) that `resolve_id` decodes. Nothing outside
the registry knows. A handle follows the index, so a run can be split under
it; children are shared, so a run inside a repeated cell belongs to the anchor.

**A value cell without text shows its value**, formatted as LibreOffice does
on loading.

## Styles

**Resolved eagerly to a flattened `ResolvedStyle`.** Each style resolves its
parent (else the family default) first and overlays its own properties.
Automatic and named styles share one index, told apart by name only. A second
cascade at query time walks the element's parents. Font names go through
`style:font-face`; PowerPoint's unresolved theme fonts (`+mn-lt`) name none,
as in LibreOffice.

**A page layout stating no paper size is A4 portrait.** A sheet keeps no
paper size and prints to the printer's paper.

**Percent units.** A percent font size, and the relative size of
`style:text-position`, multiply the inherited size. A percent line height is
of the font's own line height (100% is `normal`). A percent margin is of the
parent style's margin ([OpenDocument] 16.2), and is dropped when the parent
states none.

**`draw:fill` decides whether `draw:fill-color` is paint.** The two cascade
independently, and LibreOffice writes a fill colour with no `draw:fill`. So
the fill state rides in the resolved colour's alpha, and `draw:fill` defaults
to none. `draw:stroke` rides the same way in the stroke colour, defaulting to
solid.

**A shape takes LibreOffice's fill defaults, a frame does not.** A shape with
no `draw:fill` is filled solid in #729fcf (`XFillColorItem`). The older
OpenOffice colour LibreOffice keeps for those producers' files is not
followed. A `draw:frame` fills only as its style says; a shape enclosing no
area never fills.

**Gradients and hatches follow LibreOffice, not the spec's wording**
(`gradienttools.cxx`, `fillhatchprimitive2d.cxx`): a hatch turns
counterclockwise, a radial gradient has its end colour at the centre. A
unitless hatch `draw:rotation` is in tenths (tdf#161327). A unitless gradient
`draw:angle` is in degrees, except where LibreOffice reads tenths
(`GradientStyle.cxx`): below ODF 1.2, and at 1.2 from OpenOffice.org and its
kin or a LibreOffice before 7, which is why `meta:generator` is read.

**Shadows.** `draw:shadow` cascades through parent and default styles but not
down the element tree, so a frame's content does not cast the frame's shadow
again. LibreOffice blurs with a stack blur of radius `loext:shadow-blur`; css
`drop-shadow` takes the standard deviation, half of it. A frame that does not
fill its box casts the shadow of what it paints, as a `drop-shadow`. css
shadows before the `transform`, LibreOffice on the page, so a turned shape's
offset goes through the inverse transform.

**A page shows its own fill, else its master page's.** A fill colour with no
`draw:fill` is solid here (`XFillStyleItem`). `none`, a bare fill image name
and no fill fall through to the master, unless
`presentation:background-visible="false"`.

**Lists and the outline count as LibreOffice does**
(`SwNumRule::MakeNumString`). A level without a format drops out of the label.
Only an item with a paragraph before any nested list counts. A skipped level
opens at its start. Ten levels; a deeper one is the tenth.

**A page box carries the header and footer of its master page**, as
LibreOffice picks them: page one takes the master of the first content not
anchored to the page, else "Standard", else the first. A paragraph naming a
master page opens a box; any other box takes `style:next-style-name`. The
header height includes the spacing (`PROP_HeaderHeight`). Headers and footers
are not editable.

## Files

**A flat document is the same `Document`, minus the package.** Its
`office:document` root serves as both content and styles root. Images are
`office:binary-data`, decoded lazily and named by element id. Recognition
reads the tree the `XmlFile` built; the document model parses again with the
document parse options.

**Decryption is manifest-driven, two layouts**: a single `encrypted-package`
blob, or lazy per-file decryption that checks the password up front against
the smallest encrypted file. Algorithms, key derivations and start keys are
those of ODF 1.2 plus LibreOffice's Argon2id and AES-GCM; an unknown one
throws. An encrypted save writes ODF 1.2 encryption (AES-256-CBC, PBKDF2).
Parse a manifest with `read_manifest`, which settles its namespace prefix.

**Fail fast on structure, tolerate content.** Registry violations, unknown
crypto, a wrong password, and a missing `content.xml`, manifest or mimetype
throw. An unknown tag, an unparsable measure or colour, a missing style or
font reference, and an unknown mimetype are tolerated.

**Hostile-input limits.** Enhanced geometry stops at 65,536 generated
vertices or arc segments per path and 256 levels of formula nesting (an
equation continues the nesting of the formula that references it);
unreadable geometry is dropped rather than emitted as invalid svg. Number
format digit counts clamp at 4,096. A chart table expands at most 1,048,576
cells, else the replacement image is shown.

## Editing

All writes go through the edit API on the DOM (see
[`docs/design/structure-editing.md`](../../../../docs/design/structure-editing.md)
and [`docs/design/spreadsheet-editing.md`](../../../../docs/design/spreadsheet-editing.md)).

- **A style change makes a fresh automatic style** (`T<n>`, `P<n>`, `ce<n>`):
  a copy of the shared automatic style plus the delta, or a child of a named
  style. One base and one delta make one style. A text style change cuts or
  wraps a `text:span` around the run.
- **A slide layout** is a detached `draw:page` built at open and never saved;
  a built-in layout's styles go into `office:styles` on first use.
- **An untouched placeholder** gets a paragraph at open to type in; save takes
  it out again, or drops the `presentation:placeholder` mark where there is
  text, as LibreOffice does.
- **A cell write states the value and its rendering**: `office:value-type`,
  `office:value` and the `text:p`, through the run the cell holds so the
  run keeps its style. A multi-line value writes a `text:p` per line. A cell
  holding a formula or a link refuses. Refusals are decided before any node
  is cut.
- **A repeated cell is written by cutting the run** around the position; the
  original node stays the one written, so its element survives. An empty
  cell or one past the sheet is created first. Nothing caps the position,
  because ODF states no grid limit; inserting rows refuses past LibreOffice's
  1,048,576.
- **A covered position** refuses a value and a style.
- **A write drops the cached result of every formula that reads the cell.**
  ODF has no `fullCalcOnLoad`, so saving after an edit recalculates the
  supported formulas. A formula the dependency graph could not resolve keeps
  its result.
- **Removed nodes leave tombstones.** Their elements keep their ids and
  become unreachable; access through one throws before reading old DOM nodes.

## Features

Gaps are listed; what is not listed is read and rendered.

- **All types.** Decryption (both layouts), save with a password, file type
  and statistics, text extraction. Styles: font face and embedded fonts,
  size, weight, italic, underline, strike, colour, background, shadow,
  super- and subscript; paragraph alignment (`start`/`end` are absolute,
  unlike `w:jc`), direction (vertical modes not laid out vertically),
  margins, line height, first-line indent; page layout and page background.
  Links, images (`office:binary-data`, svm), annotations in text.
- **Edit.** Text content and style, paragraph alignment, split, merge,
  insert and remove; insert a picture, table, text box, slide or sheet.
  - [ ] other paragraph, page and drawing attributes
  - [ ] annotations on a cell or slide, range highlights, replies
- **Charts** (bar, line, area, scatter, circle, ring) from the chart's own
  `local-table`; anything else shows the replacement image.
  - [ ] stacked and percentage plots, secondary axes, trend lines, data
    labels, the axis number format
  - [ ] `draw:object-ole`
- **Tables.** Widths, heights, cell alignment, background, padding, borders,
  repetition, spans and covered cells.
- **Shapes.** Frame, group, text box, line, rect, circle, ellipse, path,
  polygon, polyline, regular polygon, connector, measure, caption (box only),
  custom shapes with enhanced geometry and Fontwork, gradient and hatch fills
  (square and rectangular gradients drawn as an ellipse), shadows,
  `draw:transform`.
  - [ ] `dr3d:scene`
  - [ ] a `draw:type` preset without `draw:enhanced-path`,
    `draw:text-areas`, `draw:handle`, `F`/`S` subpath paint
  - [ ] Fontwork on a curve, same-letter-heights, gradient on glyphs
  - [ ] text shadow in an unfilled rect, ellipse or custom shape
  - [ ] `draw:gradient-step-count`, multi-colour gradients
  - [ ] `draw:opacity`, dashes, arrowheads (`draw:marker`), `style:mirror`
  - [ ] fill image size and reference point, bitmap fills on shapes
- **Text (`.odt`).** Headings, spans, bookmarks, sections and indices as
  groups, fields and ruby (read-only), manual page breaks, headers and footers
  per page box (`-first` too), bullets and numbering, outline numbering.
  - [ ] `-left` headers and footers, and their own margins, border and
    background
  - [ ] `text:soft-page-break` (ignored on purpose, [OpenDocument] 5.1.1)
  - [ ] `text:list-level-style-image` (falls back to a bullet)
- **Spreadsheet (`.ods`).** Dimensions, value types, formulas as text,
  partial recalculation, number formats, anchored shapes. Edit: cell values,
  cell, row and column styles, insert and delete rows and columns with
  reference updates, repeated, empty and out-of-range cells.
  - [ ] editing a formula cell, or a cell of richer markup than one paragraph
- **Presentation (`.odp`) and drawing (`.odg`).** Pages and names, master
  pages, hidden slides, transitions (fade, pushWipe, barWipe, slideWipe,
  barnDoorWipe, zoom, irisWipe, ellipseWipe, pinWheelWipe, fanWipe; any
  other fades; a subtype not played falls back on SMIL's default), builds (entrance and exit; emphasis
  and motion paths do nothing).

## References

- [OpenDocument 1.2 part 1](http://docs.oasis-open.org/office/v1.2/os/OpenDocument-v1.2-os-part1.html)
- [Mimetypes](https://www.openoffice.org/framework/documentation/mimetypes/mimetypes.html)
- [Custom shapes](https://wiki.openoffice.org/wiki/Create_a_New_Custom_Shape_in_Source_in_File#Features_in_Detail)
- [AES-GCM](https://www.w3.org/TR/xmlenc-core1/#sec-AES-GCM),
  [odfdecrypt](https://ringlord.com/odfdecrypt.html)

## Open work

1. **An encrypted save always writes ODF 1.2 encryption**, also for a package
   that came with Argon2id and AES-GCM. A flat document cannot be encrypted.
2. **A text-document table expands repeated columns** one element per repeat
   (`// TODO mark as repeated` in `odf_parser.cpp`); only sheets are sparse.
3. **Style gaps.** `transparent` reads as no colour (`// TODO use alpha`);
   other alpha colours are not parsed. The style-versus-element cascade is
   provisional (`// TODO use override?`).
4. **StarOffice, template and flat mimetypes** are aliased onto the four base
   types (`odf_meta.cpp`). A flat document is parsed twice.
5. **Formula evaluation is partial.** Unsupported, repeated and array formulas
   are left unevaluated, their stale results dropped.
6. **A font name keeps its css quotes**: `TextStyle::font_name` comes from
   `svg:font-family` or `fo:font-family`, so the public value can read
   `'Liberation Serif'`.
7. **Master-page footer, date and slide-number placeholders** are not drawn:
   they need `presentation:display-*`, which is not read.
