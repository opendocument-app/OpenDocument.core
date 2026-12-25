### Editing

- Slides and drawing pages (odp, odg, pptx) take a pen and an eraser:
  `odr.editing.setTool("pen")` or `("eraser")`, `setPen({color, width})` and
  `getTool()`. The eraser removes each line it touches whole, also one that
  was in the file.
- `Presentation::insert_stroke` and `Drawing::insert_stroke` add a freehand
  line, also in the bindings.
- A drawing without text can be edited, so a blank one takes a picture.

### Formats and rendering

- pptx freeform shapes and their outlines are drawn.
- Lines keep their round or square caps.
