# December 2026 PR follow-up audit

Reviewed on 2026-12-16. Base: `origin/main` at
`556eaac7acbe0dcb3d9c161cb596cb93dc51f74b` (#1595).
The working branch was created from that freshly fetched commit.

## Scope and verdict

The inventory below contains the 180 PRs merged from December 2 through
December 16, inclusive, returned by GitHub at the start of this review. Every
PR's stated scope was screened; implementation review concentrated on the
shared editing machinery, sheet formula bookkeeping, PDF recovery and image
handling, archive/deflate boundaries, HTML output and workflow gates. This is
not a line-by-line certification of all 180 diffs. Tests exercise current main
plus these changes, not every historical intermediate commit.

Most goals describe a concrete input or user action and an observable result.
The registry/adapter architecture, shared formula model and shared native/page
transform implementation remain appropriate. The principal weakness is the
integration contract: a feature can work in an engine or browser fixture while
its capabilities, replay, undo or saved representation disagree. Two such
remaining defects are fixed here.

The earlier audits (#1463, #1568 and #1595) matter: many defects in the original
feature PRs have already been repaired. Their findings are not new discoveries
of this review. In particular, #1595 explicitly listed both editing defects
fixed here. This review reproduced them and adds regression coverage.

## Fixed here

### Cross-sheet structural edits could overwrite correctly moved formulas

A formula on `one` reading `two!A1+B1` kept that spelling after inserting a
row above A1 on `two`. Native replay correctly moved the reference, but opening
and editing the formula in the page could send the old spelling back.

Each editor now consumes its own writes plus row/column moves from every sheet,
in shared history order. Internal move records name the affected sheet; they
do not move the dependent cell's own coordinates or unqualified references.
Formula state is captured before changing the grid, and all editors repaint
after structural changes, undo and redo. The coordinator also shares the
existing repaint loops for remote edits, rollback and commit.

The new `formula-sheets.html` checks opening an editor after a foreign move,
editing before and after commit, row/column moves, deletion to `#REF!`, undo,
redo, and unchanged wire operations. The initial fixture failed six checks on
the original script. Cross-sheet **value evaluation** remains deferred to
native save; this change repairs reference movement, not that larger feature.

### Unmerge could restore text into the wrong saved paragraph

Remove leading runs from the second paragraph, merge it into the first,
unmerge, then restore the runs. The element registry showed the right text,
but reopening the saved ODT, DOCX or PPTX put the restored text in the first
paragraph. The XML removal markers had stayed on the wrong side of the cut.

Unmerge now uses each marker's parked parent to return leading markers to the
restored paragraph. Adjacent markers belonging to the preceding paragraph stay
there. A const iterator on `SideTable` permits this lookup without another
persistent reverse index. It scans parked markers only at this boundary.

Regression tests compare both live paragraphs and save/reopen results, repeat
the sequence, and include removals from both paragraphs and an empty first
paragraph. Before the fix, the original save/reopen case failed for all three
formats even though the live model passed.

### The text-clip browser test could miss the initial redraw

The fixture installed its mutation observer after loading `viewport.js`.
`document.fonts.ready` could already have triggered the redraw. Install the
observer first. The initial check failed in Chrome before this test-only
change and all three checks pass afterward. Production redraw logic is intact.

## Assessment by feature family

| PRs / area | Goal and implementation assessment | Remaining boundary |
|---|---|---|
| #1410–#1418, #1460, #1467: collaboration and presence | Streaming, presence and durable created IDs have distinct goals. Shared sent-edit bookkeeping and transform code reduce duplication. Current text, sheet and plaintext fixtures pass. | Remote caret preservation, slide collaboration and rollback limits below. |
| #1420–#1423: blocks and read-aloud | Extracting block traversal is a useful separation. Host speech and page highlighting are separate responsibilities; the format capability docs clarify the contract. | Browser fixtures do not validate a platform's speech engine. |
| #1424–#1429: PDF inspection and bindings | Incremental additions expose objects, pages, resources and content through one document lifetime. The scope is inspection, not a second renderer. | Native coverage cannot establish completeness of every binding. |
| #1432–#1443, #1592: dependencies and CI | Dependency replacement and success-only aggregate gates have concrete outcomes. Archive and compression ownership is clearer after #1595 removed dead stream wrappers. | Runner/device matrix and package publication need CI; the local build had stale mixed dependency paths. |
| #1444, #1449–#1451, #1468: sheets | Grid extent, recalculation and structure each have clear goals. Chronological shared edit history is essential and worth keeping. | Cross-sheet formula movement is fixed here; cross-sheet value evaluation remains incomplete in the page. |
| #1453–#1456, #1466, #1469–#1471, #1480: detection and archives | Byte-authorized detection with a filename hint is coherent. Central file-type metadata avoids per-binding MIME tables. Narrow libarchive format support is intentional. | Whole-file buffering and very large archives still deserve resource-budget tests. |
| #1441, #1473–#1479, #1577, #1581: WebView compatibility | These are specific compatibility fixes with named browser limitations, not arbitrary exceptions. #1475 was reverted; #1477 states the actual fallback. | Modern Chrome with removed APIs does not replace a real old WebView or WebKit run. |
| #1486–#1489: image descriptions | Accessibility goal is sound. #1486 described an error handler whose actual repair required #1487; #1489 separately introduced author descriptions. | Review the shipped sequence, not the first PR's prose alone. |
| #1491–#1521: PDF robustness and performance | Lenient reading is appropriate when accompanied by diagnostics and bounded recovery. Shared clips, font programs and sample conversion target real repeated work. Native focused suites exercise the current behavior. | Full corpus rendering, malformed-input fuzzing and visual fidelity are separate checks; recovery success is not proof of fidelity. |
| #1525–#1546: text/list/object editing | Small gesture goals are clear, but native editing, browser gestures and bindings landed in separate PRs. Shared XML editing avoids three independent implementations. | Merge/unmerge serialization is fixed here; list undo and continuation styles still need work. |
| #1547–#1554: comments, pagination, stamps and PDF arrangement | Explicit subset and incremental PDF writer constraints are sensible. Current browser checks exercise comments and page arrangements. | Remote mutation, selection preservation and saved-file checks must accompany new gestures. |
| #1555–#1557: Markdown editing | Preserving untouched source is a well-defined objective. The later audits repaired lossy edge cases. | #1556's editable document was still advertised as non-editable until #1572 fixed the capability table. |
| #1558–#1566: fonts and presentation | Font-source ordering and host fallback are useful API boundaries. Moving generic font data out of HTML in #1568 corrected ownership. | Staged placeholder support needs explicit scope, and visual transitions/builds need device testing. |
| #1569–#1594: layout and host APIs | Most changes have narrow triggers and focused fixtures. Position restoration across pagination has real-layout coverage. | `viewport.js` now combines several responsibilities; positions need a less ambiguous representation. |
| Reference updates and documentation | Necessary maintenance, with reference diffs reviewed in earlier audit PRs. | Accepting a new snapshot is evidence only when its differences have an explanation. |

## Prioritized follow-up work

These are retained risks and design work, not silently certified as fixed.
Items identified by #1595 are attributed below; they were not all independently
reproduced in this follow-up.

1. **P1: collaboration contract.** #1595 reports local caret movement after
   remote edits, accepted slide connections that disconnect on remote slide
   changes, and disconnect after a refused removal. Either implement each
   advertised operation end to end or reject the unsupported capability at
   connection time. Acceptance: two pages converge, preserve the local caret,
   and can continue after a refused transaction, with saved native replay.
2. **P1: rollback atomicity.** #1568 documents that inverse replay cannot undo
   every incidental engine mutation. Keep session invalidation on failed
   rollback. Introduce a preparation phase or a mutation journal per engine
   before promising atomic transactions. Inject a failure at each mutation
   stage and compare model, package parts and restored IDs.
3. **P1: unknown transform operations.** `try_transform` still passes inputs
   into the pair transformer without an operation capability check; unknown
   operations can survive unchanged. Explicitly reject unsupported operation
   names on both sides, including an empty opposite transaction. A newly
   replayable operation must not automatically become transformable. Add
   convergence tests for each supported pair and version negotiation tests.
4. **P2: list undo.** #1595 reports refused DOCX/PPTX undo and lost restarts.
   Preserve the full prior list state in the inverse, including restart and
   inherited level defaults. Test toggle, restart, split, merge and undo across
   native replay, browser state and a reopened file for each editable format.
5. **P2: ODT continuation styles.** #1595 reports Enter repeating a page break
   inherited from the starting paragraph. Define continuation-style behavior
   for direct and named styles, master pages and list items before removing
   individual attributes. Undo must restore the original style identity.
6. **P2: resource paths versus URLs.** #1595 reports filename links with `#`
   or `%` being misinterpreted. Separate filesystem-derived URLs from custom
   locator URLs before encoding; blind encoding can corrupt a host's already
   encoded URL. Cover spaces, non-ASCII, `%`, `#`, relative paths and queries.
7. **P2: sheet evaluation.** After this fix, a foreign row/column move updates
   references, but foreign value writes still do not recalculate dependent
   formulas in the page. Share a workbook evaluator/dependency source or mark
   all affected dependents stale. Test ordinary and 3D references, removal and
   reuse of sheet names, and unloaded rows.
8. **P2: repeatable browser gate.** Promote a bounded set of existing fixture
   pages and native replay checks into CI. Wait for each fixture's documented
   completion signal; a fixed delay can report a partial suite as successful.
   Keep actual WebKit and supported Android WebView runs as a separate matrix.
9. **P3: smaller browser modules.** Extract cohesive selection/position,
   transaction/history and gesture helpers from `document.js`; separate
   viewport geometry, page navigation and text-clip refresh from `viewport.js`.
   Preserve public APIs and measured load behavior. Do one responsibility per
   PR with its existing tests, not a broad mechanical rewrite.
10. **P3: explicit contracts.** Replace the overloaded null-run position with
    tagged position variants at the boundary. Add a capability conformance
    table/test across C++, Python, Java, Swift and wasm so a new native feature
    cannot silently miss advertised bindings or file-type metadata.

## Validation

Results are recorded for this branch below. The two skipped editing tests
cover ODS removed-sheet references and 3D endpoint contraction; they are
existing unsupported cases. No full corpus, platform binding rebuild, physical
WebView, WebKit or office-application round trip was run for this follow-up.

The configured native build initially selected Homebrew md4c/fmt, whose shared
include directory shadowed Conan's JPEG headers: header ABI 80 versus linked
library ABI 62. Five JPEG tests failed. Repointing those two package directories
to the existing Conan-generated CMake configs corrects the local build; no
production JPEG change is justified by that environment failure.

- `odr_test`: 1,154 passed, two skipped, across 55 selected suites. Includes
  editing/replay/transform/session/structure/recalculation, PDF unit tests,
  Markdown, detection, archives, compression, encoding, crypto and selected
  HTML suites. Excludes corpus sweeps.
- Chrome: 1,787 checks passed across 57 fixture pages, including sheets,
  text/plaintext editing, collaboration/presence, pagination, positions,
  viewport, read-aloud, annotations and host bridges. Affected fixtures were
  rerun after the final edits. Formula and collaboration fixtures were rerun
  with `odr_page_wasm` freshly built from this branch. This local module uses
  the available wasm-exceptions toolchain; it does not validate the release
  module's older-WebView compatibility.
- `scripts/format` with clang-format 18, JavaScript syntax and
  `git diff --check`.

Native reproduction command (run from `cmake-build-relwithdebinfo`):

```sh
./test/odr_test --gtest_filter='DocumentEdit.*:EditTransform.*:EditReplay.*:HtmlEditSession.*:DocumentStructure/*:SheetRecalculation.*:Pdf*:DocumentParser.*:FileParser.*:ReadStream.*:CffFontTest.*:SfntFont.*:Deflate.*:CfbArchive.*:LibarchiveArchive.*:CryptoUtil.*:TextEncoding.*:Markdown*:magic.*:DocumentList.*:html_common.*:html_document_style.*:HtmlFontFaces.*:HtmlPresentation.*:HtmlExport.*:Text.*:-*corpus*'
```

Browser fixture setup and completion conventions are in each
`test/browser/*/README.md`; `sheet/formula-sheets.html` needs `odr-page.js`.

## PR inventory

This is the scope inventory, not 180 independent correctness approvals.
Family assessments and validation depth are stated above. Goals were read from
the PR descriptions; later fixes and explicit remaining limitations take
precedence over a historical claim of completion.

| PR | Merged (UTC) | Stated goal |
|---|---|---|
| [#1409](https://github.com/opendocument-app/OpenDocument.core/pull/1409) | 2026-12-02 | fix(test): name the parsed style before iterating its keys |
| [#1410](https://github.com/opendocument-app/OpenDocument.core/pull/1410) | 2026-12-02 | feat(html): a connected page keeps its edits when another's arrive |
| [#1411](https://github.com/opendocument-app/OpenDocument.core/pull/1411) | 2026-12-02 | feat(html): sheet and plain-text pages stream their edits |
| [#1412](https://github.com/opendocument-app/OpenDocument.core/pull/1412) | 2026-12-02 | feat(document): a removed xlsx sheet and pptx slide come back |
| [#1413](https://github.com/opendocument-app/OpenDocument.core/pull/1413) | 2026-12-02 | test(browser): an edit corpus of real gestures, replayed through core |
| [#1414](https://github.com/opendocument-app/OpenDocument.core/pull/1414) | 2026-12-02 | feat(html): a connected page shows where the others are |
| [#1415](https://github.com/opendocument-app/OpenDocument.core/pull/1415) | 2026-12-02 | feat(html): presence for pictures and plain-text pages |
| [#1416](https://github.com/opendocument-app/OpenDocument.core/pull/1416) | 2026-12-02 | feat(html): presence on sheets and slides |
| [#1417](https://github.com/opendocument-app/OpenDocument.core/pull/1417) | 2026-12-02 | feat(html): mark the others' selections out of view on the edge |
| [#1418](https://github.com/opendocument-app/OpenDocument.core/pull/1418) | 2026-12-02 | fix(html): marks redraw when a single-page layout shows another page |
| [#1419](https://github.com/opendocument-app/OpenDocument.core/pull/1419) | 2026-12-02 | fix(test): count the slides a presentation marks, not the script naming the attribute |
| [#1420](https://github.com/opendocument-app/OpenDocument.core/pull/1420) | 2026-12-02 | refactor(html): the walk over a page's blocks moves out of search |
| [#1421](https://github.com/opendocument-app/OpenDocument.core/pull/1421) | 2026-12-02 | feat(html): a page says what a host's voice reads next |
| [#1422](https://github.com/opendocument-app/OpenDocument.core/pull/1422) | 2026-12-02 | feat(html): the page highlights where the voice is, and follows it |
| [#1423](https://github.com/opendocument-app/OpenDocument.core/pull/1423) | 2026-12-02 | feat(html): read-aloud reads a workbook a sheet at a time, a presentation a slide |
| [#1424](https://github.com/opendocument-app/OpenDocument.core/pull/1424) | 2026-12-03 | feat(pdf): a public pdf document and its objects |
| [#1425](https://github.com/opendocument-app/OpenDocument.core/pull/1425) | 2026-12-03 | feat(pdf): pages and annotations of a public pdf document |
| [#1426](https://github.com/opendocument-app/OpenDocument.core/pull/1426) | 2026-12-03 | feat(pdf): fonts and images of a public pdf document |
| [#1427](https://github.com/opendocument-app/OpenDocument.core/pull/1427) | 2026-12-03 | feat(pdf): the content of a public pdf page |
| [#1428](https://github.com/opendocument-app/OpenDocument.core/pull/1428) | 2026-12-03 | fix(test): look for a shadow in the page's markup, not its scripts |
| [#1429](https://github.com/opendocument-app/OpenDocument.core/pull/1429) | 2026-12-03 | feat(bindings): the pdf document view in pyodr, Java, Swift and npm |
| [#1430](https://github.com/opendocument-app/OpenDocument.core/pull/1430) | 2026-12-03 | docs(changelog): tidy Unreleased before the cut |
| [#1431](https://github.com/opendocument-app/OpenDocument.core/pull/1431) | 2026-12-03 | test: advance the reference outputs to main |
| [#1432](https://github.com/opendocument-app/OpenDocument.core/pull/1432) | 2026-12-03 | ci: build on the newest runner images and compilers |
| [#1433](https://github.com/opendocument-app/OpenDocument.core/pull/1433) | 2026-12-03 | refactor: deflate and zip wrap miniz, and nothing else includes it |
| [#1434](https://github.com/opendocument-app/OpenDocument.core/pull/1434) | 2026-12-03 | feat(crypto): botan 3 replaces crypto++ |
| [#1435](https://github.com/opendocument-app/OpenDocument.core/pull/1435) | 2026-12-03 | ci: windows builds on windows-2025 with visual studio 2026 |
| [#1436](https://github.com/opendocument-app/OpenDocument.core/pull/1436) | 2026-12-03 | ci: one required check per workflow |
| [#1437](https://github.com/opendocument-app/OpenDocument.core/pull/1437) | 2026-12-03 | chore: keep the stream TODO only where streaming would pay |
| [#1438](https://github.com/opendocument-app/OpenDocument.core/pull/1438) | 2026-12-03 | docs: translate_text says which types can be read aloud |
| [#1439](https://github.com/opendocument-app/OpenDocument.core/pull/1439) | 2026-12-03 | docs: read-aloud asks the open file for its capabilities |
| [#1440](https://github.com/opendocument-app/OpenDocument.core/pull/1440) | 2026-12-03 | feat(encoding): detect text encodings without uchardet |
| [#1441](https://github.com/opendocument-app/OpenDocument.core/pull/1441) | 2026-12-03 | fix(html): pagination works in WebViews before 86 |
| [#1442](https://github.com/opendocument-app/OpenDocument.core/pull/1442) | 2026-12-03 | fix(html): read-aloud skips a sheet's empty grid and no title |
| [#1443](https://github.com/opendocument-app/OpenDocument.core/pull/1443) | 2026-12-03 | ci: required checks pass only when every job succeeded |
| [#1444](https://github.com/opendocument-app/OpenDocument.core/pull/1444) | 2026-12-03 | feat(html): an ods sheet draws the grid up to the format's maximum |
| [#1445](https://github.com/opendocument-app/OpenDocument.core/pull/1445) | 2026-12-03 | test: advance the reference outputs to main |
| [#1446](https://github.com/opendocument-app/OpenDocument.core/pull/1446) | 2026-12-03 | fix(html): a fragment link stays in its document |
| [#1447](https://github.com/opendocument-app/OpenDocument.core/pull/1447) | 2026-12-03 | feat(html): slide gestures take the current page, a text box a default place |
| [#1448](https://github.com/opendocument-app/OpenDocument.core/pull/1448) | 2026-12-03 | feat(html): a page says which gestures it takes, and reports the pdf tool |
| [#1449](https://github.com/opendocument-app/OpenDocument.core/pull/1449) | 2026-12-03 | feat(html): a render computes the formulas an edit left stale |
| [#1450](https://github.com/opendocument-app/OpenDocument.core/pull/1450) | 2026-12-03 | feat(html): a workbook's page inserts, removes and moves sheets |
| [#1451](https://github.com/opendocument-app/OpenDocument.core/pull/1451) | 2026-12-03 | fix: an editable workbook render leaves the document alone |
| [#1452](https://github.com/opendocument-app/OpenDocument.core/pull/1452) | 2026-12-03 | refactor(html): shorter slide and link gestures, current docs |
| [#1453](https://github.com/opendocument-app/OpenDocument.core/pull/1453) | 2026-12-03 | feat: more MIME names for doc, xls and ppt, found in any case |
| [#1454](https://github.com/opendocument-app/OpenDocument.core/pull/1454) | 2026-12-03 | feat(jni): an exception class for a denied server socket |
| [#1455](https://github.com/opendocument-app/OpenDocument.core/pull/1455) | 2026-12-03 | feat(html): a page answers the document's colours |
| [#1456](https://github.com/opendocument-app/OpenDocument.core/pull/1456) | 2026-12-04 | feat: a file name for detection, and pdfs with data before their header |
| [#1457](https://github.com/opendocument-app/OpenDocument.core/pull/1457) | 2026-12-04 | fix(html): the page follows the caret while typing |
| [#1458](https://github.com/opendocument-app/OpenDocument.core/pull/1458) | 2026-12-04 | feat(html): a page states its document's language |
| [#1459](https://github.com/opendocument-app/OpenDocument.core/pull/1459) | 2026-12-04 | feat(html): redo for pdf marks |
| [#1460](https://github.com/opendocument-app/OpenDocument.core/pull/1460) | 2026-12-04 | feat: the edit session in Java and Swift |
| [#1461](https://github.com/opendocument-app/OpenDocument.core/pull/1461) | 2026-12-04 | fix(html): pdf search marks sit on their words in WebKit |
| [#1462](https://github.com/opendocument-app/OpenDocument.core/pull/1462) | 2026-12-04 | fix(pdf): missing Cyrillic and overlapping text |
| [#1463](https://github.com/opendocument-app/OpenDocument.core/pull/1463) | 2026-12-04 | fix: correct text handling and collaboration edge cases |
| [#1464](https://github.com/opendocument-app/OpenDocument.core/pull/1464) | 2026-12-04 | test: advance the reference outputs to main |
| [#1465](https://github.com/opendocument-app/OpenDocument.core/pull/1465) | 2026-12-04 | fix(html): documentColors skips style elements without a sheet |
| [#1466](https://github.com/opendocument-app/OpenDocument.core/pull/1466) | 2026-12-04 | fix(encoding): binary data without a NUL byte is not text |
| [#1467](https://github.com/opendocument-app/OpenDocument.core/pull/1467) | 2026-12-04 | fix: an edit after a save reaches what an earlier one created |
| [#1468](https://github.com/opendocument-app/OpenDocument.core/pull/1468) | 2026-12-04 | fix(formula): a formula reading a removed sheet shows #REF! |
| [#1469](https://github.com/opendocument-app/OpenDocument.core/pull/1469) | 2026-12-04 | fix(magic): a jpeg opens with any segment |
| [#1470](https://github.com/opendocument-app/OpenDocument.core/pull/1470) | 2026-12-04 | fix(jni): a file name cut inside a character is repaired |
| [#1471](https://github.com/opendocument-app/OpenDocument.core/pull/1471) | 2026-12-04 | fix: a pdf is found with much data before its header |
| [#1473](https://github.com/opendocument-app/OpenDocument.core/pull/1473) | 2026-12-06 | fix(wasm): the page module loads in a WebView before Chrome 85 |
| [#1474](https://github.com/opendocument-app/OpenDocument.core/pull/1474) | 2026-12-06 | fix(html): a paginated text document opens without flicker |
| [#1475](https://github.com/opendocument-app/OpenDocument.core/pull/1475) | 2026-12-06 | fix(wasm): the page module targets Chrome 69, without sign extension |
| [#1476](https://github.com/opendocument-app/OpenDocument.core/pull/1476) | 2026-12-06 | revert: the page module targets Chrome 69, without sign extension (#1475) |
| [#1477](https://github.com/opendocument-app/OpenDocument.core/pull/1477) | 2026-12-06 | fix(html): the page skips its wasm module before Chrome 74 |
| [#1478](https://github.com/opendocument-app/OpenDocument.core/pull/1478) | 2026-12-06 | fix(deflate): an inflated buffer keeps no spare room |
| [#1479](https://github.com/opendocument-app/OpenDocument.core/pull/1479) | 2026-12-06 | fix(html): a paginated document whose first pass throws shows at once |
| [#1480](https://github.com/opendocument-app/OpenDocument.core/pull/1480) | 2026-12-06 | feat: open rar, tar and gzip archives through libarchive |
| [#1485](https://github.com/opendocument-app/OpenDocument.core/pull/1485) | 2026-12-06 | fix(odf): an OpenOffice.org 1.x document reads its whole body |
| [#1486](https://github.com/opendocument-app/OpenDocument.core/pull/1486) | 2026-12-06 | fix(html): an image no longer says it failed to load |
| [#1487](https://github.com/opendocument-app/OpenDocument.core/pull/1487) | 2026-12-06 | fix(html): an image that fails to load still says so |
| [#1489](https://github.com/opendocument-app/OpenDocument.core/pull/1489) | 2026-12-06 | feat: an image's alt is the description its author gave it |
| [#1491](https://github.com/opendocument-app/OpenDocument.core/pull/1491) | 2026-12-11 | fix(pdf): a missing endobj before the next object is accepted |
| [#1492](https://github.com/opendocument-app/OpenDocument.core/pull/1492) | 2026-12-11 | fix(pdf): a stream whose /Length misses endstream is scanned |
| [#1493](https://github.com/opendocument-app/OpenDocument.core/pull/1493) | 2026-12-11 | fix(pdf): a Flate stream that ends early keeps what it inflated |
| [#1494](https://github.com/opendocument-app/OpenDocument.core/pull/1494) | 2026-12-11 | fix(pdf): the recovery scan skips lines that start with a non-integer |
| [#1495](https://github.com/opendocument-app/OpenDocument.core/pull/1495) | 2026-12-11 | fix(pdf): a ToUnicode CMap with PostScript in it is read |
| [#1496](https://github.com/opendocument-app/OpenDocument.core/pull/1496) | 2026-12-11 | fix(pdf): an indirect /CF in /Encrypt is resolved |
| [#1497](https://github.com/opendocument-app/OpenDocument.core/pull/1497) | 2026-12-11 | fix(pdf): a comment between endstream and endobj is skipped |
| [#1498](https://github.com/opendocument-app/OpenDocument.core/pull/1498) | 2026-12-11 | fix(pdf): a free xref entry with generation 65536 is clamped |
| [#1499](https://github.com/opendocument-app/OpenDocument.core/pull/1499) | 2026-12-11 | fix(pdf): a /Contents entry that is not a stream is skipped |
| [#1500](https://github.com/opendocument-app/OpenDocument.core/pull/1500) | 2026-12-11 | fix(pdf): a page written into /Kids, or a /Pages that is a page, is read |
| [#1501](https://github.com/opendocument-app/OpenDocument.core/pull/1501) | 2026-12-11 | fix(pdf): an annotation list or entry of the wrong type is skipped |
| [#1502](https://github.com/opendocument-app/OpenDocument.core/pull/1502) | 2026-12-11 | fix(pdf): a resource of the wrong type is dropped |
| [#1503](https://github.com/opendocument-app/OpenDocument.core/pull/1503) | 2026-12-11 | fix(pdf): a content-stream operator with malformed operands is skipped |
| [#1504](https://github.com/opendocument-app/OpenDocument.core/pull/1504) | 2026-12-11 | fix(pdf): a predicted stream that ends mid-row keeps the partial row |
| [#1505](https://github.com/opendocument-app/OpenDocument.core/pull/1505) | 2026-12-11 | fix(pdf): an image or content stream that does not decode is left out |
| [#1506](https://github.com/opendocument-app/OpenDocument.core/pull/1506) | 2026-12-11 | perf(pdf): elements share their clip regions |
| [#1507](https://github.com/opendocument-app/OpenDocument.core/pull/1507) | 2026-12-11 | fix(pdf): a name keeps a # that has no two hex digits |
| [#1508](https://github.com/opendocument-app/OpenDocument.core/pull/1508) | 2026-12-11 | fix(pdf): a dictionary drops a value that has no key |
| [#1509](https://github.com/opendocument-app/OpenDocument.core/pull/1509) | 2026-12-11 | fix(pdf): a page tree node without /Type is read by its /Kids |
| [#1510](https://github.com/opendocument-app/OpenDocument.core/pull/1510) | 2026-12-11 | fix(pdf): a /Root that names no object is recovered like a missing one |
| [#1511](https://github.com/opendocument-app/OpenDocument.core/pull/1511) | 2026-12-11 | fix(pdf): xref and startxref may share their line with what follows |
| [#1512](https://github.com/opendocument-app/OpenDocument.core/pull/1512) | 2026-12-11 | fix(pdf): a stream may end in endstrea where its length lands |
| [#1513](https://github.com/opendocument-app/OpenDocument.core/pull/1513) | 2026-12-11 | fix(pdf): a reference with the wrong generation reads the one object of its number |
| [#1514](https://github.com/opendocument-app/OpenDocument.core/pull/1514) | 2026-12-11 | fix(pdf): a page that does not read is left out once the file is rebuilt |
| [#1515](https://github.com/opendocument-app/OpenDocument.core/pull/1515) | 2026-12-11 | fix(pdf): the last object may lack endobj before the xref section |
| [#1516](https://github.com/opendocument-app/OpenDocument.core/pull/1516) | 2026-12-11 | fix(pdf): an operator inside a TJ array is dropped, its strings kept |
| [#1517](https://github.com/opendocument-app/OpenDocument.core/pull/1517) | 2026-12-11 | perf(pdf): convert each sample value of an image once |
| [#1518](https://github.com/opendocument-app/OpenDocument.core/pull/1518) | 2026-12-11 | fix(deflate): a corrupt stream that inflates without end is rejected |
| [#1519](https://github.com/opendocument-app/OpenDocument.core/pull/1519) | 2026-12-11 | perf(pdf): a font program embedded many times is read and written once |
| [#1520](https://github.com/opendocument-app/OpenDocument.core/pull/1520) | 2026-12-11 | fix(pdf): a CMYK JPEG shows in its colours |
| [#1521](https://github.com/opendocument-app/OpenDocument.core/pull/1521) | 2026-12-11 | refactor(pdf): tighten code from the recent robustness fixes |
| [#1522](https://github.com/opendocument-app/OpenDocument.core/pull/1522) | 2026-12-12 | test: catch references up with main |
| [#1523](https://github.com/opendocument-app/OpenDocument.core/pull/1523) | 2026-12-12 | feat(html): pages without borders, edge to edge |
| [#1524](https://github.com/opendocument-app/OpenDocument.core/pull/1524) | 2026-12-12 | fix(html): fit borderless pages without the column's gutters |
| [#1525](https://github.com/opendocument-app/OpenDocument.core/pull/1525) | 2026-12-13 | feat(editing): Shift+Enter puts a line break into a paragraph |
| [#1526](https://github.com/opendocument-app/OpenDocument.core/pull/1526) | 2026-12-13 | feat(editing): a run takes a font, superscript and subscript |
| [#1527](https://github.com/opendocument-app/OpenDocument.core/pull/1527) | 2026-12-13 | feat(editing): a run's colour goes back to automatic |
| [#1528](https://github.com/opendocument-app/OpenDocument.core/pull/1528) | 2026-12-13 | feat(editing): list items split and merge in odt and docx |
| [#1529](https://github.com/opendocument-app/OpenDocument.core/pull/1529) | 2026-12-13 | feat(editing): a paragraph goes into a list and out of it in odt and docx |
| [#1530](https://github.com/opendocument-app/OpenDocument.core/pull/1530) | 2026-12-13 | feat(editing): the page makes, switches, levels and leaves lists |
| [#1531](https://github.com/opendocument-app/OpenDocument.core/pull/1531) | 2026-12-13 | feat(bindings): a paragraph goes into a list and out |
| [#1532](https://github.com/opendocument-app/OpenDocument.core/pull/1532) | 2026-12-13 | feat(editing): a numbered list restarts at an item or counts on |
| [#1533](https://github.com/opendocument-app/OpenDocument.core/pull/1533) | 2026-12-13 | feat(editing): the page restarts a numbered list or counts on |
| [#1534](https://github.com/opendocument-app/OpenDocument.core/pull/1534) | 2026-12-13 | feat(edit): a list level takes another number format or bullet glyph |
| [#1535](https://github.com/opendocument-app/OpenDocument.core/pull/1535) | 2026-12-13 | feat(page): a list level takes another number format or bullet glyph |
| [#1536](https://github.com/opendocument-app/OpenDocument.core/pull/1536) | 2026-12-13 | feat(pptx): bullets and numbering read as lists |
| [#1537](https://github.com/opendocument-app/OpenDocument.core/pull/1537) | 2026-12-13 | feat(pptx): paragraphs go into lists and out, and take labels |
| [#1538](https://github.com/opendocument-app/OpenDocument.core/pull/1538) | 2026-12-13 | feat(editing): "- " or "1. " at a paragraph's start makes a list item |
| [#1539](https://github.com/opendocument-app/OpenDocument.core/pull/1539) | 2026-12-13 | feat(edit): a picture, a text box or a table is removed whole |
| [#1540](https://github.com/opendocument-app/OpenDocument.core/pull/1540) | 2026-12-13 | feat(edit): a frame moves and takes another size |
| [#1541](https://github.com/opendocument-app/OpenDocument.core/pull/1541) | 2026-12-13 | feat(pptx): pictures read as a frame holding their image |
| [#1542](https://github.com/opendocument-app/OpenDocument.core/pull/1542) | 2026-12-13 | fix(docx): a list counts on through every w:numId of one w:abstractNum |
| [#1543](https://github.com/opendocument-app/OpenDocument.core/pull/1543) | 2026-12-13 | feat(edit): insert a picture into the text or onto a page |
| [#1544](https://github.com/opendocument-app/OpenDocument.core/pull/1544) | 2026-12-13 | feat(edit): insert a table before a paragraph of the body |
| [#1545](https://github.com/opendocument-app/OpenDocument.core/pull/1545) | 2026-12-13 | feat(edit): insert and delete rows and columns of a text table |
| [#1546](https://github.com/opendocument-app/OpenDocument.core/pull/1546) | 2026-12-13 | feat(edit): Tab moves between the cells of a text table |
| [#1547](https://github.com/opendocument-app/OpenDocument.core/pull/1547) | 2026-12-13 | feat(odf,docx): read and show comments as annotations |
| [#1548](https://github.com/opendocument-app/OpenDocument.core/pull/1548) | 2026-12-13 | feat(odf,docx): insert and remove comments |
| [#1549](https://github.com/opendocument-app/OpenDocument.core/pull/1549) | 2026-12-13 | feat(html): edit a comment's text in place |
| [#1550](https://github.com/opendocument-app/OpenDocument.core/pull/1550) | 2026-12-14 | feat(html): show a paginated text document one page at a time |
| [#1551](https://github.com/opendocument-app/OpenDocument.core/pull/1551) | 2026-12-14 | feat(html): scale the text of a text document |
| [#1552](https://github.com/opendocument-app/OpenDocument.core/pull/1552) | 2026-12-14 | feat(html): open a text document at a text scale |
| [#1553](https://github.com/opendocument-app/OpenDocument.core/pull/1553) | 2026-12-14 | feat(pdf): a stamp the host keeps goes onto a page as ink |
| [#1554](https://github.com/opendocument-app/OpenDocument.core/pull/1554) | 2026-12-14 | feat(pdf): pages are removed, moved, turned and added |
| [#1555](https://github.com/opendocument-app/OpenDocument.core/pull/1555) | 2026-12-14 | feat(markdown): a markdown document saves, keeping what no edit touched |
| [#1556](https://github.com/opendocument-app/OpenDocument.core/pull/1556) | 2026-12-14 | feat(markdown): a markdown document is edited like an odt |
| [#1557](https://github.com/opendocument-app/OpenDocument.core/pull/1557) | 2026-12-14 | feat(markdown): markdown lists edit like odt ones |
| [#1558](https://github.com/opendocument-app/OpenDocument.core/pull/1558) | 2026-12-14 | feat(pptx): WordArt draws like Fontwork |
| [#1559](https://github.com/opendocument-app/OpenDocument.core/pull/1559) | 2026-12-14 | test: catch references up with main |
| [#1560](https://github.com/opendocument-app/OpenDocument.core/pull/1560) | 2026-12-14 | feat(html): fonts come from sources the host orders |
| [#1561](https://github.com/opendocument-app/OpenDocument.core/pull/1561) | 2026-12-14 | feat(html): the fonts a document embeds show |
| [#1562](https://github.com/opendocument-app/OpenDocument.core/pull/1562) | 2026-12-14 | feat(html): the page tells the fonts it cannot draw and takes more |
| [#1563](https://github.com/opendocument-app/OpenDocument.core/pull/1563) | 2026-12-14 | feat(html): a presentation view presents |
| [#1564](https://github.com/opendocument-app/OpenDocument.core/pull/1564) | 2026-12-14 | feat(html): a slide show plays slide transitions |
| [#1565](https://github.com/opendocument-app/OpenDocument.core/pull/1565) | 2026-12-14 | feat(html): a slide show plays builds |
| [#1566](https://github.com/opendocument-app/OpenDocument.core/pull/1566) | 2026-12-14 | feat(bindings): font sources in Java, Swift and wasm |
| [#1567](https://github.com/opendocument-app/OpenDocument.core/pull/1567) | 2026-12-14 | test: catch references up with main |
| [#1568](https://github.com/opendocument-app/OpenDocument.core/pull/1568) | 2026-12-14 | fix: address recent PR review findings across editing and rendering |
| [#1569](https://github.com/opendocument-app/OpenDocument.core/pull/1569) | 2026-12-14 | feat(html): a host picks the colour scheme a page shows |
| [#1570](https://github.com/opendocument-app/OpenDocument.core/pull/1570) | 2026-12-14 | fix(font): a CFF glyph's width is read through its subroutines |
| [#1571](https://github.com/opendocument-app/OpenDocument.core/pull/1571) | 2026-12-14 | fix(html): the page a webview stops a pixel short of is the current one |
| [#1572](https://github.com/opendocument-app/OpenDocument.core/pull/1572) | 2026-12-15 | fix(html): list and table edits hold their place in a paginated text |
| [#1573](https://github.com/opendocument-app/OpenDocument.core/pull/1573) | 2026-12-15 | fix(editing): a comment keeps the selected text, and cells go back to automatic colour |
| [#1574](https://github.com/opendocument-app/OpenDocument.core/pull/1574) | 2026-12-15 | fix(editing): a colour change names the colour stated before, not the one shown |
| [#1575](https://github.com/opendocument-app/OpenDocument.core/pull/1575) | 2026-12-15 | fix(html): a link selected whole is text, and the first page has the layout of its block |
| [#1576](https://github.com/opendocument-app/OpenDocument.core/pull/1576) | 2026-12-15 | fix(cfb): a stream remembers the sectors it has found |
| [#1577](https://github.com/opendocument-app/OpenDocument.core/pull/1577) | 2026-12-15 | fix(pdf): a text clip is drawn again once its font has loaded |
| [#1578](https://github.com/opendocument-app/OpenDocument.core/pull/1578) | 2026-12-15 | fix(odf): a table keeps its column widths, and long words break |
| [#1579](https://github.com/opendocument-app/OpenDocument.core/pull/1579) | 2026-12-15 | fix(editing): a list next to a docx heading gets a marker of its own |
| [#1580](https://github.com/opendocument-app/OpenDocument.core/pull/1580) | 2026-12-15 | fix(html): text the document hides is not shown |
| [#1581](https://github.com/opendocument-app/OpenDocument.core/pull/1581) | 2026-12-15 | fix(html): an engine without white-space-collapse keeps runs of spaces |
| [#1582](https://github.com/opendocument-app/OpenDocument.core/pull/1582) | 2026-12-15 | fix(editing): a table inserted into an odt keeps its column widths |
| [#1583](https://github.com/opendocument-app/OpenDocument.core/pull/1583) | 2026-12-15 | fix(html): the hold after a change of the scale keeps the right place |
| [#1584](https://github.com/opendocument-app/OpenDocument.core/pull/1584) | 2026-12-15 | feat(editing): a slide moves by places, and the page tells the current slide |
| [#1585](https://github.com/opendocument-app/OpenDocument.core/pull/1585) | 2026-12-15 | feat(html): a page can carry its fonts, and a view tells what it shows |
| [#1586](https://github.com/opendocument-app/OpenDocument.core/pull/1586) | 2026-12-15 | feat(html): the page prepares a print, which leaves out the text scale |
| [#1587](https://github.com/opendocument-app/OpenDocument.core/pull/1587) | 2026-12-15 | feat(html): a page tells what it offers, and why the last page stays |
| [#1588](https://github.com/opendocument-app/OpenDocument.core/pull/1588) | 2026-12-15 | feat(html): a view tells the size of its first page |
| [#1589](https://github.com/opendocument-app/OpenDocument.core/pull/1589) | 2026-12-15 | feat(html): a host reads the reader's place and goes back to it |
| [#1590](https://github.com/opendocument-app/OpenDocument.core/pull/1590) | 2026-12-15 | feat(html): the page around a frame calls its script API |
| [#1591](https://github.com/opendocument-app/OpenDocument.core/pull/1591) | 2026-12-15 | feat(html): a page that shows alone stands in the middle of the screen |
| [#1592](https://github.com/opendocument-app/OpenDocument.core/pull/1592) | 2026-12-15 | ci(android): gradle asks again for artifacts a cache holds as missing |
| [#1593](https://github.com/opendocument-app/OpenDocument.core/pull/1593) | 2026-12-15 | test: advance the references to the centred page |
| [#1594](https://github.com/opendocument-app/OpenDocument.core/pull/1594) | 2026-12-15 | fix(html): a paginated text keeps the reader's place when it is laid out anew |
| [#1595](https://github.com/opendocument-app/OpenDocument.core/pull/1595) | 2026-12-16 | fix: findings of a review of December's pull requests |
