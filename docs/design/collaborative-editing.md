# Collaborative editing design

Status: gates 1 to 3 landed for the document editor. Related: [editing](editing.md),
[document editing](document-editing.md), [structure editing](structure-editing.md),
[WASM](../../wasm/README.md).

## Scope and invariants

- Hosted or small self-hosted service; browsers and native apps share sessions.
  Start with ODT, then DOCX; sheets and presentations follow later.
- Survive brief disconnections. Taking a file offline ends collaboration;
  long-offline merging and externally replaced files are out of scope.
- Persist the original package plus accepted operations and verified
  checkpoints. Core edits that package and exports without a connected client.
- The server owns accepted revisions, conflict resolution and validation.
  The service around core owns access and persistence. Core never inspects
  the DOM.
- Client representations preserve source correspondence and emit operations.
  They never become a whole-file export path.
- Existing local editing keeps working. The envelope is not a stable format:
  page and core come from one build, so a new version replaces the old one and
  replay throws on any other version.

## Current gaps

| Today | Required |
|---|---|
| `Document::edit(json)` replays a whole log on save | A stateful edit endpoint that takes transactions as they come |
| Whole-run `setText` | Offset-relative text changes that keep concurrent intent |
| Decode-local ids; log-local negative ids | Client-scoped creation ids and a mapping back |
| Replay may partially apply before failing | Atomic transactions |
| Undo data lives only in the browser; the wire is one-way | Invertible operations on both sides |
| JS applies only the ops it chose | JS applies any accepted op, local or remote |
| Operations are parsed, not reasoned about | Transform, invert and compose, one implementation |

## Decisions

### 1. Core owns the edit endpoint, as a session the HTML service hands out

The HTML service already knows both ends of the editing protocol: the config
(`editable`, `editing_scope`), the `data-odr-id` it wrote, the editor script it
embedded and the document behind them. It hands out an edit session that takes
operations and saves the result.

```text
HtmlService::edit_session() -> HtmlEditSession
  apply(transaction) -> result      // accepted ops, inverse, id mapping, revision
  results() -> stream of results    // what other participants applied
  save(...)
```

The names are placeholders. A transaction or envelope comes in as
`std::string_view`, not a stream: it is small, removals do not carry their
subtree, and every binding already holds it as a string. The service stays a read-mostly renderer: views,
lazy pages and `warmup` keep their const, cacheable shape. The session is the
one stateful, mutable object. A service that cannot edit (pdf, archives, read-only
engines) offers no session.

`Document::edit` is deprecated, not removed at once: removing it breaks the C++
API. The wasm, jni, python and apple `edit` entry points move onto the session.
`Document` keeps its typed edit methods (`split_paragraph`, `Text::set_content`,
...). The session and [conversion](conversion.md) both write through them.

**Why:** the page and whatever interprets its operations come from one build,
so within one client the protocol cannot drift. The same session runs inside a
collaboration server to order and reconcile competing edits, and inside an app
to receive a stream of edits. The JSON wire protocol becomes the HTML layer's
concern instead of the document model's.

### 2. Operations stay the wire unit; the browser still chooses them

The browser interprets input and picks the operations, as today. Core does not
take intent ("split here") and does not send HTML or DOM patches back.
Core applies an operation to the model, and JS applies it to the view. These
are separate concerns with separate implementations, held together by
conformance tests:

```text
project(applyCore(D, T)) == applyView(project(D), T)
```

Compare supported text, formatting, structure and ids, not HTML bytes or
pixels. Test save and reopen separately.

The new requirement: JS must apply any accepted operation, including one it did
not originate. Today each op is applied as a side effect of the gesture that
chose it. A remote op needs an `applyView(op)` per op type, which then also
serves local gestures, so each op has one view implementation.

**Why:** re-rendering in core on every keystroke adds a round trip to typing
(a bridge in apps, the network for a remote client), and reconciling streamed
HTML with pending input, selection and IME composition is more error-prone than
applying a small, typed op. Intent in and patches out stays possible later.
If browser and core decisions duplicate too much logic, share them as C++
compiled to wasm (decision 5), not as a render round trip.

### 3. The page streams to a host that connects, and takes what it pushes

