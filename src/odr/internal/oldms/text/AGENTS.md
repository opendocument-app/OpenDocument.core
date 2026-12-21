# `.doc` (Word): design and open work

Shared `oldms/` conventions are in [`../AGENTS.md`](../AGENTS.md).

**Scope.** The main body's text as paragraphs, line breaks and page breaks;
character formatting (font, size, bold, italic, underline, strike, color,
highlight) and paragraph formatting (alignment, indents, spacing, line
height, break before), each from the paragraph's style plus direct
formatting; the first section's page size and margins. Fields show their
result text. Nothing else.

**Spec path.** `[MS-DOC]` *Retrieving Text* (§2.4.1), *Direct Paragraph
Formatting* (§2.4.6.1), *Direct Character Formatting* (§2.4.6.2),
*Determining Properties of a Style* (§2.4.6.5). The tree is
`root → paragraph → span → text`, plus `line_break` and `page_break`.

## Decisions and gotchas

- **Main body via `ccpText`.** `/WordDocument` interleaves the body with
  headers, notes and annotations; the `ccp*` counts partition the CP space.
  The parser clamps each piece to the remaining `ccpText` budget.
- **The FIB is self-describing.** Every array is bounded by its count
  (`csw`, `cslw`, `cbRgFcLcb`, `cswNew`). Only the `FibRgFcLcb97` prefix
  is read; a shorter block zero-fills, a longer one is skipped. `nFibNew`
  overrides `nFib`.
- **Compressed pieces** (`fCompressed == 1`) are one byte per CP at `fc/2`;
  `0x82` to `0x9F` remap per §2.9.73, every other byte is `U+00xx`.
- **Runs are keyed by stream offset (fc), not CP.** A paragraph's PAPX is the
  run holding the fc of its paragraph mark. A run boundary inside a 2-byte CP
  is pushed past it.
- **Styles.** A paragraph style (`stk` 1) is its UpxPapx and UpxChpx over its
  `istdBase` chain, bottoming out at 10pt in `Stshif.ftcAsci`. An istd that
  names no paragraph style is Normal. Index 0 of the registry is Normal
  without direct formatting.
- **Irregular SPRM sizes.** `sprmTDefTable` has a u16 size and
  `sprmPChgTabs` uses size 255 (§2.6.2).
- **Toggle operands** (§2.9.327): `0x80` takes the style's value, `0x81` its
  opposite.
- **Colors.** `sprmCIco` and `sprmCHighlight` index the `Ico` palette
  (§2.9.119). The spec's table repeats `0x0C` for `0x0D`; `0x0D` is dark red
  (`0x800000`).
- **Units.** Twips, rendered in inches like DOCX. `sprmPDyaLine` in 240ths of
  a line becomes a percentage. Justification 3 and up is justify.
- **Page layout** is the first section's `Sepx` over the §2.6.4 defaults
  (US Letter, 1.25in sides, 1in top and bottom). A negative top or bottom
  margin counts by its size.
- **Fail early on the text, tolerate the layout.** The FIB, piece table, text
  and CHPX throw on malformed input. The style sheet, PAPX and sections only
  refine the layout: where one throws, the defaults stand in and the text
  still opens (`wvware-cand4.doc` has a PapxFkp with a garbage boundary).
- **Fields** (§2.8.25): `0x13` / `0x14` / `0x15`; the instruction is hidden,
  the result shown, the separator is optional, and nesting persists across
  runs and paragraphs. `0x1E` becomes `-`; `0x09` is kept; other controls
  below `0x20` are dropped.
- **Decryption** ([MS-DOC] 2.2.6). The RC4 header is the first `lKey` bytes
  of the Table stream. The key changes every 512 bytes from each stream's
  start. The first 68 bytes of WordDocument stay plain; the Data stream is
  encrypted from its start but no fixture has one.

## Open work

- Formatting: `Pcd.Prm` piece modifiers (§2.9.214 to 216, from incremental
  saves); character styles (`sprmCIstd`, `stk` 2); auto spacing
  (`sprmPFDyaBeforeAuto` / `AfterAuto`) takes the value next to the flag
  as is; columns and sections after the first.
- Coverage: headers, footers, footnotes, endnotes, comments and text boxes
  (their own CP ranges after the body); tables (cell text renders as plain
  paragraphs; rebuild from `sprmPFInTable` / `sprmPTtp`); images, OLE and
  drawings (`PlcfSpa`, Office Art).
- XOR obfuscation ([MS-OFFCRYPTO] 2.3.7.4 to 2.3.7.6) throws
  `MsUnsupportedCryptoAlgorithm`; no fixture has it.
- No focused test of `page_break` emission.
