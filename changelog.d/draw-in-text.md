### Editing

- Text documents (odt, docx) take the pen and the eraser too. A line hangs on
  the paragraph it starts at and moves with it.
- `Document::insert_stroke` adds a freehand line to a paragraph, also in the
  bindings.

### Formats and rendering

- docx freeform shapes with an explicit colour are drawn.
- A floating docx picture in an indented paragraph stands where Word puts it,
  no longer one indent too far right.
