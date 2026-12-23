### Editing

- Paragraphs of odt, docx and pptx can be indented:
  `odr.editing.shiftIndent()` moves the selection half an inch in,
  `shiftIndent(true)` out, and list items by a level. `format` takes the left
  margin as `indent`, and `onSelectionChange` reports it.
- `Paragraph::set_style` writes `margin.left` and `text_indent`, also in the
  bindings.
- An indented paragraph of an odt or docx that becomes a list item loses its
  left and first-line indent, so the item sits where its level says.
  `Paragraph::set_list` does the same.
