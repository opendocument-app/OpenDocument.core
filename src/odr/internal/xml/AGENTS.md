# AGENTS.md — `internal/xml`

Read the root [`AGENTS.md`](../../../../AGENTS.md) first. This file covers what
xml does differently, and why, and its open work.

## Three things live here

- `xml_util` is the shared plumbing: parsing, escaping, the declared
  encoding, and the writers' attribute and sequence helpers. odf, ooxml, svg
  and the html writer go through it. It depends on no other engine.
- `xml_tree_edit` is the node editing the odf and ooxml write sides share.
  `TreeEditor::remove` parks rather than frees: the nodes move under an
  `odr:parked` element beside the document root, an empty text node marks
  where they sat, and `restore` moves both back under the same ids. It
  refuses where the remembered siblings are no longer side by side, so
  removals come back in reverse order. A list change may have moved those into
  other lists: `parked_place` looks for them there, and `unmerge` splits
  afresh where it finds none. Every writer prints through
  `print_document`, which leaves the parking out. `discard` frees, for a
  rewrite no edit takes back.
- `xml_file` is the format: xml opened as a file of its own and rendered as a
  source view. The rest of this file is about it.

## Parsing

Two sets of flags, each in one place:

- `xml::parse`, for documents, keeps whitespace-only text that is an
  element's only child (`parse_ws_pcdata_single`, for a `w:t` of one space)
  and then drops such text where it holds a line break, which is indentation
  of an empty element a reader would take for content. `WhiteSpace::all` keeps
  all of it, for a format with mixed content: odf sorts it out itself
  (`odf_white_space.cpp`).
- `parse_source` (`xml_file.cpp`), for the source view, adds `parse_full`:
  comments, processing instructions, the declaration and the doctype.

pugixml resolves no external entities and expands no internal ones, which
closes XXE and entity expansion by construction. Every parse rejects more than
1024 nested elements (`check_depth`, iterative) before any recursive consumer
runs.

## The encoding is declared in band

pugixml's `encoding_auto` resolves UTF-8/16/32 from a BOM only, so
`encoding="ISO-8859-1"` would yield invalid UTF-8 silently. The declaration
is read off the head of the file and the bytes are transcoded before pugixml
sees them. Precedence: declaration, BOM, detected guess. An encoding we can
name but not decode throws `UnsupportedTextEncoding`.

## A source view, not a document

Xml has no document semantics, only nesting. So `XmlFile` mirrors
`JsonFile`: an `abstract::TextFile`, `is_decodable()` false, one
`HtmlService`. The writer renders the tree the decoder accepted and never
parses on its own. A malformed file has no tree, so `XmlFile` throws
`NoXmlFile` and the file falls back to the line list.

The tree is a normalisation: indentation, quote style, character references
and line-ending spelling are lost. Pretty-printing is the feature.

`XmlFile` parses once and keeps the tree, about twice the file, for its
lifetime. pugixml is dom-only, so there is no bounded probe like csv's, and a
source view's contract is that what opened will render.

## Writing decisions

- **Mixed content is not reindented.** Nothing short of a schema tells
  significant whitespace from the other kind, so an element with any text
  child renders its children inline, untouched. An element whose children are
  all elements is indented and foldable. The tests pin this first.
- Highlighting is server-side spans, one per token.
- Folding is `<details>`/`<summary>`, the start tag as summary, open by
  default. The scripts are the shared `search.js` (opens the section of a
  hit) and `viewport.js`.
- No line numbers. The column carries the fold handles, reserved on every
  line so folding does not shift siblings.
- Indentation is spaces, not padding, so a copy carries it.
- Not `html::escape_text`, which folds spaces into `&nbsp;`.
- An attribute value takes whichever quote needs no entity.

## Detection

Xml is the last try in `open_file`'s unknown-type path, after csv and json.
Svg and flat ODF have no signature of their own: `is_svg_file` and
`is_flat_opendocument_file` inspect the tree `XmlFile` already built. What is
left over is a source view: `.xhtml`, `.rels`, `.plist`, rss feeds.

## Open work

- **Test data.** There are no `.xml` samples, so
  `FileTypeCapabilities.declaration_matches_the_engines` checks nothing for
  xml. Wanted: a minified `content.xml`, a hand-formatted file with comments
  and a doctype, a non-UTF-8 declared encoding, a malformed file. What a
  string literal can express stays inline in `xml_file_test.cpp`.
- **Size.** A `content.xml` is routinely tens of megabytes; the dom is 1.5 to
  2 times that and the html 5 to 10 times, both in a phone's WebView. Wanted:
  a node budget in `HtmlConfig` like `spreadsheet_limit`, with a visible
  truncation notice, and folds closed below some depth past a lower
  threshold. Measure on a real `content.xml` first.
- **The archive seam.** The filesystem view links every entry as an
  `application/octet-stream` data url, so `word/document.xml` in a zip
  downloads. Routing entries through `html::translate` is a separate feature.

Deferred by decision: a byte-faithful mode (a lexer that keeps formatting and
renders a malformed file up to the break), XSLT, rendering xhtml as html,
namespace resolution, and expand-all, collapse-all or search within the tree.
