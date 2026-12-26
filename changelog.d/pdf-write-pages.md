### PDF

- `write_pdf` in `<odr/pdf.hpp>` writes pages of one or several open pdfs as a
  new one, from `PdfPage` handles and without JSON. Python, Java, Swift and npm
  have it too. Marks not yet saved still go through `PdfFile::export_pages`.
