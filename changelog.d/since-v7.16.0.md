### Editing

- Row and column edits update formula references on other sheets in the page,
  including undo and redo. Editing a dependent formula could otherwise save
  its old references over the correctly shifted ones.
- Undoing a paragraph merge keeps removed runs with their original paragraph
  in ODT, DOCX and PPTX. Restoring them could look correct in the live document
  but put their text in the preceding paragraph after saving.
- A merge of two paragraphs keeps the bookmarks and commented ranges that start
  or end in the second one, and a split or a new paragraph does not repeat
  them. A docx section stays with its last paragraph: a split made two of it,
  and a merge lost it.
- A docx refuses a picture or a comment in a comment's text. It wrote a file
  with references that name nothing.
- An xlsx takes a sheet with the name of one that was removed, and keeps both
  apart. The saved file could show the removed one. Undoing the removal then
  throws `std::invalid_argument`, as two sheets would have the name.
- An ods refuses that restore too. It kept two sheets of one name.
- Taking back the start of an odt list that continues another one leaves it
  continuing.
- Markdown keeps a heading that ends with `#`, a `!` ahead of a link, a line
  break in bold text and a `~~~` block whose info has a backtick. A list item
  or a table row without text at the end of a block is not dropped.
- Concurrent edits whose result depends on the order are a conflict: two
  elements put at one place, a paragraph's style or end against its split, rows
  against columns of a text table, two list labels, a formula against rows or
  columns of a sheet. Each participant could end with another document.

### Host page API

- A click into a comment's text no longer selects the comment, which the next
  key deleted. A format across a comment leaves its text alone.
- Backspace on a selection between two empty paragraphs no longer merges others
  and keeps the text, but is refused.
- Backspace removes a picture alone in its paragraph, and a line break at the
  start of a list item before the item's marker.
- Undo and redo put the caret back in a text without pages.
- `odr.editing.format` answers false for a colour, size or mark that the
  document could not take. It failed at the save.
- In a text document and on slides, `odr.editing.connect` drops what was undone
  before it, a redo of which the session could not know.
- A picture another participant puts on a slide is drawn. It ended the
  connection.
- A link to a place that text pagination has yet to lay out goes there.
- Under `HtmlPageLayout::single`, a relayout of a text, such as one by
  `odr.setTextScale`, keeps the page read and not the caret's.
- `odr.setPage` no longer reports an `odr.onPositionReached`.
- Page calls of `odr.annotation` in a view of some pages of a pdf are refused
  with `partialDocument`. The save dropped the pages the view left out.
- A slide that goes on by itself waits for its animations, and typing during a
  slide show does not edit the document behind it.
- The host bridge takes `fonts.missing` and `fonts.add`.

### Formats and rendering

- A pdf with a damaged object, a content stream that ends in the middle of an
  operand, a font map or an annotation that does not decode or a missing
  `endobj` loses only that, and not the page or the document. A page tree that
  names its nodes over and over no longer runs out of memory.
- A damaged deflate stream, in a pdf or a zip, no longer puts old memory of the
  process into the output.
- A blank page put into a pdf is not cut by the crop box of the document, and
  two pages that share their annotations both keep the added ones.
- A listing of an archive with encrypted entries names those, and links the
  others. It failed as a whole.
- A gzip of an empty file opens.
- Text that starts with `BM`, `true` or `ID3` opens as text, and so does text
  with the separators U+0001 and U+001C to U+001F between its fields.
- A directory of fonts with several weights draws text in the one nearest to
  regular or bold, and an unreadable folder in it costs only its own fonts.
- Legacy Office files with many small streams open faster.

### Bindings

- `ListDefinition::numbers_headings()` and `TextStyle::hidden` are in Python,
  Java and Swift too.
- Java's `ListCount` and `ListDefinition` no longer use `List.of`, which an
  Android older than API 34 may not have.
- Swift's `Paragraph.listLabel` is a label of format `none`, and not nil, where
  the level states none. The npm types say so too: `listLabel()` may answer
  `{ format: 'none' }`, which `setListLabel` does not take. `EditResult.ops` and
  `restarts` and `headings` of a list definition are in them now.
- Swift reads a name that is not valid UTF-8, such as that of a pdf font, with
  U+FFFD for what is not. It was empty.
