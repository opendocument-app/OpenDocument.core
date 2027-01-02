# Collaborative editing design

Status: the edit session, streaming, version 3 ops, the transform and presence
are built for document, plain-text, sheet and presentation pages. The
collaboration service, checkpoints and collaborative undo are open.
Related: [editing](editing.md), [document editing](document-editing.md),
[structure editing](structure-editing.md), [read-aloud](read-aloud.md)
(paints with the same highlight layer), [WASM](../../wasm/README.md).

## Scope and invariants

- Hosted or small self-hosted service; browsers and native apps share sessions.
- Survive brief disconnections. Taking a file offline ends collaboration;
  long-offline merging and externally replaced files are out of scope.
- Persist the original package plus accepted operations and verified
  checkpoints. Core edits that package and exports without a connected client.
- The server owns accepted revisions, conflict resolution and validation. The
  service around core owns access and persistence. Core never inspects the DOM.
- Client views preserve source correspondence and emit operations. They never
  become a whole-file export path.
- The op envelope is not a stable format: page and core come from one build, so
  a new version replaces the old one and replay throws on any other version.

## Decisions

### 1. Core owns the edit endpoint, as a session the HTML service hands out

`HtmlService::edit_session()` returns an `HtmlEditSession` that applies a
transaction or a whole envelope and answers the accepted ops, their inverse,
the id mapping and the revision. The host broadcasts accepted results and saves
through the document or file. A service that cannot edit offers no session.
The service itself stays a read-mostly, cacheable renderer.

