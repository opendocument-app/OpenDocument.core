# OpenDocument (`odf/`) — design & open work

Rules and design decisions for this module. The per-feature checklist is in
[`README.md`](README.md). The shared architecture is in the top-level
[`AGENTS.md`](../../../../AGENTS.md). Read it first.

**Scope.** Reads all four ODF document types (`.odt`, `.odp`, `.ods`, `.odg`),
their template, flat-xml and legacy StarOffice variants. Reader, style
resolver and a partial editor. Relies on [ZIP](../zip/) (container),
[XML](../xml/) (recognises a flat document) and [SVM](../svm/) (embedded
images).

## The registry is an index over the pugixml DOM

The `Document` keeps the parsed `content.xml` and `styles.xml` resident
(`m_content_xml`, `m_styles_xml`). Every `RegistryElement` stores a live
`pugi::xml_node` beside its tree ids, and every style, content or attribute
read goes back to the node. This is why pugixml is built in compact mode (see
the top-level `AGENTS.md`), and why a text edit is a DOM splice and `save`
re-serialises the tree.

The rest is the shared machinery: `internal::ElementRegistry<RegistryElement,
StoredId>` with the payload tables `m_texts`, `m_tables`, `m_sheets`,
`m_sheet_cells` and `m_shape_types`, and one `ElementAdapter` derived from
`internal::RegistryElementAdapter`.

## Design decisions

**Parsing is a name-keyed dispatch table.** `odf_parser.cpp` maps an XML tag to
a `TreeParser`. An unknown tag is skipped, and the recursion continues into its
children. Many tags collapse onto a generic type: `text:h` is a paragraph,
`text:section`, `text:table-of-content` and the fields (`is_text_field`) are a
`group`, `draw:g` is a frame. A container gets its own children parser
(`parse_presentation_children` walks only `draw:page`).
`parse_master_page_children` leaves out the placeholders
(`presentation:class`), as LibreOffice draws none of them on a slide. The
footer, date and slide number ones need `presentation:display-*`, which is not
read.

**A field shows the text its producer saved**, read-only, as LibreOffice
shows it until it updates the field. A field that shows nothing keeps an
element without children, so an edit moves it with its paragraph: one with
`text:display="none"`, hidden text saved as hidden, a page field in a header or
footer, and Impress's uncomputed `<number>`. A ruby shows its base text,
read-only like a field: a split cannot pass through its groups.

**Every `draw:*` shape is a `frame`.** `create_shape_element` records the kind
in `m_shape_types`, and `frame_shape_type` reads it back. `draw:rect` and
`draw:caption` are `rect`, `draw:line` and `draw:measure` are `line`,
`draw:circle` and `draw:ellipse` are `ellipse` unless `draw:kind` cuts them,
and every shape whose geometry is drawn rather than named is `custom`.

**A frame floats by its stated position, not by its wrap.** As in
LibreOffice, `style:horizontal-pos` places the frame and `style:wrap` only
names the sides text may flow on. `wrap_by_position` derives `TextWrap` from
both.

**Text runs are coalesced.** A maximal run of consecutive text nodes
(`node_pcdata`, `text:s`, `text:tab`) is one `text` element spanning
`[first, last]` (`Text.last`). `text:line-break` is its own element and ends
the run. Reading expands `text:s` to N spaces (`text:c`) and `text:tab` to
`\t`.

**Sheets are modelled sparsely, off-tree.** A `Sheet` side-struct holds
`columns`, `rows` and `cells` keyed by position. A repeated column, row or cell
is stored once, at the end of the range it repeats over, and resolved with an
upper bound, whether or not the cell has content. This matters: expanding a
repeat per position lets a 400-byte document ask for a `1048576 × 1024` grid,
because both counts are legal repeats. Only a non-empty cell gets a
`sheet_cell` element. The `SheetCell` payload carries the anchor's
`TablePosition` and an `is_repeated` flag.