The page exposes the stream in JavaScript; the host decides where it goes. A
transaction is one gesture: the three ops of a mid-run Enter travel, apply and
fail together.

```js
odr.editing.connect({ submit(transaction) { /* to the host */ } });
odr.editing.receive(message);   // from the host
odr.editing.disconnect();
```

- **Out.** While connected, every local transaction goes to `submit` as soon as
  the view applied it, with its client-scoped id and base revision.
- **In.** The host pushes three kinds of message: an acknowledgement (revision
  and id mapping for a submitted transaction), a refusal (the page rolls the
  transaction back, decision 4) and a transaction from elsewhere (the page
  applies it with `applyView`, decision 2).
- **Not connected.** The page works as today and only records.

Over a WebView, `submit` is the `host_message_handler` bridge from
[editing](editing.md) decision 2 with a `transaction` message type, and the
host calls `odr.editing.receive` with a JSON string. In a browser the host
script wires it to a socket or to a wasm session.

| Host | Flow |
|---|---|
| App, local file | connected to the native session, or not connected and saving the final envelope |
| Browser, wasm | the same, with the wasm session |
| Collaboration client | connected to the server, which accepts in order and pushes everyone's transactions |

The core session takes both: transactions one by one, and a whole envelope.

What landed, `HtmlService::edit_session()` and `odr.editing`:

```text
page -> host   {type: "transaction", client, id, base, version: 3, ops}
host -> page   {type: "ack", id, revision}
               {type: "refuse", id, reason}
               {type: "transaction", revision, ops, client?}  // another client's
both ways      {type: "presence", ...}                    // presence.md
HtmlEditSession::apply(transaction) -> {revision, ops, ids, inverse}
```

- A gesture's steps are recorded in one task and go out as one transaction
  at its end. One transaction is in flight; the next waits for its answer.
- `base` is the revision the page last heard of. The session transforms a
  transaction on an earlier revision past what it applied since
  (`internal::transform`, decision 5), and answers the ops as applied, which
  is what a host broadcasts. It keeps the last 1000 transactions for that.
- A participant's transaction that arrives while the page has its own
  unanswered was ordered before them. The page rewrites its unanswered
  transactions to run after it, and it to run after them, with the
  transform of decision 5, and shows the result. A refusal after that takes
  a transaction back by its inverse, rewritten the same way.
- Where the transform finds a conflict, the session will refuse that
  transaction too. The page takes it and every one after it back at once,
  reports `EditConflict`, and takes the session's refusal quietly; an
  acknowledgement instead means the two disagree, and ends the connection.
- A page without the transform (no `HtmlConfig::collaborative_editing`, or
  a module from before it) disconnects instead, and the host renders it
  again.
- A refusal takes back the transaction and every one queued after it.
- Undo while connected sends the inverse of the gesture; redo sends the
  inverse of that inverse, which restores what the gesture created instead
  of creating it again.
- Created ids are never renamed: the session maps `<client>:<n>` for its
  whole length, so a page keeps the id it minted.
- A pushed transaction clears the page's undo history, until collaborative
  undo (gate 5) transforms a local inverse past it.
- The document, sheet and plain-text editors stream. `connect` refuses on a
  page holding edits it has not handed over: what a page made before
  connecting never reaches the session.
- A sheet applies another participant's ops through its own paths, so its
  formulas move and compute as for a local edit. A deleted row or column has
  no inverse, so undoing one while connected is refused; a sheet insert,
  removal or move it cannot show ends the connection.
- A plain file has no elements: its ops are `insertText` and `deleteText` at
  UTF-16 offsets into the whole text, the lines joined by `\n`, with no id.
- An open composition is recorded as a step of its own before the page takes
  an answer or a pushed transaction.
- The page's inverse of a merge splits after the paragraph's last addressed
  element, core's after its last child. A trailing bookmark or line break
  without an address ends up on different sides of the cut.
- `apply` and a render of the same service share one document; a host
  serialises them.

