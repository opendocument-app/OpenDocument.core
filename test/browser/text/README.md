# text editing checks

What the embedded text editor does and refuses. Run with
`test/browser/text/serve`; `concurrent.html`, `presence.html` and the other
presence pages need `ODR_PAGE_WASM` (see [`../README.md`](../README.md)).
`concurrent.html?seed=N` repeats a run.

`concurrent.html` connects two copies of `peer.html` to a session it fakes
with the transform of the wasm module, the code core's session runs. Messages
wait until the checks deliver them, so edits cross; 400 random ones must leave
both pages showing what the session holds. Their presence goes straight to
the other page, often ahead of the transactions it was taken after.

`random-sharing.html` connects two copies of `shared-page.html`, which take
random gestures of every kind: typing, Enter, line breaks, formats, paste, undo
and redo. Edits cross and conflict, and both pages must end the same.
`random-sharing.html?seed=N` repeats a run, and `&runs=M` plays as many from
there on.

`presence.html` plays the host of one connected page: what it sends of its
selection and when, and where it shows the others' as edits move them.

`dark.html` checks that what is drawn over the text, others' carets and the
block read aloud, keeps its colour under `document-dark.css`.

`draw.html` draws and erases on a drawing page, `draw-text.html` in flowing
text, where a line hangs on the nearest paragraph.

`empty.html` is a new document: one addressed paragraph and no run. The
editor decides on load whether a page is its own, so that shape needs a page
of its own.

`markdown.html` is a body that states what its file can hold, as a markdown
file's does (`data-odr-formats`, `data-odr-inserts`): bold and a list go
through, and underline, alignment, a list label, a table and a comment are
refused.

`objects.html` holds a picture, a table and a slide with a text box and a
table frame: a press selects a picture, Escape or a press on its border a text
box, and Delete, Backspace or `removeTable` takes the object away with one
`removeElement`.

`paste.html` pastes what Word, LibreOffice, Google Docs and a page of ours put on
a clipboard, tables and pictures, in a text and on a slide, and sees that none
of it runs or loads anything.

`hidden.html` holds a paragraph and a run the document hides: neither takes
room, and no edit starts in one, so what is typed shows.

`lists.html` is an odt list as `translate` writes it, nested list and
whitespace included: Enter opens the next item, Backspace and Delete join
items, and the markers count again from each item's `data-odr-count`. Tab
outside a list types a tab.
`DocumentEdit.a_delete_across_items_replays_as_the_page_sends_it` replays its
ops in the core.

`slides.html` is a presentation cut down to two slides and the templates
the renderer writes after them: `insertSlide` and `insertTextBox` clone a
template, give its placeholders fresh created names, and log the op that
names them; typing into an empty placeholder starts with `insertRun`.

`tests.html` holds the shapes the editor handles: two runs beside each other,
a run under a link, a run under a style-only wrapper, a paragraph with a
picture and no run, one a picture leads and one it ends, a line break inside a
paragraph, fields, and the `<wbr>` / `<br>` line box the renderer ends every
paragraph with. The checks drive `beforeinput`. The editor cancels the event and splices the
page itself, so the markup stays what the renderer wrote and every change has
an operation.

Rules the checks follow:

- `defaultPrevented` does not say whether an edit was taken, because the
  editor cancels the event on a refusal too. `input()` answers `"taken"` or
  `"refused"` from the refusal channel.
- `reset()` rebuilds the page between groups, clears the log and turns the
  mode on again, because every edit is a real edit.
- A synthetic `InputEvent` has an empty `getTargetRanges()`, so the editor
  falls back to the selection. An Android WebView gives it the same. Each
  check sets the selection first. `extendForDelete` covers a Backspace whose
  range the browser did not state: one character, or the paragraph boundary
  at the caret.
- A word or line delete without a stated range goes as far as the selection of
  the browser does, and stays in its paragraph.
- Two identical refusals within two seconds are one event (`editing.js`), and
  a refusal is keyed by its run.
- Each group asserts the operations as well as the text: which ops, in which
  order, naming which ids. `test/src/document_edit_test.cpp` replays the same
  shapes in C++.
- Scope `paragraph` runs on the same fixture. The group sets
  `data-odr-editing-scope` on `<body>`, which the editor reads per edit.
- Formatting is driven two ways: `odr.editing.format` and `toggle` for a
  host's button, and a `formatBold` input for the chord. The checks read the
  `style` attribute back. `onSelectionChange` is checked by dispatching
  `selectionchange` by hand, because the browser raises it after the script.
- A composition is driven as a browser fires one: a `beforeinput` that cannot
  be cancelled, the run written by hand, and the `input` after it.
- No check uses `execCommand`. Chrome's scripted path raises no cancelable
  `beforeinput`, so `execCommand("insertParagraph")` bypasses the editor. A
  real Enter goes through the gate.

`refusals.html` is a connected page whose edits the session refuses after
another's landed. `comes-back.html` checks that an undo, a redo and a refusal
put everything back where it was. `joined.html` checks the look of joined
paragraphs. `slide-stream.html` takes another participant's slides and
text boxes. `paginated-lists.html` counts lists whose elements a view projects.
An uncancelable `beforeinput` stands for Chrome before 76 there and in
`tests.html`: the check writes what the browser would, before the `input`.
`check-composition.cjs` composes at a caret with a mark set, and wherever a
caret can stand outside a run, plain and in `paginated-composition.html`; what
it composed is then replayed on a fresh page. It also has another participant
split the paragraph being composed in, or move its slide, which waits for the
composition.
`check-loading.cjs` uses a page before its last script is there.

`fonts.html` checks missing-font discovery for quoted family names and names
that also exist on JavaScript's object prototype.
