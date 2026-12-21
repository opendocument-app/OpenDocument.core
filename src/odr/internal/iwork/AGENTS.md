# AGENTS.md — `internal/iwork`

Read the root [`AGENTS.md`](../../../../AGENTS.md) first. This file holds the
rules of the module. [`PLAN.md`](PLAN.md) lists the open work.

A `.pages` opens as a text document (paragraphs and the tables its text
anchors), a `.key` as a presentation (the text boxes of each slide as frames),
a `.numbers` as a spreadsheet (one odr sheet per Numbers table, with the
values the app last computed). iWork '13 and later only, read-only.

## The files split by framework, not by app

One `ElementRegistry`, `Document` and `IworkFile` serve all three apps.
Apple factored the format by framework: `TSWP` text, `TSD` drawables, `TST`
tables and `TSP` packages mean the same thing in every app; only the spine
above them is per app. The parsers split along those seams: `iwork_table`
(tiles to a `TableModel`, no registry, testable as data), `iwork_text` (a
storage to elements; every recursion closes here), `iwork_parser` (the three
spines), `iwork_archive` (package, components, references), `iwork_crypto`.

The module is `iwork`, not `apple`, because `apple/` is the bindings.

## There is no spec, so a fixture is the citation

Apple never published the `.proto` schemas. Where `oldms/` cites
`[MS-XLS] §2.4.1`, this module cites a fixture and an offset. A byte layout
verified against a file in the repo is the only claim treated as fact. Field
numbers and type ids carry their citation where they are declared, mostly in
`iwork_types.hpp`.

Read `numbers-parser`, `keynote-parser`, `obriensp/iWorkFileFormat` and
`libetonyek` for facts. Copy code from none of them.

Fixtures are `test/data/input/odr-public/{pages,key,numbers}/`. Shapes no
fixture holds are built by `test/src/internal/iwork/iwork_test_util.hpp`. It
is test-only and must never grow into a writer.

## Fail soft on an unmapped type id, fail fast on broken framing

An unknown type id means Apple shipped a version we have not mapped. A reader
that throws on one cannot open next year's files, so it is skipped. An unknown
cell record version reads as an empty cell, not a wrong one.

Framing throws: overrunning lengths, short Snappy blocks, unterminated
varints, unknown identifiers, dimensions over 32 bits, non-UTF-8 text, a wrong
root type at a spine. A wrong archive under one table drawable loses that
table, not the document.

## Every declared size is the file's word

A table declaring millions of cells, a tile list naming one tile repeatedly,
or a reference list naming one object a million times are each a few bytes on
the wire. Every element and every byte of text is spent against the parse-wide
`Budget` as it is produced, so a package built to expand throws
`std::runtime_error` instead of exhausting memory. Repeats are siblings, so no
cycle check would catch them. Nesting (a cell holding a table holding a cell)
costs stack, so it is bounded by depth instead. Each table is decoded once per
parse.

## No new dependencies

- Snappy: the `.iwa` framing is Apple's own, not Snappy's stream framing.
  Only the block decoder applies.
- Protobuf: with no schemas a code generator has nothing to generate, and conan
  `protobuf` would land in the wasm, android and apple builds. Fields are read
  by number.

Both stay inside `iwork/` until a second user appears.

## `Message` views the buffer it was read from

Nested messages, strings and packed fields are `std::string_view`s into the
input. The buffer must outlive the `Message`; `Message(some_temporary())`
dangles and compiles.

## An `.iwa` is an object graph, not a tree

Objects reference each other by identifier across components, and components
decompress on demand. Component names are not file names: the locator often
carries an identifier suffix (`CalculationEngine-1732585.iwa`), so never glob
for one. Detection reads `/Index/Document.iwa` directly, the one component
whose name never carries a suffix.

## Which app wrote the package

The extension is not consulted (a caller may have lost it), and
`Properties.plist` does not name the app. Type ids are namespaced per app,
and Keynote and Numbers collide (both document archives are type 1), so an id
means something only once the app is known. Keynote writes one `Slide`
component per slide and the others none; a type-1 root without one is Numbers.

## Model decisions

- Keynote: render a slide's drawable list, not its title and body placeholder
  references. An empty placeholder is referenced but not drawn. Slides are
  numbered in presentation order. A zero size is a box that grows with its
  text, so that side of the `Rect` stays unset.
- Numbers: each table becomes its own odr sheet, `<sheet> – <table>`, because
  taking only the first would drop data. Sheet cells are found by coordinate,
  not through the child chain, as in `odf`.
- A cell value is IEEE 754 decimal128 and is formatted as a decimal, never
  through a double. `util::number::to_string_significant` is for CSS lengths
  and is the wrong tool. Only numbers report `ValueType::float_number`.
  Formats are not read, so `0.075` shows where Numbers shows `7.5%`.
- Pages: a table anchored at `U+FFFC` is emitted after its paragraph as a
  sibling, because a paragraph cannot hold a table. A table cell's rich text is
  an ordinary storage, read by the same walk as the body.
- Paragraph boundaries come from the paragraph style run table, not from `\n`.
  Pages ends a paragraph with `\n`, Keynote with `\r`; `U+2028` is a line
  break. Run tables count UTF-16 units over UTF-8 text; an index landing
  mid-character is an error.

## A password-protected package

No spec. Worked out from fixtures saved by the 15.3.1 apps, with the John the
Ripper `iwork` format and obriensp/iWorkFileFormat as starting points; each
fact is pinned by a test or fixture.

- `.iwpv2` holds the PBKDF2-HMAC-SHA1 parameters (iterations refused above
  10,000,000) and a check block, so a wrong password is known before any member
  is read. `.iwph` is the plain hint. Only NFC passwords were seen to work;
  nothing normalizes.
- Every member except `Metadata/Properties.plist` and
  `Metadata/DocumentIdentifier` is AES-128-CBC in segments, each with an
  HMAC-SHA1 keyed with the password, not the AES key. Members over 1 MiB may be
  split into 1 MiB segments; the first segment's HMAC decides.
- The member naming the app is encrypted, so before decryption the type is
  guessed from plain member names (`Slide` → Keynote, `Tables/` → Numbers,
  else Pages). A Pages document with a table may be guessed as Numbers;
  decryption reads the real type. A caller that asks for a type gets it, as
  for encrypted OOXML.
- The decrypted filesystem hides `.iwpv2` and `.iwph` from `exists`,
  `is_file` and `open`, but the file walker still lists them.

## Not read yet

Styles (so page layout is empty and every style is the default), images and
other non-table drawables, Keynote masters and notes, number formats, formulas
(a cell shows what the app last computed, as `.xls` does) and merged ranges
(a merge renders as separate cells). See [`PLAN.md`](PLAN.md).
