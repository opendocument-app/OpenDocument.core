### PDF

- The eraser takes highlight, underline, strike-out, squiggly and ink
  annotations a pdf already has, those of other programs too, with their popup
  and replies. One the file locks stays. The save is an incremental update, so
  the bytes of an erased annotation remain in the file: it is no redaction.
- A stamp placed on a pdf page can be moved and sized after the file is saved
  and opened again. `PdfFile::annotate` marks it with the subject `Stamp`.
