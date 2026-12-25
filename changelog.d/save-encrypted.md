### Editing

- `Document::save` with a password writes an encrypted file: OpenDocument with
  the encryption of ODF 1.2 and docx, xlsx and pptx with the agile encryption
  of Office. `is_savable(true)` and `FileTypeCapabilities::encrypt` are true
  for them. A flat OpenDocument file cannot be encrypted. A password that is
  empty or holds a NUL throws `std::invalid_argument`.
- An xlsx or pptx that was opened with a password no longer saves without one.
  `is_savable()` was true for it, and the save wrote it in the clear.
- `Document::remove_password` lets a document that was opened with a password
  be saved without one. It is `removePassword` in Java, Swift and JavaScript.
