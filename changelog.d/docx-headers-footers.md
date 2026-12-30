### Text documents and presentations

- The headers and footers of a `.docx` are shown on its pages, with those of a
  first page that differs. They are read-only, and a page number in them stays
  empty, as in an `.odt`. `PageLayout::margin` of such a document is the one up
  to the header or footer.
- A text document with a header or footer prints with the margin up to the body
  on every sheet, not only on the first.
