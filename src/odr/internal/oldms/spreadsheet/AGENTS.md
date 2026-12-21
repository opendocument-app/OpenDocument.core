# `.xls` (Excel, BIFF8): design and open work

Shared `oldms/` conventions are in [`../AGENTS.md`](../AGENTS.md).

**Scope.** The cell text of every worksheet, with font formatting and fill
color per cell. Every value is a display string. No number or date formats,
merged cells, borders, drawings or charts.

**Specs.** `[MS-XLS]` and `[MS-CFB]`. The tree is
`sheet → sheet_cell → paragraph → text`, one `sheet_cell` per non-empty cell.

## Decisions and gotchas

- **Pre-rendered text, not typed values.** Every value (SST and inline
  strings, `RK`, `MulRk`, `Number`, `BoolErr`, cached `Formula` results)
  becomes its display string and `ValueType::string`. Typed values wait on
  the number-format chain. A string formula result is the next `String`
  record.
- **Numbers** use locale-independent `fmt` with 15 significant digits, close
  to Excel's General. RK (§2.5.217): bit 0 divides by 100, bit 1 selects a
  30-bit integer over the high 30 bits of a double.
- **Cells hang off their sheet by `parent_id` only**, as in
  `ooxml/spreadsheet`; lookup is the sheet's `(column, row)` map.
- **`CONTINUE`.** A record body is capped at 8224 bytes, so the SST spills
  into `Continue` records, possibly mid-string. `BiffReader` hops into them
  transparently, and character data re-reads a flags byte at each hop
  (§2.5.293): the encoding can switch at the boundary.
- **Nested substreams are skipped.** An embedded chart is a whole `BOF` to
  `EOF` substream inside the worksheet, and its data cache holds
  `Dimensions` and cell records that would replace the sheet's. The parser
  reads records only at depth 1, and a chart's `EOF` must not end the sheet
  (`MergeCells` and others follow the drawings, §2.1.7.20.5).
- **Fail early** on a missing or non-BIFF8 `BOF` (`vers != 0x0600`), a
  missing `CONTINUE`, an out-of-range SST index, a malformed `MulRk`, a
  truncated record. **Pass through**, as LibreOffice does: cells outside the
  grid are dropped, `Dimensions` is clamped, `MulRk` takes its count from
  the body size, a stream ending without `EOF` ends the substream.
- **Styles** resolve once per XF in the `StyleRegistry`; a cell keeps its
  `ixfe`. `FontIndex` 4 does not exist (§2.5.129): below 4 is zero-based,
  above is one-based. `Icv` colors (§2.5.161): `0x08` to `0x3F` index the
  `Palette` record or the default palette; `0x40`, `0x41` and `0x7FFF` are
  automatic and stay unset. Every fill pattern renders as its foreground
  color. A `dyHeight` of 0 leaves the size unset.
- **Decryption** ([MS-XLS] 2.2.10). `FilePass` selects XOR (type 0) or RC4
  (1). Record headers stay plain, and so do the bodies of `BOF`, `FilePass`,
  `UsrExcl`, `FileLock`, `InterfaceHdr`, `RRDInfo`, `RRDHead` and
  `BoundSheet8.lbPlyPos`. RC4 rekeys every 1024 bytes. XOR starts each record
  at the array index where its encrypted bytes end, plus 4 for `BoundSheet8`,
  as msoffcrypto-tool does; the XOR fixture's sheet name needs the 4. Only
  `/Workbook` is decrypted.

## Open work

- Number and date formats: `XF.ifmt` names a built-in format ([MS-XLS]
  2.4.126) or a `Format` record. The shared parser and formatter are in
  [`number_format/`](../../number_format/). Dates are serials from
  1899-12-31, or 1904 with `Date1904`. Today a date shows its serial.
- Typed cell values (number, boolean, date) instead of strings.
- Merged cells (`MergeCells`), borders and alignment from `XF`, column
  widths (`ColInfo`), row heights (`Row`), hidden rows and columns.
- `Blank` and `MulBlank` are skipped, so a fill on an empty cell is lost.
- `RString` cells are skipped.
- BIFF5 and BIFF7 throw (no SST, inline `Label` strings).
- Drawings, charts and images.
