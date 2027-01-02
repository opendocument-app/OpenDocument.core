# Changelog

What changed in the engine, for whoever builds against it — the apps, the
bindings, and the packages on maven, PyPI, npm and SwiftPM. Each
[release](https://github.com/opendocument-app/OpenDocument.core/releases) puts
its section on top of the generated per-pull-request list. Back to v5.3.0;
before that the releases are all there is.

An entry goes into a file in [`changelog.d`](changelog.d/README.md) in the pull
request that makes the change, and only for what a consumer notices: API,
formats, rendering, behaviour, packaging. Refactoring, tests and CI are in the
generated list already. A breaking change says **Breaking** first.

The release run writes these entries here under the version and deletes the
files. A release with no entries is refused.

## v7.20.0 - 2027-01-02

### Bindings

- Swift and Objective-C refuse text with half an emoji, as Java does.
  `setContent` wrote an empty text and reported success.
- Java's `DecodedFile.editableContent` keeps the document it is given alive
  during the call.
- Java's `Text.setStyle`, and the cell, row and column styles of a `Sheet`,
  refuse a text style that states `hidden`, as the other bindings do. They
  ignored the field.

### Editing

- Where two people change the same text, only that edit is taken back, not what
  you typed elsewhere since.
- Typing Japanese, Chinese or Korean on a selected cell of a spreadsheet no
  longer loses what is typed.
- When another person splits or joins the paragraph you type in, your cursor
  stays in your text, and a word you are composing is not cut off.
- Deleting a word or a line works where the browser does not say what goes, as
  on some Android devices, and Ctrl+K on a Mac leaves the next paragraph.
- Text typed after a line break takes the look of the text before it. It was
  plain.
- An empty line between two line breaks takes Enter, Shift+Enter, a paste, an
  inserted picture or table, and a style such as bold for what is typed next.
  All were refused.
- Enter, Shift+Enter and a paste of several lines right before a line break
  leave the caret and the text before it. They went past it.
- A table whose file states another number of columns than its rows have cells
  refuses new and removed rows and columns with `unsupportedEdit`. The page took
  them, and the save failed.
- `odr.editing.connect` answers false on a page that cannot be edited.
- Removing or moving several slides calls `onEditChange` once, and its undo
  puts the selection back.
- In a plain text file, Backspace removes a joined emoji or a flag whole, typing
  over a selection is one undo, and the page follows the caret.
- Enter followed by Backspace, or text typed and deleted again, no longer
  counts as a change to save.
- Joined paragraphs look the same on the page and in the saved file: as in
  LibreOffice, the text keeps formatting its paragraph states itself and takes
  the look of the style of the paragraph it joins.
- The caret stays in place when another participant types into the same text
  while a search highlights something in it. It jumped to the start of the text.
- The caret stays in its place when another participant types in the same
  stretch of text.
- Two people who edit the same paragraph at the same time no longer end up with
  different texts.
- On iPhone, iPad and Mac, Backspace in a text with nothing in it no longer
  removes the whole text from the page.
- Cutting, deleting a word or a line and Shift+Enter work in a plain text file.
- A session no longer disconnects where it refuses deleted rows or columns that
  another participant's edit crossed, or a change of lists.
- Formulas read the same rows on every page after two participants inserted or
  deleted rows at the same time.
- Text brought back into a paragraph that was joined and parted again no longer
  goes to the paragraph before it on the other pages.
- A refused join of paragraphs no longer puts text into the wrong paragraph.
- Redoing and undoing the removal of a paragraph between two lists puts it back
  in its place.
- Underline and strikethrough can be removed from text that had them in the
  file.
- Text that one participant brings back where another splits or joins paragraphs
  goes to the same place on every page, as does a slide next to one that moves.
- In a shared document, text taken from the end of a paragraph comes back in the
  same place for everyone after a join there was undone.
- Undoing the removal of the last list no longer ends the session of the others.
- Rows and columns can be inserted and deleted through a merged cell of a
  spreadsheet, which grows or shrinks.
- Redo of text typed with an input method leaves the caret behind it. It went to
  the start.
- A sheet column that an undo brings back can be sorted the other way with one
  click.
- Text that runs over the next cell is cut right in a row below the screen that
  an insert above it moved.
- An empty line between two line breaks takes text. Typing there did nothing.
- Undoing an edit over several list items no longer moves text to another item
  for the people you share the document with.
- In Safari, a new list item no longer shows the caret before its number or bullet.
- In Safari, a zoomed and scrolled page keeps its place, and a host gets the right boxes from `odr.getViewportRect`.
- In Safari, a print waits for the fonts that still load.
- In Safari, a shared document no longer stops following the others after some edits of theirs.

### Text documents and presentations

- Each cell of a table in a `.doc` starts on a line of its own.
- Inserted and moved text, fields and smart tags of a `.docx` and fields of a
  `.pptx` are shown.
- Undoing a merge of two paragraphs leaves a field at the end of the first one
  there. It moved to the second one.

### PDF

- Text made only of characters HTML cannot hold no longer reads memory outside
  the text.
- A page with thousands of clipped paths no longer hangs Firefox.
- An image or a masked graphic that blends with the page does so also where it is clipped.
- Fonts that bring their own character encoding show the right glyphs, and
  selected text matches them. Some quotes and ligatures were other letters.
- Type 1 fonts with an unusual glyph scale are drawn at the right size.
- A page whose gradient or colour stores its function values as references is
  shown, not left out.
- Transparent images whose mask is a JBIG2 image with shared symbols keep their
  transparency.
- AES-128 encrypted files that do not repeat the key length open.
- Undo, redo and the eraser are fast on a page with many marks.

### Pages

- A line of a text file that holds only a form feed is an empty line. It had no
  height, and its number covered the next one.
- A paginated text shows in a viewport of less than a third of a page, such as
  that of a phone held sideways. Its page stayed empty.
- `odr.readAloud.previous()` no longer stops a reading that is still starting.
- A page loads one more script, `base.js`, ahead of its others, which need it.
  It is among the resources of a view, so a host that loads those in their
  order changes nothing. One that names the scripts itself has to add it.
- `odr.getPage()` and `onPageChange` follow a pinch zoom: the current page is the
  one on screen, not the one at the top of the window around it. An edit of the
  current slide no longer takes one the reader has zoomed away from.
- `odr.preparePrint({page})` prints the one page of a paginated text document
  too. It printed the whole document.
- `odr.preparePrint({page, keep: true})` prints the one page until the next
  `preparePrint`. Without `keep`, an Android web view printed every page once
  another paper was chosen in the print dialog.
- In Safari and other WebKit browsers, a page no longer starts with an empty line
  where the page before it ends at a line break, and it takes as many lines as
  fit.
- A page that ends between blank lines of one paragraph no longer grows to hold
  all the text that follows.

### Spreadsheets

- Formulas in a sheet too wide to show in full read the rows added to it.
- Cells can be justified, and xlsx cells that are show it.
- In a shared sheet, undoing an alignment on a justified cell justifies it again
  for the others too.
- Pictures of a `.xlsx` that are anchored to one cell, as openpyxl writes them,
  are shown. `Frame::anchor_cell` names the cell, which `x` and `y` of such a
  frame count from.
- A `.xlsx` whose elements carry a namespace prefix (`<x:sheet>`), as the Open
  XML SDK writes them, opens. It failed with `null identifier`. A `.docx` or
  `.pptx` with other prefixes than the usual ones shows its content too. A
  saved part has the usual prefixes.
- In a shared sheet, undoing an alignment no longer leaves the cell aligned to the left for the others.
- Scrolling and the up and down keys are fast in a long sheet, most of all on iOS and in Safari.
- The arrow keys, Tab and Enter move on from a merged cell, and formatting a
  whole column of a long sheet is fast.
- Pictures and lines of a `.xlsx` sit at the cell they are anchored to. They
  were placed by the column widths of Excel, which are not those of the page,
  so a picture could cover other cells. One that states no size, as openpyxl
  writes it, is shown. `Frame::x` and `y` count from `Frame::anchor_cell`.

### Rendering

- A justified paragraph that goes on over the next page keeps its last line on the page justified.

### API, files and saving

- `HorizontalAlign` has `justify`, for cells.

### Read-aloud

- The highlight stays, and the page still follows the voice, where a search or an
  edit cut the text being read.
- Browsers from before 2021 show what is being read. They showed nothing.

### HTML output

- Text that states no underline or strikethrough no longer shows that of the
  text around it.

## v7.19.0 - 2027-01-01

### Text documents and presentations

- `odr.editing.insertComment` turns line breaks and tabs of its text into
  spaces instead of refusing it.
- The headers and footers of a `.docx` are shown on its pages, with those of a
  first page that differs. They are read-only, and a page number in them stays
  empty, as in an `.odt`. `PageLayout::margin` of such a document is the one up
  to the header or footer.
- A text document with a header or footer prints with the margin up to the body
  on every sheet, not only on the first.
- A slide show plays the iris, ellipse, pinwheel and fan transitions of an
  `.odp`, and the circle, diamond, wheel and wedge ones of a `.pptx`. They were
  fades. `SlideTransitionEffect` has a value for each.
- A line spacing in percent also opens up Hindi and other Indic, Thai, Khmer,
  Burmese, Chinese, Japanese and Korean text, whose fonts are taller than Latin
  ones: 120% came out as single spacing or less.

### Host page API

- With all pages in one column, `odr.getPage()` answers the next page once less
  than half of the one at the top of the window shows. So do the page counter,
  the slide that `odr.editing` works on without a `page`, and the slide a show
  starts at. `getPosition()` is unchanged.
- `odr.onDrawingToolChange({tool})` tells which drawing tool of `odr.editing`
  is armed, also where leaving the edit mode puts it down.
- `odr.getCapabilities().editing.documentGestures` lists the calls the page
  would take with the whole document in reach, for a host that shows under the
  scope `paragraph` what a wider scope adds.
- `insertComment`, `insertTable`, `insertImage` and `paste` of `odr.editing`
  go to the last caret where a dialog of the host took the selection away.
  `odr.editing.hasCaret()` tells whether there is one.
- `odr.setLinksToHost(true)` hands links out of the document and the entries of
  an archive to `odr.onLinkPress`, for a host whose web view does not tell it
  of navigations. `odr.focusEntry(href)` puts the focus back on an entry.
- `odr.setPage` finishes a cell that is open for editing on the sheet it turns
  away from. Its editor stayed over the other sheet.
- `odr.getActivity()` tells whether the user is composing a word or holding a
  press, and whether a swipe may turn the page.
- `odr.getPages()` lists the pages, slides or sheets with their size and, in
  an editable render, an id that stays with a slide as others are moved.
- `odr.getPageRect(index)` answers where a page, slide or sheet is in the
  window. A host looked its element up to take a picture of it.
- `odr.pagination.getState()` has `shown`, whether the first pages fill the
  window and are visible, and `busy`, whether layout work is queued. A host
  read the markup for both.
- `odr.editing.insertImage` takes a picture without `width` and `height`: it
  gets the size of the file, no wider than the text and no larger than the page.
  With only one of them, the other follows from the proportions of the file.
- `odr.setPointerZoom(true)` has Ctrl with the wheel and the pinch of a
  trackpad zoom the document around the pointer instead of the web view.
- `odr.preparePrint({page})` has the next print show one page, slide or sheet
  alone, and loads no other.
- `odr.onSelectionChange` states `table: true` where the selection starts in a
  table of a text whose rows and columns can change, and is also called when
  only that changes.
- `insertRows`, `deleteRows`, `insertColumns` and `deleteColumns` of
  `odr.editing` also work on the table at the caret of a text, so a host needs
  no second set of calls.
- `odr.editing.takeOperations()` answers the edits and starts the page's log
  over, as `getOperations()` and `committed()` do in two calls. What the user
  types in between can no longer get lost.
- `odr.editing.usualSlideLayout()` answers the index of the layout with a title
  and a content, whatever the language of the file. A host compared the names.

### API, files and saving

- `Document::edit_fitting` applies what it can of operations that `edit`
  refuses, and returns the ones it left out. All bindings have it.
- `DecodedFile::find_document` gives the document of a document file, a `.csv`
  or a Markdown file, and nothing for any other. `DecodedFile::editable_content`
  answers what of a file can be changed and written back: its document, its text,
  its marks or nothing. All bindings have both; in wasm, `editableContent`.

### Editing

- **Breaking**: an edit that is refused after a part that cannot be taken back
  throws `EditRollbackFailed`, with a code of its own, where it was a
  `std::invalid_argument` that only its message told apart. It is
  `ODRError.editRollbackFailed` in Swift, `OdrException.EditRollbackFailed` in
  Java and `EditRollbackFailedError` in Python.
- In a WebView before Chrome 76, Enter, Shift+Enter, Backspace and Delete are
  saved as they show. Enter inside a line lost the text before the caret, and
  Backspace at the start of a paragraph lost the paragraph. Other edits of these
  keys across paragraphs were not saved.

### HTML

- A print keeps the backgrounds of a document, such as a highlight, the fill of
  a cell or of a slide. Search hits, the marks on a sheet, the block read
  aloud, the selections of other participants and a slide show are left out.

### Bindings

- wasm: `Document.configure` renders an open document with another
  `HtmlConfig`, without decoding the file again. Edits stay.

### Spreadsheets

- An edit marks the formulas on other sheets that read the cell as outdated,
  and `odr.onCellsStale` tells of them. They looked up to date before.

## v7.18.0 - 2026-12-27

### Editing

- A paste keeps its formatting in text documents and in text on slides: styles,
  lists, alignment, and in a text document tables and pictures. Shift with the
  paste chord takes the text alone. A picture that is only a web address is
  left out: nothing is loaded.
- `odr.editing.paste({text, html})` does the same for a host's own menu, and
  text alone without `html`.
- In an older WebView, undo in a session no longer throws (before Chrome 69),
  and a cell takes numbers with the decimal separator of the document (before
  64) and dates in Gregorian years and Latin digits (before 80).
- Tab, Shift+Tab and leaving a list are fast with many items selected: with
  2,000 of them each took several seconds.
- Editing a text works again in browsers before Chrome 88, such as the WebView
  of an Android phone that is not updated. Some edits threw an error there.
- Light text pasted from a dark block or table cell, such as code from a dark
  editor, takes that colour as its highlight, so it can be read. So does white text on
  any other fill.
- A translucent highlight is pasted as light as it looks.
- Making a long list, or undoing that, no longer hangs: 900 paragraphs took over
  a second, and twice as many four times that.
- A table goes into a table of contents, a section or a content control. The
  page took one there, and the save failed.
- A slide's text box shows its handles while the caret is in it, and its border
  moves it, so both work by touch. A press on the border selects the box.
- The handles of a box or a picture keep their size on screen under any zoom,
  and a finger hits them from farther away.

### Host page API

- `odr.annotation.movePage`, `rotatePage` and `removePage`, and
  `odr.editing.moveSlide` and `removeSlide`, also take a list of pages, as
  one undo step. Moved pages land together, in the order they are in.
- `odr.annotation.copyPage` puts a page in again, and `insertPages` pages of
  another pdf, from the fragment core renders of it. Both show at once and can
  be marked after a save.

### PDF

- An annotation is found again where only the cross-reference table is wrong
  about it.
- The annotations of a page are found again where only the cross-reference
  table is wrong about their list.
- `PdfFile::export_pages` writes picked pages as a new pdf, with all they use
  and their pending marks, also from an encrypted or repaired file. The new
  file has no encryption, and its form fields cannot be filled.
- `odr.annotation.getAnnotations` takes the pages to state, for that.
- A pdf opens where its table of link names is damaged, or where a small file
  names the same part of it over and over, which took forever.
- A pdf opens without decoding its images. Each is decoded when it is first
  drawn, or read through `PdfImage`, and none for text extraction or a search
  of pages not loaded yet: a scan of 250 pages took up to a minute to open.
- `PdfFile::annotate` and `export_pages` take other pdfs by name, whose pages
  the payload states as `{"source": name, "page": index}` (version 3), and a
  page twice. Older builds refuse such a payload.
- Scans in JBIG2 decode about 2.5 times as fast.
- A page whose list of annotations is damaged shows without them, and can be
  marked. It was left out before.
- A mark on a page whose list of annotations names another object by mistake no
  longer overwrites that object.
- A page whose contents are damaged stays in the document, with what of them
  still reads, also in an export of its pages. It was left out before.
- `write_pdf` in `<odr/pdf.hpp>` writes pages of one or several open pdfs as a
  new one, from `PdfPage` handles and without JSON. Python, Java, Swift and npm
  have it too. Marks not yet saved still go through `PdfFile::export_pages`.
- Images written as png compress about twice as fast, and are about 4 % larger.

## v7.17.0 - 2026-12-25

### PDF

- The `"eraser"` tool of `odr.annotation` takes each mark not yet saved that
  it touches, whole. One drag is one undo; `eraserWidth` sets its reach.
- `odr.annotation.undo` takes back a `remove` as well, not only the last
  mark. `onAnnotationChange` says `canUndo`, which a host reads instead of
  `count`: after an erase nothing may be pending and still be undone.
  `clear` drops the history with the marks.
- The eraser takes highlight, underline, strike-out, squiggly and ink
  annotations a pdf already has, those of other programs too, with their popup
  and replies. One the file locks stays. The save is an incremental update, so
  the bytes of an erased annotation remain in the file: it is no redaction.
- A stamp placed on a pdf page can be moved and sized after the file is saved
  and opened again. `PdfFile::annotate` marks it with the subject `Stamp`.
- A page can be turned before it has loaded, and one that loads late keeps its
  size as it is turned.
- A turned page and an added blank one print on a sheet of their own shape.
- Under a single-page layout, marks on a page not shown stay, and a stroke
  begins under the pen in WebKit.
- A selection over text of mixed sizes makes one box per line.
- `odr.annotation` throws on an unknown tool, and on a colour or a width that
  is no number, which made a save fail.
- A stamp placed on a pdf page, such as a signature, can be moved and sized
  until the save. It shows handles once placed, and a tap on it brings them
  back. A corner keeps its proportions, and each drag is one undo.

### Editing

- Composed text (an input method, or a phone's keyboard) is saved wherever the
  caret stands: in an empty list item, after a line break, beside a picture, or
  at an end of a link. It showed on the page and was missing from the file.
- One undo takes back all of a composition.
- A selection that starts or ends in an empty paragraph can be deleted, typed
  over and formatted.
- Under pagination, lists are numbered as they are without it.
- A session takes another participant's slides and text boxes instead of
  disconnecting, and a refused deletion comes back after another's edit.
- Backspace and Delete beside a picture in a text no longer take a character
  too, in browsers that state no range.
- A mark set on the caret applies to composed text.
- A gesture reports one `onEditChange`. Formatting a long selection no longer
  slows down with its length squared.
- A frame an odf transform turns offers no move, which a save refused. Dragging
  the side of a frame without a height saves.
- A refused paste deletes nothing.
- Undo and redo bring back what was typed or pasted after a new paragraph, and
  no longer fail after a list was ended with Enter.
- Another participant's undo of a deletion across links, bold text or lists
  puts everything back where it was.
- Text documents (odt, docx) take the pen and the eraser too. A line hangs on
  the paragraph it starts at and moves with it.
- `Document::insert_stroke` adds a freehand line to a paragraph, also in the
  bindings.
- Slides and drawing pages (odp, odg, pptx) take a pen and an eraser:
  `odr.editing.setTool("pen")` or `("eraser")`, `setPen({color, width})` and
  `getTool()`. The eraser removes each line it touches whole, also one that
  was in the file.
- `Presentation::insert_stroke` and `Drawing::insert_stroke` add a freehand
  line, also in the bindings.
- A drawing without text can be edited, so a blank one takes a picture.
- Sheets (ods, xlsx) take the pen and the eraser too.
- `Spreadsheet::insert_stroke` adds a freehand line to a sheet, also in the
  bindings.
- Tab in an edited text paragraph outside a list or a table types a tab instead
  of moving the focus to the next control.
- Undo and redo work after pagination was switched on or off since the edit.
  They changed the text, then threw and reported no edit, or lost the caret.
- An empty text box's prompt keeps to one line, and is cut short where the box
  is too narrow for it. In a large font it ran onto the box below.
- An optional value of an editing call, such as the `page` of `removeSlide`,
  may be `null` and counts as unstated. The call was refused.
- Adding a row or a column to a table whose rows leave a hole is refused. It
  threw.
- An indented paragraph of an odt or docx that becomes a list item in the page
  loses its left and first-line indent, which won over the level's. A new list
  is moved in by the left one, so the item stays where it was.
- `Paragraph::remove_indent` and `remove_text_indent` take a paragraph's own
  indents away, `ParagraphList::with_indent` moves a new list in, and
  `ListDefinition::indent` states by how much, also in the bindings.
- `Paragraph::set_style` writes `text_indent`, also in the bindings.
- A line drawn on a docx paragraph moves with its indent in the file too.
- A save of Markdown keeps blocks side by side in a list item apart. A quote ran
  into a quote or a paragraph below it, and a table into what follows.
- In Markdown, a list level that is refused behind an empty list item no longer
  changes the document. A paragraph after a code block in an item can go a level
  below that item.
- Saving Markdown no longer crashes where a nested list starts with a quote
  whose text was removed.
- A refused edit no longer disconnects a page where taking it back leaves a list
  item empty.
- In odt and Markdown, Delete at the end of a paragraph and Backspace at the
  start of one reach past list items that hold nothing.
- Paragraphs of odt, docx and pptx can be indented:
  `odr.editing.shiftIndent()` moves the selection half an inch in,
  `shiftIndent(true)` out, and list items by a level. `format` takes the left
  margin as `indent`, and `onSelectionChange` reports it.
- `Paragraph::set_style` writes `margin.left`, also in the bindings.
- Text composed in a plain-text file, as with a Chinese or Japanese keyboard and
  most Android keyboards, is saved. It showed on the page and was in no
  operation.
- Undo and redo in a plain-text file leave the caret at the edit instead of at
  the start of the line.
- `Document::save` with a password writes an encrypted file: OpenDocument with
  the encryption of ODF 1.2 and docx, xlsx and pptx with the agile encryption
  of Office. `is_savable(true)` and `FileTypeCapabilities::encrypt` are true
  for them. A flat OpenDocument file cannot be encrypted. A password that is
  empty or holds a NUL throws `std::invalid_argument`.
- An xlsx or pptx that was opened with a password no longer saves without one.
  `is_savable()` was true for it, and the save wrote it in the clear.
- `Document::remove_password` lets a document that was opened with a password
  be saved without one. It is `removePassword` in Java, Swift and JavaScript.
- In a session, undoing a deletion across paragraphs that took whole runs of
  bold text, links or list items no longer fails or puts them into the wrong
  paragraph.
- In a session, a split can be redone after a list change was undone and
  redone, and undoing a list change over nested items no longer fails.
- In Markdown, an item can go back into a list nested in one of the other
  kind.
- An emptied cell of an ods counts as empty in the formulas a save computes,
  where products and the sums over them became `#VALUE!`.
- Spaces beside a tab, a line break or the edge of a paragraph are kept when an
  odt is saved.
- A tab or spaces at the start of a Markdown paragraph are kept when it is
  saved.
- A drawing on a sheet no longer locks the cell A1. The reason `shapes` is not
  given any more.
- An element of an OpenDocument master page has the same id on every platform.
  It followed the order of a hash map, so a session between platforms could
  address another element.

### Documentation

- The documentation is at [docs.opendocument.app](https://docs.opendocument.app/),
  with guides and a reference of the C++, Python, Java, Swift and JavaScript
  APIs. It follows the latest release.
- The formats table of the readme groups the formats by family, and says what
  Read and Edit mean.
- The API a rendered page offers on `window.odr` has a
  [reference](https://docs.opendocument.app/page/): every call, callback and
  type. It is generated from the TypeScript declarations in
  `frontend/page-api.d.ts`.
- The design docs on the site are shorter and fewer: each keeps the decisions
  and their reasons, and related ones are merged. The formats table lists jp2,
  psd, wmf and emf, which open but do not render.

### Formats and rendering

- docx freeform shapes with an explicit colour are drawn.
- A floating docx picture in an indented paragraph stands where Word puts it,
  no longer one indent too far right.
- pptx freeform shapes and their outlines are drawn.
- Lines keep their round or square caps.
- xlsx freeform shapes with an explicit colour are drawn.
- Cells of an OpenDocument spreadsheet that are set to wrap show their text on
  several lines, as far as the height of the row allows.
- In every spreadsheet, a cell that wraps breaks a word longer than the column,
  shows all of its text when merged over several rows, and keeps a number on one
  line.
- `HtmlConfig::fragment` writes a view as an element to put into another page:
  its styles and its content, without `<html>`, `<head>` and scripts. With a
  `name_suffix` of its own for each, a page holds any number of views, created
  with `odr.create`.
- Every style rule starts at `.odr-document`, the class of `<body>`, instead of
  `body`, `:root` or a bare element. The `--odr-*` variables are stated there
  too: an override on `:root` no longer wins, one on `.odr-document` does.
- `HtmlConfig::name_suffix` ends the class names, the ids and the pdf fonts the
  renderer makes up, so that views of several files do not clash in one page.
  Empty by default.
- An encrypted OpenDocument file whose manifest names its namespace with
  another prefix than `manifest` is recognised as encrypted and opens.
- Pictures, charts and drawings on a sheet are no longer cut off after the
  first rows.
- An editable sheet no longer carries the text editor's scripts, which did
  nothing there. Its page is about 260 KB smaller.
- A pdf and a formula are computed the same on every platform. On arm64 a
  coordinate could differ in the last digit, and on x86-64 `MOD(3,0.1)` of an
  xlsx was 0 where it has no certain answer.

### Spreadsheets

- An edit that many formulas read shows their results in one layout. The first
  row of a 5,000-row balance took twice as long to edit, and 42 seconds in a
  page without lazy layout.
- A cell that states an error without its text, as `t="e"` without a value in
  xlsx, reads as empty. The page stopped computing the sheet's formulas, and a
  save computed none that reads the cell.
- A read-only sheet selects a range of cells: a drag, or Shift with a click or
  an arrow. The arrows, Tab and the Ctrl jumps move the pinned cell there too.
  A drag across cells no longer selects their text as well, and a click on the
  pinned cell collapses the range.
- Copying a selected range of cells writes it tab-separated, as spreadsheets
  paste it.
- The page computes a chain of formulas the file states no results for, however
  long it is. Past 16 cells it showed no result.
- A computed result no longer lands in another cell after its row or column was
  deleted.
- Under a sort, a selection, a copy, a format and a row edit reach the rows as
  shown, not the rows between the two numbers.
- `getOperations()` takes in what an open cell editor holds, and
  `disable()` commits it.
- Delete and Backspace clear the whole selection, a selected row or column too.
- Another participant's edit no longer closes an open cell editor. An undo a
  session cannot be told exactly, as of an overwritten boolean, is refused.
- Enter that ends a composition no longer commits the cell.
- The arrows, Tab and Enter scroll to the cell they reach, and a click in the
  cell editor keeps the selection.
- Every row deleted and undone stands above the empty grid again.

### Build and packaging

- The scripts and stylesheets of the pages are bundled and minified, the scripts
  to less than half their size. Configuring downloads esbuild for it, about
  4 MB, pinned by hash. A build without a network names one with `ODR_ESBUILD`.
  `ODR_FRONTEND_MINIFY=OFF` leaves both readable.
- With `HtmlConfig::embed_shipped_resources` off, the text editor is
  `document-editor.js`, which was `document.js`, and the sheet editor
  `sheet-editor.js`, which was `sheet-editing.js`. `blocks.js` is part of
  `search.js`, and `highlight.js` of `editing.js`.
- `@opendocument/odr-core/page` gives TypeScript the types of `window.odr` on a
  rendered page.
- The npm and Maven packages name [opendocument.app](https://opendocument.app/)
  as their homepage, as the Python and Conan packages do.

### Fixes

- `capabilities_by_file_type` and `DecodedFile::capabilities` say that Pages,
  Numbers and Keynote files can be decrypted, as they can.

### Host page API

- A page can create and destroy its document. `odr.destroy()` ends the one of a
  rendered page: its listeners, timers and overlays go, and the markup stays. A
  host that sets `window.odr = {autoStart: false}` ahead of the scripts creates
  it with `odr.create(root, callbacks)` on an element of its choice, one at a
  time.
- A host can call `destroy()` from inside any callback. What called it threw a
  `TypeError` before.
- `destroy()` calls no callback. It called `onEditModeChange` on a document that
  was being edited.
- `odr.sheet`, `odr.sheets` and `odr.editing` offer what `page-api.d.ts`
  declares. The calls beside it are gone, such as `odr.sheet.valueAt` and
  `formulaAt`. A double click on the cell stands in for `odr.editing.editAt`.
- `odr.sheet.pin(position)` is removed. `odr.goToCell(column, row)` selects a
  cell of the current sheet and scrolls to it. No call stands in for
  `pin(null)`: Escape or a click outside the sheet clears the selection.
- `odr.editing.hasModule()` is removed. `odr.editing.loadFormulas()` tells
  whether the page computes formulas, as a promise and no longer a boolean, and
  loads the module for it. Only an editable spreadsheet has it.
- A search finds no hit inside a Hangul syllable or a voiced kana, and takes a
  line break as a space.
- Read-aloud no longer repeats the end of a paragraph that a search has marked.
- `setZoom(null)` and `setTextScale(null)` change nothing.

### Text documents and presentations

- A space that stands alone between two formatted words, links or fields is
  shown and saved. LibreOffice writes one between a bold and an italic word; the
  words ran together, and a save without any edit took the space out of the
  file.

## v7.16.1 - 2026-12-19

### Editing

- Text composed in a text shown in pages is saved where it is all its line
  holds, or where it replaces a whole run of one format, such as a bold word.
  It was lost, or went into the text beside it.
- Text typed on an on-screen keyboard over a selection of differently formatted
  text, or of several paragraphs, is saved, and so is what it replaced. Either
  could show on the page and be in no operation.
- Text composed in WebKit, as with a Japanese or Chinese keyboard on iOS, is
  saved where it is all its line holds. The line went from the page.
- A new OpenDocument file states version 1.2, so OpenOffice opens it without a
  warning.
- The title and text of a new `.odp` slide are placeholders in other office
  apps, to click into. They were empty boxes nobody could see.
- A title or text of an `.odp` nobody typed into takes text. OpenOffice and
  LibreOffice save it without a paragraph, so the page had nowhere to type. One
  left empty is saved as it was.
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
- Text typed on an on-screen keyboard into an empty line is saved: a new text
  box, the line after Enter, or one whose text was deleted. It showed on the
  page but was in no operation.

### Formats and rendering

- The outline of Fontwork and WordArt scales with the slide. It was a hairline
  on a phone, so the text showed its fill colour only.
- With `HtmlConfig::format_html`, Fontwork takes the width of its shape. It took
  about half of it.
- A line spacing in percent is as wide as in office apps, in OpenDocument,
  Word and PowerPoint files. It was taken of the font size and not of the
  font's line height, so single spacing came out too tight and 150% as little
  more than single.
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

### Host page API

- The dark theme keeps the colour of another participant's caret and name, and
  of the block read aloud where the browser paints no highlights. They were
  see-through.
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
- A slide show covers the page in the dark theme too, where the view showed
  beside the slide.
- A slide show runs in Chrome and WebView before 87 too, where it showed an
  empty black page.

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

## v7.16.0 - 2026-12-15

- Large legacy Office files (`.doc`, `.xls`, `.ppt`) and encrypted ones open
  much faster. Every read walked the stream's sector chain from its start; a
  5 MB `.doc` took 33 seconds and now takes less than one.
- A pdf title filled with a picture shows in an older webview too. Chromium 91
  left it out when the page was drawn before the font had loaded.
- A table in an OpenDocument text or slide keeps its column widths, and a word
  wider than its column breaks. Wide content pushed the table off the page.
- So does a table inserted into an `.odt` while it is edited. It did only once
  the document was opened again.
- A paragraph next to a docx heading with numbering of its own opens a list of
  its own. It took the heading's, and showed no bullet where that shows no
  marker. The same holds next to an odt list without markers.
- `ListDefinition::numbers_headings()` tells whether the items of a docx list
  are all headings.
- Text an odt, docx or doc hides is not shown, found by search or read aloud,
  and a paragraph of nothing else takes no line. `TextStyle::hidden` tells it.
- Runs of spaces and tabs in a text or slide keep their width in a browser
  before Chrome 114 or Safari 17.4, such as the webview of an older Android.
- A host that scrolls the page right after it loads, to restore a place, keeps
  that place. The page went back to the top.
- `odr.setPage` right after `odr.annotation.rotatePage` stays on that page. A
  webview could move on, and the next page tool took another page.
- A search hit shown right after a change of the zoom stays in view. The page
  went back to where it was.
- `odr.editing.moveSlide({by: -1})` moves a slide by as many places, and
  `odr.editing.currentSlide()` tells which slide a slide tool takes. A tool no
  longer takes a selected slide that the reader scrolled away from. A move
  puts the caret in the moved slide, so moving again takes the same one.
- A slide show that ends after the device turned leaves the view at the slide
  shown last. It could be at another one.
- `HtmlConfig::embed_fonts` embeds every font file the font sources offer as
  data urls. The npm package does so by default: a sandboxed frame cannot load
  linked ones.
- `HtmlView::kind()` tells whether a view shows the document, a slide, a sheet
  or a page.
- `odr.preparePrint()` loads every part of the page, its fonts and its images
  before a print, and always answers; `odr.onPrintReady` hears it too.
- A print of a text document leaves out the reader's text scale.
- `odr.onReady` tells a host what a page offers, as `odr.getCapabilities()`
  answers: the edits and format keys its document takes, annotation, pages,
  search and more.
- Removing the only slide is refused with the reason `lastPage`, and
  `odr.onAnnotationRefused` tells the same for the last page of a pdf.
- `HtmlView::page_size()` gives the size of the first page in points, such as
  for the paper of a print.
- `odr.getPosition()` tells where the reader is, and `odr.setPosition` goes
  there in this or another render of the same file, in any layout and once the
  page is laid out. A text tells the place in its text, so it survives another
  layout, text size or width.
- Under the continuous layout, `odr.setPage` and `#page=N` go to a page of a
  text that is not laid out yet. They did nothing before.
- `HtmlConfig::host_origin` names the page that may call the script API of a
  view in a frame through `postMessage`, also where the frame is sandboxed. It
  gets answers and the `odr.on*` callbacks the same way. Off by default.
- A page that shows alone and is smaller than the screen stands in the middle
  of it: under `HtmlPageLayout::single`, and the only page of a document. So
  does a picture. They stood at the top. A sheet stays there.
- A paginated text keeps the reader's place when its pages are laid out anew,
  after a rotation, another text size, a font that arrives late or a print. In
  a long document on a slow device it ended up pages away.

## v7.15.1 - 2026-12-15

- In a paginated text, typing after a paragraph became a list item, as `- `
  at its start makes it, stays in that paragraph. It went into another one.
- A list change keeps the caret or the selection where it was. It selected
  the whole item, so the next key replaced its text.
- `odr.editing.removeTable` works in a paginated text, and the caret goes
  into the paragraph after the table, else the one before it.
- A press on a picture in a paginated text selects it, with a handle to
  resize it, and Backspace or Delete takes it away.
- In a paginated text, a block put before the first one, such as a table,
  shows. Only a new layout showed it.
- Formatting the word at the caret keeps the caret. It selected the word, so
  the next key replaced it.
- Undoing the list that `- ` made puts the caret after the marker again.
- `capabilities_by_file_type` says that markdown can be edited.
- `odr.editing.insertComment` keeps the selected text and puts the comment
  after it. It replaced the selection.
- `odr.editing.supports` answers false for a table, a picture or a comment
  where the file or the page takes none, as markdown, slides and the scope
  `paragraph` do.
- The text of a cell takes the automatic colour in ods and xlsx:
  `odr.editing.format({color: null})`, and a `font_color` with alpha 0 in
  `Sheet::set_cell_style`.
- A change of a text colour or highlight names the one the run or the cell
  stated before, null for automatic. It named the one shown, such as that of
  dark mode, and taking the change back wrote it into the file.
- `color: null` on a run in an odt or docx link gives the link's colour back.
  It made the run black.
- The page shows a `color: null` as the next render does. An xlsx cell on a
  dark fill turned white.
- A link selected whole takes formatting and typing. It showed the handles of
  a picture and took neither.

## v7.15.0 - 2026-12-14

### Review fixes

- Table row and column deletion invalidates retained handles safely; column
  edits preserve the IDs of surviving columns. Unmerge refuses a removed
  non-paragraph without restoring it.
- Failed edit rollback resolves created names correctly. An HTML edit session
  whose rollback cannot complete refuses further edits until reloaded.
  Rebasing rejects fractional coordinates before transforming them. Transform
  coordinates reject overflow, multi-range sheet presence moves
  consistently, and refused remote styles leave no extra cells behind.
- Markdown saves preserve backslashes and entity-like text in link targets;
  new nested lists use Markdown's numbering. Comments reject invalid dates
  and frames reject non-finite dimensions before writing them.
- `FontFace` and `FontSource` live in `<odr/font.hpp>`; the old `HtmlFontFace`
  and `HtmlFontSource` names remain aliases. Font CSS escapes HTML delimiters,
  embedded font aliases remain available, and browser font discovery and
  selection preserve quoted family names, including commas in ODF family lists.
- Automatic text colour overrides inherited colour in ODF and DOCX and stays
  legible over solid dark fills, including after a browser edit. Slide builds
  advanced during a transition stay advanced. Tall PDF stamps respect
  their configured width, and page arrangements validate references and
  rotation without overflowing.
- Text detection rejects binary control data and invalid UTF-8 prefixes.
  Empty encrypted blocks still validate their key and IV, finished deflate
  streams reject another finish safely, JPEG decoding releases its state on
  allocation failure, and archive entry sizes are checked before narrowing.

### Editing

- A markdown document saves: `Document::is_savable()` is true and
  `Document::save` writes markdown. A block no edit touched keeps its bytes,
  and what lies between blocks (link definitions, html, rules) stays.
- A markdown document is editable like an odt: typing, Enter, Backspace,
  removal and bold, italic and strikethrough. A block holding what the model
  does not, such as an image or raw html, stays read-only. The page refuses
  what markdown cannot hold, as the new body attributes `data-odr-formats`
  and `data-odr-inserts` state.
- Markdown lists edit like odt ones: a paragraph goes into a list and out,
  a level down and up, and a numbered list starts again. Two lists of one
  kind side by side are written with the other marker, as markdown needs.

- A pdf view removes, moves, turns and adds pages:
  `odr.annotation.removePage`, `movePage`, `rotatePage`, `insertPage` and
  `getPages`, undone like a mark. `getAnnotations` then says version 2 with
  the pages to keep, and `PdfFile::annotate` writes them in the same
  incremental update.
- A pdf page takes a stamp the host keeps, such as a signature:
  `odr.annotation.setStamp({strokes})` and the `"stamp"` tool. A tap places
  it at `stampWidth` points wide, a drag fits it in the box drawn, and it is
  written as ink in the pen's colour and width, so undo and save work as for
  drawing.
- A comment's text edits in place in the page: its popover takes the caret,
  and typing, Enter and Backspace work there as in any paragraph, without
  reaching the text around it.
- A comment goes in and out of an odt or docx: `insert_annotation_before`,
  `insert_annotation_after` and `append_annotation` with author, date and
  one paragraph of text, in the bindings too, and `remove`. A docx without
  comments gets the part, its relationship and content type. The op
  `insertAnnotation` and `odr.editing.insertComment` put one at the caret; a
  selection or Backspace takes it away.
- Tab and Shift+Tab move the caret from cell to cell of a text table, and
  Tab past the last cell adds a row.
- Rows and columns of a text table come and go in odt and docx:
  `Table::insert_rows`, `delete_rows`, `insert_columns` and
  `delete_columns`, in the bindings too. Merges grow and shrink with them.
  The sheet ops take an `id` for a text table, and
  `odr.editing.insertTableRow`, `removeTableRow`, `insertTableColumn` and
  `removeTableColumn` work at the caret's cell.
- A table goes before a paragraph of the body in odt and docx:
  `Document::insert_table_before`, in the bindings too, as wide as the text,
  with plain borders and an empty paragraph in each cell. The op
  `insertTable` and `odr.editing.insertTable` put one at the caret, as Word
  does.
- A picture goes into the text or onto a slide or drawing page:
  `insert_image_before`, `insert_image_after` and `append_image`,
  `Presentation::insert_image` and `Drawing::insert_image`, in the bindings
  too; PNG, JPEG or GIF. The package gets the part, with its manifest entry,
  relationship and content type. The op `insertImage` carries the bytes as
  base64, up to 10 MiB, and `odr.editing.insertImage` puts one at the caret or
  on the page.
- A picture or a table goes with the frame it is all of, in odt, odp, docx
  and pptx, so no empty frame stays behind. **Breaking:** `Document::remove`
  refuses a table row or cell with `UnsupportedOperation`, as it did a
  column, since it left the grid's spans broken.
- A frame moves and takes another size, in odt, odp, docx and pptx:
  `Frame::move_to` and `Frame::resize` in C++ and the bindings, the op
  `setFrameBox`, and on the page handles on a selected frame, which a slide's
  frame can also be dragged by.
- On the page, a press selects a picture and Escape a slide's text box;
  Delete or Backspace removes it. `odr.editing.removeTable()` removes the
  table the caret is in.

- Shift+Enter puts a line break into a paragraph, and Backspace or Delete
  next to one takes it out, in odt, odp, docx and pptx. The page refused it.
  The op is `insertLineBreak`; `Document::insert_line_break_before`,
  `insert_line_break_after` and `append_line_break` are the C++ calls.
- A run takes a font and goes up or down for superscript or subscript, in
  odt, odp, docx and pptx: `format({font, position})` and
  `toggle("superscript")` or `toggle("subscript")` on the page, with the
  browser's own chords for both. `Text::set_style` writes `font_name` and
  `font_position` and no longer refuses them.
- A docx run marked superscript or subscript shows raised or lowered.
- A run's colour goes back to automatic with `format({color: null})`, in odt,
  odp, docx and pptx; through C++, a `font_color` with alpha 0.
- In an odt or docx list, Enter opens the next item and the markers after it
  count on; Backspace at the start of an item, Delete at the end of the one
  before and a delete across items join the paragraphs, and an item or list
  left empty goes. `split_paragraph` and `merge_paragraph_with_next` do the
  same in C++, which used to refuse a docx list or leave an odt item with two
  paragraphs.
- On the page, typing `- `, `* `, `1. ` or `1) ` at the start of a paragraph
  makes it a bulleted or numbered list item; one undo keeps what was typed.
- A paragraph goes into a list, bulleted or numbered, at a level, and out of
  it again, in odt and docx: `Paragraph::set_list` and `remove_list` in C++,
  `Paragraph::list` to read it back, and the op `setParagraphList`. Without a
  list style it takes the one of a list of its kind next to it, else a default
  the document gains on first use; a docx without lists gains a numbering
  part. Leaving the middle of a list keeps the numbers after it counting on.
- A docx list ends where a first-level item has another `w:numId` of another
  `w:abstractNum`; a restart of the same numbering goes on in the list.
- The page makes lists: `format({list: "ordered" | "unordered" | null})`,
  `format({level})`, and `toggle("orderedList")` / `toggle("unorderedList")`,
  which on a caret in a list switch the whole list. Tab and Shift+Tab move an
  item a level. Enter in an empty item and Backspace at the start of one take
  it out of its list. `onSelectionChange` reports `list` and `level`.
- The page restarts a numbered list at an item or lets it count on:
  `format({listStart: n | null})`, with `listStart` in `onSelectionChange`.
- The page gives a list level another number format or bullet glyph:
  `format({listLabel: {format} | {bullet}})`, with `listLabel` in
  `onSelectionChange`.
- The bindings put a paragraph into a list and out: `ParagraphList` and
  `Paragraph.list` / `set_list` / `remove_list` in Python, Java and Swift, and
  `Document.paragraphList` / `setParagraphList` in JavaScript.
- The bindings tell how a list item was counted and what a list's style
  defines: `ListItem.count` and `List.definition`, with `ListCount`,
  `ListDefinition`, `ListLevel` and `ListNumberFormat`, in Python, Java and
  Swift (`ListElement.definition` in Java), and `Document.listItemCount` /
  `listDefinition` by paragraph id in JavaScript, spelled as `data-odr-count`
  and `data-odr-list`.
- A numbered list starts again at an item, at 1 or any number, or counts on,
  in odt and docx: `Paragraph::set_list_start` and `list_start` in C++ and the
  bindings, and the op `setListStart`. On the first item of a list, counting
  on continues the numbered list before it, as Word's "continue numbering"
  does.
- A list level takes another number format (`1`, `01`, `a`, `A`, `i`, `I`) or
  bullet glyph in odt and docx: `ListLabel` and `Paragraph::set_list_label` /
  `list_label` in C++ and the bindings, and the op `setListLabel`. Each list
  the editor makes has a list style of its own.
- pptx paragraphs go into bulleted and numbered lists and out, change level
  and take another number format or glyph, in the core, the bindings and the
  page. A restart refuses in pptx.

### API

- `ListItem::count()` tells how an item was counted, as a `ListCount` of
  `ListLevel`s and a `ListNumberFormat`, so a host can number its markers
  again after an edit; absent where the engine states none.
- `List::definition()` tells a list's style and every level of it, as a
  `ListDefinition`, so a host can mark an item at a level no item showed yet.
- `ListDefinition::family()` names the lists a level's label change reaches
  beyond those of its style: in docx, every `w:numId` of one `w:abstractNum`.
- `ListDefinition::can_restart()` tells whether an item of the list can start
  its numbering again; a pptx list cannot.

### HTML output

- `odr.getPage()` and the `#page=N` it writes name the page at the top of a
  continuous view when the page before still shows a pixel or two of its
  foot, as WebView 83 leaves it after scrolling to `#page=N`. A host that
  reopened at the page the hash named went back one page each time.
- `odr.setColorScheme("light" | "dark" | null)` overrides
  `prefers-color-scheme` for a render with `HtmlColorScheme::system`; `null`
  restores it. An Android webview reports the app's theme there, so a host
  keeps a document light in a dark app with this.
- A pdf whose embedded CFF fonts keep a glyph's width behind a subroutine
  call no longer draws its letters on top of each other: the width is read
  through `callsubr` and `callgsubr`.
- A presentation view presents: `odr.presentation.start(index)`, `stop()`,
  `next()`, `previous()` and `state()` show one slide at a time fitted to
  the window, stepped by keys, taps and swipes, and
  `odr.onPresentationChange` tells the host. A hidden slide is skipped:
  `Slide::hidden()` reads pptx `show="0"` and odp
  `presentation:visibility="hidden"`, and the view marks it
  `data-odr-hidden`.
- A slide show plays slide transitions: `Slide::transition()` reads pptx
  `p:transition` (also inside `mc:AlternateContent`) and the odp drawing
  page style into a fade, push, wipe, cover, uncover, split or zoom with
  its duration and the time after which the show goes on by itself; the
  view writes it as `data-odr-transition`.
- A slide show plays builds: `Slide::animations()` reads the main sequence
  of pptx `p:timing` and the odp `anim:par` tree into entrances and exits
  of frames and paragraphs (appear, fade, fly, wipe, split, zoom), each
  with its click step, delay and duration. The view writes them as
  `data-odr-animation` on each target and `data-odr-steps` on the slide,
  and `odr.presentation` steps through them.
- Fonts come from `HtmlConfig::font_sources`, asked in their order: the
  document's own (`HtmlFontSource::document()`), a `directory` of font
  files, `faces` the host lists by file or url, and the `system()`. A face
  a file serves gets an `@font-face` whose `src` follows that order, and a
  browser fetches it only for text that uses it. Every font name is followed
  by its metric-compatible stand-ins: Calibri by Carlito, Arial by
  Liberation Sans and Arimo, and so on.
- Font sources in every binding: `HtmlFontSource` and `HtmlFontFace` in
  Python, Java and Swift, and `fontSources` in wasm as plain objects
  (`{type: "faces", faces: [{family, url, weight: "bold"}]}`).
- The fonts a document embeds show: odf `svg:font-face-uri`, docx
  `w:embedRegular` and its kin (obfuscated `.odttf`), and pptx
  `p:embeddedFont` (Embedded OpenType `.fntdata`; not one compressed with
  MicroType Express).
- `odr.fonts.missing()` tells the families a view names that no font draws,
  and `odr.fonts.add(family, source)` loads one into the open page.
- pptx WordArt (`a:prstTxWarp`) draws like Fontwork: a warp fills the box,
  a follow-path preset keeps its height, and text on a curve is laid out
  straight. The box keeps its fill, and the text keeps its own color.
  `Frame::text_path` answers for it on a box of `ShapeType::none`.
- `odr.setTextScale(f)` makes the text of a text document `f` times its size,
  from 0.5 to 4, and wraps its lines anew; pages keep their size, so there
  are more of them. The text read stays at the top of the viewport.
  `odr.getTextScale()`, and `onTextScaleChange` through the host bridge as
  `textScaleChange`. The editor reports and records the sizes the document
  states. `HtmlConfig::text_scale` opens the view at a scale, in the bindings
  too (`textScale`).
- `HtmlPageLayout::single` shows a paginated text document (odt, docx, doc,
  rtf, …) one page at a time, as it does slides and pdf pages. Pagination
  keeps two pages ahead of the one shown; `odr.setPage`, End and `#page=N`
  turn to a page it has yet to reach once it is there, and the page shown
  follows the caret onto the next page while typing.
- Comments in odt and docx show: a marker where the comment sits and, while
  it is hovered or focused, its author, date and text. They read as
  `ElementType::annotation`, an `Annotation` with `author()` and `date()`
  and its paragraphs as children, in the bindings too; plain text leaves
  them out.
- pptx pictures (`p:pic`) show, at their place and size.
- pptx bullets and numbering show: `a:buChar`, `a:buAutoNum` and `a:buNone`
  through the master, layout and shape list styles, counted as LibreOffice
  counts them, with symbol-font glyphs in Unicode. A paragraph's `indent`
  applies.
- A list item whose paragraph hangs draws its marker in the hang rather than
  in an indent of its own.
- A paragraph that ends in a line break shows its empty last line.
- A docx list item a level deeper than any before it no longer leaves the
  level above unopened: the next item there counts on from it (`1.1.`, then
  `2.`), as LibreOffice numbers it.
- A docx list counts on through every `w:numId` of one `w:abstractNum`, as
  Word and LibreOffice number it, where each `w:numId` started again at 1;
  a `w:startOverride` starts its level again only where its `w:numId` is
  first used.

## v7.14.0 - 2026-12-12

### HTML output

- `HtmlConfig::page_borders`, on by default, in every binding. Off, slides,
  drawing pages and pdf pages run edge to edge on screen, without the gaps,
  margins and shadows of the column; `min_content_margin` still applies.

## v7.13.0 - 2026-12-12

### File types

- RAR, tar and gzip files open as an archive listing like zip, read through
  libarchive (`FileType::roshal_archive`, `tape_archive` and `gzip`). RAR 4
  and 5: an encrypted entry is listed, and reading it throws
  `FileEncryptedError`. A gzip of a tar lists the tar; of any other file, that
  one file.

### HTML output

- An image's `alt` is empty, so a screen reader skips it. It said "Error:
  image not found or unsupported" for every picture, shown or not. A picture
  that fails to load still shows that text.
- A picture's `alt` is the text alternative its author gave it: `svg:title`
  or `svg:desc` in ODF, `descr` or `title` in DOCX, `descr` in XLSX, so a
  screen reader reads it. A file name, which Word fills in when nobody wrote
  one, is skipped for the next field, and a picture Office marks decorative
  has none. A described picture that fails to load keeps its description,
  and so does an external one that is not loaded.

### API, files and saving

- `Image::description()` returns that text alternative: `description()` in
  Python and Java, `imageDescription` in Swift, clear of
  `NSObject.description`.
- A corrupt compressed stream fails instead of inflating without end. One
  fuzzed PDF grew to gigabytes of memory until it was killed.

### Text documents and presentations

- An OpenOffice.org 1.x document (`.sxw`, `.sxc`, `.sxi`, `.sxd`) shows its
  whole body. One that starts with sequence declarations was blank, and any
  other showed only its first paragraph or table.

### PDF

- A PDF whose producer left out an `endobj`, as TXT2PDF does, opens. It
  failed with "expected stream".
- A PDF stream whose `/Length` is wrong, as Canon printers, macOS Quartz and
  others write it, is read up to its `endstream`. The file failed with
  "unexpected characters (expected: endstream …)".
- A PDF with a compressed stream that stops early opens and shows what the
  stream holds, as macOS Preview annotations, HP scanners and others write
  them. It failed with "deflate: stream ends early".
- A damaged PDF is rebuilt even when a line in it starts with a number that is
  no object header, such as the second row of a form field's rectangle. The
  rebuild failed with "invalid or out-of-range PDF integer".
- A PDF whose fonts carry the text mapping Acrobat PDFWriter or cairo writes
  opens. PDFWriter puts PostScript inside a dictionary there, and cairo puts
  the font file name with its spaces; either failed the whole file with "not
  a name" or "invalid PDF number".
- A PDF locked with only an owner password opens without asking for one when
  its encryption settings sit in separate objects. It asked for a password.
- A comment between a PDF stream's `endstream` and `endobj` is skipped. The
  file failed with "unexpected characters (expected: endobj …)".
- A PDF whose cross-reference table gives a free entry the generation 65536
  is read through that table instead of being rebuilt.
- A PDF page whose content list names something that is no content stream, as
  iLovePDF, PDFsam or a later edit can leave it, shows the rest of its
  content. The file failed to open.
- A PDF opens when a page sits directly in the page list rather than in an
  object of its own, or when the document's page tree is the one page itself.
  Such a page cannot be annotated: `annotate` throws `std::invalid_argument`.
- A PDF page opens when its annotation list is no list or names something
  that is no annotation, which PyPDF2 and others write. A link whose
  rectangle has a corner in a separate object is placed. Either failed the
  file.
- A PDF page opens when a font or image it lists is no font or image, when a
  list of them is no list, or when a drawing's bounding box has a corner in a
  separate object. The entry is left out; the file failed to open.
- A PDF page with a malformed instruction in its drawing, such as a number
  written `.020.594` or a font named `undefined`, shows everything else on the
  page. One such instruction failed the whole file.
- A PDF whose compressed data ends in the middle of a row of a predicted
  stream opens, with that last row as far as it goes. The file failed with
  "data not a whole number of rows".
- A PDF with an image or a drawing that cannot be decoded opens, and only
  that image or drawing is missing. One broken stream failed the whole file.
- A PDF that nests many clipping paths opens in a fraction of a second. One
  such page took two minutes and over 6 GB of memory.
- A PDF whose names carry a stray `#` opens, the `#` read as itself.
- A PDF with a stray value in a dictionary, such as a font name with an
  unescaped space, opens. The stray value is dropped with a warning.
- A PDF whose page tree leaves out `/Type` opens. A node with `/Kids` is read
  as a branch of the tree and one without as a page; it failed with
  "map::at: key not found".
- A PDF whose trailer names its catalog with the wrong generation opens. The
  catalog is found by scanning the file, as when the trailer has none; it
  failed with "bad_variant_access".
- A PDF that writes its cross-reference offset on the `startxref` line, or
  its first subsection on the `xref` line, has that table read rather than
  the file rebuilt.
- A PDF whose streams end in `endstrea`, one letter short, opens where the
  stream length lands on it.
- A PDF that refers to an object with the wrong generation number opens,
  the reference read as the one object of that number. It failed with
  "bad_variant_access".
- A damaged PDF in which one page cannot be read, or whose page tree loops,
  opens with the pages that can be read. It failed as a whole.
- A PDF whose last object has no `endobj` before the cross-reference table
  opens. It failed with "expected stream".
- Text whose producer writes an operator inside a `TJ` array is shown. The
  whole array was dropped.
- Large PDF images in gray, indexed, RGB or ICC RGB colour convert up to twice
  as fast. Each sample value's colour is worked out once, not once per pixel.
- A font program that a PDF embeds many times over is read and written once.
  A 133-page file that embeds one 369 KB font 410 times converts in 6 s
  instead of 49 s, peaks at 431 MB instead of 1.9 GB, and its document shrinks
  from 275 MB to 64 MB.
- A PDF's CMYK photos show in their colours. A browser reads every CMYK
  JPEG as inverted, so they showed like a negative, and transparent ones on
  black; about one PDF in fifteen of a web sample has them. Such a JPEG, and
  one with a `/Decode` or a colour space a browser does not know, is decoded
  and written out again as RGB. New dependency: `libjpeg-turbo`.

## v7.12.6 - 2026-12-06

### Viewing

- A paginated text document whose layout fails shows its text at once, as
  before v7.12.4. It stayed blank for five seconds.
- A pdf of many small streams takes much less memory to open. Since v7.12.0
  each stream kept 64 KiB of spare room, so a book took 220 MB instead of
  64 MB, and a large manual 870 MB instead of 550 MB.

## v7.12.5 - 2026-12-06

### Spreadsheets

- An editable sheet does not load its formula module in a browser older than
  Chrome 74, such as the WebView 69 of an Android 8 phone that never updated
  it. There the module aborted at times as editing began. Editing works as
  in a page without the module: a formula cell is locked, and one that reads
  an edited cell is marked stale instead of computed.
  `odr.editing.hasModule()` says whether the page computes with it.

## v7.12.4 - 2026-12-06

### Viewing

- A paginated text document opens without flicker. It used to paint once at
  actual size before the fit, fade its pages in from half opacity, and lay them
  out and fade them in a second time a moment later.

## v7.12.3 - 2026-12-06

### Spreadsheets

- The formula module of an editable sheet loads in a WebView before Chrome 85,
  down to 74. Before, its script did not parse there, and no formula cell
  computed after an edit.

## v7.12.2 - 2026-12-04

### File types

- A pdf is recognized with up to 64 KiB of other data before its header, such as
  a long HTTP response header. It was 1 KiB.
- A jpeg is recognized whatever its first segment, such as an ICC profile or
  XMP.

### Bindings

- Java: `new File(path, name)` takes a name cut inside a character, such as half
  an emoji, and replaces the half with U+FFFD.

## v7.12.1 - 2026-12-04

### Editing

- A page kept after a save can edit what it created before it. The next
  `Document::edit` refused with "has not been created".
- `Document::edit` refuses to create an element under an id an earlier call on
  the same document used.

### Formulas

- A formula that reads a removed sheet shows `#REF!`. It was empty in an ods and
  kept its old result in an xlsx.

### File types

- Binary data without a NUL byte is no longer taken for text.

### Host page API

- `odr.editing.documentColors()` no longer throws in old WebViews, such as 58.

## v7.12.0 - 2026-12-04

### Editing

- Late session edits recognize a created element by either its client-scoped
  name or its numeric id, so mixing them no longer misplaces inserted text.
- Plain-text sessions reject fractional offsets and unsupported version
  numbers without changing the text or revision.
- Delayed presence messages no longer hide newer selections or bring back
  participants who have left.
- `odr.annotation.redo` brings back the pdf mark that `undo` took, and
  `odr.onAnnotationChange` says in `canRedo` whether there is one.
- `odr.editing.insertTextBox`, `insertSlide`, `removeSlide` and `moveSlide` take
  the current page where nothing is selected. `insertTextBox` without `x`, `y`,
  `width` and `height` puts the box in the middle of the page.
- The page scrolls to the caret after an edit, above an on-screen keyboard too.
  With pages on, typing on a slow device no longer scrolls away from the caret.

### Viewing

- A page states its document's language in `<html lang>`, where the document
  has one. Only odf does so far.
- Pagination of text documents works in Chromium and WebView before 86. With
  `text_document_margin` the document came out blank there, without it the
  pages vanished on the next layout.
- Search marks, selections and highlights in a pdf sit on their words in Safari
  and in Android WebViews without `text-justify`, including pages initially
  hidden by the single-page layout.
- Cyrillic and other non-Latin text in a pdf no longer goes missing where its
  TrueType font names the letters in `/Differences`.
- Text in a pdf no longer overlaps where its font keeps the glyph widths in an
  indirect object.
- An ods sheet draws the empty grid past its content, up to the format's
  16,384 columns and 1,048,576 rows, whatever size the file states. Many ods
  files state only their content and had no grid.
- A link to a place in the document (`#p2`) scrolls there in an `about:srcdoc`
  frame, instead of navigating the frame to the page that embeds it. Under
  `HtmlPageLayout::single` it turns to the page of its target. While editing, it
  is not followed.

### File types

- A `.doc` with truncated optional style, paragraph or section data still
  opens its text using default formatting.
- `File::from_disk` takes a name, for a file whose name on disk is not the
  document's, such as a cached copy. Detection needs it for Markdown.
- A pdf with other data before its header, such as a saved HTTP response header,
  is detected as pdf.
- `file_type_by_mimetype` and `file_type_by_file_extension` ignore case, and
  know the other MIME names that mail and file apps send for doc, xls and ppt,
  such as `application/x-msword`.

### Read-aloud

- Plain-text extraction includes spreadsheet values without text paragraphs,
  and an empty numbered item no longer numbers the block after it.
- `odr.readAloud` and search pass over the column letters and row numbers of
  the empty grid around a sheet.
- `odr.readAloud.start("view")` starts at the first text in reading order that
  shows. It could skip a title, most often on the pages of a read-only document.

### Formulas

- An HTML render computes the formulas an edit left stale, as a save does.
  Before, a formula set through `Document::edit` showed an empty cell until
  `recalculate`. Ask `recalculate` before a render for what changed.

### Host page API

- `odr.editing.documentColors()` answers the text, highlight and fill colours
  the document states, for a colour picker.
- `odr.editing.enable()` also reaches an editor whose script runs after it, so a
  host need not wait for the page to load.
- `odr.editing.supports("insertTextBox")` says whether a page takes that call,
  for every `odr.editing` gesture: a csv takes no `format`, a page of one slide
  no `insertTextBox`.
- `odr.editing.insertSheet`, `removeSheet` and `moveSheet` edit the sheets of a
  workbook in its whole-document page, each one undo step. `sheetNames()`
  answers their names in order.
- `odr.onAnnotationToolChange({tool})` reports the armed pdf marking tool, also
  over the host bridge, as `annotationToolChange`.

### Bindings

- Java and Swift have the edit session: `HtmlService.editSession()` answers an
  `HtmlEditSession`. A transaction it cannot merge is an `EditConflict`.
- Java: `OdrException.ServerSocketDenied` for code 53, where an Android app has
  no network permission.

### Build and packaging

- The crypto behind encrypted documents is [Botan 3](https://botan.randombit.net/)
  instead of Crypto++, whose last release, 8.9.0 from 2023, does not build with
  Visual Studio 2026. The conan package requires `botan/3.14.1`, built with only
  the modules odrcore uses, and no longer `cryptopp`. Decryption is faster where
  the CPU has AES and SHA instructions, and the native library is smaller.
- Text encoding detection is built in instead of
  [uchardet](https://www.freedesktop.org/wiki/Software/uchardet/), so the conan
  package no longer requires `uchardet`. It also names UTF-16 and UTF-32
  without a byte-order mark, Mac Roman, KOI8-U, Turkish and Korean text, which
  uchardet misnamed or left unknown.

## v7.11.0 - 2026-12-03

### Editing

- `HtmlService::edit_session()` hands out the one `HtmlEditSession` of an
  editable document: `apply` takes a transaction, a version-3 envelope,
  whole or not at all, and answers its revision, the ids it created and its
  inverse. A document page connects with `odr.editing.connect`, then sends
  each gesture as a transaction (`odr.onTransaction` over the host bridge)
  and takes `ack`, `refuse` and other participants' transactions through
  `odr.editing.receive`. wasm carries it as `Document.applyTransaction` and
  `editRevision`, python as `HtmlService.edit_session`. A transaction made
  on an earlier revision is transformed past what the session applied
  since, and refused with the new `EditConflict` (`ErrorCode::edit_conflict`)
  only where the two cannot both be kept. See
  `docs/design/collaborative-editing.md`.
- `HtmlConfig::collaborative_editing` writes the page module, which now
  transforms ops too, into an editable document or plain-text page (about
  730 KB). A
  connected page then keeps its unanswered edits when another participant's
  arrive, rewriting both, and takes back at once one that conflicts,
  reporting `EditConflict`. Without it such a page disconnects, as before.
- Sheet and plain-text pages connect and stream too. A sheet applies another
  participant's cell writes, styles and row and column changes through its
  own paths, so formulas move and compute. A plain file's session takes
  `insertText` and `deleteText` at UTF-16 offsets into its whole text, with
  no id. Concurrent styles of one cell, row or column keep the later keys; a
  row or column style crossing a cell's on a shared key is an `EditConflict`.
- A connected document, plain-text or sheet page shows where the other
  participants are: a caret in each one's color with its name, a tint over
  what it selected, and an outline around a picture it selected whole; in a
  sheet, its cell outlined, solid while its editor is open, and its range
  tinted; on a slide but in none of its text, that slide outlined. One out
  of view is a marker on the edge of the view, which scrolls or turns to it
  when clicked. The
  page sends its own selection as a `presence` message
  (`odr.onPresence` over the host bridge) and takes the others' through
  `odr.editing.receive`; a host relays them and adds `name` and `color`.
  `odr.editing.peers()` lists them, `odr.editing.follow(client)` keeps one
  in view. A pushed transaction that names its `client` moves that
  participant's caret with what it typed. The page module gains
  `transformPosition`. See `docs/design/collaborative-editing.md`.

- `Document::edit` and `TextFile::edit` take edit envelope version 3 and refuse every other
  version. Every op states what it replaces (`from`, or the text it deletes),
  text changes travel as `insertText` and `deleteText` at UTF-16 offsets, a
  new run is `insertRun`, a created element is named `"<client>:<n>"`, and
  `restoreElement` brings back a removed one. An envelope applies whole or
  not at all. A page records version 3 itself, so a host that passes
  `getOperations()` through changes nothing. See
  `docs/design/document-editing.md`.

- `Document::restore` brings back what `Document::remove` took, under the
  same ids, and `Document::unmerge_paragraph` takes back
  `merge_paragraph_with_next`. A removed element is kept until the document
  closes; a save leaves it out. Every format restores what it removes, xlsx
  sheets and pptx slides included. Removals come back in reverse order.
- Removing an ods or xlsx sheet leaves the formulas that read it as written:
  they read `#REF!` until the sheet is restored. An xlsx save writes them as
  `#REF!` while the sheet is gone, with their cached results dropped, and
  leaves out the calculation chain, which Excel rebuilds.
- Removing an odp slide leaves the custom shows that list it as they are;
  LibreOffice passes over a name no page carries. Removing a pptx slide
  leaves what names it as written too; a save leaves out its entries in
  custom shows and sections, the links and outline entries that lead to it,
  its relationship, content type, part and notes slide while it is gone.

- `HtmlConfig::editing_frame_prompt` words the prompt an empty frame on a
  slide or drawing page shows, at render time; unset keeps "Add text", an
  empty string shows none. `odr.editing.setFramePrompt` still overrides it.
  The bindings carry it as `editing_frame_prompt` (Python) and
  `editingFramePrompt` (Java, Swift, wasm).

### Build and packaging

- The formula module is the page module now, since it also carries the op
  transform: `odr-page.js` with `createOdrPage`, the wasm target
  `odr_page_wasm` in `wasm/page`, and the release asset `odr-page-<tag>.js`.
  A page written with external resources loads `odr-page.js`.
  `ODR_PAGE_MODULE` names the module to embed; `ODR_FORMULA_MODULE`, as an
  option or in the environment, still works and is deprecated.
- `blocks.js` is a new shipped script: the walk over the page's text that
  `search.js` takes, written before it. A host that links the resources
  (`embed_shipped_resources = false`) serves it beside the others.

### Text output

- `odr::text::translate` (`<odr/text.hpp>`) writes a file's text in reading
  order, for speech or search, without going through HTML: a paragraph per
  line, an empty line between slides, drawing pages, sheets and pdf pages, and
  a sheet row per line with a tab between the cells that hold something. List
  numbers and heading numbers are kept, bullets, headers, footers and images
  left out. `FileTypeCapabilities::translate_text` says which types write any:
  the office formats, iWork, rtf, pdf, txt, csv and md. The bindings carry it
  as `pyodr.text.translate`, `PlainText.translate` (Java),
  `TextTranslator.translate` (Swift) and `Document.text()` (wasm), and the
  capability as `translate_text` / `translateText`.
- `translate_text <input> [password]` is a CLI that prints it.

### Reading aloud

- Document, pdf and plain-text pages carry `odr.readAloud`, in the new shipped
  script `read-aloud.js`: the page says what to read next and highlights where
  the voice is, and the host speaks. `start("selection" | "view" | "start",
  {continuous})`, `next()`, `previous()` and `stop()` drive it; the host
  reports `progress(id, begin, end)` and `done(id)`. The page sends `{id,
  text, lang, flush}` through `odr.onReadAloud` (`readAloud` over the host
  bridge), the next one as soon as the one before goes out, and `null` where
  nothing is left. One utterance is a block: a paragraph, a table cell, a list
  item, a cell of the sheet shown, a pdf's or plain-text file's lines up to
  the end of a sentence; longer than 1000 UTF-16 units, it goes in parts.
  Headers, footers and list markers are left out; a picture is read by its
  description. A presentation stops at the end of a slide unless `continuous`.
  See `docs/design/read-aloud.md`.
- `odr.chunks.load(element)` loads the chunk an element is in, and resolves
  once it is filled.

### PDF inspection

- `PdfFile::document()` parses a pdf into a read-only `PdfDocument`
  (`<odr/pdf.hpp>`), whose handles share the parse and stay valid for as
  long as one is held. `PdfPage` has its boxes as `PdfRect`, rotation,
  annotations, the fonts and images its resources name, and `content()`:
  what its content stream paints, in paint order, as `PdfText`, `PdfPath`,
  `PdfImageDraw`, `PdfShadingFill` and `PdfGroup`, in user space with
  colours in sRGB. `PdfAnnotation` has its subtype, rect, contents, colour
  and what its appearance paints; `PdfFont` and `PdfImage` their reference
  and what the parser read. Each handle has `object()`, the raw dictionary as
  a `PdfObject`, and `PdfDocument::object` reads any object by its
  `PdfObjectReference`. See `docs/design/pdf-inspection.md`.
- pyodr, Java, Swift and npm bind the view by one set of rules: a value the
  file need not state is `None`, `null` or `nil` rather than a `has_*` pair,
  and the content kinds are classes, or plain objects with a `kind` in npm.
  npm's `Document.pdfDocument()` addresses the session's one parse by page
  and annotation index, and hands out fonts, images, content and objects as
  plain values that survive `postMessage`.
- Swift names `ODRErrorValueNotStated`; Python raises `ValueNotStatedError`.

## v7.10.0 - 2026-11-28

### Editing

- In the editing mode, a frame the editor can type into shows a dashed
  outline, so a reader sees where a slide's, a drawing's or a document's text
  boxes are. The box carries `odr-text-frame`; the outline is not printed.
- On a slide or a drawing page, the frame the caret is in is outlined solid
  (`odr-text-frame-active`), and an empty one the caret is not in shows a
  prompt in its first paragraph's style (`odr-text-frame-empty`). The prompt
  reads "Add text" until a host sets its own with
  `odr.editing.setFramePrompt(text)`; an empty string shows none.

## v7.9.0 - 2026-11-28

### Documents

- Legacy Word (`.doc`) documents render on their page: the first section's
  size and margins, the paragraph styles of the style sheet with their fonts,
  sizes and spacing, and direct paragraph formatting (alignment, indents,
  spacing, line height, page break before). Text that used to fall back to
  10pt now takes the size its style gives it.

- DOCX tables with a fixed layout (`w:tblLayout w:type="fixed"`) keep their
  column widths in HTML, so a wide table nested in a narrow cell is clipped
  to it instead of stretching its column. New `TableLayout` and
  `TableStyle::layout`, mirrored in python, java and swift.

- DOCX text resolves major/minor Latin theme fonts from the document's theme
  relationship, in defaults, named styles and direct formatting. Theme font
  references override their literal counterparts in the same `w:rFonts`;
  a missing theme falls back to the literal or inherited font. East Asian,
  complex-script and language-specific theme font selection remain unmodelled.

- `Document::as_spreadsheet()`, `as_presentation()`, `as_drawing()` and
  `as_text_document()` return a handle per document type, holding what only
  that type answers; each throws the new `WrongDocumentType`
  (`ErrorCode::wrong_document_type`) for another type. See
  `docs/design/document-types.md`.
- `Document::dependents`, `unresolved_formulas` and `recalculate` are
  deprecated for their `Spreadsheet` namesakes and go in the next major.
  `Spreadsheet::dependents` takes a `std::span`.
- The bindings have the same handles: `as_spreadsheet()` and the others in
  python, `asSpreadsheet()` in java, swift and npm, each a subclass of that
  binding's `Document`. `recalculate` stays on every binding's `Document`.

### Units

- `DynamicUnit` tells its `dimension()` (length, angle, dimensionless), its
  `known()` unit and its `factor_to(unit)`. `Measure::magnitude_in(KnownUnit)`
  and `Measure::to(KnownUnit)` convert within a dimension and throw
  `std::invalid_argument` across dimensions or for a unit of unknown size.
- `Presentation::insert_text_box`, `Drawing::insert_text_box` and a
  `setTextStyle` font size also take lengths in `m` and `q`.

### Document creation

- `create_document` also makes an odg: one blank A4 portrait drawing page,
  margins of 1 cm, and Liberation Sans 18pt for text. Its `create` capability
  is true in every binding; the existing drawing API can add text boxes,
  format their text and save the new document.

- `create_document` makes odp and pptx files. A new presentation has a 16:9
  page, one title slide, and six slide layouts: Title Slide, Title and
  Content, Section Header, Two Content, Title Only and Blank.

### Spreadsheets

- Removing an ods or xlsx sheet at the end of a 3D formula range moves that
  endpoint to the next sheet inside the range. The formula previously kept
  naming the deleted sheet.
- XLSX cell borders show their hairline, thin, medium or thick weight and
  solid, dotted, dashed or double pattern. An explicit `none` paints no
  border. Dash-dot and slanted patterns use dashed CSS borders of the same
  weight. Every border previously rendered as a thin solid line.

- `Spreadsheet::insert_sheet(index, name)` adds an empty sheet to an ods or
  xlsx. An empty name takes the next free `SheetN`. A name another sheet has,
  ignoring case, or one Excel or LibreOffice refuses throws
  `std::invalid_argument`. Formulas recompute on the next
  `Spreadsheet::recalculate`.
  In every binding, on its `Spreadsheet`: `insert_sheet` in python,
  `insertSheet` in java and npm, `insertSheet(at:name:)` in swift.
- `Document::remove` takes a sheet of an ods or xlsx, and
  `Spreadsheet::move_sheet(sheet, index)` moves one. A reference to a removed
  sheet becomes `#REF!`, as Excel and LibreOffice write it. Removing the last
  sheet throws `std::invalid_argument`. An xlsx sheet holding a table or a
  pivot table, or one a pivot cache reads, is refused.

### Presentations

- Removing a pptx slide also removes links to it and its outline-view entries,
  preserving the linked text and shapes. It previously saved dangling
  references that could make PowerPoint request repairs. Unrecognised incoming
  references to the slide or its notes are left unchanged and may dangle;
  they do not prevent deletion.
- `Presentation::slide_layouts()` lists the layouts a slide can start from,
  each a `Slide` outside the document as
  `Presentation::insert_slide(index, layout)` adds it to an odp or pptx. A
  layout refuses edits. A pptx offers its own layouts; an odp offers its own
  and then the six built-in ones it lacks.
- `Presentation::insert_text_box(page, x, y, width, height)` and
  `Drawing::insert_text_box` add a text box with one empty paragraph to a
  slide of an odp or pptx, or a page of an odg. It draws no fill and no
  outline.
- Both are in every binding, on its `Presentation`, and the text box also on
  its `Drawing`: `slide_layouts`, `insert_slide` and `insert_text_box` in
  python, `slideLayouts`, `insertSlide` and `insertTextBox` in java and npm,
  `slideLayouts()`, `insertSlide(at:layout:)` and
  `insertTextBox(on:x:y:width:height:)` in swift. npm lists a layout as
  its name and its placeholders' boxes, lengths as strings such as `2.1cm`;
  `insertSlide` answers the ids of the slide, its placeholders and their
  paragraphs, and `insertTextBox` those of the box and its paragraph.
- Removing and moving in every binding, the moves on `Spreadsheet` and
  `Presentation`: `remove`, `move_sheet` and `move_slide` in python,
  `remove`, `moveSheet` and `moveSlide` in java, `remove(_:)`,
  `moveSheet(_:to:)` and `moveSlide(_:to:)` in swift, and `removeSheet(sheet)`
  (on `Spreadsheet`), `moveSheet(sheet, index)`, `removeElement(slideId)` and
  `moveSlide(slideId, index)` in npm, which lists the views again afterwards.
- `Document::remove` takes a slide of an odp or pptx, and
  `Presentation::move_slide(slide, index)` moves one. A pptx slide goes with its
  notes slide and its entries in custom shows and sections, and a moved one
  joins the section it lands in. An odp slide leaves its custom shows.
- npm: a sheet or slide inserted directly or through `edit` is a view from
  the next `listViews`.
- A new pptx states a default text style, the theme's body font at 18pt, as
  PowerPoint writes it, so a text box shows in Calibri.
- A pptx placeholder takes its position, text size, font, alignment and
  vertical anchor from its slide layout and master when the slide does not
  state them. Theme fonts (`+mj-lt`, `+mn-lt`) resolve to the theme's
  typefaces, and the presentation's default text style applies to every shape.

### Viewing

- Opt-in browser pagination formats text progressively near the viewport,
  splits paragraphs at line boundaries, and honors manual breaks, mixed page
  sizes and first/continuing headers and footers. Live edits retain the caret
  and scroll position while reflowing the affected pages. Search and printing
  temporarily use source flow; oversized indivisible blocks expand visibly.
  `text_document_pagination` defaults off; page breaks, borders and animation
  default on. All settings are available in the bindings and through
  `odr.pagination.setOptions`; progress and page metadata have runtime APIs.
- While pagination has layout work queued, its root carries
  `aria-busy="true"`, so assistive technology and screenshots can wait for the
  pages to settle. The reference output now renders text documents paginated.
- Text HTML exposes inert page-layout and marginal templates, plus authored
  master-page transitions and explicit-break markers, for browser pagination.
  Existing visible page layout is unchanged.

- PDF pages retain their previous screen height precision, avoiding subpixel
  shifts in Firefox after the WKWebView printing fix.
- PDF printing in WKWebView no longer inserts a blank sheet after each A4
  page. Print boxes fit a whole CSS-pixel height, with their contents scaled
  proportionally by less than one pixel rather than clipped. Screen geometry
  and the declared paper sizes stay unchanged.
- `odr.chunks.loadAll()` loads every lazy chunk before a host prints. Its
  Promise rejects if a script fails or does not fill its chunk. Concurrent
  calls share loads, and a failed chunk can be retried. It keeps the current
  page and viewport. `odr.onChunksLoaded({success, message?})`, forwarded as
  `chunksLoaded`, also reports completion to hosts that cannot await a Promise.

- `HtmlConfig::page_layout` takes `HtmlPageLayout::single`: a view of a
  workbook, a presentation, a drawing or a pdf shows one sheet or page at a
  time. Every sheet and page is an `odr-page` in either layout.
- The page script answers `odr.getPageCount()`, `odr.getPage()` and
  `odr.setPage(index)`, calls `odr.onPageChange({page, count})` (forwarded as
  `pageChange`), and keeps `#page=N` in the URL, 1-based: a link opens at
  that page. Under `single`, the arrow, page and Home/End keys turn pages.
- In every binding: `page_layout` in python, `pageLayout` in java, swift and
  npm.

### Spreadsheet view

- Deleting a column in WebKit shrinks the sheet and its empty grid by the
  rendered column width. WebKit reports a `<col>`'s computed width as zero,
  which left the sheet too wide and lost the width needed by undo.
  Fractional widths and widths on hidden sheets are preserved too.
- A sheet's grid goes on past its content, up to the format's last row and
  column, as in Excel and LibreOffice: gridlines, column letters and row
  numbers, drawn by the page and grown as the reader scrolls. An empty cell
  there can be selected, by a click, the editor's arrows or
  `odr.goToCell(column, row)`, and edited: the page makes the rows and
  columns up to it, the edit is the usual `setCell`, and its undo takes them
  away again. An edit that would make more than 200,000 cells on the way is
  refused with `unsupportedEdit`. Inserting or deleting rows and columns
  in the grid records nothing. Nothing is printed past the content.
- In the editing mode Ctrl (or Cmd) with an arrow jumps as in a desktop
  application, Ctrl+Home goes to A1 and Ctrl+End to the last cell of the
  content; Shift widens the selection. A style chord or `format` on an empty
  cell of the grid makes it and styles it.
- An empty column and row of the grid take the size the file states for the
  first ones past the content, where it states one.
- A csv saved after a write past its last row states each row it adds with
  the sheet's fields (`,,`) rather than a single `""`, so the file still
  reads as a csv.
- A workbook's whole-document view works on every sheet, not only the first:
  sticky headers, row loading, the grid and the editor. `odr.sheet` answers
  for the sheet the reader is in (the one pinned last, or the one shown
  under `HtmlPageLayout::single`), `odr.sheets` lists them all, and one
  undo history and one op log hold every sheet's edits in the order taken.
- `HtmlConfig::spreadsheet_grid` (on by default) and the page's
  `odr.sheet.setGrid(enabled)` and `setSheetOptions({grid})` turn it off;
  `odr.sheet.hasGrid()` answers whether it is drawn.
  `spreadsheet_grid` in python, `spreadsheetGrid` in java, swift and npm.
- `.odr-sheet` states `data-odr-sheet-extent`, `data-odr-sheet-max` and
  `data-odr-sheet-default-size`, and `data-odr-cut` also in a read-only
  render.

### Editing

- A source/view adapter lets the text editor target original runs through
  projected fragments, preserving selection, undo and composition without
  changing the version 2 editing protocol.
- Picking a keyboard suggestion or autocorrection in WebKit replaces the
  word being typed. The text editor deleted the word and put nothing in, and
  the plain-text editor refused the edit
  (opendocument-app/OpenDocument.ios#233).
- The edit envelope takes `insertSheet`, `insertSlide` and `insertTextBox`.
  `insertSlide` and `insertTextBox` name the slide, its placeholders and the
  text box's paragraph by negative ids, so later operations can type into
  them.
- The edit envelope takes `removeSheet` and `moveSheet`, which address a
  sheet by its position, and `removeSlide` and `moveSlide`, which name a
  slide by its id, a negative one for a slide the envelope inserted.
- An editable presentation or drawing page takes `odr.editing.slideLayouts`,
  `insertSlide` and `insertTextBox`, and records the ops above. Its render
  carries a `<template>` per slide layout and one for a text box, and each
  slide or page states `data-odr-page`.
- An editable presentation takes `odr.editing.removeSlide({page})` and
  `odr.editing.moveSlide({page, index})`, on the selected slide where `page`
  is left out, and records `removeSlide` and `moveSlide`.

## v7.8.0 - 2026-11-14

### HTTP server

- `HttpServer::bind` throws the new `ServerSocketDenied`
  (`ErrorCode::server_socket_denied`) if the platform refuses the process any
  socket. GrapheneOS does this to an app without the Network permission. It
  threw `ServerBindFailed`.
- The message of `ServerBindFailed` names the reason on Linux, macOS, Android
  and iOS, for example `server bind failed: 127.0.0.1:29665 (Address already
  in use)`.

### Text documents and presentations

- The headings of an odt are numbered after its `text:outline-style`, "1",
  "1.1", "1.2.1", as Word and LibreOffice number chapters, up to the ten
  levels LibreOffice has. The HTML writes the number before the heading.
- Lists and the outline of an odt count as LibreOffice does: a list item that
  holds no paragraph, only a nested list, is not counted; a level an item
  skips opens at its start; and a level without a number format is left out of
  the label with its period. A form saved by Word numbered its fields "2.1.",
  "3.1." where Word and LibreOffice show "1.1.", "1.2.". A list may name the
  outline as its style. A list deeper than ten levels counts on the tenth.
- An odf shape or text box filled with a gradient or a hatch is painted as
  LibreOffice paints it; square and rectangular gradients are drawn as an
  ellipse, and a solid hatch with no fill color is backed by LibreOffice's
  default blue. Multi-color and transparency gradients are not read. The dark
  sheet clears a gradient or hatch as it clears a solid fill.
- A slide or drawing page of an odp or odg shows its background: the color,
  gradient, hatch or picture of its own drawing-page style, else its master
  page's unless `presentation:background-visible` is false. A picture is
  stretched, tiled or centered after `style:repeat`. The dark sheet keeps a
  picture and clears a gradient or hatch.
- Fontwork in an odf document is drawn as its text, in the shape's fill color
  and outline, and no longer as the shape's guide lines with plain text inside.
  With `draw:text-path-mode="shape"` each line is stretched to fill the shape,
  with `path` to its width. Text on a curve (arch, wave, circle) is laid out
  straight.
- An odf shape or text box casts the shadow its style states
  (`draw:shadow`), with its offsets, color, opacity and blur, offset on the
  page also where the shape is turned or mirrored; a text box without a
  covering fill casts the shadow of what it holds. The dark sheet clears every
  shadow.
- An odf shape whose styles state no `draw:fill` is filled solid, as
  LibreOffice draws it, in #729fcf where no style states a color. A text
  frame still fills only as told, and a line, measure, polyline or connector
  takes no default fill.

### API, files and saving

- The new `Paragraph::marker` returns a heading's number in a numbered
  outline, empty for any other paragraph, in Python, Java and Objective-C
  too.
- With `text_document_margin`, an odt's page box shows the header and footer
  of its master page, the first page's where it differs; a paragraph naming a
  master page opens a box of that page. `style:header-left` and the headers'
  own margins, border and background are not read.
- `MasterPage` has `header()`, `footer()`, `first_header()`, `first_footer()`
  and `next_master_page()`, `Paragraph` has `master_page()`, and `PageLayout`
  the `header_min_height`, `header_spacing`, `footer_min_height` and
  `footer_spacing` the layout states.
- `GraphicStyle` carries the new `fill_gradient` (`GradientFill`) and
  `fill_hatch` (`HatchFill`), in Python, Java and Objective-C too.
- `Slide` and `Page` have `background()`, the `GraphicStyle` the page is
  filled with, and `GraphicStyle` the new `fill_bitmap` (`BitmapFill`, a
  `File` and its `BitmapRepeat`), in Python, Java and Objective-C too.
- `Frame::text_path()` returns the `TextPathMode` of a Fontwork shape, none for
  any other frame, in Python, Java and Objective-C too.
- `GraphicStyle` carries the new `shadow` (`Shadow`), in Python, Java and
  Objective-C too.

### Fixes

- Java and Android: `Document.rootElement()` returns `null` for a missing root.
  It returned a wrapper around a null native handle, crashing on element access.
- A shape or connector with a stroke width of zero is drawn with a hairline,
  as LibreOffice draws it. It was invisible.
- An odf shape whose style turns the stroke off (`draw:stroke="none"`) is no
  longer outlined with an inherited stroke color. `GraphicStyle::stroke_color`
  then has an alpha of 0.
- An odt or odg whose page layout states no paper size is laid out on A4; one
  stating only its width or height takes the other from A4.
- In the editable view, Backspace or Delete at a paragraph's edge joins the
  two paragraphs and takes nothing else. Where Chrome stated the range from
  outside the runs, it took the whole next paragraph's text, wrote a
  paragraph's text twice, or took its last character. A picture that leads
  or ends a paragraph moves with the merge rather than being deleted.
- An odt frame stands at its `style:horizontal-pos` whatever its
  `style:wrap`, as in LibreOffice. A header logo wrapped `dynamic` and
  positioned `left` floated right.
- A doc, xls or ppt opens when its storage directory gives a stream a child or
  links to an unused slot. A link past the directory throws `CfbFileCorrupted`,
  not a `std::invalid_argument` with an empty message.
- A slide no longer draws its master page's placeholders, such as "Click to
  edit Master title style" over its own title. `MasterPage::children` leaves
  them out.
- A text file in utf-8 with few non-ascii characters among much ascii, for
  example a flat odt with a single soft hyphen or umlaut, opens. uchardet
  named it MAC-CENTRALEUROPE, IBM852 or ISO-8859-11, and the file was
  `UnknownFileType`.
- A text style that names its family in `fo:font-family`, as PowerPoint's odp
  and many odg and ods do, is set in that family rather than the browser's
  default serif. `style:font-name` still outranks it, and PowerPoint's
  unresolved theme fonts such as `+mn-lt` are no family.
- An ods cell saved with a value but without its text, as LibreOffice 4.2
  saved a row of sums, shows the value in its data style and counts as
  content of the sheet. It was blank. `SheetCell::value` states that text.
- A list bullet set in Symbol, Wingdings or Zapf Dingbats shows as its
  Unicode character in an odt too (Symbol's U+F0B7 as •, Wingdings' "§" as
  ▪), not as a box or a letter. In a docx, the bullet's font now tells the
  fonts apart, so Symbol's dot is a dot on every level. Any other private-use
  bullet, such as one of OpenSymbol, takes the level's default.
- The fields of an odt, odp or odg show the text their producer saved,
  read-only; only date and time did, and those were editable like the text
  around them. A ruby shows its base text, read-only too, without its
  annotation. A field displayed as `none`, hidden text saved as
  hidden, and a page number, page variable or page continuation in a header
  or footer stay empty. So does a page number an odp or odg saved as its
  placeholder, such as `<number>`. A field that shows nothing moves with its
  paragraph when an edit merges or splits it, and a paragraph holding only
  such a field keeps the height of an empty line.
- In the editable view a field cannot take the caret. A point in a field is
  its edge, and an edit that would take a field's text, or the text around it
  while the field stays, is refused, as is Enter right after a field.
  Backspace or Delete beside a field takes nothing, not the character or the
  paragraph boundary beyond it. Formatting over a field is taken; the field's
  own text is not formatted. Typing after a field that ends its paragraph
  goes after it, and Enter there opens a paragraph after it.

## v7.7.0 - 2026-10-31

### Encryption

- A docx, xlsx or pptx with agile encryption, the default of Office 2010 and
  later, opens with its password. It threw `MsUnsupportedCryptoAlgorithm`.
- An encrypted xls opens with its password: RC4, RC4 CryptoAPI and XOR
  obfuscation. An xls that Excel encrypted with its default password, for a
  workbook whose structure is protected, opens without a password.
- An encrypted doc opens with its password: RC4 and RC4 CryptoAPI. A doc
  with XOR obfuscation throws `MsUnsupportedCryptoAlgorithm`.
- An encrypted ppt opens with its password, pictures included.
- Agile OOXML encryption accepts the specification's `SHA-1` name and
  rejects malformed numeric attributes and verifier lengths before hashing.
- Encrypted ppt record lengths are checked before adding the header size,
  preventing overflow on 32-bit targets.
- A password-protected Pages, Numbers or Keynote file is detected and opens
  with its password. It was reported as a zip.

### Spreadsheets

- An xls sheet with an embedded chart keeps its cell values and its size.
  The data cache of the chart replaced cells near A1 and the size of the
  sheet.

### HTML

- Loading a chunk with many search matches no longer exceeds the browser's
  function argument limit or breaks selection and navigation.

### Build and packaging

- The formula module of the Android AAR, the xcframework, the PyPI wheels and
  the conan package is built without exception handling, so it loads in a
  WebView before Chrome 95 too. Native wasm exceptions need Chrome 95, so in
  7.6.1 such a WebView refused every typed formula. The module is as small
  and as fast as in 7.6.1: 646 KB, 5 µs for `A1+A2*3`, 61 µs for a `VLOOKUP`
  over 100 rows. The npm package keeps native exceptions, because its core
  needs them anyway.

## v7.6.1 - 2026-10-25

### HTML output

- `odr.search` no longer computes the style of the parts of a page the
  browser does not lay out. On a text file of 200,000 lines it took 31 s and
  ran out of memory in an Android WebView; it now takes half a second.
- A text file and a sheet state the height of a part far from the viewport
  so that a browser before Chrome 95 keeps it too. Such a browser dropped it,
  so the parts had no height, the scroll bar was short, and a step to a far
  search hit did not reach it.

### Build and packaging

- The Android AAR, the xcframework, the PyPI wheels and the conan package
  embed the formula module of their version, so an editable ods or xlsx sheet
  computes what is typed into it, as the npm package does. In 7.6.0 only the
  npm package carried it, and the others locked the formula cells. Each
  native library is about 640 KB larger. A build names the module with
  `ODR_FORMULA_MODULE`, now also from the environment.

## v7.6.0 - 2026-10-25

### Spreadsheets

- Under `HtmlEditingScope::paragraph`, a sheet page refuses a typed formula
  with `outOfScope` (1010) and computes no formula cell. An edit marks them
  stale and raises `odr.onCellsStale`, and a save computes them.

### Text documents and presentations

- A run whose text is only spaces keeps its spaces. Word writes one wherever
  the formatting changes at a space, so words ran together in docx, also in a
  file that odr saved after an edit.

### HTML output

- In an editable text file, a delete across three or more chunks of lines
  completes, and it can be saved, undone and redone.
- A row or column edit recalculates every formula in the sheet page, also
  `ROW()`, `COLUMN()` and a reference whose position changes.
- `font-family` ends with a generic family, so a font that is not installed
  falls back to one of the same kind: a sans-serif font for Calibri, not the
  browser's serif default. A bare font name is quoted, but a generic family
  such as the `monospace` of Markdown code stays a keyword.
- An editable ods or xlsx sheet page carries the formula module, where the
  build has one: the npm package does, and another build names it with
  `ODR_FORMULA_MODULE`. The page is about 540 KB larger.
- A text file, a pdf, a sheet, a presentation and a drawing let the
  browser lay out only the lines, pages, rows and slides near the viewport.
  A text file of 1 M lines shows its first frame after 0.85 s, not 154 s,
  and a deck of 600 slides after 150 ms, not 570 ms.
  `HtmlConfig::lazy_layout` (on by default, also in the bindings) turns
  this off.
- The npm package takes `lazyLayout` in its html config too.
- The find of the browser does not reach a part that is far from the
  viewport, but `odr.search` does. A host that offers the find of its web
  view needs `odr.search` instead, or `lazy_layout` off
  (opendocument-app/OpenDocument.droid#732).
- The line numbers of a text file are in each line, so a wrapped line keeps
  its number beside it.
- `HtmlConfig::lazy_loading` (off by default, also in the bindings) writes
  the parts of a view after the first as scripts beside the page, which the
  page loads when the reader comes near. `bring_offline` writes the
  scripts, and the HTTP server serves them. A print shows a part that has
  not loaded as empty space.
  - A text file of 1 M lines is then a page of 495 KB.
  - The sheet of 500 K cells in `efficiency-big-1.ods` is a page of 370 KB.
    Such a sheet has no sort control, because a sort needs every row.
  - A pdf renders each page after the first alone, and links the fonts as
    files. The 2985 pages of a technical manual are a document of 1.4 MB,
    which the HTTP server answers after 0.5 s, not 5.4 s. The script of a
    page renders in half the time it took, because the service tests each
    font once whether it re-encodes. A pdf in the single layer keeps every
    page in the document.
- `odr.search` finds the parts that have not loaded, from a search index
  that `HtmlConfig::lazy_loading` writes beside the page
  (`text-search/<n>.js`, `sheet<n>-search/<m>.js`, `pdf-search/<n>.js`).
  A step to a hit loads its part. For a pdf, the service renders each page
  once for the index and keeps the text: 4.9 s for the technical manual,
  whose index is 5.3 MB.
  - Where parts load, `odr.search` returns the hits it knows at once. The
    new `odr.onSearchChange({count, current, complete})`, which the host
    bridge forwards as `searchChange`, and `odr.searchDone()`, a Promise,
    give the final count.
- `odr.search` no longer finds the row numbers and the column letters of a
  sheet, because they label the cells and are not their content.
- The HTTP server looks up the linked files of a pdf under a lock of their
  own. A render of another view of the same pdf added to that list while it
  was read, which could crash the server.
- With `HtmlConfig::embed_images` off, an image loads once the reader comes
  near it (`loading="lazy"`), so a page fetches 3 of the 187 images of a
  long docx at the start. A print still shows every image.
- With `HtmlConfig::embed_images` off, an SVM image is a file of SVG, as
  its data url is, and every linked image states its media type. Before,
  the browser got the SVM as it is, labelled `image/jpg`, and showed a
  broken image. An SVM that does not convert is an empty file and a
  warning.

### Spreadsheets

- The sheet editor takes a function name as LibreOffice shows it in the
  language of the document, for example `SUMME` for `SUM` in a German one,
  and opens a formula cell with those names. The file keeps the English
  ones. The names come from LibreOffice's translations, for the 16
  languages of the boolean words.
- A recalculation and a save compute a cycle where the document iterates
  (`table:iteration` in an ods, `calcPr iterate` in an xlsx), as LibreOffice
  and Excel do: each group of cells that read each other, from what they
  hold, until no cell changes by the difference. The sheet page computes
  them the same way.
- A recalculation and a save compute a reference into another document from
  the copy the file caches: the hidden sheet of an ods, and the
  `externalLink` part of an xlsx.
- A recalculation, a save and the sheet page compute an array formula and
  every cell of the range it fills, in an ods and an xlsx. The page locks
  the range with the new code `array` (1013), and refuses a row or column
  edit through it. `SheetCell::array_span()` gives the range. A function
  maps over the elements of an array, as `SUM(LEN(A1:A3))` reads three
  lengths, also in `SUMPRODUCT`.
- The formula evaluator computes `NOW`, `TODAY`, `RAND`, `RANDBETWEEN` and
  `CELL`. A recalculation, a save and the sheet page compute them with the
  local clock and random numbers, the page on every edit of the sheet.
  `CELL` answers `address`, `col`, `row`, `contents` and `type`, where
  LibreOffice and Excel agree.
- The formula evaluator computes `OFFSET` and `INDIRECT`, in a
  recalculation, a save and the sheet page. `INDIRECT` reads A1, R1C1 where
  its second argument is false, and a name; in an ods also LibreOffice's
  `Sheet1.A1`. Where LibreOffice refuses with a code of its own, or Excel
  does not document the result, the cell has no answer.
- The sheet editor takes formula input where the page carries the formula
  module. A typed `=SUM(A1;B1)` computes at once and goes into the log in the
  syntax of the file, and a formula cell opens on its formula. A formula cell
  is locked only where the build has no module. A formula that does not
  parse refuses with the new code `formulaInvalid` (1012).
- Localized function input accepts lowercase and mixed-case non-ASCII letters,
  including German umlauts and Russian names.
- A locale tag with a script (`pt-Latn-BR`), with `_` (`de_CH`) or in another
  case (`DE-ch`) now selects the function names, the decimal sign and the
  grouping, the month names and the boolean words of its language and region.
  Before, the script read as the region, and the other two missed the tables.
- An xlsx formula with a cached string result writes valid formula-result XML.
  Rejecting an invalid formula no longer creates an empty cell or grows the sheet.
- `Sheet::set_cell` and the `setCell` op write a formula: `{"type":
  "formula", "formula": "of:=[.A1]*2"}`, in the syntax of the file. A formula
  cell can now be overwritten, except the anchor of an array or of a shared
  xlsx formula. A save computes the new formula, and an xlsx drops the
  `calcChain` entry of a formula that a value replaced. A csv refuses a
  formula.
- An xlsx whose `calcChain` an edit empties no longer keeps an empty one,
  which the schema does not allow: the part, its relationship and its
  content type go.
- `SheetCell::number_format()` gives the format code a cell shows a number
  in, for example `0.00%`, and nothing for `General`. Python and Java have it
  too. `Sheet::cell_number_format(column, row)` gives it by position, so an
  empty cell has the format of its row or its column.
- An editable sheet page that carries the formula module computes its formula
  cells as the user edits: a commit, an undo and a redo show the new results
  in the format of each cell. A cell the evaluator has no answer for stays
  stale, and only those reach `odr.onCellsStale`. A row or column edit moves
  each formula of the page as a save moves it, so the page computes after it
  too, and takes formula input. A boolean result takes the words the page
  shows its booleans in, for example `WAHR` and `FALSCH`.
  `odr.editing.loadFormulas()` loads the module ahead of the first edit.
- An editable sheet page states what a formula in the page reads: the syntax
  and the calculation settings of the document on `<body>`, the name of the
  sheet, the format code of every cell (`data-odr-format`), so a typed
  formula shows its result in the format of its cell, the type and the
  value of a boolean or an error cell (`data-odr-type`), and the names the
  document defines (`data-odr-formula-names`), so a formula with a name
  computes in the page too.
- An ods cell right after a merge at the end of its row can be written. The
  write refused, because the new cell landed one column too far.
- An xlsx cell with the built-in date format 14 or 22 shows the date as Excel
  shows it for en-US, for example `1/1/2014` and not `01-01-14`.

### Build and packaging

- Each release has `odr-formula-vX.Y.Z.js`: the formula evaluator as one
  script with its WebAssembly inside, about 530 KB. A page that computes its
  formula cells as the user edits will carry it.

## v7.5.2 - 2026-10-10

### Text documents and presentations

- The browser text editor attaches to a page with an addressed paragraph and
  no run, as a new odt or docx renders. Typing there went nowhere and said
  nothing.

### API, files and saving

- `DecodedFile::file()` returns the file an odf, ooxml, iWork or legacy Office
  package was read from. It returned an empty handle, so `file().name()` threw
  `NullPointerError`, and so did `fileName` in npm for every such document.

## v7.5.1 - 2026-10-10

### Spreadsheets

- A formula that reads through `INDIRECT` or `OFFSET` is unresolved, and a
  browser edit marks a formula with unresolved reads as stale.
- An ods formula with spaces before a function's parenthesis, as LibreOffice
  writes `ROUND (`, parses, computes and moves with structural edits.
- A row or column edit refuses before it changes anything where an affected
  formula does not parse.

### Printing

- A pdf page, a slide, a drawing page and a text page with margins print one
  to a sheet, at the size of the page and without the grey viewer background.
  A dark render prints in light colors.
- A text page that holds a frame anchored to the page, such as a letter
  template, prints whole on one sheet, so the frame stays in place.

### PDF

- A JPEG image with a soft mask shows its transparency, not the color the
  JPEG holds there, which is often black.
- Text in Adobe small capitals and old-style figures (`Asmall`,
  `oneoldstyle`) is found by a search and copies as letters and digits.

### Other

- A copied `HtmlView` stays usable after its `HtmlService` is destroyed.
- `bring_offline` reports a page or a resource it fails to write, also where
  only closing the file fails.
- XML nested deeper than 1024 elements is refused before a document tree is
  built or HTML is rendered, so it cannot overflow the stack. A standalone XML
  file that deep opens as plain text.
- A UTF-16 or UTF-32 json is detected as json.

## v7.5.0 - 2026-10-06

### Spreadsheets

- `Sheet::insert_rows`, `delete_rows`, `insert_columns` and `delete_columns`,
  and their ops, for an ods, an xlsx and a csv, in every binding
  (`insertRows` and so on in java and npm, `insertRows(at:count:)` and so on
  in swift). What names a moved row or column moves with it: formulas, also
  on other sheets and in xlsx tables, merges, conditional formats,
  validations, cell styles, xlsx `x14` extensions, sparklines, page breaks,
  pivot tables and tables, and the ranges of ods and xlsx charts. A reference
  into a removed range becomes `#REF!`. An edit that cuts a merge, an xlsx
  array formula, the place of a pivot table, or the header or totals row of a
  table refuses with `UnsupportedOperation`.

- The sheet editor inserts and deletes rows and columns, one undo step each:
  `odr.editing.insertRows("above" | "below")`, `deleteRows()`,
  `insertColumns("left" | "right")` and `deleteColumns()`, or Ctrl or Cmd
  with Shift and `+` or `-` on a header. An edge inside a merge refuses with
  `unsupportedEdit`.

- `Document::recalculate`, in every binding (`recalculateWithError:` in
  objective-c), writes the results of the stale formulas of an ods or an
  xlsx and returns the changed, circular and unevaluated cells. A save
  recalculates after an edit. A cell it cannot compute, such as an array
  formula, has no result in an ods and keeps its old one in an xlsx. STDEV.S,
  STDEV.P, VAR.S and VAR.P are new.

- `odr::create_document(FileType)` makes an empty odt, ods, docx or xlsx, and
  `FileTypeCapabilities::create` names the types it makes, in every binding
  (`pyodr.create_document`, `odr.create` in npm).

- A csv is editable and savable: `Sheet::set_cell` and the `setCell` op write
  a value, and `Document::save` writes UTF-8, with a byte order mark unless
  the source was UTF-8 without one. A cell style is refused.

- Dates and times: a date `CellValue` states days since 1899-12-30 (a 1904
  xlsx date counts 1462 more), and a time its length in days. `setCell` takes
  `"date"` and `"time"` values. An ods writes `office:date-value` or
  `office:time-value` and the text of its data style; an xlsx writes a serial
  and, without a date format, the built-in format Excel gives. The sheet
  editor reads a typed ISO 8601 or locale-order date or time, opens a cell on
  its value, and sorts a date or time column by the value. An ods keeps
  fractional seconds, and a non-finite number or date is refused.

- Number display: an xlsx cell shows its number as its `numFmt` or a built-in
  format says, a date or time format types it `ValueType::date` or `time`,
  and a boolean shows `TRUE` or `FALSE`. A number written into an ods cell
  with a data style shows as that style says, in its language (`1.234,50 €`).
  Month and day names follow the language of an ods data style or of an xlsx
  format code (`[$-419]d mmmm` shows `15 марта`). An ods `percentage` or
  `currency` cell is `ValueType::float_number`.

- The sheet editor opens a formatted number on its value in the spelling of
  `Document::locale` (BCP 47, in every binding), and an unchanged commit
  writes nothing. A string that reads as a number, or starts with `'` or `=`,
  opens with a leading `'`, so it stays a string.

- A cell takes several lines: Alt or Ctrl with Enter breaks a line. An ods
  writes a `text:p` per line, and an xlsx turns `wrapText` on.

- `Sheet::set_row_style` and `set_column_style`, and their ops, style a whole
  row or column of an ods or an xlsx, also past the stated cells, in every
  binding. The sheet editor uses them for a header selection.
  `HorizontalAlign::general` (`align: null` in the ops and in
  `odr.editing.format`) sets a cell back to the alignment of its value type.

- The sheet editor refuses with `ErrorCode::edit_sheet_cut` (1011, `sheetCut`)
  over a sheet the limits cut, or a move past the rendered extent.

- Reading: an ods or xlsx cell that states no value is `ValueType::unknown`,
  and an ods formula error is `ValueType::error`. An ods cell with a value or
  a formula but no text is read, so its formula survives a save. Merged and
  covered ods cells, also after an array formula, read at their own column.
  An xlsx cell without a style of its own takes the style of its row, else of
  its column. An xlsx infers omitted row and cell coordinates, resolves its
  styles and shared strings through relationships, and opens and takes
  formatting edits without a styles part.

- Formulas: parsing, rounding and numbers ignore the host locale. A formula
  nested more than 64 levels deep does not parse. An ods `&` of a boolean
  follows the LibreOffice in `meta:generator`, and an xlsx comparison near
  the 15th digit gets no answer. Recalculation finds long cycles. Rewritten
  references keep quoted sheet spans, and extreme shifts give `#REF!`.

- Number formats: correct negative signs in scaled, percentage and fraction
  formats, fraction literals, percent signs and subnormal values. A format
  that cannot represent a value falls back to General, and cyclic ods style
  inheritance no longer hangs.

- Rendering: a preview keeps the ods cells at its window boundaries and
  trims an xlsx to the cells with content, a border or a fill. The cell
  budget bounds the columns too. Text no longer spills over a cell that a
  merge from above covers. An explicit transparent background or `none`
  border overrides an inherited ods style. ODF charts keep missing points at
  their categories, honor repeated rows and draw single-slice pies.

### Text documents and presentations

- Text typed into an empty paragraph of a docx or pptx gets a run of its own,
  with the formatting of the paragraph mark, so Word, PowerPoint and
  LibreOffice show it.

- An explicit OOXML off value clears inherited bold, italic, underline,
  strike and shadow. A docx opens without a styles part, and a pptx slide
  keeps its own background without a layout.

- PPTX edits keep one text node per DrawingML run and copy run properties on
  insert. Unsupported containers, synthetic docx list wrappers and pptx slide
  removal refuse instead of leaving dangling nodes.

- Browser text editors delete a whole supplementary Unicode character when
  the browser gives no range.

### PDF

- Text: Identity-H/V fonts keep two-byte codes, embedded CMaps match complete
  codes for mixed-width CJK text, and predefined CMaps keep inherited
  mappings, which restores text in vertical CJK fonts.

- Images: JPEG 2000 ignores the Decode array and scales low bit depths to
  the full range. Soft masks apply the full Decode interval, and inline
  images keep them. TIFF and PNG predictors decode packed samples of 1, 2 or
  4 bits. Gradients read sampled and calculator functions. Lab, ICC and
  indexed colors honor their component ranges.

- Encryption: named crypt filters with an explicit or omitted `None` method
  work, also with AES-256, and AES-256 uses only the first 127 bytes of a
  password. AES padding is checked before it is removed.

- Annotations: ink keeps its final pointer-up position and follows one
  pointer at a time. Authors and comments keep Unicode text when saved.
  Snapshots do not expose pending state, and unknown option keys change
  nothing.

- A malformed file no longer crashes, hangs or exhausts memory. Cross-reference
  tables, object streams, incremental updates, objects, functions, color
  spaces, fonts, images, JBIG2, LZW and fax data are bounds-checked. An image
  with an invalid parameter is skipped, and the rest of the page renders.
  Recovery and incremental updates use the latest generation of an object.

### Other formats

- Fonts: Type1 conversion honors subroutine returns, fractional widths,
  vertical side bearings and unencrypted charstrings. SFNT output uses format
  12 for large character maps, writes Unicode names, and a broken character
  map no longer hides the next one.

- StarView keeps the character positions of supplementary Unicode text, and
  unknown record extensions no longer shift later fields.

- iWork dates keep their calendar range and the sign of expanded years.

- Legacy Office reports an unencrypted document as decodable.

- A malformed iWork, legacy Office, StarView, Markdown, RTF, CFB, ZIP, XML,
  CSV or font file is refused instead of overflowing, wrapping or reading
  past its end. A CSV keeps its carriage-return line endings and separator
  directives, and a ZIP keeps full entry names.

### HTML output

- A document view honors its configured output filename. Audio and video are
  served at custom locator paths, and a named in-memory WebM keeps its MIME
  type.

- A document image or archive entry cannot replace a viewer script or
  stylesheet; a colliding image is embedded. Locale metadata is escaped, and
  invalid length units cannot inject markup.

- PNG output splits large image data into bounded chunks.

### API, files and saving

- A save over a path keeps the destination on a write failure, keeps lazy
  resources when it saves over the input, and keeps its permissions.
  Temporary copies are private and exclusive. A filesystem copy onto itself
  keeps its source.

- Stream copies and reads report a failure instead of returning partial
  data, also in the python, java and apple bindings.

- Empty file and HTML handles throw instead of dereferencing null, and a
  handle to a removed cell or node is retired before the node is freed.

- `DecodedFile::file_meta`, `identify` and the position `to_string` methods
  are no longer `noexcept`.

- Paths normalize repeated separators and accept names that begin with
  `..`. Quantities and integers parse independently of the host locale, and
  JSON edits validate their indices, version and operations.

### Bindings and CLI

- WebAssembly: the TypeScript declarations include `ErrorCode` and
  `spreadsheetStyleBuffer`. Reentrant calls from callbacks and invalid
  numbers are refused, and CSV editing shares one document.

- Java: handles are released on failure, dependent handles refuse calls
  after their owner closes, out-of-range numbers are refused, equality agrees
  with hashing, and Unicode survives in exception messages.

- Apple: `Measure(string:)` is failable, a CSV delimiter must be one
  character, and a root without a text-root interface is an `Element`.

- Python: `Frame.line()` returns its `DrawingLine`, and the CLI opens output
  paths with URL-special characters.

- CLI: `meta` accepts every decoded file type, `server` detects its input,
  and `back_translate` supports text and CSV. The container keeps executable
  permissions and forwards arguments.

### Build and packaging

- The declared CMake minimum is 3.20, also for Python wheels.
  `ODR_CLANG_TIDY=ON` runs clang-tidy during the build.

- Conan packages include the license text, and Android profiles identify
  NDK 28.1 as Clang 19. Android packaging refuses a missing or empty native
  library, and the JNI jar requires JDK 17.

## v7.4.0 - 2026-10-03

- `PdfFile::permissions` reports the permission bits of an encrypted pdf, in
  every binding. `HtmlConfig::pdf_enforce_permissions`, off by default as
  pdf.js `enablePermissions` is, makes the page refuse a copy and a print that
  the file does not allow.

- By default the page loads no image that a document names outside itself,
  and a relative link loses its `href`. Only a link with a navigable scheme
  leaves the view, in a new window. `HtmlConfig::allow_external_content` (in
  every binding) restores both. An image `data:` url always loads.

- `HtmlConfig::host_message_handler` names a function, such as
  `webkit.messageHandlers.odr.postMessage`, that gets every `odr.on*` callback
  of the page as one JSON `{type, detail}` string. The host needs no injected
  script for this.

- `HtmlConfig::sheet_edit_on_click` and `pdf_annotation_mark_on_selection` set
  the start values of `setSheetOptions({editOnClick})` and
  `odr.annotation.setOptions({markOnSelection})`, in every binding.

- A sheet cell is written with its spaces and tabs as they are, and
  `spreadsheet.css` preserves them. The sheet editor no longer saves a
  no-break space in place of a space, and it keeps a space at the start or
  the end of a value. Nothing is indented inside a cell any more.

- A run of a document is written with its spaces and tabs as they are, in
  place of `&nbsp;` and `&emsp;`, and `document.css` preserves them. An edit
  in the text editor no longer saves a no-break space or an em space in place
  of a space or a tab. A line can now break where two runs meet at a space,
  and a tab goes to the next 0.5in tab stop.

- The text editor shows a typed space at the end of a run, and two typed
  spaces in a row. Before, the space was in the document but did not show,
  and the caret did not move.

- A paragraph of an odt, odp, odg, docx or pptx file takes an alignment
  (`Paragraph::set_style`, `setParagraphStyle`, `odr.editing.format({align})`,
  and the bindings). The docx reader now reads `w:jc="both"` as justified.

- The python, Java, Objective-C and npm bindings style a sheet cell
  (`Sheet::set_cell_style`). In Java and Objective-C, a `TableCellStyle` can
  now be built and written.

- The sheet editor formats cells. A selection is a rectangle, spanned by a
  shift click, a shift arrow, a mouse drag or a header click, and
  `odr.editing.format` and `toggle` take `fill` and `align` beside the text
  keys. `onSelectionChange` reports what the selected cells agree on. One
  gesture is one undo step, and the log holds one `setCellStyle` op per cell.

- A cell of an ods or xlsx file takes a style: `Sheet::set_cell_style` and
  the `setCellStyle` op write the fill, the horizontal alignment, and bold,
  italic, underline, strikethrough, colour and size.

- **Fix**: in an ods file, a value written into a covered cell landed outside
  the merge, and one written into an empty cell right of a merge failed. The
  first now refuses, and the second lands in its cell.

- **Fix**: an xlsx column in a gap between `<col>` ranges took the width and
  the style of the next range. It now has neither.

- **Fix**: many xlsx fills showed a wrong colour. A cell now shows its fill,
  theme colours and tints, italic, underline, strikethrough and every
  alignment.

- **Fix**: a cell fill disappeared in the dark color scheme. The cell now keeps
  its fill in a dark version with the same hue, and the text stays readable on
  it.

## v7.3.2 - 2026-09-24

- **Fix**: a markdown document in the paged view put its text on the edge of
  the page. The page now has a margin of `2em` on each side.

- **Fix**: a selection in a pdf view moved away from the text a little more
  at every word of a line. It now stays on the text for the full line.

- **Fix**: a selection in a pdf view showed a white hole at many spaces
  between words, and after a word of one letter. It now covers the space.

## v7.3.1 - 2026-09-23

- **Fix**: with the pen armed, a drag on a pdf page that had no mark yet
  scrolled the page on iOS instead of drawing. It draws now.

- **Fix**: a selection dragged in a pdf view no longer jumps to the page's
  start or end over blank space or a link.

## v7.3.0 - 2026-09-23

- **Fix**: a pdf CFF font with no glyph but `.notdef` is no longer embedded,
  because browsers reject it. Its text uses a substitute font.

- **Fix**: a pdf whose zlib streams declare a smaller window than they use
  failed to open with "Inflator: error in compressed block". It opens now.

- **Performance**: a pdf with a `ToUnicode` range on every page no longer
  spends about 7 MB a page on it, and JBIG2 scans decode about a third faster.

- **Fix**: a pdf from old Ghostscript (8.x) showed every glyph as an empty box
  or as the wrong glyph. Its embedded TrueType fonts now show the right glyphs.

- **Fix**: a pdf that starts its cross-reference table on the line of the
  last `endobj` (`endobj xref`) failed to open with "expected stream". It
  opens now, and its metadata reads.

- **Fix**: a pdf image compressed as a fax (`CCITTFaxDecode`, Group 3 or 4)
  was left out, so a scanned page came out blank. It shows now.

- **Performance**: a black-and-white pdf image becomes a 1-bit png rather than
  an 8-bit colour one, so a 600-dpi scan translates about 8 times faster.

- **Fix**: a pdf text clip (`Tr` 4 to 7) was ignored, so a title filled with
  a picture covered the whole page. The paint now stays inside the glyphs.

## v7.2.2 - 2026-09-20

- **Fix**: drawing on a pdf put the stroke about twice as far from the page's
  corner as the finger went, in a webkit view that fits the page to the screen.

## v7.2.1 - 2026-09-20

- **Fix**: marking text in a pdf view left the selection one handle, because a
  run of the selection layer clipped the end that handle belongs to. Nothing
  clips a run now, so both handles show and the mark can be adjusted.

- **Fix**: selecting text in a pdf view hid the words it selected. The
  `::selection` background v7.2.0 states is `Highlight`, which is opaque, and
  the layer carrying it paints over the glyph layer. It is see-through now, so
  the text reads through its own selection.

## v7.2.0 - 2026-09-20

- **Fix**: a pdf underline and squiggle were drawn through the text rather than
  under it, both in the view and in the saved file. They now hang below the
  glyphs. A strike-out still crosses the text.

- **Fix**: a pdf mark cut the tails off the text it marked and broke apart at
  every word gap, because it took the selection layer's em box. It now covers
  the glyphs under the selection, as one box per line.

- Fitting the width states a `minimum-scale` where the content is more than
  four screens wide, which the browser's own floor of 0.25 cannot reach. An A0
  pdf page now zooms out to fit; narrower content is unchanged.

- `odr.editing.setSheetOptions({editOnClick})` states whether a click opens a
  sheet cell's editor, because the pointer is a guess: an android WebView
  reports a fine one on a touch screen. Unstated, the pointer answers.

- **Fix**: selecting text in a pdf view showed the invisible layer that carries
  it, as a second set of glyphs over the drawn ones. That layer now stays
  transparent under `::selection`, and states the highlight background, which
  an author `::selection` otherwise drops.

- A tap opens a sheet cell's editor where the pointer is coarse, so a phone
  needs one tap rather than a double tap. A mouse keeps the double click.

- **Fix**: a second click on a pinned cell cleared the pin while the sheet was
  being edited, so a reader who tapped a cell twice lost it. A cell now holds
  its pin there; a row or column header still clears on that click.

- Editing scope `paragraph` takes `odr.editing.format` inside one paragraph and
  refuses it over two, rather than refusing every call. The `formatBold` chords
  stay behind the gate.

## v7.1.0 - 2026-09-19

- The pdf view reports the pending annotation count on
  `odr.onAnnotationChange({count})`, and `odr.annotation.press` and `recolor`
  do what a tool button does.

- The wasm `Document.edit`, `save`, `isEditable` and `isSavable` work for a
  plain text file, which saves as UTF-8.

- `TextFile::is_savable` is false for a json file.

- `TextFile::edit`, `save` and `save_to_memory`, also in Python, Java,
  Objective-C and Swift. `write_edited` is deprecated.

- **Fix**: one undo in the document view's editor took back only part of an
  edit that took several steps, such as Enter inside a run, and showed states
  between the steps that the reader never made. `odr.editing.undo()` and
  `redo()` now take back and replay the whole edit.

- **Fix**: the document view's editor recorded nothing an Android keyboard
  typed, so a save lost it. A composition is now recorded after each change.

## v7.0.0 - 2026-09-13

- **Breaking**: `DocumentPath`, `Element::document_path()` and
  `Element::navigate_path()` are gone, with their python and Java mirrors.
  An element is addressed by `Element::identifier()` and
  `Document::element_by_id()`, which is what the edit envelope uses.

- **Breaking**: `ValueType` gains `boolean`, `date`, `time` and `error`, and
  the odf and xlsx readers report them; a boolean states 1 or 0 as its number.
  `Sheet::set_cell` writes a boolean and refuses the other three. The enum
  mirrors in every binding follow.

- **Breaking**: `TextStyle::font_name` is a `std::string` rather than a
  `std::string_view` that borrowed from the document, so a style outlives the
  document it was read from and a caller can build one.

- `Text::set_style` and the edit op `setTextStyle {id, style}` write bold,
  italic, underline, strikethrough, highlight, colour and size onto a run of
  an odf, docx or pptx document. The other engines refuse it.

- A `.docx` run's shading (`w:shd`) renders as its background where no
  highlight paints over it.

- The document view's editor formats text under scope `document`:
  `odr.editing.format({bold, italic, underline, strikethrough, highlight,
  color, size})`, `odr.editing.toggle("bold")`, the ctrl/cmd+B, I and U
  chords, and `odr.onSelectionChange` for a host's buttons. A toggle on a
  collapsed caret marks the next typed text. Scope `paragraph` refuses it.

- `Text::set_style` in every binding: `Text.set_style` in python,
  `Text.setStyle` in Java, `-[ODRText setStyle:error:]` in Objective-C, both
  with a constructible `TextStyle`, and `setTextStyle(id, style)` in npm.

- A run that is both underlined and struck through renders both lines. The
  page wrote two `text-decoration` declarations, and the second replaced the
  first.

- **Breaking**: `all_file_types()` and `all_text_encodings()` return a
  `std::span` over the library's tables instead of a `std::vector`, like the
  other table lookups. The bindings still hand out a list.

- `HtmlConfig::editing_scope` narrows the document view's editor to edits
  inside one paragraph (`paragraph`); the page refuses the rest with the new
  `ErrorCode::edit_out_of_scope` (1010, `outOfScope`). Bound in every binding.

- Writing a cell of an `.ods` takes the cached result of every formula reading
  it away, keeping the formula itself, so the saved file states no number that
  is now wrong. Such a cell renders empty until a reader computes it.

- An editable sheet view states each formula cell's expression
  (`data-odr-formula`, `odr.sheet.formulaAt`) and the cells it reads, and marks
  the ones an edit left out of date (`odr-sheet-stale`, `odr.onCellsStale`).

- `Document::dependents(position)` answers which cells' formulas read a
  position, directly or through another, and `unresolved_formulas()` those
  whose references could not all be read. A position is the new
  `SheetPosition`: the sheet by its place among the document's sheets.

- A shared formula in an `.xlsx` is read for every cell of its group, not only
  the master that spells it: `SheetCell::value().formula()` answers a member
  with the expression moved to it, and `#REF!` where it moved off the grid.

- `TablePosition::try_to_column_num` / `try_to_row_num` read a column or row
  spelling as an optional instead of throwing, and without case. **Fix**:
  `to_column_num` wrapped silently past the index range instead of refusing.

- **Breaking**: the codes the page reports through `odr.onError` and
  `odr.onEditRefused` moved from 1 to 9 onto 1001 to 1009. `readOnly` is 1005,
  not 5; the `reason` string is unchanged.

- **Added**: `odr::ErrorCode` (`odr/error_code.hpp`), one number space every
  binding reports for both a thrown exception and a refused edit. `ODRError`
  casts from it, `OdrException.getCode()` and the wasm envelope's `code` carry
  it, and `enumTables()` and the python module expose it.

- **Breaking**: `AnchorType` gains `none` as its first value, so every later
  ordinal shifts by one. `Frame::anchor_type()` answers it for a frame that
  does not exist, instead of `as_char`, which a real frame also answers.

- **Fix**: a percentage `fo:margin` on an odf paragraph is resolved against the
  parent style ([OpenDocument] 16.2) instead of being dropped. LibreOffice
  writes `fo:margin="100%"` for "whatever the parent had".

- **Fix**: `Text::set_content` on an `.xlsx` run did nothing and said nothing.
  An xlsx declares `edit`, so a caller had no way to learn the write was
  dropped; it now throws `UnsupportedOperation`, as every other engine that
  cannot write a run does.

- **Fix**: the pdf object parser skipped over `null`, `true` and `false`
  without reading them, so `nXYZ` parsed as null. The keyword is checked now,
  without case, as the surrounding parser already allows.

- Every binding reaches the structural edit API. python, jni and apple take
  elements (`remove`, `insertTextBefore`/`After`, `appendText`,
  `splitParagraph`, `mergeParagraphWithNext`, `insertParagraphAfter`); wasm
  addresses the same operations by element id, because nothing escapes it as a
  handle. `element_by_id` and `TextFile.write_edited` are bound too.

- **Breaking**: a csv and a markdown file hold a text file instead of being
  one. `is_text_file()` answers false for them; the plain-text view is
  `as_csv_file().text_file()` / `as_markdown_file().text_file()`. `CsvFile` and
  `MarkdownFile` are bound in python, jni and apple to carry both views.

- A selection reaching over a picture is taken, and the picture goes with the
  text: a frame carries `data-odr-id`, so an operation can name it. A frame
  holding text of its own is still refused.

- **Fix**: undoing a paragraph split threw, taking every later edit in the
  session with it — the node it restored each moved child before could be the
  line box, which the split had replaced.

- **Fix**: deleting across several lines of a `.txt` left stray line numbers
  in the gutter. The renderer writes whitespace between the number cells, so
  `lastChild` there was a text node and the removal took that instead of a cell.

- **Fix**: two refusal messages described what their code meant before the
  editor could span runs. `newLine` said "new line not supported" though Enter
  is taken, and `range` said "an edit has to lie inside one run of text" though
  it now marks a range reaching over a picture. The codes are unchanged.

- **Fix**: `odr.editing.getOperations()` and `odr.generateDiff()` stated
  `"version": 1` while `Document::edit` takes 2, so every save the browser
  produced was refused. A check page now asserts the version.

- A `.txt` view carries `odr.editing` like every other view, rather than the
  second API `text.js` was. **Breaking**: `HtmlConfig::editable` no longer
  writes `contenteditable` — `odr.editing.enable()` does.

- `TextFile::write_edited` saves an edited plain file and `is_savable()` says
  whether it can; `txt` states `edit` and `save`. The output is UTF-8 whatever
  the source encoding was, because there is no encoder back.

- A `.pptx` can be edited and saved: every text operation a `.docx` takes, and
  a save that writes the slide parts back into the package. Its
  `FileTypeCapabilities` now states `edit` and `save`.

- A text document is edited the way a reader expects: typing, replacing and
  deleting across runs and paragraphs, Enter, Backspace at a paragraph start,
  and a plain-text paste that opens a paragraph per line.

- **Undo and redo are the editor's.** `odr.editing.undo()` / `redo()` answer
  for a text document, `odr.onEditChange` reports `canUndo` / `canRedo`
  truthfully, and ctrl/cmd+Z is taken.

- Enter is no longer refused. Reason `newLine` (1001) now marks only a soft
  line break, which no operation carries.

- A paragraph splits, merges and is inserted — `splitParagraph`,
  `mergeParagraph`, `insertParagraph`, and the matching `Document` methods in
  C++. Enter, Backspace at a paragraph start and a delete across paragraphs.

- An edit can span several runs: the new `insertText` and `removeElement`
  operations, and `Document::remove` / `insert_text_before` / `insert_text_after`
  in C++. ODF and `.docx`; every other format refuses.

- **Fix**: a `.docx` edit keeps the space at either end of a run, by stating
  `xml:space="preserve"` on the `w:t` that needs it.

- **Breaking** (wire only): an edit operation names its element by the id the
  render writes into the page, `data-odr-id`, not by a document path. The
  envelope is `{"version": 2, ...}`; version 1 is refused. An editable render
  addresses its paragraphs as well as its runs.

- `Element::identifier()` and `Document::element_by_id()` are the two ends of
  that address, in C++ and in the python, jni and apple bindings.

- `odr.editing` is on every document view, not only on a sheet's. The mode,
  the refusals, the log and the `odr.onEdit*` callbacks are one surface a host
  wires per document, and each format attaches its own editor to it.

- **Breaking**: `HtmlConfig::editable` writes the editing scaffolding rather
  than `contenteditable` - the address an op names, the lock on a locked cell,
  the state on `<body>`, the editor script. `odr.editing.enable()` writes
  `contenteditable`, so switching modes needs no second render.

- **Breaking**: a render with `editable` off carries no editing markup at all,
  and the document's editable state moved off the `.odr-sheet` table onto
  `<body>` as `data-odr-editable`. The table keeps `data-odr-sheet`.

- **Breaking**: a refused new line reaches `odr.onEditRefused` with reason
  `newLine` rather than `odr.onError`, keeps its code, and now fires only
  inside an editable run while the mode is on.

- `HtmlConfig::keyboard_navigation` and `keyboard_shortcuts`, both on by
  default, decide whether the page takes the keys that move the selection and
  the undo chord. An open editor's own keys are never taken away.

- A text document is edited as a document: the mode makes the whole view
  editable rather than each run, so the caret, a selection and a double click
  cross runs and paragraphs the way a reader expects.

- Every edit a text document cannot replay is refused through
  `odr.onEditRefused` rather than silently impossible: a new line
  (`newLine`, 1001), an edit landing outside every run (`range`, 1008), and
  anything else the browser offers (`unsupportedEdit`, 1007).

- **Fix**: searching a text document while the mode is on no longer marks it
  unsaved. The log is collected from `input`, which the browser raises for an
  edit it applied, rather than from every text mutation - a search highlighting
  nine matches was nine no-op `setText` operations.

- **Fix**: double-clicking a sheet cell no longer flashes its border off. A
  click on the pinned cell clears the pin, and the second click of a double
  click was taking it - so selecting a word left the border coming and going.

- A cell of several runs is written rather than locked: the write replaces what
  the cell shows with one run. A cell holding one run is written through it, so
  that run keeps its style. The `rich` lock stays on what a write would take
  away unseen: several paragraphs, a link, a line break.

- An `.xlsx` cell the file states no `c` for is written: the write states the
  `c` in its row in column order, the `row` in `sheetData` in row order where
  the file states none, and widens `dimension` to hold the new cell. A position
  a merge covers still refuses, whether or not the file states a `c` for it.

- **Fix**: a cell in the last row or column of a merged range reports
  `SheetCell::is_covered` as true. `TableRange::contains` left the end of the
  range out, so an `.xlsx` merge too big to walk cell by cell marked one row
  and one column too few.

- A `.ods` sheet grows to the position a write names. Past the last cell of a
  row, past the last row, or past both, the write states the rows and the empty
  cells it takes to reach it and declares the columns the sheet stops before,
  so the extent covers the new cell.

- An empty `.ods` cell can be written: the write cuts the run of empty cells
  the position belongs to and states the `text:p` the file spells none of. A
  merged cell that holds no paragraph takes one the same way.

- A sheet cell can be typed into: an overlay opens on a double click or a key,
  Enter and Tab commit, and `odr.editing.getOperations()` hands the host the
  envelope `Document::edit` takes.

- `odr.sheet` also answers what the page shows: `valueAt`, `showValue`,
  `reflow` and `lower`.

- A sheet edit can be taken back: `odr.editing.undo()`, `redo()`, ctrl/cmd+Z,
  and `committed()` after a save; `odr.onEditChange` reports the state of the
  log to the host.

- **Fix**: a zip entry name with a leading slash is read relative to the
  archive root rather than throwing, and one named `/` alone is dropped. An
  `.odt` carrying such an entry now opens; LibreOffice still refuses it.

- The rendered sheet exposes `odr.editing`: `enable()` / `disable()` turn the
  mode on, `lockAt()` answers for a cell, and a refusal reaches the host as
  `odr.onEditRefused` / `odr.onEditModeChange`, whose codes share the space
  `odr.onError` numbers. Beside it `odr.sheet` addresses the view the way an op
  does — `cellAt`, `positionOf`, `pinned` and `pin`, by position rather than by
  where a cell happens to sit after a merge or a sort.

- A sheet states in its markup what the page cannot work out: the sheet an op
  names (`data-odr-sheet`), whether the document can be edited at all
  (`data-odr-editable`), and the lock on a cell that cannot be —
  `data-odr-lock` of `formula`, `rich` or `shapes`, with an `odr-locked` class
  beside it.

- A sheet rendered with `HtmlConfig::editable` carries no `contenteditable`
  and no `data-odr-id`: its editing is an overlay, so the markup states
  none. A cell's runs fold into the `td` as they do read-only.

- **Breaking** (wire only) `Document::edit` takes an op envelope,
  `{"version": 2, "ops": [...]}`, with `setCell` writing a sheet cell by
  position and `setText` carrying what the `modifiedText` map carried.

- `Sheet::set_cell` writes a repeated `.ods` cell: the run is cut into the
  position written and the parts around it, which keep the value they had.
  Only a cell the file states no element for still refuses.

- **Fix**: a repeated `.ods` cell answers for the position it was looked up
  at rather than the anchor of its range, so `SheetCell::position()`,
  `Sheet::cell()` and `DocumentPath` all name the cell that was asked for.

- `Sheet::set_cell` and `::clear_cell` write one cell of an `.ods` or an
  `.xlsx`, and `Document::is_editable` is true for both. An absent, repeated,
  covered, formula or richly marked-up cell refuses.

- `.xlsx` gains `Document::save`, with `edit` and `save` capabilities to match.
  A saved workbook sets `fullCalcOnLoad`, since nothing here computes a formula.

- **Fix**: a `.xlsx` cell holding an inline string (`t="inlineStr"`) read as
  empty.

- `CellValue` is what a cell holds — type, number, text, formula — read by
  `SheetCell::value` and written by `Sheet::set_cell`. Immutable, built from a
  text or a number, its getters throwing `ValueNotStated` where a cell states
  none. `value_type` is unchanged and stays what the renderer asks.

- `PdfFile::annotate` writes highlight, underline, strike-out, squiggly and ink
  annotations into a pdf as an incremental update — source bytes untouched,
  any viewer reading them — in every binding, with an `annotate` capability.

- The rendered pdf view exposes `odr.annotation`: the five tools, live preview
  and undo, whose `getAnnotations()` produces exactly what `annotate` takes.
  It marks on `mark()`, and `setOptions` holds the gesture policy: what marks,
  which pointers draw, what a touch on an armed page does.

- `PdfFile::is_annotatable` answers for the file what the `annotate` capability
  answers for the format, and narrows it. Encrypted and repaired pdfs say no.

- **Breaking**: `html::edit` becomes `Document::edit`, in every binding —
  java's `Html.edit(document, diff)` becomes `document.edit(diff)`, and so on.
  `Text::set_content` is unchanged.

- **Breaking**: `DecodePreference` becomes `DecodeOptions`, gains a `csv` field
  and is all `open` takes besides the file and logger. `CsvFile::from_file` and
  `::with_options` go — use `DecodeOptions::as(type)` / `::as_csv(options)`.

- **Breaking**: naming a type reports the engine's own refusal, so
  `open(f, DecodeOptions::as(FileType::rich_text_format))` on non-rtf bytes
  throws `NoRtfFile`, not `UnknownFileType`. Detection alone is unchanged.

- `TextEncoding` and its five lookups now reach the java, python, objc and wasm
  bindings, and a text file reports `encoding()` beside the `charset()` it
  keeps. wasm gets it as `Odr.enums.TextEncoding`. Nothing is removed.

- **Breaking**: `odr::open` is the only way to decode a file. The `DecodedFile`
  and `DocumentFile` constructors and `DocumentFile::from_disk`/`::from_memory`
  are gone, in every binding; narrow with `open(...).as_document_file()`.

- **Breaking**: `DecodedFile::list_file_types`/`::mimetype` and
  `DocumentFile::type`/`::meta` are gone, in every binding. Use the free
  `odr::list_file_types`/`odr::mimetype`, or `odr::open(...).file_type()`.

- **Breaking**: `html::translate` takes only a `DecodedFile`, `Document`,
  `Filesystem` or `Archive` now; drop the cache path, in every binding. Open a
  file as `FileType::text_file` to render it as a numbered line list.

- **Breaking**: the inert `HtmlConfig` fields `background_image_format`,
  `background_image_dpi`, `no_drm` and `embed_outline` are gone, with their
  java, python, objc and wasm mirrors. Drop them; nothing replaces them.

- **Breaking**: `TextFile::charset()` and the `UnknownCharset` exception are
  gone. Use `TextFile::encoding()`, which returns `TextEncoding::unknown` where
  `charset()` returned `nullopt`. The bindings' own `charset()` is unchanged.

- **Breaking**: `GlobalParams` is gone, with its java, python and objc mirrors,
  `OdrAndroid.init`, and the `ODR_WITH_LIBMAGIC` / `ODR_BUNDLE_ASSETS` cmake
  options. All of it was inert; delete the calls, nothing replaces them.

- **Breaking**: building `odr` from source now needs a **C++23** compiler. Using
  it does not — the public headers still compile as C++20, and the package
  forces no standard on a consumer.

- **Breaking**: the drawing elements `Rect`, `Line`, `Circle` and `CustomShape`
  are gone, with their `ElementType` values and `Element::as_rect`/`as_line`/
  `as_circle`/`as_custom_shape`. Every shape is a `Frame` now, naming itself
  through the new `ShapeType Frame::shape_type()` and carrying `Frame::path()`
  and the new `Frame::line()`. Shapes gain `anchor_type()` and `z_index()`,
  which only frames had. Mirrored in the JNI, Apple and Python bindings. No
  rendered html changes. Closes #773.

## v6.14.0 - 2026-09-06

- Fixed: a semi-transparent colour wrote `rgba(0,0,0,0,501961)` where the host
  had set a global locale with a comma decimal separator. Adds a `fmt`
  dependency.

- A sheet cell keeps its text on one line unless the file says to wrap it, read
  into a new `TableCellStyle::wrap_text`. A line too long for its cell spills
  over the empty cells beside it and is cut where the next has content. #238

- A spreadsheet view writes far less html for the same rendering: repeated style
  blocks become classes, and a plain cell drops the run around it. The register
  file's 500,000 cells fall from 121 MB to 38 MB. New
  `HtmlConfig::spreadsheet_style_buffer`. #822

- New `Sheet::page_layout()`: the paper an ods states for a sheet, read from
  the master page its table style names. Mirrored in the Python, JNI and Apple
  bindings. Empty for xlsx, xls, numbers and csv.

- A printed sheet is fitted to the paper the file states, at the file's own
  column proportions. Towards #816.

- A right-to-left document renders right-to-left. `style:writing-mode`,
  `w:bidi` and `a:pPr@rtl` are read into a new `TextDirection` on
  `ParagraphStyle` and `PageLayout`, and the view's root carries it as
  `<html dir>`. Towards
  [OpenDocument.droid#653](https://github.com/opendocument-app/OpenDocument.droid/issues/653).

- **Breaking**: `TextAlign` gains `start` and `end`, which `w:jc` now resolves
  to instead of `left` / `right`; they follow the paragraph's direction.
  `fo:text-align`'s same-named values stay absolute. Existing enumerators keep
  their values, so only an exhaustive `switch` needs changing. Mirrored in
  every binding.

- A printed sheet drops our row/column ruler and is capped to the page width
  rather than cut off at the right edge. Print only; the on-screen view is
  unchanged. Towards #816.

- New `File::name()`: the file name on disk, the entry name inside an archive,
  or the name `File::from_memory(data, name)` was given. A named in-memory file
  gets the same name-derived type candidate a path does, so `notes.md` bytes
  decode as markdown. Mirrored in every binding; wasm takes it as
  `odr.open(bytes, { name })` and `odr.detect(bytes, name)` and exposes
  `Document.fileName`.

## v6.13.0 - 2026-09-03

- A `.md` opened by path decodes as markdown rather than as plain text, and
  `list_file_types` offers it. The extension only adds a candidate the bytes
  already allow; `File::from_memory` has no name, so it still needs
  `FileType::markdown`. Closes #760.

- **Breaking**: a document decrypted from a password-protected package is no
  longer savable — every `save` overload throws `UnsupportedOperation`, where it
  used to write the content out unprotected. Towards #64.

- A `.docx` `wp:anchor` drawing floats at its offset with its wrap and side,
  instead of sitting in the line. Closes #803.

- A `.docx` table's own borders (`w:tblPr/w:tblBorders`) are drawn, and no
  longer four times too thick. New `TableStyle::border`,
  `::border_inside_horizontal` and `::border_inside_vertical`, mirrored in the
  JNI, Apple and Python bindings.

- A table cell in a text document starts its content at the top, as word and
  odf do.

- A fitted or zoomed view scales its text with the page in WebKit, where the
  type used to stay at its unscaled size. `HtmlViewportMode::fit_width_by_view`
  is usable on iOS. Closes #761.

- A PDF `gs` applies the `/ExtGState` stroke parameters `/LW`, `/LC`, `/LJ`,
  `/ML` and `/D`. A producer that sets the line width only there — Canva does —
  used to have every stroke drawn at the initial width of 1.

- A manual page break starts a new page box, and prints as `break-before:page`.
  New `BreakType` and `ParagraphStyle::break_before`/`break_after`, mirrored in
  the JNI, Apple and Python bindings. Towards #174.

- ODF's `text:soft-page-break` is no longer part of the element tree, so a
  `DocumentPath` past one shifts.

- New `DocumentFile::thumbnail()`, the preview the package carries or
  `nullopt`, mirrored in the JNI, Apple and Python bindings. Closes #21.

- **Breaking** (Swift only): `HtmlConfig`'s optional settings are Swift
  optionals of the real type rather than `NSNumber`/`NSValue` boxes —
  `spreadsheetLimit` is a `TableDimensions?`, `initialZoom` a `Double?`, and so
  on. ObjC callers see the boxed properties unchanged. Closes #759.

- The HTML renderer warns, rather than silently dropping, when it reaches an
  element type it has no `translate_*` for. Across the test corpus that is
  `page_break` and nothing else. Towards #150.

- An ODF `draw:object` chart is drawn from the chart part's own markup, not
  from the replacement image beside it: bar, line, area, scatter, pie and ring,
  with their titles, legends, axes and series colours. An object holding no
  chart we can read keeps the replacement. Closes #179.

- An ODF custom shape is drawn as the shape its `draw:enhanced-geometry`
  describes rather than as its bounding box: `draw:enhanced-path`,
  `draw:equation`, `draw:modifiers` and the two mirror attributes. Closes #159.

- ODF draws the shape elements it used to drop whole: `draw:path`,
  `draw:polygon`, `draw:polyline`, `draw:regular-polygon`, `draw:connector`,
  `draw:ellipse`, `draw:measure` and `draw:caption`. New `path()` on
  `CustomShape`, mirrored in the JNI, Apple and Python bindings.

- An ODF `draw:circle` is drawn as an ellipse rather than a circle inscribed in
  its box.

- An ODF drawing shape is drawn where its `draw:transform` puts it. New
  `transform()` on `Frame`, `Rect`, `Line`, `Circle` and `CustomShape`,
  mirrored in the JNI, Apple and Python bindings.

- A StarView metafile's text is decoded by the charset it names. Every
  encoding but `UCS2` used to emit the file's own bytes, and the invalid utf-8
  a non-ascii label made of that cost the whole image.

- A curve in a StarView metafile is drawn as a curve. The polygon flags that
  say which of its points are bezier control points were read and dropped, so
  every curve came out as a line through them.

- A StarView metafile's map mode is read in full: its unit, so a drawing that
  switches to twips or points is no longer off by the factor between them, and
  the relative map mode, which composes with the one before it rather than
  replacing it.

- A StarView metafile draws its gradients, hatches and transparent shapes:
  `GRADIENT`, `GRADIENTEX`, `HATCH` and `TRANSPARENT`.

- A spreadsheet decodes in less memory: 626 MB peak instead of 914 MB on a
  297 MB `content.xml`. Rendered output is unchanged.

- A StarView metafile draws its remaining primitives: `LINE`, `ELLIPSE`,
  `ROUNDRECT`, `ARC`, `PIE`, `CHORD`, `POINT` and `PIXEL`. The lines are what
  rules a table drawn as a metafile, which used to come out as floating
  numbers.

- A StarView metafile clips what it says it clips: `CLIPREGION` and the two
  that intersect one into it. A drawing that ran outside the clip used to be
  shown in full.

- A StarView metafile draws its bitmaps (#194): `BMP`, `BMPEX` and their
  scaling and part variants, transparency mask included. Such a chart used to
  render as an empty frame.

- A text action in a StarView metafile draws the run it names, not the whole
  string. Text drawn in runs used to overprint itself into a smear.

- StarView metafile text keeps its font: italic, bold, underline, strikeout,
  rotation, alignment, per-character positions, and the width a stretched run
  fills (#95).

- A StarView metafile draws through a graphics state stack: a colour, font or
  map mode set inside a `PUSH` no longer leaks past its `POP`.

- A filled StarView shape keeps its outline, a poly-polygon cuts its holes, a
  line takes its `LineInfo`, and the font size scales with the drawing.

- Text in a StarView metafile is escaped into the svg it renders as. An `&` or
  `<` in a label used to cost the whole image.

- A StarView metafile translation logs what it drops: unimplemented actions,
  and a failure it used to fall back from silently.

- An html attribute value drops the control characters xml forbids. One
  escaper writes both html and svg now.

## v6.12.0 - 2026-08-30

- New `Document::save(std::ostream &)` and `Document::save_to_memory()`, which
  returns the saved document as an in-memory `File`. The path overloads are
  unchanged.

- The wasm binding gained `edit(diff)`, `save()`, `isEditable()` and
  `isSavable()`, so a browser can save an edit back.

- Memory saves in the other bindings: `save_to_memory()` returns `bytes` in
  python, `saveToMemory()` `byte[]` in java, `-saveToMemoryWithError:` `NSData`
  in Objective-C.

- Two entries of the same zip document can be read at once; nothing serialises
  on a single lock any more.

- The zip backend is `miniz/3.1.1`, up from `3.0.2`. Rendered output is
  unchanged.

- New `FileType::hypertext_markup_language` for `html`, `htm`, `xhtml`,
  `text/html` and `application/xhtml+xml`. Classification only: no `open`, no
  `translate_html`, and never detected from its bytes.

- **Breaking** An ods sheet stores a repeated cell once, at the range it
  covers, rather than once per position: `SheetCell::position()` reports the
  anchor of that range instead of the position the cell was looked up at, and
  `Sheet::cell()` hands back the same element everywhere in it.
- An ods `table:number-columns-repeated` beside a `table:number-rows-repeated`
  no longer inflates — the grid's own `1048576 × 1024` asked for three billion
  elements out of four hundred bytes.
- An xlsx `<mergeCell>` whose `ref` names more positions than the sheet has
  cells opens again; `ref="A1:XFD1048576"` used to visit all 17 billion.
- Decoding a spreadsheet costs about half the memory it did — pugixml is built
  in compact mode and the ods sheet index is sorted vectors rather than maps.
  A consumer that includes an internal header now needs `PUGIXML_COMPACT`, and
  the conan package declares it.

## v6.11.0 - 2026-08-29

- No view declares `<base target="_blank">` any more. A link back into what
  serves the page — an archive entry, a PDF `#pN` anchor, a relative hyperlink —
  navigates in place; only a link that leaves the page carries
  `target="_blank" rel="noopener noreferrer"`.

- A document hyperlink renders without an `href` unless its target is `http`,
  `https`, `mailto`, `ftp`, `ftps`, `tel` or a relative reference — the
  allowlist a PDF `/URI` action already went through. `Link::href()` is
  unchanged.
- `HtmlView::sheet_cut` reports the extent a sheet's cells span against the
  extent the rendered markup carries, or nothing where the limits cut nothing.
  Bound in python, jni, wasm and apple as `sheet_cut` / `sheetCut`.
- New `HtmlConfig::spreadsheet_cell_limit`, 500000 cells for one sheet, bounds
  the rows a sheet keeps by its width; `spreadsheet_limit` rises from 10000 to
  100000 rows. wasm gains both.
- A saved document opens in LibreOffice again: every zip entry's size goes into
  its local header instead of a trailing data descriptor, which LibreOffice
  rejects on a stored entry — an odf package always stores `mimetype`.
- `HtmlConfig::min_content_margin` puts a floor under the distance the
  generated content keeps from the view's border, per side. A set side raises
  the inset a view already has, never lowers it; a sheet is never inset. Bound
  in python, jni, wasm and apple as `minContentMargin`.
- **Breaking** Bytes that do not read as text no longer come back as
  `text_file` and render as nonsense - `decode` throws `UnknownFileType` and
  `list_file_types` comes back empty. A file is text when it is empty, or its
  encoding can be named and it carries no NUL outside utf-16 and utf-32.
- `open(file, as)` no longer returns a container holding another document type
  as the type that was asked for. An encrypted ooxml still opens as whichever
  was asked - it names no inner type until it is decrypted.
- `.fodt`, `.fodp`, `.fods` and `.fodg` open, render, edit and save like their
  packaged counterparts instead of decoding as an xml source view. An
  `office:binary-data` image now decodes in a package too.
- `Document::as_filesystem` answers with an empty filesystem for a document
  that is one file rather than a package.
- A `.pages` file opens as a text document and renders its body text and the
  tables it anchors, instead of the zip it is made of; styles and images are not
  read yet.
- A `.key` file opens as a presentation and renders the text of each slide in
  boxes where the file positions them, instead of the zip it is made of; slide
  masters, styles, images, tables and presenter notes are not read yet.
- A `.numbers` file opens as a spreadsheet instead of the zip it is made of,
  with one sheet per Numbers table named `<sheet> – <table>`. Cells show the
  values the app last computed; number formats, merged ranges, charts and
  formulas are not read yet.
- An rtf opens and renders as a text document instead of throwing
  `UnknownFileType`. Its text, encoding, paragraphs and tabs are read;
  formatting, tables and pictures are not yet.
- A markdown file opens and renders as prose: CommonMark plus GFM, parsed with
  md4c (a new dependency); raw html, images and rules are not modelled yet.
  Like a csv it stays a text file that also loads as a document, through
  `as_markdown_file()`.
- Markdown has no signature, so it decodes only when `FileType::markdown` is
  asked for — a `.md` still comes back as a text file.
- `psd`, `jp2`, `wmf` and `emf` no longer declare `translate_html` — no browser
  paints them, and `html::translate` throws `UnsupportedFileType` instead of
  writing a blank page. They are still detected and still open.
- `odr.setZoom(value, focus)` holds the point the pinch is centred on. Webkit
  does not carry an applied `body{zoom}` in `getBoundingClientRect`, so the
  focus moved with the zoom.
- New `odr.getViewportRect(element)`: the element's box in the coordinates
  `elementFromPoint` takes, for a host hit-testing while a zoom is applied.
- A view whose zoom does not follow the viewport — `viewport_width`,
  `initial_zoom`, a sheet — keeps the reader's place across a width change.
- New `HtmlViewportMode::fit_width_by_view`: the view measures the fit and keeps
  it current, so a rotation refits instead of holding what it opened at. For a
  host whose web view does not fit a top-level document itself.
- A `.pptx` whose package relates a part that is not xml — a Google Slides
  export relates a protobuf — opens instead of throwing `NoXmlFile`. Only the
  slides `p:sldIdLst` names are read.
- A `.pptx` line break (`a:br`) renders as one instead of joining the runs
  around it, and a run's font, a paragraph's alignment and its left and right
  margins arrive: they were read from the wordprocessingml attributes, which a
  pptx never carries.
- New `PageLayout::background_color`, the ground a page is painted on. A `.pptx`
  slide takes it from the slide, its layout or its master; nothing else sets it
  yet.
- A `.pptx` renders in colour: text, highlights and shape fills, including the
  ones its theme names. Line height, space before and after, sub/superscript and
  vertical text alignment arrive with them. Tinted and shaded theme colours
  still come out at full strength, and shapes a master or layout draws are still
  missing.
- An odf shape or frame that is not filled no longer paints the colour of one
  that was.
- Text in a pdf can be selected, searched and copied where it came out as CJK
  before. A simple font's codes are one byte each, whatever codespace its
  `ToUnicode` map declares, and producers routinely declare two.
- A pdf page that is off screen is no longer laid out or painted. On a drawing-
  heavy file this halves the time to open and takes a zoom step from ~340ms to
  ~50ms.
- A pdf image placed on several pages is one image, and the pdf view honors
  `HtmlConfig::embed_images`, which it used to ignore.
- Text in a pdf no longer comes out in giant overlapping type on a browser with
  a minimum font size. A line block one would clamp is laid out at 24px and
  scaled back down. Such a run is also placed more accurately.

## v6.10.1 - 2026-08-21

- A linked image in a docx or xlsx (`embed_images = false`) is named relative
  to the document, like odf, so a host serving the html under a mount point
  resolves it.

## v6.10.0 - 2026-08-20

- Html views take a zoom from their host: `odr.getZoom()`, `setZoom(value,
  focus)`, `adjustZoom()`, `resetZoom()`, `isZoomFitted()`, `onZoomChange`.
  `HtmlConfig::initial_zoom` sets what they open at, script or no script.
- A pdf that nests parentheses inside a string opens, and keeps its document
  metadata — `cairo` and `pdfTeX` write their `/Producer` that way.
- A jni build without a JDK fails instead of shipping a package missing
  `odr-core-java.jar`. `ODR_JNI_JAR=OFF` is how the AAR build asks for the
  native half alone.
- A `FileWalker` over a document or an archive can be steered: `flat_next()`,
  `pop()` and `depth()` do what they say instead of nothing.
- A directory a document or an archive only implies is one: `exists()` and
  `is_directory()` answer for `/` and for a path that files sit under.
- `Odr.load()` works under a Content-Security-Policy without `'unsafe-eval'`:
  the wasm module is linked with `-sDYNAMIC_EXECUTION=0`, so embind builds its
  invokers without `new Function`. `script-src 'self' 'wasm-unsafe-eval'` is
  now enough.
- `wasm/README.md` says what Content-Security-Policy the rendered output needs,
  and what each directive is for. The failures are quiet: a pdf whose `data:`
  fonts are blocked renders as tofu rather than falling back.
- An odf table keeps the rows and columns a grouping element holds, such as the
  `<table:table-header-rows>` LibreOffice writes for a repeating header row.
  They were dropped from the output entirely, in text documents and
  spreadsheets alike.
- Text copied out of a pdf laid out glyph by glyph reads as words, not as
  `L o r e m`. A word break also survives a run with nothing extractable in it.
- An encrypted `.doc`, `.ppt` or `.xls` reports itself encrypted and raises
  `FileEncrypted` instead of a parse error, so a reader can prompt for the
  password. Decrypting them is still out of reach.
- Marking text in a rendered pdf highlights the words rather than a trail of
  narrow boxes beside them.
- A pdf that writes `Tm(text)Tj`, with nothing between the operator and the
  string, renders that text instead of dropping it.
- An embedded font that will not re-encode says so in the log rather than being
  swapped for a substitute in silence.
- Paged output rendered **into a frame** fits the viewport itself. A viewport
  meta tag is honoured for the top-level document only, so an embedder got no
  fit at all. Only ever down, and a top-level document is left to the meta tag.
- **New** `HtmlConfig::viewport_width`: the width the output will be shown at,
  in css pixels. The fit is then a factor in the emitted css — no script, framed
  or not. Bound in the python, wasm, jni and apple bindings as `viewportWidth`.
- An image view fits the viewport too: `img{max-width:100%}`, so a scan wider
  than the frame stops overflowing. `actual_size` still shows it 1:1.
- Output that fits itself keeps the reader's place when the viewport changes.
  The browser's own guess is wrong here because the scale changes with the
  width, and a long document came back a page or more from where it was.

## v6.9.0 - 2026-08-18

- A filled pdf form shows what was filled in, and a marked-up one its markup:
  an annotation's appearance stream is painted onto the page. Hidden, no-view
  and popup annotations stay unpainted.
- A scanned pdf page is no longer blank: `JBIG2Decode` images decode in house.
  MMR/Huffman, refinement and halftone regions still skip the image.
- Justified pdf text is spaced as the file asks: word spacing (`Tw`) applies to
  runs painted with an embedded font, which had rendered short.
- A pdf page is turned as its `/Rotate` says.
- A pdf whose subset font names its glyphs `gidNNNNN` reads correctly, and a
  named glyph variant such as `hyphen.case` is the one painted: a simple font's
  `/Encoding` names select through the font program's charset.
- A pdf whose Flate streams omit the ADLER32 trailer opens.
- A `.docx` is spaced the way word spaces it: paragraph spacing before and after
  and line height (`w:spacing`), the `w:contextualSpacing` that keeps a list
  tight, and table row heights (`w:trHeight`, as a minimum height).
- A `.docx` table follows its table style: the paragraph and text properties
  `w:tblStyle` names reach everything in the table.
- **Deprecated** `HtmlConfig::embed_outline`, `no_drm`,
  `background_image_format` and `background_image_dpi`. Nothing has read them
  for a while; they still store and return what is set.

## v6.8.0 - 2026-08-18

- A file can be read in the dark: `HtmlConfig::color_scheme` is `light`, `dark`
  or `system`, following the reader's `prefers-color-scheme`. Every view honors
  it but the pdf one, and the colors the file authored give way to it. Bound in
  the python, wasm, jni and apple bindings as `HtmlColorScheme`.
- `FileTypeCapabilities::color_scheme` says whether a type's view honors it —
  every type that renders but pdf, audio and video. Bound in the bindings too.
- A text document reflowed to the viewport is inset 3mm from the screen edge
  rather than starting at the first pixel of it.
- Prose is no longer read as a csv. A separator that every field follows with a
  space, in fields long enough to be sentences, is punctuation; `a, b, c` with
  short values is still a csv. One record is a line, not a table.
- A large text file appears at once: sizing the line numbers laid the page out
  once per line. A megabyte took 38s and now takes under a second.

## v6.7.1 - 2026-08-16

- A pdf whose fonts are not embedded sits where the file puts it: a recovered
  word break was both written into the run and spanned by its offset, so every
  word drifted another space right and a search hit landed on its neighbour.
- A pdf's bold and italic text is bold and italic — a non-embedded font is
  asked for by the name of that cut, not faked at the regular cut's widths.
- A pdf line that mixes fonts or sizes puts each run at its own baseline
  instead of against the metrics of whichever run opened the line. Subscripts
  and superscripts sit where the file puts them, and the text after a bullet
  no longer parts company with the highlight that selects it.
- A search hit or a selection running across words in a pdf paints the word
  gaps between them rather than leaving a sliver of white in each. A gap wider
  than the text is left alone: it is a column of white, not a space.

## v6.7.0 - 2026-08-16

- `odr.search()`, `searchNext()`, `searchPrevious()` and `resetSearch()` now
  come with every view that renders text — a pdf, a text file, an xml view, an
  archive listing — as the shipped `search.css` and `search.js`, which a host
  that links rather than embeds has to serve.
- A search hit in a pdf tints its glyphs instead of covering them; a pdf's
  glyph layer and the text view's line numbers are not searched.
- A keyword is found across the spans it happens to be written in — a pdf puts
  a word in each — and a space matches whichever kind the page carries. It
  still does not run across a line, a cell or a paragraph.
- A tap on a paged document reaches its text: a negative `z-index` painted the
  page behind its container, which took every tap. No caret, and no keyboard on
  ios.

## v6.6.0 - 2026-08-14

- A paragraph states its own font, so a run that names none of its own is read
  at that font instead of at nothing. Slides whose text was there but invisible
  now show it.
- An empty paragraph keeps the height its font implies, whether or not the file
  names a size for it, and copying across one yields a blank line.
- A sheet's cells read in the font the file names, falling back to the sheet's
  own only where it names none.
- An image stays inside its frame on a page read without the shipped stylesheet,
  rather than covering the whole page.
- A frame that names a side instead of an offset sits on that side, so a centred
  image in an odt is centred. The side it names is `GraphicStyle`'s new
  `horizontal_position`, carried by the python, java and objc bindings.
- A pdf that comments its content stream renders: `%` to the end of the line is
  white space wherever it stands, not the start of a token.
- Text that decodes to half a surrogate pair costs that character a replacement
  mark instead of the whole document.
- A pdf's text sits where the file puts it: a line was placed against the
  browser's default font rather than its own, which dropped small text by
  several points.
- A pdf's cmyk colours are converted as Adobe converts them, so a process cyan
  reads as one instead of as pure `#00ffff`.
- A pdf page is the size of its crop box and shows what is on it and no more,
  as a viewer shows it.
- A pdf's JPEG 2000 images render. New dependency: `openjpeg`.
- A frame anchored to the page sits where the page says, whatever the text
  around it wraps like - a letter's address and date boxes land in their fields
  instead of in the running text.
- A text document is laid out on the master page it names, so a letter template
  keeps the margins that leave room for its letterhead.
- A docx or odt that chains its styles deeply opens instead of taking the
  process down with it: the `w:basedOn` / `style:parent-style-name` chain is
  walked onto a stack rather than recursed, so its length costs no stack.
- A document's xml parts are read once instead of buffered twice on the way into
  the parser, which lowers the memory opening a large one takes.

## v6.5.0 - 2026-08-10

- An xml file opens as xml and reads as a foldable, highlighted source view
  rather than as one very long line, in the encoding its declaration names.
- An svg is recognised by reading it rather than by what it is called, so bytes
  that are not one no longer open as an image that cannot be shown.
- A text file reads in a quieter gutter: the line numbers line up with their
  lines, stay out of a copy of the page, and the hovered line is marked.
- Every page states its own body margin and background instead of inheriting the
  browser's, so no view opens inset by an eight-pixel border.

## v6.4.0 - 2026-08-09

- csv opens as a spreadsheet, its dialect probed unless the caller gives one,
  and a value that only looks numeric left as text.
- Text encodings are named and decoded, so a document that is not UTF-8 comes
  out as text rather than mojibake.
- An archive's entries are served as files instead of one page of base64.
- A docx renders on the page it was written for, and a numbered list carries its
  markers as text a copy keeps.
- Sheets render in a quieter grid, under a ruler that stays put while scrolling.

## v6.3.0 - 2026-08-08

- The engine runs in the browser. A WebAssembly build published as
  `@opendocument/odr-core` renders documents with no server.
- A file can be opened from memory — `File::from_memory` — and every entry point
  that took a path now also takes a `File`.
- `translate` no longer needs a cache path. The overloads taking one remain and
  ignore it; nothing on the render path writes to disk.
- svg, ico, jxl, jp2, psd, wmf and emf are detected and translated as images.
- Embedded PDF fonts no longer render as tofu or as the wrong glyphs.
- Two translates can run at once. The unit registry and the logger clock were
  not thread-safe, and the HTTP server serves from a thread pool.
- argon2id is implemented in-tree, which drops the `conan-odr-index` remote:
  every dependency now comes from ConanCenter.

## v6.2.0 - 2026-08-02

- Objective-C bindings and a Swift package, with the `OdrCoreObjC.xcframework`
  attached to each release.
- The renderer's css and js are written into the html, so a consumer no longer
  ships `odr.js` or points the library at a data directory.
- Audio and video play in the browser, and the media formats the engine could
  only name are now opened.
- `mimetype` is answered without libmagic, and the libmagic option is
  deprecated.
- The html viewport config is bound for Java and Python.
- A release reports where it landed, so one that reached only some of the
  package registries is visible instead of silent.

## v6.1.0 - 2026-07-30

- The supported-format tables are public, with a per-file-type capability query,
  so a caller can ask what the engine does with a type before holding a file.
- The Java library and a new Android AAR are published to Maven Central, the
  AAR tested on a device.
- `HttpServer::stop()` and destruction wait for `listen()` to return.
- A JNI wrapper stays reachable while its handle is in a native call.

## v6.0.1 - 2026-07-27

- The logger thread attaches to the JVM on Android.

## v6.0.0 - 2026-07-27

**Breaking.** A cleanup of the public API, source-incompatible throughout.

- The deprecated API and the pdf2htmlEX / wvWare backends are gone, and with
  them `DecoderEngine` and the whole decoder-selection dimension — with the
  external backends dropped there was one engine left to select.
- `FileMeta` absorbs `DocumentMeta`, `Logger` is a value type with a public
  `ILogger` sink, and `HttpServer::listen` splits into `bind` and `listen`.
- Shape geometry is typed: `Frame`, `Rect`, `Line`, `Circle` and `CustomShape`
  return `Measure`, not `std::string`. `Measure::to_string` keeps 7 significant
  digits instead of 4, so drawing coordinates stop being rounded away.
- Every exception derives from `odr::Exception`; `Color` uses `from_rgb` /
  `from_argb`; `const char *` is gone from the public headers in favour of
  `std::string_view`.
- Two long-standing defects: `ElementIterator::operator++(int)` could not
  advance, and elements compared equal across unrelated documents.
- The python wheel ships the libmagic database inside it.

## v5.7.1 - 2026-07-26

- The Java API loads on Android API 26 again.
- Conan consumers can turn the cli off.

## v5.7.0 - 2026-07-26

- Python bindings (`pyodr`) live here rather than in `OpenDocument.py`.
- JNI bindings with an `app.opendocument.core` Java API, published to GitHub
  Packages.

## v5.6.0 - 2026-07-25

- Initial zoom is configurable through `HtmlViewportMode`, and fixed-size
  content — PDF and images — opens fit-to-width on mobile.

## v5.5.0 - 2026-07-25

- Legacy Microsoft formats gain formatting: character formatting in doc and ppt,
  cell fonts and fills in xls, and pictures, slide size and slide names in ppt.
- OOXML gains pptx slide size and tables, xlsx merged cells and value types, and
  docx table merges; ODF gains sub/superscript, percent line-height and
  first-line indent.
- PDF exposes per-page html views, and a page range limits any document.

## v5.4.1 - 2026-07-11

- **Relicensed from GPL-3.0 to MPL-2.0.**
- The HTTP server is optional (`ODR_WITH_HTTP_SERVER`), and asset bundling
  defaults to off.

## v5.4.0 - 2026-07-05

- **PDF is rendered by this engine.** Text is placed by its baseline, embedded
  TrueType, CFF, Type1 and Type3 fonts are used and missing ones substituted
  against standard-14 metrics, and images, paths, clipping, shadings, tiling
  patterns, transparency and blend modes are drawn. Links become `<a>` overlays.
- Encrypted PDFs open with the standard security handler, damaged
  cross-reference tables are recovered, and xref streams, object streams and
  hybrid files are read.
- Text extraction handles ToUnicode CMaps, composite fonts and the legacy CJK
  CMaps, so older documents no longer come out garbled.
- Initial ppt and xls support, read in-tree.

## v5.3.0 - 2026-06-06

Mostly build and CI.

- Plain-text output honours `HtmlConfig::editable`.
- CMake options are prefixed `ODR_`.
