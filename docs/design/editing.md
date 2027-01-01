# Editing design

The editing mode every view shares, the op envelope it records, and how core
replays it. The editors are in [document editing](document-editing.md),
[spreadsheet editing](spreadsheet-editing.md) and
[plain-text editing](txt-editing.md); what they create is in
[object editing](object-editing.md) and [structure editing](structure-editing.md).

## Decisions

### 1. Fat browser, replay on save

The browser applies edits itself and records operations. On save, core
replays the coalesced log onto the source document. JavaScript and C++ must
implement the same op semantics.

**Why:** a live C++ model needs incremental rendering and a round trip per
edit. Replay works offline and fits the one-shot `translate` and
`back_translate` pipeline.

### 2. JSON over the WebView message bridge

`HtmlConfig::host_message_handler` names a function on `window`, such as
`webkit.messageHandlers.odr.postMessage` or `odrHost.postMessage`.
`host-bridge.js` calls it with a JSON string `{type, detail}` for each
`odr.on*` callback; `type` drops the `on` prefix. `ready` comes once the
page's scripts have run, with what `odr.getCapabilities()` answers.

`HtmlConfig::host_origin` is the way in for a page that embeds the view in a
frame it cannot reach into. It posts `{call, args, id}` and the frame answers
`{type: "answer", detail}` with `{id, value}` or `{id, error}`. The bridge
takes calls only from the parent window, only from the stated origin, and only
of the JSON-in, JSON-out functions it lists. An opaque origin cannot be stated,
as that would let any page in.

Do not name an Android interface `odr`; the page uses that namespace. The
bridge script runs last, so hosts can replace its callbacks afterwards. The
CLI reads the same envelope from a file.

**Why:** a localhost server has a port and a lifecycle. One script in the
library replaces a script per app, which would drift. A string is the one
argument both platforms take, because an `addJavascriptInterface` method
takes no object.

### 3. Record operations, do not compute a diff

**Why:** a diff is ambiguous (edited, or deleted and reinserted?). An op
replays with no interpretation step.

### 4. Address by stable element id, not by path

`data-odr-id` carries an `ElementIdentifier`, resolved by
`Document::element_by_id`. New elements append to the registry; removed ids
are never reused. An id holds for one `translate`, `edit`, `save` cycle;
`back_translate` replays against a fresh decode, which assigns the same ids
because parsing is deterministic.

**Why:** a path is positional, so an insert or a delete shifts every later
path. An id does not move.

### 5. Ops address locations and ranges, not only elements

Inserts name an anchor (`after`, `before` or `parent`), and text changes
name an offset into a run (decision 15). The page splits a partially
selected run before it formats it.

### 6. Every op carries its inverse

Each op states what it replaces, so it can be taken back without other state:
by core when a later op of its envelope fails, and by a collaborating page
([collaborative editing](collaborative-editing.md) decision 4). A removal does
not carry the removed payload: core keeps the removed element, and
`restoreElement` brings it back under its ids. Core checks the old value
where the model states it exactly, the text of a run, and refuses a
mismatch. Ops are taken back last first, but neighbouring `setParagraphList`
in document order: an item goes in below the one before it.
Persistent change tracking still belongs to
`<text:tracked-changes>`, `w:ins` and `w:del`.

### 7. Core validates and rolls back

Replay validates every op and, on a failure, takes back the completed ones.
An op without an inverse is a rollback boundary: a failure after it can leave
earlier edits applied, and an envelope holding one answers no inverse. A
failed rollback invalidates the HTML edit session, which must be reloaded
before more edits. Browser checks give feedback but do not replace replay
validation.

Path saves write a temporary file beside the destination and replace it after
a successful close. Before that, `release_source` moves a ZIP source that
reads from the destination onto a private copy. Only the saving document's
source is moved. Stream saves may leave partial output on failure.

### 8. The browser editor is hand-rolled and model-first

The editor intercepts `beforeinput` and applies supported changes itself.
IME composition is observed through `input` because it cannot be cancelled.

**Why:** native `contenteditable` output differs per browser and does not
map onto the element model.

### 9. One mode for every format; a format brings only its editor

`odr.editing` owns the mode, the operation log, undo/redo, refusals and the
host callbacks (`onEditChange`, `onSelectionChange`, `onEditRefused` with
`odr::ErrorCode` names). The format's editor calls `attach({...})` of
`parts.editing`; a document has one, and a second throws. A gesture is a call
of `odr.editing` that the editor carries out: `editing.ts` lists them, hands each
on under its name and refuses what the editor does not have.
`odr.editing.supports(name)` says whether the page takes a gesture, so a
host can hide its control.

**Why:** a host wires the mode once for every format. A cell is edited by an
overlay and a paragraph by a caret, so the editors share the log and nothing
else.

### 10. The page states its editing frame on `<body>`

