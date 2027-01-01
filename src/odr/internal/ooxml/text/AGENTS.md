# `.docx` (Word)

Reads `word/document.xml` into the element model, resolves styles from
`word/styles.xml`, edits and saves. Shared OOXML mechanics are in
[`../AGENTS.md`](../AGENTS.md).

## Decisions and quirks

**Lists are detected structurally**, before the tag table: a paragraph with
`w:pPr/w:numPr` is an item, nested by `w:ilvl`. A first-level item opens a new
list only where its `w:numId` shares no `w:abstractNum` with the one before:
Word's restart is a new `w:num` of the same abstract numbering, and the list
goes on through it. A list edit writes `w:numPr` and rebuilds the lists with
the parser's `link_list`, so an edited list has the parsed shape. A new item
joins a neighbour's numbering only where that shows a marker of its kind and
numbers more than headings (`w:outlineLvl`); `definitionFor` in
`document-editor/lists.ts` uses the same rule. A label edit changes the `w:lvl` of the
`w:abstractNum` and of every `w:lvlOverride` of it, since an override's
`w:lvl` wins. Levels outside 0–8 are ignored ([MS-OE376] 2.1.283); an absent
`w:start` is zero ([ECMA-376] 17.9.26).

**Numbering counts per `w:abstractNum`**, not per element, at load and after
an edit splits, merges or moves an item, so it survives interleaved lists. A
`w:startOverride` restarts only where its `w:numId` is first used, as Word
and LibreOffice count. Label expansion is shared with ODF
(`common/list_numbering`). The walk recurses through an explicit self
argument: NDK clang crashes on a recursive `this auto self` lambda.

**Page layout is the first `w:sectPr` in document order.** The model has one
layout per text root; `w:body/w:sectPr` describes the last section, not the
one the document opens with.

**Headers and footers are the first section's**, in one master page that is its
own next. The model measures a margin to the header, Word to the body, so
`w:top` splits into `w:header` and a least height. A title page without a
header of its own gets an empty one ([ECMA-376] 17.10.6), and `PAGE` results
are cleared, as one header stands for every page. The parts are not saved, so
their elements are not editable.

**Styles**: the `w:basedOn` chain is flattened once per style; the element
cascade (`docDefaults` → style → direct properties, plus the paragraph-mark
`w:rPr`) is computed on demand. A `w:tblStyle` contributes its whole resolved
style, so its paragraph and text properties reach the cells.

**Theme fonts**: the theme part comes from the `theme` relationship, not a
fixed path. A resolvable `asciiTheme`/`hAnsiTheme` wins over the literal name
in the same `rFonts` ([MS-OI29500] 2.1.88, note e). The model has one face per
run: ASCII first, HAnsi as fallback.

**Table borders are lowered onto cells**, because css cannot draw an inside
rule from the `<table>`. Each edge resolves cell `w:tcBorders`, then the
neighbour's opposite edge, then `w:tblBorders`, and only the leading cell
emits a shared edge, so a rule is drawn once. Where two cells conflict, the
leading cell wins; Word picks the heavier.

**An anchored drawing stays in the text flow** (`at_paragraph` whatever
`relativeFrom` says), because css only wraps text around an in-flow box. A
page-relative offset is dropped.

**`w:contextualSpacing`** is decided per paragraph against the `w:pStyle`
of its `w:p` siblings, and the flag is kept apart from the resolved style so
an inherited one is seen.

**Writing properties**: `CT_RPr` and `CT_PPr` are sequences Word enforces,
so each written property goes at its rank (`run_property_order`,
`paragraph_property_order`) and replaces an existing one whole. A highlight is
`w:highlight` for the sixteen named colours and `w:shd` otherwise; the reader
takes `w:shd` only where no highlight names a colour ([ECMA-376] 17.3.2.32).
Justified is `both` ([ECMA-376] 17.18.44); the reader also accepts `justify`.
`w:t` with spaces needs `xml:space="preserve"`.

## Features

- [x] read: paragraphs, headings, runs, line breaks, tabs, hyperlinks,
  bookmarks, tables (`w:gridSpan`, `w:vMerge`), images, comments;
  `w:sdt`, `w:customXml`, `w:smartTag`, `w:fldSimple`, `w:ins`, `w:moveTo`,
  `w:bdo` and `w:dir` as groups; `w:del` and `w:moveFrom` are not shown
- [x] lists: bullets and numbering (`w:numFmt`, `w:lvlText`, `w:start`,
  `w:lvlOverride`, `w:numStyleLink`)
- [x] text style: font family (literal and Latin theme), embedded `.odttf`
  fonts, size, bold, italic, underline, strike, colour, highlight and
  `w:shd`, shadow, superscript and subscript (`w:vertAlign`)
- [x] paragraph style: alignment (`start`/`end` stay direction-relative),
  `w:bidi`, indentation, margins, line height, `w:contextualSpacing`
- [x] tables: width, `w:tblLayout`, vertical alignment, borders, row height
  (as a minimum), `w:tblStyle`
- [x] page layout (`w:sectPr`: size, orientation, margins), headers and footers
  with `w:titlePg`
- [x] floating drawings: offsets, `wp:align` side, wrap modes, `behindDoc`
- [x] edit: text, text and paragraph style, lists, insert text, split and
  merge paragraphs, remove elements, comment insert/remove/edit
- [x] save, with or without a password

## Open work

- Lists: a `w:numPr` inherited through `w:pStyle`; picture bullets
  (`w:lvlPicBulletId`); `w:lvlOverride` beyond `w:startOverride` and a
  replacement `w:lvl`. Symbol-font bullets map through a small table.
- A first-line indent (`w:firstLine`, `w:hanging`) is not rendered; the page
  has it in `data-odr-first-line`, for undo.
- Fonts: East Asian and complex-script theme faces, supplemental script
  fonts, `w:themeFontLang`.
- Paragraph spacing: `w:beforeLines`/`w:afterLines`, autospacing.
  `w:lineRule="atLeast"` renders as a fixed height; a true minimum needs a
  second field on the public `ParagraphStyle`.
- Styles: `w:default="1"`; `w:tcW` (read and dropped, it fights the column
  width); `w:tblStylePr` conditional formats; `w:hRule="exact"`; Word's
  heavier-border rule.
- One page layout, header and footer per section; `w:evenAndOddHeaders`.
- Drawings: page-relative origin, `wp:positionV` alignment,
  `relativeHeight` stacking; shapes other than freeforms in an RGB color
  without text.
- Comment ranges and replies.
- `append_text` accepts paragraphs, spans and links only.
