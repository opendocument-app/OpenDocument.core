### PDF

- A pdf opens without decoding its images. Each is decoded when it is first
  drawn, or read through `PdfImage`, and none for text extraction or a search
  of pages not loaded yet: a scan of 250 pages took up to a minute to open.