**A repeated cell is addressed by position, not by index.** One element stands
for many positions, so `sheet_cell` hands out
`tag | ordinal(15) | column(24) | row(24)` (`positional_id`) for a repeat and
the index otherwise. `resolve_id` decodes it against the sheet's cell index.
It is the `ElementRegistry::resolve_id` hook, identity for every other engine,
and `RegistryElementAdapter` navigates through `element_at`, so nothing else
knows. Consequences: `SheetCell::position()` and the id name the cell asked
for; a handle follows the index, so a run can be split under it; children are
shared, so a run inside a repeated cell belongs to the anchor.

**A value cell without text shows its value.** LibreOffice formats a
number, date, time or boolean on loading, so `sheet_cell_value` states that
text where the file saved none, each copy of a repeated cell too.

**The sheet containers are sorted vectors, not maps.** Parsing appends in
document order, so the keys only grow, and a vector costs less than a tree
node per entry. The cells of every row live in one array per sheet, and each
row records where its run starts, so `register_cell` must follow its row's
`register_row`. `reserve_sheet` counts the row and cell nodes first, so the
arrays are allocated once. The elements are a `std::deque`, because
`create_element_` hands back a reference the parser holds on to.

**Ids are stored narrow, payloads in sorted arrays.** `StoredId` is 32 bits.
Every boundary widens it to the public 64-bit `ElementIdentifier`. The payload
tables are `SortedSideTable`s written in id order. `m_list_types` and
`m_list_markers` are plain `SideTable`s, written when lists and the outline
are resolved.

**Styles resolve to a flattened `ResolvedStyle`, eagerly.** `StyleRegistry`
builds name-to-node indices from both files. Automatic and named styles land
in one `m_index_style`, told apart by name only. Then it builds a `Style` for
every entry: each one resolves its `style:parent-style-name` (else the
`style:family` default) first, copies that resolved base and overlays its own
properties. A second cascade runs at query time: `get_intermediate_style`
walks the element parent chain and overrides partial styles down to the
target. Font names go through `style:font-face` to `svg:font-family`. Without
`style:font-name`, `fo:font-family` names the family. PowerPoint's unresolved
theme fonts (`+mn-lt`) name none, as in LibreOffice. Master pages are
parsed into the element tree and into the style index.

**A page layout stating no paper size is on A4 portrait.** LibreOffice takes
the locale's paper, upright also for a landscape layout, and completes the
width and the height each on its own (`XMLPageMasterContext`). A sheet keeps
no paper size and prints to the printer's paper.

**Percent units.** A percent font size, and the relative size of
`style:text-position`, multiply the inherited size. A percent line height
passes through. It is of the font's own line height, so the renderer writes
100% as `normal`, and others as a CSS ratio of 1.15 font sizes. A percent
margin is of the same margin in the parent style ([OpenDocument] 16.2), and
is dropped when the parent states none.

**`draw:fill` decides whether `draw:fill-color` is paint.** The two cascade
independently, and LibreOffice writes a `draw:fill-color` with no `draw:fill`
beside it. So the fill state rides in the resolved colour's alpha. `draw:fill`
sets it, `draw:fill-color` sets the rgb and keeps it, and `draw:fill` defaults
to none, so a colour with no fill anywhere in the chain paints nothing.
`draw:stroke` and `svg:stroke-color` ride the same way in the stroke colour's
alpha, but `draw:stroke` defaults to solid.

