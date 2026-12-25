### Host page API

- `odr.annotation.copyPage` puts a page in again, and `insertPages` pages of
  another pdf, from the fragment core renders of it. Both show at once and can
  be marked after a save.

### PDF

- `PdfFile::annotate` and `export_pages` take the pdfs whose pages the payload
  names (version 3), and a page twice. Older builds refuse such a payload.
