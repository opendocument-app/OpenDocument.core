### Editing

- `Document::save` with a password writes an encrypted file: OpenDocument with
  the encryption of ODF 1.2 and docx, xlsx and pptx with the agile encryption
  of Office. `is_savable(true)` and `FileTypeCapabilities::encrypt` are true
  for them. A flat OpenDocument file cannot be encrypted.
- An xlsx or pptx that was opened with a password no longer saves without one.
  `is_savable()` was true for it, and the save wrote it in the clear.