**A shape takes LibreOffice's fill defaults, a frame does not.** ODF states
no default for `draw:fill`. The resolved style takes none, as above, but a
shape is then filled solid as LibreOffice fills it, in #729fcf
(`XFillColorItem`) where no style it composes states `draw:fill-color`. For
the files of OpenOffice.org and Apache OpenOffice it keeps their older color
(`XMLGraphicsDefaultStyle.cxx`, fdo#75872); that is not followed here. A
`draw:frame` fills only as its style says, a shape enclosing no area (line,
measure, polyline, connector) never (`viewcontactofsdredgeobj.cxx`,
`sdrpathprimitive2d.cxx`).

**Gradients and hatches follow LibreOffice, not the spec's wording**
(`basegfx/source/tools/gradienttools.cxx`,
`drawinglayer/source/primitive2d/fillhatchprimitive2d.cxx`): a hatch turns
counterclockwise, and a radial gradient has its end color at the center. A
unitless hatch `draw:rotation` is in tenths (tdf#161327). A unitless gradient
`draw:angle` is in degrees, except where LibreOffice reads tenths
(`xmloff/source/style/GradientStyle.cxx`): below ODF 1.2, and at 1.2 from
OpenOffice.org and its kin or a LibreOffice before 7. `Document` reads
`meta:generator` once, on construction. The fill kind and the gradient or hatch name cascade
independently, through `StyleRegistry::graphic_attribute`. So does
`draw:shadow`, through the parent and default styles, but it does not pass
down the element tree: `GraphicStyle::override` takes it whole from the
element's own style, so what a frame holds does not cast the frame's shadow
again, and `draw:shadow="hidden"` clears it. LibreOffice blurs a shadow with a
stack blur of radius `loext:shadow-blur`
(`drawinglayer/source/primitive2d/shadowprimitive2d.cxx`), close to a css
`box-shadow` of that blur; `drop-shadow` takes the standard deviation, half
of it. A frame whose fill leaves it open, none or a hatch without its
ground, casts the shadow of what it paints and holds, as a `drop-shadow`. A
group casts none from its style; its children cast their own. css shadows an
element before its `transform`, and LibreOffice offsets a shadow on the page,
so a turned or mirrored shape's offset goes through the inverse of its
transform.

**A page shows its own fill, else its master page's**, as LibreOffice
renders it. The fill is the `style:drawing-page-properties` of the page's
`draw:style-name`, then of the master page's. A `draw:fill-color` without a
`draw:fill` is solid (`XFillStyleItem` defaults to solid), and a solid fill
without a color is `#729fcf` (`XFillColorItem`), not the master's. An explicit
`none`, a fill image name alone, and no fill attribute at all fall through to
the master, unless `presentation:background-visible="false"`.

**Lists and the outline count as LibreOffice does**
(`SwNumRule::MakeNumString`). A level without a format drops out of the label.
Only an item with a `text:p` or `text:h` before any nested list counts; Word
nests deeper items that way. A skipped level opens at its start. There are ten
levels; a deeper one is the tenth. A heading in a `text:list` is numbered as an
item.

**A page box carries the header and footer of its master page**, as
LibreOffice picks them. Page one takes the master page of the first content
that is not anchored to the page, else "Standard", else the first. A paragraph
naming a master page opens a box; any other box takes `style:next-style-name`.
A box opening a run takes the first page's variants. The header height holds
the spacing (`PROP_HeaderHeight`). The header and footer carry no editing
address, and an embedded image in them is written once.

**A flat document is the same `Document`, minus the package.** Its
`office:document` root carries what `content.xml` and `styles.xml` carry
between them, so the flat constructor passes that root as both roots. Images
are `office:binary-data`, base64 decoded lazily by the adapter and named after
their element id, because the `xlink:href` beside the bytes names no file of
ours. `save` re-serialises the one tree. Recognition is `office:document` plus
a known `office:mimetype`, read off the tree the `XmlFile` built.
`odf_flat_file.cpp` then reparses with the document parse options, because a
source view's options cannot substitute for them.

**Decryption is manifest-driven, two layouts.** `odf_crypto.cpp` supports a
single `encrypted-package` blob (decrypt, inflate, new ZIP filesystem) and
lazy per-file decryption (`DecryptedFilesystem` decrypts on `open()` and
validates the password up front against the smallest encrypted file).
Algorithms: AES256-CBC, AES256-GCM, Triple-DES-CBC, Blowfish-CFB. Key
derivation: PBKDF2 and Argon2id (the LibreOffice `loext:` extension). Start
key: SHA1 and SHA256, with the 1K variants. An unknown algorithm throws.

**Fail fast on structure, tolerate content.** A registry-id violation, an
already-parented child, unknown crypto, a wrong password, and a missing
`content.xml`, manifest or mimetype throw. An unknown tag, an unparsable
measure or colour (`nullopt`), a missing style or font reference, and an
unknown mimetype are tolerated.

## Editing

- **Text.** Runs and paragraphs: `text_set_content`, `text_insert`,
  `paragraph_split`, `paragraph_merge_next`, `paragraph_insert_after`,
  `element_remove`. `text_set_style` writes weight, style, underline,
  line-through, size, colour, background, font family and text position. It cuts the `text:span`
  around the run (`TreeEditor::isolate`) or wraps a bare run in a new one,
  and points it at a fresh automatic style `T<n>`
  (`StyleRegistry::create_text_style`): a copy of a shared automatic style
  plus the delta, or a child of a named style.
- **A paragraph alignment.** `paragraph_set_style` points `text:style-name`
  at a fresh automatic style `P<n>` (`StyleRegistry::create_paragraph_style`)
  that carries `fo:text-align`. It is made as a cell style is, and one base
  and one delta make one style.
- **A sheet.** `spreadsheet_insert_sheet` adds a `table:table` with one column
  and one row before the sheet at the index, and registers it through
  `parse_sheet_tree`.
- **A slide.** At open, a presentation gets a detached `draw:page` per layout
  of `list_slide_layouts` (`odf_slide_layout`) in `m_layouts_xml`, which is
  never saved. `presentation_insert_slide` writes a `draw:page` the same way
  (`write_slide`); a built-in goes into `office:styles` on first use. See
  `docs/design/structure-editing.md`.
- **A placeholder.** An untouched one holds no paragraph, so
  `fill_placeholders` gives it one at open to type in. `settle_placeholders`
  takes it out of the copy a save writes, or the `presentation:placeholder`
  mark where there is text: LibreOffice drops the mark of a frame that holds
  any paragraph.
- **A text box.** `presentation_insert_text_box` and
  `drawing_insert_text_box` add a `draw:frame` with a `draw:text-box` to a
  slide or a drawing page (`write_text_box`), styled by the one
  `StyleRegistry::create_text_box_style` makes per automatic-styles element.
- **A picture or a table.** `write_picture` adds the part under `Pictures/`
  and its manifest entry (`office:binary-data` in a flat document);
  `paragraph_insert_table_before` writes a `table:table` whose table, column
  and cell styles come from `StyleRegistry::create_fixed_style`, one per
  automatic-styles element and set of attributes.
- **Cells.** `sheet_set_cell` writes `office:value-type`, `office:value` and
  the `text:p` under the cell, because the file states the value and shows a
  rendering of it. It writes through the run the cell holds, so the run keeps
  its style, and replaces the runs of a paragraph that holds several.
  `text_run_of` descends through a single span before it looks for the run,
  the same walk `spreadsheet.js::runOf` makes over the page. A value of
  several lines writes a `text:p` per line, as LibreOffice does; the later
  ones copy the first one's paragraph style. A cell that holds a formula or a
  link refuses. Refusals are decided before any node is cut.
- **A cell style.** `sheet_set_cell_style` claims the cell as a value write
  does and points `table:style-name` at a fresh automatic style `ce<n>`
  (`StyleRegistry::create_cell_style`): a copy of the automatic style the
  cell shows (its own, else the row's or column's default) plus the delta, or
  a child of a named one. One base and one delta make one style. The fill is
  `fo:background-color`, the alignment `fo:text-align` with
  `style:text-align-source="fix"` (`general` is `value-type` and no
  `fo:text-align`), and the text keys are `text_set_style`'s.
- **A covered position** refuses a value and a style. The index holds no
  covered cell, so `is_covered` walks the row's DOM.
- **A repeated cell** is written by cutting the run: `claim_cell` copies the
  `table:table-row` and the `table:table-cell` around the position and leaves
  the original node as the one written, so its element survives.
  `reindex_sheet` rebuilds the position index off the DOM.
- **An empty cell** carries no element, because `index_sheet_rows` builds one
  only for a node with content or a span. `claim_cell` appends the `text:p`
  before the reindex, so the reindex builds the element.
- **A position past the sheet** is reached by `grow_to_cell`. It appends the
  rows and the empty cells it needs and declares the columns, so
  `dimensions` covers the new cell. A repeated row is cut first. Nothing caps
  the position, because ODF states no grid limit. LibreOffice drops a cell
  past its own limit.
- **A write drops the cached result of every formula that reads the cell**
  (`drop_stale_results` over `SheetDependencies`). The value attributes go and
  the `text:p` is removed as an element. The formula, the style and an
  anchored drawing stay. A formula the graph could not resolve
  (`SheetDependencies::unresolved`) keeps its result. ODF has no
  `fullCalcOnLoad`. `Spreadsheet::recalculate` computes supported stale formulas,
  and saving after an edit invokes it. Unsupported formulas remain empty.
- **Removed nodes leave tombstones.** Where a write rebuilds a paragraph, the
  old children leave the DOM, and their elements keep their ids and become
  unreachable. Access through a retired element or its descendants throws
  before reading its old DOM nodes.

## Module layout

| File (`odf/`) | Role |
|---|---|
| `odf_file.{hpp,cpp}` | `OpenDocumentFile`: entry point, type and encryption, `decrypt()`, builds the `Document` |
| `odf_flat_file.{hpp,cpp}` | `FlatOpenDocumentFile`: the same for a flat document, plus the root-element recogniser |
| `odf_meta.cpp` | `parse_file_meta`: mimetype to `FileType`, document type, page and table counts, encryption flag |
| `odf_manifest.{hpp,cpp}` | `META-INF/manifest.xml` to per-file crypto entries, smallest-file tracking |
| `odf_crypto.cpp` | Decryption: hashing, key derivation, cipher dispatch, package or lazy filesystem |
| `odf_element_registry.{hpp,cpp}` | Element store, payload tables, sparse sheet index, `positional_id` |
| `odf_parser.{hpp,cpp}` | `content.xml` to registry: dispatch table, run coalescing, sheet cursor |
| `odf_document.{hpp,cpp}` | `Document` (owns the DOMs, the registry and the adapter), the `ElementAdapter`, edit and `save` |
| `odf_style.{hpp,cpp}` | `StyleRegistry` and `Style`: indices, eager flatten, master pages, `ResolvedStyle` readers, `create_text_style` |
| `odf_list.{hpp,cpp}` | List styles and the outline resolved to markers |
| `odf_table.{hpp,cpp}`, `odf_value_cursor.hpp` | Table and cell helpers |
| `odf_geometry.{hpp,cpp}`, `odf_enhanced_geometry.{hpp,cpp}` | Shape paths, transforms, `draw:enhanced-path` |
| `odf_chart.{hpp,cpp}` | Charts drawn from an embedded chart object |

Geometry expansion is limited to 65,536 generated polygon vertices or arc
segments per path. Formula nesting is limited to 256 levels in total, and an
equation continues the nesting of the formula that references it.
Unreadable geometry is dropped rather than emitting invalid SVG.

Number-format digit counts are clamped to 4,096 per field before expanding
placeholders; a negative count keeps the default.

Chart tables expand at most 1,048,576 cells, including gaps in ragged rows.
Larger tables fall back to the embedded replacement image.

## Open work

1. **Save never re-encrypts.** A document decrypted from a password-protected
   package reports `is_savable(false) == false`, and every `save` overload
   throws `UnsupportedOperation`. Unencrypted saves re-serialize `content.xml`,
   `styles.xml` and every part an edit loaded, such as an embedded chart.
2. **Covered and repeated cells are heuristic.** `// TODO covered cells` and
   `// TODO mark as repeated` in `odf_parser.cpp`.
3. **Style gaps.** `transparent` reads as no colour; as a background it clears
   the inherited one (`// TODO use alpha`). Other alpha colours are not parsed.
   The style-versus-element cascade is provisional (`// TODO use override?`).
4. **StarOffice, template and flat mimetypes** are aliased onto the four base
   types (`odf_meta.cpp`). A flat document is parsed twice: once to recognise
   it, once to build the tree.
5. **Formula evaluation is partial.** Recalculation reports unsupported,
   repeated and array formulas as unevaluated; their stale results are dropped.
6. **A font name keeps its quotes.** `TextStyle::font_name` comes from
   `svg:font-family` or `fo:font-family`, which are css values, so
   `Liberation Serif` arrives as `'Liberation Serif'`. The renderer copes,
   but the public value shows the quotes.