**Why:** the page owns the view and the host owns the transport. A host that
connects gets every edit as it happens and can push edits in. A host that does
not keeps the one-shot save. [Editing](editing.md) decision 3 ("record
operations, not a diff") still holds; only the moment the operations cross the
boundary changes.

### 3b. The final envelope stays, in the new format, compacted

`odr.editing.getOperations()` keeps returning one envelope of everything since
`committed()`, now in version 3. It is compacted with compose, in JavaScript
(decision 5), before it leaves the page:

- consecutive text changes to one run fold into one;
- consecutive style changes to one element fold into one, later keys winning;
- an element created and removed again drops out with every op that named it;
- old values come from the first op and new values from the last, so the
  compacted ops are still invertible.

The compacted envelope has no transaction boundaries and no revisions. It is
for replay on save, not for collaboration; a connected host needs no final
envelope.

### 4. Operations become invertible

Each op carries what it replaces. The old value is both the precondition and
the inverse:

```json
{"op": "setTextStyle", "id": 41, "from": {"bold": false}, "style": {"bold": true}}
```

A removal does not ship the removed subtree across the bridge. Core keeps a
removed element detached under its retired id until the next checkpoint. Its
inverse is `restoreElement` with that id. Ids are never reused, so the inverse
cannot name the wrong element.

Inverses are needed for:

- rolling back a pending local transaction the server refused, together with
  the pending work that depends on it;
- applying a transaction atomically in core: apply, and invert what was applied
  on failure;
- undo in a shared session, as a new transaction built from the inverse and
  transformed past what others did since;
- rebasing pending work on the client, where undo-apply-redo is simpler than
  transforming every remote op past it.

Convergence itself does not need them. A conflict is resolved by transforming
one op past another (decision 5), not by inverting it.

This supersedes [editing](editing.md) decision 6 (the payload is one-way) and
decision 7 (no rollback) once the new op version lands. The cost decision 6
avoided, shipping a removed picture or table, stays avoided through
`restoreElement`.

**Why now:** the op schema is being revised for offsets and ids anyway. Adding
inverses later would be a third schema version.

### 5. The op algebra is one shared implementation; applying is not

Transform reads only operations, and every participant must compute it
identically, or they diverge. It is one C++ implementation
(`internal::transform`): native in the session, and compiled into the
[formula evaluator](formula-without-exceptions.md)'s wasm module for the
page, which `HtmlConfig::collaborative_editing` writes into an editable
document page. The module builds without exception handling, so a conflict is
a value there (`internal::try_transform`).

**Why the module in the page, not a call over the bridge:** a browser has no
native core, so it needs the module anyway; one path serves every host. And
the page must answer a pushed transaction before the reader's next
keystroke lands; a synchronous transform keeps that ordering trivial, where
an async bridge call per remote transaction would let local edits slip in
between. The cost is about 80 KB on the module, and 730 KB on a page that
asks for it.

Applying stays two implementations, model and view (decision 2). So does
invert: core answers an op's inverse as it applies it, from the model, and
the page from the ops it made. Neither needs to match the other: each side
only applies inverses it computed, and a page's undo travels as ops the
session transforms like any other.

Compose stays in JavaScript, where `getOperations()` (decision 3b) folds the
save envelope. A C++ compose comes with checkpoints (gate 4), its first
caller.

### 6. Version 3 replaces version 2

- **Text by offset.** `insertText` / `deleteText` at an offset inside a run,
  next to whole-run `setText`. Whole-run replacement reproduces a local edit
  but overwrites a concurrent one. This revisits
  [document editing](document-editing.md) decision 2. Offsets and lengths
  count UTF-16 code units, as JS does; core converts. An offset inside a
  surrogate pair is refused.
- **Old values on every op** (decision 4).
- **Client-scoped creation ids.** A created element is `{client, n}`, not a
  log-local negative id, so concurrent creations cannot collide. The result maps
  each to its registry id, and later ops from any client may name either. A
  page that is not connected uses one fixed client.
- **Transactions.** A streamed transaction is applied atomically. A compacted
  envelope (decision 3b) is one transaction.

Version 2 is dropped, not kept beside it: `Document::edit`, `TextFile::edit`
and the session throw on it as they do on version 1. Version 3 therefore
covers every op version 2 had, cells, sheets, slides, text boxes and the
plain-text `setContent` included, each with its old value and its inverse.

## Components

| Component | Responsibility |
|---|---|
| Core edit session (native or wasm) | Validate, apply atomically, invert, map ids, stream results, save |
| Op algebra (C++, native and wasm) | Transform, invert, compose, position mapping |
| Frontend | Input to ops, `applyView` for local and remote ops, `connect` / `receive` / `getOperations`, pending queue, rebase, selection and IME |
| Host | Connects the page to a session or a server, or saves the final envelope |
| Collaboration service | Authentication, access, ordering, durable log, resume, checkpoints, export; a thin wrapper around core sessions |

Each participant speculates locally in its DOM. The server session is the
authority for a shared document; an app's native session is the authority for
local editing. Core's `HttpServer` serves HTML services and need not become the
collaboration backend. One process with a local database first; several
instances need document ownership and fencing.

## Acceptance and recovery

1. The client applies the transaction to its view and queues it. Initially one
   transaction in flight per client; later typing queues behind it.
2. The server checks access, profile, epoch, base revision and transaction id.
   A reused id with different contents is an error.
3. The server transforms the transaction past the ones accepted since its base,
   then applies it atomically. Refusal changes no revision.
4. Acceptance is recorded durably before it is acknowledged.
5. The server broadcasts the accepted ops, revision and id mapping. Clients
   apply them in order, fetch gaps, and do not apply their own twice.

On refusal the client applies the inverse of the refused transaction and of
the pending work that depends on it, and keeps that work recoverable. Retries
return the recorded outcome. Outside the retained history a client takes a
fresh snapshot and offers its pending edits for explicit recovery; it never
drops them silently.

## Conflicts and undo

The bounded set that landed. Where two ops touch one place, the one the
session ordered later wins, whichever way round the transform runs, so both
orders converge:

- Text ops of one run shift, split or merge by UTF-16 offset; an insertion
  into a deleted range lands where the range was; two insertions at one
  place keep the session's order.
- Of two marks on one run, two styles of one cell, row or column, or two
  writes to one cell, the later one's keys or value win; the earlier gives
  way, and the later takes over its `from`.
- Cell positions follow row and column inserts and deletes, and two of
  those on one axis shift past each other where their ranges do not meet.
- Sheet positions follow sheet inserts, removals and moves.

Refused as `EditConflict`, which a host can tell from a bad transaction by
its error code: an op naming what another removed or merged away, a row or
column style and a style of a cell or line it crosses that share a key,
`setText` against any other text change of its run, two structural changes
of one paragraph, row or column changes whose ranges meet, a cell a delete
took, and two ops that place slides.

Define transform, reported no-op or conflict for: disjoint edits, same-position
insertions, overlapping deletions, insertion into a deleted range, text against
split/merge/removal, formatting against text (including at boundaries), and
undo after remote edits. Ordering alone does not preserve intent. Start with a
bounded set; refuse other combinations with a structured reason and recoverable
work, never by overwriting concurrent text.

Undo is a new transaction: the inverse of the local transaction, transformed
past what was accepted since. It never reverses server history. Undo retention
is bounded; a checkpoint does not clear it the way `editing.committed()` does
today.

## Checkpoints, export and audit

A checkpoint is a source package, an accepted revision, id metadata and a
profile. At a fixed revision: save, reopen, verify supported state and
mappings, persist, then publish the reference atomically. Keep the previous
base and log until verification and retention allow cleanup. Detached elements
held for `restoreElement` are released at a checkpoint, so undo and refusal
windows cannot reach back past one.

Trigger checkpoints by log size and replay cost. On export failure keep
acknowledged work; repeated failure stops new acceptance before storage limits
are reached. Successful replay proves neither validity nor fidelity: save,
reopen and check with independent ODT/DOCX readers, including unknown content.

Audit submitted and accepted transactions, authors, base and result revisions,
profiles and refusal reasons, retained separately from replay history.

## Mixed versions

Within one client, decision 1 fixes the protocol: one build rendered the page
and interprets its ops. Across clients it does not. Ids agree only when the same
build decodes the same bytes, because id assignment follows parse order.

- A session's profile is the server core build plus the op version. A client
  edits only if its view came from a compatible build: rendered by the server,
  or by a local core of a tested-equivalent build.
- Every participant must apply every op of the session. Never drop unknown ops
  or downgrade a session for an older client. On mismatch keep pending work and
  refuse editing; offer read-only only through a compatible render.
- Semantics are fixed within an epoch. Upgrade by stopping new submissions,
  settling accepted work, verifying a checkpoint with the new core, remapping
  ids and starting a new epoch. Pending work from the old epoch needs explicit
  recovery.
- Server-supplied JS does not upgrade an app's native core or bridge. Whether
  assets are bundled or fetched is open.

## Libraries to evaluate

| Candidate | Investigate |
|---|---|
| [Yjs](https://docs.yjs.dev/api/document-updates) | Sync, deduplication and awareness transport around our own ops |
| [ShareDB](https://share.github.io/sharedb/types/) | Server-side OT framework fed with our op type and transform |
| [Automerge](https://automerge.org/docs/reference/concepts/) | Persistence and sync primitives |

The op algebra is core-owned (decision 5). A library could serve transport,
sync or presence, never the document model or the exporter, and only with a
concrete reason over our own code; none has one yet.

## Implementation gates

1. **Version 3 ops and conformance.** Old values, offsets, client-scoped ids,
   transactions, `restoreElement`, atomic apply, compacted `getOperations`,
   for every op. Version 2 is removed and refused. The page records version 3,
   and the fixtures of every binding move to it. Corpus
   (`test/browser/corpus`): real browser gestures in Chromium, the page's
   envelope and transactions applied to core, compared with what the page
   shows, also after a save and a reopen. Paragraph splits at start, middle
   and end, empty paragraphs, styled spans, links, merges, Unicode, IME,
   selections, marks, undo and redo, and content the editor does not know;
   `python/tests` replays the recording in CI.
2. **Edit session and streaming.** `HtmlService` hands out a session that
   takes version 3 transactions one by one or as an envelope;
   `Document::edit` is deprecated; the bindings move onto it. `applyView` per
   op type in JS. The page gets `connect`, `receive` and `disconnect`; undo
   while connected sends the inverse as a new transaction. Done when edit
   tests and app flows pass both connected and through the final envelope.
3. **Op algebra.** Landed: `transform` in C++ for the bounded set below, used
   by the session and, through the wasm module, by the page, with a
   randomized convergence check of concurrent text edits in C++ and one of
   two pages in a browser (`test/browser/text/concurrent.html`). Invert and
   compose stay where they are computed (decision 5).
4. **Minimal service.** Access, profile negotiation, ordered durable
   acceptance, deduplication, resume, checkpoints and export. Inject crashes
   around acceptance and checkpoint replacement. Done when every acknowledged
   edit survives a restart and exports without clients.
5. **Two clients.** Remote ops, pending work, refusal rollback, selection and
   IME, collaborative undo, presence. Test disconnects, lost acknowledgements,
   conflicts and incompatible clients.
6. **Apps and deployment.** Native WebView and browser together, deliberate
   mismatches, self-hosting, documented upgrade, recovery and retention limits
   measured on realistic documents.

## Settle before gate 1

- **Restoring a removed element.** Today `Document::remove` frees the XML
  nodes and invalidates the ids. Instead, the engine unlinks the element from
  the registry tree but keeps its id, and moves its nodes into a parking
  element of the same XML document (pugixml moves nodes only within one
  document), which is never saved. `restoreElement` moves them back and
  relinks. Masking the nodes in place was considered: every positional read
  (repeated rows and cells, sheet and slide order, siblings) and the save
  would have to skip them, and a missed one leaks removed content.
- **Ops have no side effects beyond what they carry.** Removing a sheet
  leaves formulas that reference it as written; they evaluate to `#REF!`
  while it is gone and work again once it is restored. Implicit cleanups,
  such as `remove_run` dropping a format wrapper it left empty, are recorded
  in the op's old value or dropped.
- **Atomic apply in core.** Invert-on-failure only works if every op that
  applied can be inverted, so restore comes first.
- **Sheet editor log.** `sheet-editing.js` keeps its own log and undo beside
  the document editor; both record version 3 and compose.

## Open choices

Whether a connected page still offers undo before an acknowledgement;
retention of detached elements; conflict and retention policies; IME and
recovery UX; transport.

Decided: `Document::edit` is deprecated as soon as everything that calls it
has the session to move to. The CLI's back-translation and Python's
`Document.edit` have no `HtmlService`, so that waits for a session a document
hands out without one. A library is used only where it gives a concrete
reason over our own code.
