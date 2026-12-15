# Editing design

Shared editing behavior for the [document](document-editing.md),
[spreadsheet](spreadsheet-editing.md) and [plain-text](txt-editing.md) views.

## The pieces

- `html::translate` and `HtmlConfig::editable` emit editing state, element
  addresses and the format's editor script.
- `frontend/editing.js` owns `odr.editing`: mode, operation log, undo/redo,
  refusal codes and host callbacks. Format editors attach to it.
- `Document::edit` replays version 3 envelopes. Document operations address
  runs and paragraphs; spreadsheet operations address sheets and coordinates.
  `TextFile::edit` handles plain text.
- ODF and OOXML adapters apply document edits. CSV supports cell values and
  row/column insertion and deletion.
- `back_translate` replays an envelope onto a source file and saves it.

## Decisions

### 1. Fat browser, replay on save

The browser applies edits locally and records operations. On save, C++
replays the coalesced log onto the source document. No per-keystroke round
trip is required; JavaScript and C++ must implement the same op semantics.

**Why:** a live C++ model needs incremental rendering and a round trip per
edit. Replay works offline and fits the one-shot `translate` and
`back_translate` pipeline.

### 2. JSON over the WebView message bridge

`HtmlConfig::host_message_handler` names a function from `window`, such as
`webkit.messageHandlers.odr.postMessage` or `odrHost.postMessage`.
`host-bridge.js` calls it on its parent object with a JSON string
`{type, detail}` for each `odr.on*` callback. `type` drops the `on` prefix;
`detail` carries the arguments, including both arguments of `onError` and
`onZoomChange`.

`ready` comes once the page's scripts have run, with what
`odr.getCapabilities()` answers: which parts of the script API this page has,
and which gestures and format keys its document takes. Another message, such
as `paginationChange`, can come before it.

`HtmlConfig::host_origin` is the way in, for a page that embeds the view in a
frame it cannot reach into, as a sandboxed one. It posts `{call, args, id}`,
and the frame posts `answer` with `{id, value}` or `{id, error}`, and the
callbacks above unless a handler takes them. `host-bridge.js` takes a call only
from the parent window, only where that has the stated origin, and only of the
functions it lists: those that take and answer JSON. An opaque origin cannot
be stated, as that would let any page in. An app with a WebView needs none of
this, as it evaluates scripts in the page.

Do not name an Android interface `odr`; the page uses that namespace. The
bridge script runs last, and hosts can replace its callbacks afterwards.
The CLI reads the same operation envelope from a file.

**Why:** a localhost server has a port and a lifecycle. One script in the
library replaces a script per app, which would drift. A string is the one
argument both platforms take, because an `addJavascriptInterface` method
takes no object.

### 3. Record operations, do not compute a diff

The wire payload is a coalesced operation log.

**Why:** a diff is ambiguous (edited, or deleted and reinserted?). An op
replays with no interpretation step.

### 4. Address by stable element id, not by path

`data-odr-id` carries an `ElementIdentifier`, resolved by
`Document::element_by_id`. IDs remain stable for one translate/edit/save
session. New elements append to the registry; removed IDs are never reused.

**Why:** a path is positional, so an insert or a delete shifts every later
path. An id does not move.

### 5. The schema addresses locations and ranges, not only elements

Inserts name an anchor, and text changes name an offset into a run in UTF-16
code units. The browser splits a partially selected run before formatting it.
See [document editing](document-editing.md).

### 6. Every op carries its inverse

Each op states what it replaces, so it can be taken back without other state:
by core when a later op of its envelope fails, and by a collaborating page
([collaborative editing](collaborative-editing.md) decision 4). A removal does
not carry the removed payload: core keeps the removed element, and
`restoreElement` brings it back under its ids. Persistent change tracking
still belongs to `<text:tracked-changes>`, `w:ins` and `w:del`.

### 7. C++ validates operations and rolls back reversible changes

