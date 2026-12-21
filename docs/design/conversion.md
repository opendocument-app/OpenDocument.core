# Document conversion design

Status: proposed, not implemented. There is no `odr::convert` yet.

`odr::convert` turns a document into one of another file type with the same
document type: docx to odt, xls to xlsx, csv to ods. It reads the source
through the public model and writes the target only through the edit API,
starting from [`create_document`](document-creation.md).

## Why the edit API

A writer per target format would interpret each format a second time. The
odf and ooxml engines already write paragraphs, cells and styles, and the
editor tests them against LibreOffice and Word. A converter with writers of
its own would drift from them.

So the converter walks the source and, for each element, calls the method
that makes it. What it needs and the edit API lacks becomes an edit method
first, which the editor then has too. The cost is that a conversion carries
only what the edit API can write. That is the contract: it reports what it
leaves out, and its fidelity grows with editing.

## Contract

```cpp
enum class ConversionLossKind { dropped, restyled };
struct ConversionLoss final { ElementIdentifier element; ConversionLossKind kind; };
class Conversion final {
  const Document &document() const noexcept;
  const std::vector<ConversionLoss> &losses() const noexcept; // reading order
};
Conversion convert(const Document &source, FileType target,
                   const Logger &logger = Logger::null());
```

- The target is a `FileType` that `FileTypeCapabilities::create` lists, else
  `UnsupportedFileType`. The document types must match, else
  `WrongDocumentType`: text to spreadsheet is not a conversion.
- The source is any `Document`, including `CsvFile::document()` and
  `MarkdownFile::document()`. A pdf is no `Document`, so it is no source.
- The result is in memory and unsaved; the source does not change.
- A target of the source's own file type goes through the walk, not a copy.
  The tests use it.
- What cannot be written is a loss, not a failure. An element the edit API
  cannot make is `dropped` (named by the root of its subtree); a style field
  no edit method writes is `restyled`.

## The walk

The walk includes the public headers and `internal/formula`, never an
engine.

- What the blank starts with is reused (its paragraph) or removed at the end
  (`Sheet1`, the title slide), since a workbook refuses to lose its last
  sheet.
- Styles are resolved: the walk makes the element, reads its style back from
  the target, and states the fields that differ. One table lists the fields
  each edit method writes, and a test sets every listed field through every
  target engine, so the table cannot claim a field an engine refuses.
- A sheet is walked over `Sheet::content()`, never its full dimensions.
- A sheet name the target refuses fails the conversion. Renaming it would
  mean rewriting every formula that names it.
- A formula is parsed in the source's syntax and written in the target's;
  the save recalculates it.
- A slide comes from the target's `Blank` layout; a slide's or drawing
  page's text frame becomes `insert_text_box` at the same position and size.

## What the edit API still needs

Each item is an edit method first, written by every target engine and tested
on its own, then one line of the walk. Spreadsheets come first: their model
is the most complete and a reader expects the least layout of them.

- Spreadsheets: function names spelled for the target (`_xlfn.CONCAT` must
  not reach an ods), a cached result kept beside a formula the evaluator
  cannot answer, column widths and row heights, merged cells, number formats,
  hidden rows and columns, freeze panes, the page layout.
- Text documents: heading levels (else the target's outline and table of
  contents lose them), links and bookmarks, the page layout, master pages,
  headers and footers, a document default text style.
- Presentations: the slide size (a 4:3 source otherwise lands on a 16:9
  page), shapes, backgrounds and masters, placeholders, speaker notes.

What the reader does not model (footnotes, comments, fields, sections,
charts, tracked changes) is not in the walk either. The reader comes first.

## Validation

1. Every corpus file that opens as a `Document` converts to every target of
   its type, saves and reopens.
2. Converted to its own type, its HTML is compared with the source's
   (`htmlcmp`); each difference is a reported loss.
3. Each target opens in LibreOffice; docx, xlsx and pptx pass
   `OpenXmlValidator`.

## Surfaces

- The CLI: `convert <input> <output>`, the target by the output's extension,
  printing the losses.
- Every binding, after core.
- The apps offer "Save as" with every `create` target of the document's
  type, and say what was left out.

## Open work

- The whole of it, spreadsheets first, each after the edit methods it needs.
- A csv target, once `create_document` makes an empty csv.
