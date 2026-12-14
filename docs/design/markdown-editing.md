# Markdown editing design

A markdown file edits in its rendered view like an odt, and saves back as
markdown. Status: done.

## Decisions

### 1. Only what was edited is written anew

Each top-level block of the tree knows its byte range in the source. A save
copies a block nobody touched byte for byte, with everything between it and
the next one: blank lines, link reference definitions, html blocks, rules. A
block an edit touched, or made, is written by `markdown_writer`, and nothing
else is.

**Why:** markdown has many spellings of one tree: `*` or `_`, setext or ATX,
indented or fenced code, tight or loose lists, reference or inline links, hard
wrapping. One whole-file rewrite reformats every block for one typo, and the
diff is the file. A block-level splice keeps the diff to the edit.

**Ranges.** md4c reports no offsets, but its text callbacks point into the
source. A block runs from the start of the line its first text is on to the
end of the line its last text is on. The opening fence above a code block,
the closing fence below it and a setext underline join it.

### 2. A block the model cannot hold is not editable

Images, inline html, html inside a container, a rule inside a container, a
link title, and a block with no text at all are not in the model, or not
whole. Writing such a block anew would drop them, so its elements answer
`is_editable()` false and it stays as the source has it.

### 3. The writer writes what the model says, in one spelling

ATX headings, `-` or the list's own bullet, the list's own delimiter and
start, `*` and `**`, `~~`, backtick fences as long as needed, a code block's
info string, `\` hard breaks, inline links, GFM tables with their
alignment. Whitespace stays outside emphasis, so it still parses as
emphasis. Text is escaped wherever it would read as syntax. A list keeps
whether it was tight. A regenerated block re-parses to the same tree, which
the tests check for every block of a corpus.

### 4. The page offers what markdown can hold

Markdown has bold, italic and strikethrough, and no underline, colour, size,
font, alignment, picture, comment or table edit. The body says so:
`data-odr-formats="bold italic strikethrough list level listStart"` and an empty
`data-odr-inserts`, which the page reads before it takes a gesture, and
refuses the rest as `unsupportedEdit`. The engine throws
`UnsupportedOperation` for them too, for a host that sends ops of its own.

`data-odr-list-defaults` supplies decimal numbering and the same bullet at
every level when a new list has no neighbouring definition to copy.

**Why:** an edit the file cannot hold would be lost at the save, or be
refused only once the host applies it, long after the page showed it.

**Tree.** `markdown::TreeEditor` splits, merges, removes and restores over the
registry alone, as `xml::TreeEditor` does over a dom: a split paragraph in a
list item opens an item of its own, a merge takes the lists it empties, and
the ordered items number on. A style is spans: the run leaves the spans that
held it and gets one for each style it keeps; the links stay around it.

### 5. Lists edit as the page's odf model says, spelled as markdown

`setParagraphList` and `setListStart` follow `Paragraph::set_list`: a
paragraph joins the list before it, else the one after, else a new one; a
level goes under the item before; taken out, the items after count on. What
markdown has no word for maps onto what it has:

- A list's style is its kind and marker (`ordered.`, `bullet-`), the
  definition the page gets with `data-odr-list`; each list counts on its own
  from its start (`data-odr-count`).
- Counting on is a start. The rest of a cut list starts where the count was,
  and a list after one it continues joins it, as the page joins one a cut
  left.
- Two lists of one kind side by side are written with the other marker
  (`.` and `)`, `-` and `*`), because markdown reads them as one otherwise.
  The page shows the old marker until it renders again.
- No list labels: markdown numbers in decimal and bullets as it likes, so
  `listLabel` is not in `data-odr-formats`.

**Checked against the page:** list gestures in a rendered `.md`, their ops
applied through core, and the result rendered again, give the page's items,
levels and numbers.

## Steps

1. **Save.** Ranges, the writer, `Document::save` for markdown. An unedited
   save is the source byte for byte.
2. **Text.** Typing, Enter, Backspace, styles and removal edit the tree,
   and the view is editable.
3. **Lists.** A paragraph goes into a list and out, as in odt.
