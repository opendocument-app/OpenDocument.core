### Editing

- An indented paragraph of an odt or docx that becomes a list item in the page
  loses its left and first-line indent, which won over the level's. A new list
  is moved in by the left one, so the item stays where it was.
- `Paragraph::remove_indent` and `remove_text_indent` take a paragraph's own
  indents away, `ParagraphList::with_indent` moves a new list in, and
  `ListDefinition::indent` states by how much, also in the bindings.
- `Paragraph::set_style` writes `text_indent`, also in the bindings.
- A line drawn on a docx paragraph moves with its indent in the file too.
