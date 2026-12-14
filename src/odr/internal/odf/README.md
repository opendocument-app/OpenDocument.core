# ODF implementation

Reader, style resolver and partial editor for OpenDocument files: `.odt`,
`.odp`, `.ods`, `.odg`, their template, flat-xml and legacy StarOffice
variants. Design and open work are in [`AGENTS.md`](AGENTS.md). Relies on
[ZIP](../zip/README.md) and [SVM](../svm/README.md).

## Features

### Core (all document types)

- [x] open
  - [x] decryption
    - [x] algorithms: AES256-CBC, AES256-GCM, Triple-DES-CBC, Blowfish-CFB
    - [x] key derivation: PBKDF2, Argon2id
    - [x] start key / checksum: SHA1, SHA256, and the 1K variants
    - [x] per-file and single `encrypted-package` layouts
- [x] meta data
  - [x] file type detection, including templates and StarOffice mimetypes
  - [x] document statistics (page and table count)
- [x] text extraction
  - [x] spaces (`text:s`), tabs (`text:tab`), line breaks
- [x] save
  - [ ] encryption on save
- [x] edit
  - [x] text content
  - [x] text style (weight, style, underline, line-through, size, colour,
    background)
  - [x] structural edits: insert text, split, merge and insert paragraphs,
    remove elements
  - [x] paragraph alignment
  - [ ] other paragraph, page and drawing attributes

### Styles (all document types)

- [x] font
  - [x] family / name (resolved against `style:font-face`)
  - [x] embedded fonts (`svg:font-face-uri`)
  - [x] size (absolute and percentage)
  - [x] italic, bold
  - [x] underline, strike through
  - [x] color, background color
  - [x] shadow
  - [x] superscript, subscript (`style:text-position`, with the relative font
    size)