Replay accepts version 3 only and validates every operation. A failure takes
back completed reversible operations. Operations without an inverse can leave
changes applied; [document editing](document-editing.md) lists the exceptions.
A failed rollback invalidates the HTML edit session, which must be reloaded
before more edits. Browser checks provide feedback but do not replace replay
validation.

Saving is separate. Path saves write a temporary file beside the destination
and replace it after a successful close. Before replacement, `release_source`
moves a ZIP source reading from the destination onto a private copy for lazy
resource reads and later saves. Only the saving document's source is moved;
other open documents are not protected. Hard links keep the old bytes.
Stream saves may leave partial output on failure.

### 8. The browser editor is hand-rolled and model-first

The editor intercepts `beforeinput` and applies supported changes itself.
For the document editor, addressed DOM runs and paragraphs are the model;
there is no parallel tree. IME composition is observed through `input`
because it cannot be cancelled.

**Why:** native `contenteditable` output differs per browser and does not
map onto the element model.

### 9. One mode for every format; a format brings only its editor

`odr.editing` exposes mode controls (`enable`, `disable`, `isEnabled`,
`isEditable`), operations (`getOperations`, `undo`, `redo`, `committed`), and
formatting (`format`, `toggle`). `odr.editing.supports(name)` says whether the
page takes the call of that name, so a host can hide its control.
`odr.onEditChange` reports `dirty`, `canUndo` and `canRedo`;
`odr.onSelectionChange` reports selection state.

Every page takes `insertImage`, at the caret or on a page, and a text page
`insertTable`, at the caret in the body, and `insertTableRow`,
`removeTableRow`, `insertTableColumn` and `removeTableColumn` at the caret's
cell, and `insertComment` at the caret or after what is selected; see
[object editing](object-editing.md). A presentation or drawing page also takes
`slideLayouts`, `insertSlide` and `insertTextBox`, and a presentation
`removeSlide` and `moveSlide`. A workbook's
page takes `sheetNames`, `insertSheet`, `removeSheet` and `moveSheet`. See
[structure editing](structure-editing.md).

`odr.editing.documentColors()` answers the colours the document states, for a
host's colour picker.

Editors call `odr.editing.attach({name, enable, disable, operations, undo,
redo, ...})`; only `operations` is required. One that attaches while the mode is
on is enabled at once. Operations are concatenated,
and undo tries each editor in turn. Refusals use `odr.onEditRefused` with
`odr::ErrorCode` values exposed as `odr.errorCodes`.

**Why:** a host wires the mode once for every format. A cell is edited by an
overlay and a paragraph by a caret, so the editors share the log and nothing
else.

### 10. The page states its editing frame on `<body>`

| Attribute | Meaning |
|---|---|
| `data-odr-editable="true" \| "readOnly"` | whether `enable()` can succeed |
| `data-odr-keyboard="navigation shortcuts"` | enabled key classes (decision 12) |
| `data-odr-editing-scope` | scope (decision 14) |
| `data-odr-sheet-edit-on-click="true" \| "false"` | initial `editOnClick`; absent uses the pointer type |
| `data-odr-formats="bold italic …"` | the `format` keys the file can hold; absent is all |
| `data-odr-inserts="picture comment table"` | what the file can take inserted; absent is all |
| `data-odr-automatic-color="none" \| "link"` | where the file states no colour for an automatic one, so the text shows what it is in: everywhere, or in a link; absent is nowhere |
| `data-odr-table-layout="fixed"` | a table inserted here keeps its column widths and breaks long words; absent lets its content size them |
| `data-odr-list-defaults` | JSON `numbers` and `bullets` arrays cycled by level for new lists; absent uses the ODF/docx defaults |

`data-odr-id` addresses editable elements. `odr-locked` and
`data-odr-lock="<reason>"` mark refused regions. Explicit `readOnly`
distinguishes a non-editable page from older output without these attributes.

### 11. `HtmlConfig::editable` writes the scaffolding; JavaScript turns the mode on

