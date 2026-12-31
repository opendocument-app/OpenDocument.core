### API, files and saving

- `DecodedFile::find_document` gives the document of a document file, a `.csv`
  or a Markdown file, and nothing for any other. `DecodedFile::editable_content`
  answers what of a file can be changed and written back: its document, its text,
  its marks or nothing. All bindings have both; in wasm, `editableContent`.