- [x] paragraph
  - [x] alignment (`start` / `end` are absolute here, unlike `w:jc`)
  - [x] base direction (`style:writing-mode`; the vertical modes are not laid
    out vertically)
  - [x] margins (a percentage is of the parent style's margin)
  - [x] line height (absolute and percentage)
  - [x] first line indent (`fo:text-indent`)
- [x] links
- [x] images
  - [x] internal and external references, `office:binary-data`
  - [x] svm
- [x] embedded objects (`draw:object`)
  - [x] charts (`chart:bar`, `line`, `area`, `scatter`, `circle`, `ring`),
    drawn from the chart part's own `local-table` #179
  - [ ] stacked and percentage plots, secondary axes, trend lines, data labels
  - [ ] the axis number format (a date axis shows its serial number)
  - [ ] `draw:object-ole` (an OLE blob, not ODF markup)
  - [x] anything else falls back to the `draw:image` replacement
- [x] tables
  - [x] column width, row height, table width
  - [x] cell vertical alignment, background, padding, borders
  - [x] cell / column / row repetition
  - [x] column and row spans, covered cells
- [x] drawings / shapes
  - [x] frame, group (`draw:g`), text box
  - [x] line, rect, circle, ellipse
  - [x] path, polygon, polyline, regular polygon, connector (drawn from the
    `svg:d` the producer wrote)
  - [x] measure (`draw:measure`, with its `text:measure` label)
  - [x] caption (`draw:caption`; the box, not the tail)
  - [ ] 3-D scene (`dr3d:scene`)
  - [x] custom shapes (bounding box, fill/stroke) #159
    - [x] enhanced geometry (`draw:enhanced-path`, `draw:equation`,
      `draw:modifiers`, `draw:mirror-horizontal` / `-vertical`)
    - [ ] a `draw:type` preset with no `draw:enhanced-path` (needs
      LibreOffice's preset table; every file in the corpus writes the path)
    - [ ] `draw:text-areas` (text is laid out in the whole box)
    - [ ] `draw:handle` (the interactive control points)
    - [ ] `F` / `S`: one subpath painted differently from the rest
    - [x] Fontwork (`draw:text-path`): the text in the shape's fill and
      outline, stretched after `draw:text-path-mode`; the path not drawn
    - [ ] Fontwork text on a curve, `draw:text-path-same-letter-heights`,
      and a gradient on the glyphs (its first color is used)
  - [x] graphic style: stroke width/color, fill color, vertical align, text wrap
  - [x] gradient fills (`draw:gradient`; square and rectangular drawn as an
    ellipse, an ellipsoid not turned by `draw:angle`) and hatch fills
    (`draw:hatch`, with `draw:fill-hatch-solid`)
  - [x] shadows (`draw:shadow`, its offsets, color, opacity and
    `loext:shadow-blur`)
  - [ ] the shadow of the text in a rect, ellipse or custom shape, which
    LibreOffice casts where the shape has no fill (a text box casts it)
  - [ ] `draw:gradient-step-count`, multi-color gradients
    (`loext:gradient-stop`)
  - [ ] `draw:opacity` / `draw:opacity-name`, and the dash a `draw:stroke`
    names
  - [ ] arrowheads (`draw:marker`, `draw:marker-start` / `-end`)
  - [x] transform (`draw:transform`, its operation list composed to one matrix)
  - [ ] mirror (`style:mirror`, and `draw:mirror-*` on a shape with no
    enhanced geometry)
- [x] page layout (size, orientation, margins, base direction)
- [x] page background (`style:drawing-page-properties` of the page, else of
  its master page; color, gradient, hatch, bitmap after `style:repeat`)
  - [ ] `draw:fill-image-width` / `-height`, `draw:fill-image-ref-point`, and
    bitmap fills on shapes
- [x] annotations (`office:annotation` in the text; inserted and
  removed at a point, its text edited in place; not on a cell or
  slide, no range highlight, no replies)

### Text documents (`.odt`)

- [x] headings and paragraphs
- [x] spans
- [x] bookmarks
- [x] sections (rendered as generic groups)
- [x] fields of [OpenDocument] 7: the text the producer saved, read-only;
  `text:display="none"`, hidden text saved as hidden, a page field in a
  header or footer and Impress's `<number>` show nothing
- [x] ruby (the base text, read-only; the annotation is not drawn)
- [x] table of contents / indices (rendered as generic groups)
- [x] manual page breaks (`fo:break-before`, `fo:break-after`)
- [x] headers and footers (`style:header`, `style:footer`, `-first`; not
  `-left`, nor their own margins, border and background), one per page box
- [x] a paragraph naming a master page opens a box of that page
- [ ] producer-recorded automatic breaks (`text:soft-page-break`)
- [x] listings
  - [x] bullets
  - [x] numbering (`text:list-style` levels resolved to markers: format,
    prefix / suffix, `text:display-levels`, `text:start-value`,
    `text:continue-numbering`; an item without a paragraph is not counted, a
    skipped level opens at its start, a level without a format is left out)
  - [ ] `text:list-level-style-image` (falls back to a bullet)
  - [x] `text:outline-style` (headings numbered, `Paragraph::marker`)

### Spreadsheet documents (`.ods`)

- [x] sheets
  - [x] dimensions, content range detection
  - [x] cell value types (float, boolean, date, time, string)
  - [x] cell values (`office:value`, and `table:formula` as its own string)
  - [x] shapes anchored to a sheet
  - [x] partial formula recalculation; unsupported stale results are cleared
  - [x] number formats, including dates and times
- [x] edit
  - [x] cell values (number, string, boolean, date, time, cleared)
  - [x] cell, row and column styles
  - [x] insert and delete rows and columns, updating references
  - [x] a repeated cell, by cutting the run around the position written
  - [x] a cell the file states no element for
  - [x] a cell past the last row or column
  - [ ] a formula cell, and a cell of richer markup than one plain paragraph

### Presentation documents (`.odp`)

- [x] slides (`draw:page`), slide names
  - [x] hidden slides (`presentation:visibility`)
  - [x] transitions (`smil:type` on the drawing page style: fade, pushWipe,
    barWipe, slideWipe, barnDoorWipe, zoom; any other type fades)
  - [x] builds (`anim:par` main sequence: entrance and exit of shapes and
    paragraphs; emphasis and motion paths play as nothing)
- [x] slide master page (`style:master-page`)
- [x] paging (e.g. style slides, center)

### Graphics / drawing documents (`.odg`)

- [x] pages (`draw:page`), page names
- [x] page master page
- [x] shapes (see drawings / shapes above)

## References

- https://www.openoffice.org/framework/documentation/mimetypes/mimetypes.html
- http://docs.oasis-open.org/office/v1.2/os/OpenDocument-v1.2-os-part1.html
- custom shapes: https://wiki.openoffice.org/wiki/Create_a_New_Custom_Shape_in_Source_in_File#Features_in_Detail
- AES-GCM encryption: https://www.w3.org/TR/xmlenc-core1/#sec-AES-GCM
- https://ringlord.com/odfdecrypt.html
