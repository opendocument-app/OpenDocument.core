# AGENTS.md — `internal/markdown`

Read the root [`AGENTS.md`](../../../../AGENTS.md) first. This file holds what
markdown does differently, and why. [`PLAN.md`](PLAN.md) holds the open work.

## A text file that also loads as a document

The row is `FileCategory::text` with `DocumentType::text`, the shape
`abstract::CsvFile` has: `MarkdownFile` holds a `text::TextFile` (the source)
and hands out a document (the prose), so `is_text_file()` is false for a
`.md`. It is composition, not inheritance, because a `TextFile` is what the
library edits and writes back as plain text, and markdown is not that. It is a
decoder to a `TextRoot`, not a markdown-to-HTML renderer, because the element
api is what the bindings get.

## The name detects it, not the content

`detect_by_content` is false. Markdown has no signature, and a content probe
matches every plain text file with a `#` or a `*` in it. The extension adds
markdown as a candidate once the bytes decode as text, ahead of the csv, json
and xml probes. A name only adds a candidate, so a `.md` that holds a zip is
still a zip. Bytes without a name need `DecodedFile(file, FileType::markdown)`.

Nothing rejects at parse time, because any UTF-8 byte sequence is some
markdown document. The one failure is an undecodable encoding
(`UnsupportedTextEncoding`), because `Text::content()` is UTF-8 to every
binding.

## md4c, not a hand-rolled parser

CommonMark has about 650 conformance cases, and lazy continuation, link
reference definitions, emphasis flanking and list-item indent arithmetic are
where a hand-written parser goes wrong. md4c is a SAX parser that maps onto
`create_element`/`append_child` with one id stack and no intermediate tree.
Dialect: GitHub, with whitespace collapsed.

The C boundary imposes two rules:

- An exception must not unwind through md4c's frames. Every callback runs
  through `invoke`, which parks the exception and returns non-zero;
  `parse_tree` rethrows once `md_parse` has returned.
- md4c assumes UTF-8, so the text is decoded before it.

## Mapping decisions

- **The root page layout has no size**, because markdown is flow content, and
  a `2em` margin so that a paged view keeps the text off the edge.
- **A heading is a paragraph with the heading text style plus a bold span.**
  `html::translate_paragraph` takes only font family and size from a
  paragraph's text style; weight, slant and decoration come from spans. The
  size stays off the span, because it is in `em` and would compound. A `TH`
  cell is built the same way.
- **A code block is one monospace paragraph per line.** The model has no
  pre-formatted block and `ParagraphStyle` has no `white-space`, so one
  paragraph would collapse the newlines. `html::escape_text` keeps
  indentation. The info string is kept for a save but not exposed.
- **A tight list item opens a paragraph of its own.** md4c omits
  `MD_BLOCK_P` there, and `html::translate_list_item` writes the marker into
  the item's first paragraph, so without one the marker is lost.
- **A block quote is a group plus a left margin per level.**
- **Table columns hang off their own chain**, as in `odf`. A column on the row
  chain is not a compile error: the renderer writes a `<col>` for every row it
  meets.
- **A NUL follows the block it is in.** md4c reports it as `MD_TEXT_NULLCHAR`
  from a verbatim block too, then re-sends the byte at the head of the next
  code or html chunk. So the U+FFFD is buffered with code, dropped with raw
  html, and the re-sent byte is skipped.
- **Nesting is bounded** at `Parser::max_depth`. One quote opens per `>`,
  md4c caps nothing, and `html::translate_element` recurses without a guard.
- **A task list item's box (`☐`/`☑`) replaces its marker**, because the model
  has no checkbox. An ordered item keeps its `number()`.
- Rules, raw html and images are not modelled: rules and raw html are
  dropped, an image's alt text flows through.

## Saving

Design: [`docs/design/markdown-editing.md`](../../../../docs/design/markdown-editing.md).
The document keeps the source. Each top-level block has a byte range, and a
block the model cannot hold whole (images, raw html, link titles, a rule
inside a container, a block with no text) is lossy and not editable. The
writer copies every range no edit touched, with the gap after it, and writes
the rest anew. A removed block's gap keeps its non-blank lines, so a link
definition outlives the paragraph above it. `text_set_style` throws for what
markdown cannot hold, and the page is told that set up front.

The writer's spelling must re-parse to the same tree. `markdown_writer_test`
checks that over a corpus; run it over a large set of real markdown when the
writer changes.

## Known gaps

- Named entities beyond the five XML ones plus `&nbsp;` stay literal; numeric
  references resolve. The conan md4c ships no `entity.h`, and its
  `entity_lookup` struct is private, so a declared copy of the layout would
  corrupt silently on a mismatch. Vendoring the table is the other option.
  Decide before promising CommonMark conformance.
- Raw html is dropped. A passthrough element means deciding what
  `Text::content()` returns for it in four bindings.
