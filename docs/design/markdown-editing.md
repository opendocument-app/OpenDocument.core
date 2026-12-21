# Markdown editing design

A markdown file edits in its rendered view like an odt, and saves back as
markdown, rewriting only the blocks an edit touched.

## Decisions

### 1. Only what was edited is written anew

Each top-level block knows its byte range in the source. A save copies an
untouched block byte for byte, with everything up to the next one (blank
lines, link reference definitions, html blocks). A block an edit touched or
made is written by `markdown_writer`. An unedited save is the source.

**Why:** markdown has many spellings of one tree (`*` or `_`, setext or ATX,
fenced or indented, tight or loose, reference or inline links, hard wrapping).
A whole-file rewrite reformats every block for one typo. A block splice keeps
the diff to the edit.

md4c reports no offsets, but its text callbacks point into the source; a
block runs from the line of its first text to the line of its last, plus its
fences or setext underline.

### 2. A block the model cannot hold is not editable

Images, inline html, html or a rule inside a container, link titles and
blocks with no text are not in the model, or not whole. Writing such a block
anew would drop them, so its elements answer `is_editable()` false.

### 3. The writer writes the model in one spelling

ATX headings, the list's own bullet, delimiter and start, `*` and `**`,
`~~`, backtick fences, `\` hard breaks, inline links, GFM tables. Text is
escaped where it would read as syntax. A regenerated block re-parses to the
same tree, which the tests check over a corpus.

### 4. The page offers only what markdown can hold

The body states `data-odr-formats` (bold, italic, strikethrough and list
keys) and an empty `data-odr-inserts`, and the page refuses the rest with
`unsupportedEdit`. The engine throws `UnsupportedOperation` for them too.

**Why:** an edit the file cannot hold would be lost at the save, or refused
only once the host applies it, long after the page showed it.

### 5. Lists follow the odf model, spelled as markdown

`setParagraphList` and `setListStart` behave as in
[document editing](document-editing.md#lists). What markdown has no word for
maps onto what it has:

- A list's style is its kind and marker; each list counts from its own
  start.
- Counting on is a start: the rest of a cut list starts where the count was.
- Two lists of one kind side by side are written with the other marker
  (`.`/`)`, `-`/`*`), because markdown would read them as one.
- No list labels: markdown numbers in decimal and bullets as it likes.
