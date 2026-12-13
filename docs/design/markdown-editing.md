# Markdown editing design

A markdown file edits in its rendered view like an odt, and saves back as
markdown. Status: step 1 done, steps 2 and 3 planned (below).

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

## Steps

1. **Save.** Ranges, the writer, `Document::save` for markdown. An unedited
   save is the source byte for byte.
2. **Text.** Typing, Enter, Backspace, styles and removal edit the tree,
   and the view is editable.
3. **Lists.** A paragraph goes into a list and out, as in odt.