The `data-odr-*` attributes on `<body>` are the contract between the
renderer and the scripts: whether `enable()` can succeed (`editable`, with
an explicit `readOnly`), the key classes (`keyboard`), the scope
(`editing-scope`), the `format` keys and inserts the file can hold
(`formats`, `inserts`), how automatic colour and new tables and lists
behave (`automatic-color`, `table-layout`, `list-defaults`) and the empty
frame prompt (`frame-prompt`). An absent attribute means the default.
`odr-locked` and `data-odr-lock` mark refused regions.

**Why:** the scripts are static files, so a config value reaches them only
through the markup.

### 11. `HtmlConfig::editable` writes the scaffolding; JavaScript turns the mode on

`editable` controls element addresses and the editor scripts. Editing starts
disabled; hosts call `odr.editing.enable()` after wiring callbacks. A
read-only document view still includes `editing.js`: `enable()` refuses with
`readOnly` and `getOperations()` answers an empty envelope.

**Why:** `data-odr-id` on every run is the expensive half of the render, and
it cannot be added later.

### 12. A host keeps the keys it needs

The active editor always handles Escape, Enter and Tab while editing.
Navigation keys (`HtmlConfig::keyboard_navigation`) and undo/redo chords
(`HtmlConfig::keyboard_shortcuts`) are separate classes, both on by default.

**Why:** navigation collides with a host that moves a selection, the chords
with a host that owns undo.

### 13. Every edit the page cannot replay is refused

The document editor makes the body `contenteditable` and admits only the
`beforeinput` types it can record; one input event is one undo step. A
selection over part of a text box or table refuses with `range`, any other
unsupported edit with `unsupportedEdit`. A change that slips past the gate
(scripted `execCommand`) raises `unnameableEdit`.

**Why:** `contenteditable` per run makes every run a wall the caret cannot
cross. The list is closed, because an edit we cannot replay costs the reader
the document.

### 14. The scope is host policy, and the page refuses past it

`Document::is_editable` reports engine support. `HtmlConfig::editing_scope`
is host policy: `document` (default) or `paragraph`, where edits and host
formatting stay within one paragraph, formatting chords refuse, and a sheet
takes values only. Violations refuse with `ErrorCode::edit_out_of_scope`
(`outOfScope`). The editor reads the scope per edit, so a host can change it
without rendering again.

**Why a paragraph and not a run:** Word splits runs by revision session, so a
limit at a run would stop in the middle of uniform text.

### 15. Text changes travel as UTF-16 offsets

`insertText` and `deleteText` name a run and an offset into it, so two
participants typing into one run both keep their text. Offsets count UTF-16
code units, as JavaScript does; core converts to UTF-8 and refuses an offset
inside a surrogate pair. Whole-run `setText` stays for a composition read
back as a whole.

### 16. A created element is named by the page

An op that creates an element names it `"<client>:<n>"`, where a page's own
elements are numbers, and later ops use that name. Replay keeps the map to the
minted id: `Document::edit` for the document's life, so a page kept after a
save can name what it created before, and an edit session for its length.
Clients cannot collide; a page that is not connected draws a random client.

**Why not the registry id:** core assigns it at replay, after the page needed
a name for its next op, and `Document::edit` answers nothing.

### 17. Read-only engines say nothing

The adapter's edit hooks default to throwing `UnsupportedOperation`.

**Why:** most engines read only, so a pure virtual would cost a throwing body
in each.

## The op envelope

```json
{"version": 3, "ops": [{"op": "insertText", "id": 41, "offset": 3, "text": "x"}]}
```

Replay refuses every other version: the envelope is not a stable format, page
and core come from one build. The ops, by area:

- text: `setText`, `insertText`, `deleteText`, `insertRun`,
  `insertLineBreak`, `splitParagraph`, `mergeParagraph`,
  `insertParagraph`, `removeElement`, `restoreElement`
- formatting and lists: `setTextStyle`, `setParagraphStyle`,
  `setParagraphList`, `setListStart`, `setListLabel`
  ([document editing](document-editing.md))
- cells and tables: `setCell`, `setCellStyle`, `setRowStyle`,
  `setColumnStyle`, `insertRows`, `deleteRows`, `insertColumns`,
  `deleteColumns` ([spreadsheet editing](spreadsheet-editing.md),
  [object editing](object-editing.md))
- objects: `setFrameBox`, `insertImage`, `insertStroke`, `insertAnnotation`,
  `insertTable` ([object editing](object-editing.md))
- structure: `insertSheet`, `removeSheet`, `moveSheet`, `insertSlide`,
  `removeSlide`, `moveSlide`, `insertTextBox`
  ([structure editing](structure-editing.md))
- plain text: `setContent` ([plain-text editing](txt-editing.md))

Row and column deletions and making a list continue another have no inverse.

## Open work

- A shared replay conformance corpus. Browser checks assert emitted logs;
  `document_edit_test.cpp` tests replay separately.
- Per-element refusal reasons; `element_is_editable` answers a bool.
- PDF annotation and page arrangement use `odr.annotation` and
  `PdfFile::annotate`, outside this mode
  ([PDF page editing](pdf-page-editing.md)).
