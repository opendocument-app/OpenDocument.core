### Editing

- Paragraphs of odt, docx and pptx can be indented:
  `odr.editing.shiftIndent()` moves the selection half an inch in,
  `shiftIndent(true)` out, and list items by a level. `format` takes the left
  margin as `indent`, and `onSelectionChange` reports it.
- `Paragraph::set_style` writes `margin.left`, also in the bindings.