`Document` keeps its typed edit methods; the session and
[conversion](conversion.md) both write through them. `Document::edit` stays
for one-shot replay until callers without an `HtmlService` (the CLI's
back-translation, Python's `Document.edit`) have a session to move to; then
it is deprecated.

**Why:** the page and whatever interprets its operations come from one build,
so within one client the protocol cannot drift. The same session runs inside a
collaboration server and inside an app. The JSON wire protocol is the HTML
layer's concern, not the document model's.

### 2. Operations stay the wire unit; the browser still chooses them

The browser interprets input and picks the operations. Core does not take
intent and does not send HTML or DOM patches back. Core applies an op to the
model, JS applies it to the view (`applyView`, one per op type, used for local
and remote ops alike). Conformance tests hold the two together:

```text
project(applyCore(D, T)) == applyView(project(D), T)
```

comparing text, formatting, structure and ids, not HTML bytes or pixels.

**Why:** re-rendering in core on every keystroke adds a round trip to typing,
and reconciling streamed HTML with pending input, selection and IME is more
error-prone than applying a small typed op. Shared logic goes into C++
compiled to wasm (decision 5), not a render round trip.

### 3. The page streams to a host that connects, and takes what it pushes

```text
odr.editing.connect({submit}) / receive(message) / disconnect()

page -> host   {type: "transaction", client, id, base, version: 3, ops}
host -> page   {type: "ack", id, revision}
               {type: "refuse", id, reason}
               {type: "transaction", revision, ops, client?}   // another client's
both ways      {type: "presence", ...}                         // see Presence
```

- A transaction is one gesture; its ops travel, apply and fail together. One
  transaction is in flight; the next waits for its answer.
- `base` is the revision the page last heard of. The session transforms a
  transaction on an earlier revision past what it applied since (it keeps a
  bounded history) and answers the ops as applied, which is what a host
  broadcasts.
- A pushed transaction that arrives while the page has its own unanswered
  ones is ordered before them: the page transforms both ways and shows the
  result. What a formula reads after two edits of rows or columns depends on
  which came first, as does where a `restoreElement` puts the element next to a
  split, a merge or a move, and some edits cannot run after the page's own.
  There the page takes its own back, applies the pushed transaction and then its
  own again; one that no longer applies is gone, as the session refuses it too.
- A refusal takes the page back to where it was ahead of the transaction, by
  the exact undo of each step since, another's too. The page then applies again
  what the others did since. Every edit can be taken back like this, also one
  without an inverse. The ones queued after it stay where it only changed texts,
  styles or values: its inverse goes ahead of them, and they follow it as they
  follow another's edit. Otherwise they are taken back too.
- Where the page's transform finds a conflict it takes the work back at once
  and reports `EditConflict`; an acknowledgement then means page and session
  disagree, and ends the connection.
- Created ids are `"<client>:<n>"` and never renamed: the session maps them
  for its whole length.
- Undo while connected sends the inverse as a new transaction. A pushed
  transaction clears the page's undo history until collaborative undo exists.
- `connect` refuses on a page holding edits it has not handed over.
- A page without the transform (no `HtmlConfig::collaborative_editing`)
  disconnects instead of rebasing, and the host renders it again.
- A plain-text file has no elements: its ops are `insertText` / `deleteText`
  at UTF-16 offsets into the whole text, lines joined by `\n`.
- `apply` and a render of the same service share one document; a host
  serialises them.

Over a WebView, `submit` is the host bridge of [editing](editing.md)
decision 2 with a `transaction` message; around a sandboxed frame,
`HtmlConfig::host_origin` carries both ways. A host that does not connect
keeps the one-shot save of the final envelope.

**Why:** the page owns the view and the host owns the transport.
[Editing](editing.md) decision 3 ("record operations, not a diff") still
holds; only the moment the operations cross the boundary changes.

### 3b. The final envelope stays, compacted

`odr.editing.getOperations()` returns one version 3 envelope of everything
since `committed()`, or while connected since the last edit of another
participant, compacted in JavaScript: text changes to one run fold,
style changes to one element fold with later keys winning, an element created
and removed again drops out with its ops. Old values come from the first op
and new values from the last, so the result stays invertible. It has no
transaction boundaries and no revisions; it is for replay on save.

### 4. Operations are invertible

Each op carries what it replaces; the old value is both precondition and
inverse:

```json
{"op": "setTextStyle", "id": 41, "from": {"bold": false}, "style": {"bold": true}}
```

A removal does not ship the removed subtree. Core keeps the element detached
under its retired id and its inverse is `restoreElement`. The engine moves
the nodes into a parking element of the same XML document, which is never
saved. **Why not mask nodes in place:** every positional read and the save
would have to skip them, and a missed one leaks removed content.

Ops have no side effects beyond what they carry: removing a sheet leaves
formulas naming it as written (`#REF!` until it is restored); an implicit
cleanup is recorded in the op's old value or dropped.

Inverses serve atomic apply in core (invert on failure), undo in a shared
session and rebasing pending work. Convergence itself uses
transform, not inversion. `deleteRows` and `deleteColumns` have no inverse
yet, nor does a `setListStart` that joins a first item to another list: an
envelope that fails after one leaves the document changed, and undoing one
while connected is refused.

### 5. The op algebra is one shared implementation; applying is not

Transform reads only operations, and every participant must compute it
identically. It is one C++ implementation (`internal::transform`): native in
the session, and compiled into the page module (`odr-page.js`), which
`HtmlConfig::collaborative_editing` embeds in an editable page. The module
builds without exceptions, so a conflict is a value there
(`internal::try_transform`).

**Why the module in the page, not a bridge call:** a browser has no native
core anyway, and the page must answer a pushed transaction before the next
keystroke lands; a synchronous transform keeps that ordering trivial.

Applying and inverting stay two implementations, model and view. Each side
only applies inverses it computed. Compose stays in JavaScript
(decision 3b); a C++ compose comes with checkpoints, its first caller.

### 6. Version 3

- Text by UTF-16 offset (`insertText`, `deleteText`) beside whole-run
  `setText`, which overwrites a concurrent edit. Core converts; an offset
  inside a surrogate pair is refused. Revisits
  [editing](editing.md) decision 15.
- Old values on every op (decision 4).
- Client-scoped creation ids; a page that is not connected draws a random
  client.
- A compacted envelope is one transaction; replay rolls back reversible ops
  on failure.

Version 2 is refused like version 1; version 3 covers every op it had.

## Conflicts

Where two ops touch one place, the one the session ordered later wins,
whichever way round the transform runs:

- text ops of one run shift, split or merge by UTF-16 offset; an insertion into
  a deleted range lands where the range was;
- of two styles or two writes to one run, cell, row or column, the later
  one's keys or value win;
- cell positions follow row and column inserts and deletes, sheet positions
  follow sheet inserts, removals and moves.

Everything else that meets is refused as `EditConflict` (its own error code,
so a host can tell it from a bad transaction): an op naming what another
removed or merged away, overlapping row or column changes, two structural
changes of one paragraph, two insertions at one place of the tree, a formula
against a row or column change, and the like. Refusal never overwrites
concurrent text and keeps the refused work recoverable.

## Presence

Every participant sees where the others are: a caret or selection with a name
label in a document, an outlined cell or range in a sheet, a marked slide in a
presentation.

1. **Presence is not an edit.** No revision, history, undo or persistence; a
   lost update is replaced by the next. It travels on the same stream:

   ```text
   page -> host  {type: "presence", client, seq, base, selection}
   host -> page  {type: "presence", client, name, color, seq, base, selection}
                 {type: "presence", client, selection: null}   // left or hid
   ```

   `name` and `color` come from the service: the page does not know who is
   logged in, and colors must not collide. The page sends at most one update a
   frame, only when the selection changed and no transaction is unanswered.
   Without a `submit` it goes to `odr.onPresence`. `HtmlEditSession` does
   not take presence; the host relays it. **Why:** a selection changes far
   more often than the document; acceptance and persistence buy nothing.
2. **A selection is addressed like an op**, so the same transform moves it:

   ```text
   document  {ranges: [{anchor: {element, offset}, focus: {element, offset}}]}  // UTF-16
             {frame: element}                                                   // picture, text box
   plain     {ranges: [{anchor: {offset}, focus: {offset}}]}
   sheet     {sheet, ranges: [{anchor: {column, row}, focus: {column, row}}], editing}
   slides    {slide, ranges?, frame?}
   ```

   A caret is a range whose ends are equal. A selection the page cannot
   address is sent as the nearest addressable caret, or `null`.
3. **Moved by the edits after `base`.** Each end moves like an insert
   position in `internal::transform_position` (`transformPosition` in the
   page module), past the transactions the page has seen since `base` and
   its own unanswered ones. Edges do not grow. An end whose element was
   removed is hidden until the next update. An update with a `base` older
   than the page's bounded history is dropped.
4. **A typing peer's caret follows its transactions.** A pushed transaction
   names its author's `client` and moves that caret as it applies; a per-client
   `seq` drops a late update so the caret never jumps back.
5. **Drawn on a layer the editor never sees.** Ranges use the CSS Custom
   Highlight API; carets, labels, frame outlines and sheet boxes sit in one
   overlay outside every editable root (`editing/session/remote-marks.ts`). **Why:** nothing
   touches the DOM, so input, selection, search marks and recording are
   undisturbed. A selection out of view is a marker on the edge of the view;
   clicking it scrolls there. Layout is read once per frame for all peers.
6. **Hosts** list participants with `odr.editing.peers()` and scroll with one
   by `odr.editing.follow(client)`. A sheet tab or slide thumbnail is the
   host's to mark. A host that does not handle `presence` drops it.

## The collaboration service (open)

| Component | Responsibility |
|---|---|
| Core edit session (native or wasm) | Validate, apply, roll back, map ids, count revisions |
| Op algebra (C++, native and wasm) | Transform, position mapping |
| Frontend | Input to ops, `applyView`, pending queue, rebase, selection and IME |
| Host | Connects the page to a session or a server, or saves the final envelope |
| Collaboration service | Access, ordering, durable log, resume, checkpoints, export; a thin wrapper around core sessions |

Each participant speculates locally; the server session is the authority for a
shared document, an app's native session for local editing. Core's
`HttpServer` need not become the backend. One process with a local database
first; several instances need document ownership and fencing.

**Acceptance.** The server checks access, profile, epoch, base revision and
transaction id (a reused id with other contents is an error), transforms,
applies, records the acceptance durably, then acknowledges and broadcasts.
Refusal changes no revision. A failed rollback invalidates the session:
restore a checkpoint and reconnect everyone. Retries return the recorded
outcome. A client outside the retained history takes a fresh snapshot and
offers its pending edits for explicit recovery; it never drops them silently.

**Checkpoints.** A source package, an accepted revision, id metadata and a
profile. Save, reopen, verify, persist, then publish the reference atomically;
keep the previous base and log until verification and retention allow cleanup.
Detached elements are released at a checkpoint, so undo and refusal cannot
reach back past one. Trigger by log size and replay cost. Successful replay
proves neither validity nor fidelity: check with independent ODT/DOCX readers.
Audit submitted and accepted transactions separately from replay history.

**Mixed versions.** Ids agree only when the same build decodes the same bytes.
A session's profile is the server core build plus the op version; a client
edits only with a view from a compatible build. Every participant applies
every op; never drop unknown ops or downgrade a session. Upgrade by settling
accepted work, verifying a checkpoint with the new core and starting a new
epoch.

**Libraries.** Yjs, ShareDB or Automerge could serve transport, sync or
presence, never the document model or the op algebra, and only with a concrete
reason over our own code; none has one yet.

## Open work

- The minimal service: access, profile negotiation, ordered durable
  acceptance, deduplication, resume, checkpoints and export, with crashes
  injected around acceptance and checkpoint replacement. Done when every
  acknowledged edit survives a restart and exports without clients.
- Collaborative undo: a local inverse transformed past what others did since,
  instead of clearing history on a pushed transaction.
- A split that undoes a merge fails on a page where what followed the paragraph
  is gone. Core then puts it in as a new split would.
- Undo of a list change does not say what an item counted on from, so one that
  continued the list before it starts at 1 on the other pages.
- Inverses for `deleteRows` and `deleteColumns`, for their undo in a session.
- Tests of disconnects, lost acknowledgements and incompatible clients;
  native WebView and browser in one session; self-hosting, upgrade and
  retention limits measured on realistic documents.
- Choices: retention of detached elements, conflict policy, IME and recovery
  UX, transport; whether presence is shown outside editing mode; whether the
  server derives `base` instead of trusting the page; showing a remote IME
  composition before it is committed.
