# `.ppt` (PowerPoint): design and open work

Shared `oldms/` conventions are in [`../AGENTS.md`](../AGENTS.md).

**Scope.** Each slide's text in positioned text boxes, direct character
formatting (font, size, bold, italic, underline, color), and JPEG and PNG
pictures of slide shapes. No paragraph styles, no master-inherited
formatting or pictures, no master or notes pages, charts, tables or
animations.

**Specs.** `[MS-PPT]`, `[MS-ODRAW]` (Office Art records), `[MS-CFB]`. The
tree is `root → slide → frame → paragraph → span → text`, with
`line_break` (`0x0B`) between spans.

## Decisions and gotchas

- **Slides resolve only through the persist directory.** `CurrentUserAtom`,
  then the `UserEditAtom` chain newest first (newest offset per id wins),
  then the live `DocumentContainer`, then the slide list in presentation
  order. No scan fallback: stream order is not presentation order in an
  incrementally saved file, and a scan can find a stale container. Only a
  missing slide list (optional, §2.4.1) yields no slides.
- **Slide text lives in two places.** The `SlideContainer`'s
  `ClientTextbox` records are authoritative. The outline
  (`SlideListWithText`, §2.4.14.3) is optional and LibreOffice leaves it
  empty, but PowerPoint placeholders often hold an `OutlineTextRefAtom`
  (§2.9.78) that indexes the i-th outline text block. Inline text wins.
- **`SlideListWithText` recInstance** selects the list: `0` slides, `1`
  masters, `2` notes.
- **Top-level shapes only**: the root group's direct children plus the
  drawing's optional loose shape. The first shape of the root group is the
  group itself and is dropped. Anchors are master units (1/576 inch); an
  `OfficeArtClientAnchor` is 8 bytes (`SmallRectStruct`) or 16
  (`RectStruct`), field order top, left, right, bottom.
- **Character runs** come from the `StyleTextPropAtom` after each text atom.
  Its paragraph runs come first and must be skipped field by field
  (`TextPFException` has variable `tabStops`). Runs count UTF-16 units and
  cover one implicit final paragraph mark. Style index 0 is 18pt, standing in
  for the unread master styles. Only explicit sRGB colors (index `0xFE`) are
  used.
- **Fonts** come from the `FontCollection` in `RT_Environment`, indexed by
  `FontEntityAtom.recInstance`; read before any style is resolved.
- **Pictures** go through the BLIP store: `pib` (picture shape) or
  `fillBlip` (picture fill, how LibreOffice places pictures), `pib` wins, a
  one-based index into the `OfficeArtBStoreContainer`. A shape flagged
  `fBackground` gets a full-slide anchor if it has none and is moved first
  so it renders underneath.
- **Slide size** is the `DocumentAtom`'s, else 10in by 7.5in.
- **Fail early** on any record that overruns its container, a missing
  required child or stream, a looping `UserEditAtom` chain, or an
  unresolved persist reference. Text-container recursion stops at 1024
  levels. Unknown children, nested groups and shapes without an anchor pass
  through.
- **Decryption** ([MS-PPT] 2.3.7). The spec allows RC4 CryptoAPI only.
  `UserEditAtom`, `PersistDirectoryAtom` and the
  `CryptSession10Container` are plain; every other persist object restarts
  RC4 with its persist id as block number, header included. Overlapping
  objects are refused, which bounds the work. The Pictures stream restarts at
  block 0 for each field of a record; the spec does not list the fields, so
  they follow Apache POI's `HSLFSlideShowEncrypted` and only POI-made files
  test them. PowerPoint's default password is not tried: no fixture has it.

## Open work

- Nested groups: map each child anchor through the group's `OfficeArtFSPGR`
  rect, composing down the nesting.
- Inherited anchors: placeholders without an anchor take their geometry from
  the master's placeholder (`OfficeArtClientData.placeholderAtom`).
- Master-inherited formatting (`TxMasterStyleAtom`) and scheme colors
  (index below `0xFE`).
- Pictures: WMF, EMF, PICT, DIB (needs a synthesized BMP header) and TIFF are
  skipped. Master-slide pictures are not rendered; LibreOffice photo decks put
  each photo on a per-slide master.
- Auto-field metacharacters (`RT_*MetaCharAtom`: slide number, date,
  header, footer) are ignored.
- No fixture uses `OutlineTextRefAtom`; one authored in PowerPoint is needed.
