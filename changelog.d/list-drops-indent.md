### Editing

- An indented paragraph of an odt or docx that becomes a list item loses its
  left and first-line indent, which won over the level's. A new list is moved in
  by the left one, so the item stays where it was. `Paragraph::set_list` does
  the same, and `ListDefinition::indent` states the shift, also in the
  bindings.
- `Paragraph::set_style` writes `text_indent`, also in the bindings.
- A line drawn on a docx paragraph moves with its indent in the file too.