`editable` controls element addresses and format editor scripts. Editing
starts disabled; hosts call `odr.editing.enable()` after wiring callbacks.

`editing.js` is included on read-only document views too: `isEditable()` is
false, `enable()` refuses with `readOnly`, and `getOperations()` returns an
empty envelope. `odr.generateDiff()` remains available. Keyboard policy is
emitted on every document view, including read-only spreadsheets.

**Why:** `data-odr-id` on every run is the expensive half of the render, and
it cannot be added later. A read-only sheet still takes Escape to clear a
pinned cell.

### 12. A host keeps the keys it needs

| Class | Keys | Config |
|---|---|---|
| Active editor | Escape, Enter, Tab while editing | always handled |
| Navigation | arrows, Tab, Escape, editor activation keys | `HtmlConfig::keyboard_navigation` |
| Shortcuts | ctrl/cmd+Z, ctrl/cmd+Y, ctrl/cmd+shift+Z | `HtmlConfig::keyboard_shortcuts` |

Both options default to on. Capture-phase handlers use `preventDefault`, so
hosts with their own bindings should disable the corresponding class.

**Why:** navigation collides with a host that moves a selection, the chords
with a host that owns undo, so the two are separate. The scripts are static
files, so a config value reaches them only through the markup.

### 13. One editable view, and every edit it cannot replay is refused

The document editor enables `contenteditable` on the body and restricts
`beforeinput` to supported operations. One input event is one undo step.

| Edit | Behavior |
|---|---|
| typing or deletion across runs and paragraphs | apply |
| Enter | split paragraph |
| Backspace at paragraph start | merge with previous paragraph |
| plain-text paste | insert text and split paragraphs at newlines |
| inline formatting under `document` scope | split partial runs and restyle |
| paragraph alignment | align selected paragraphs |
| composition, autocorrect, dictation | record each `input` |
| soft line break (Shift+Enter) | insert a line break |
| selection over a picture | apply using the frame address |
| press on a picture, Escape in a slide's text box | select the object whole |
| Delete or Backspace on an object selected whole | remove it, or the frame it is all of |
| other input on an object selected whole | nothing |
| drag on a handle of a frame selected whole | resize it, or on a slide move it |
| selection over part of a text box or table, or outside runs | refuse with `range` |
| unsupported list, rule, drop or other edit | refuse with `unsupportedEdit` |

Scripted `document.execCommand` can bypass the gate. A run removed by browser
editing raises `unnameableEdit`.

**Why:** `contenteditable` per run makes every run a wall the caret cannot
cross. `beforeinput` fires before the browser changes anything and is
cancelable. The list is closed, because an edit we cannot replay costs the
reader the document.

### 14. The scope is host policy, and the page refuses past it

`Document::is_editable` reports engine support. `HtmlConfig::editing_scope`
sets host policy through `data-odr-editing-scope`; violations report
`ErrorCode::edit_out_of_scope` (1010, `outOfScope`).

| Scope | Accepted edits |
|---|---|
| `document` (default) | decision 13 |
| `paragraph` | edits and host formatting confined to one paragraph; no formatting chords; in a sheet, values only, and an edit marks its formulas stale rather than computing them |

The editor reads the attribute per edit, so a host can change scope without
rendering again.

**Why a paragraph and not a run:** Word splits runs by revision session, so a
limit at a run would stop in the middle of uniform text.

## Open work

- A shared replay conformance corpus. Browser checks currently assert emitted
  logs; `document_edit_test.cpp` tests replay separately.
- Per-element refusal reasons; `element_is_editable` currently returns a bool.
- PDF annotation uses `odr.annotation`, `PdfFile::annotate` and
  `odr.onAnnotationChange` and `odr.onAnnotationToolChange`; PDF pages do not
  include `editing.js`. A stamp the host keeps (`setStamp`, the `"stamp"`
  tool) is placed as ink, so `PdfFile::annotate` needs no stamp type.
