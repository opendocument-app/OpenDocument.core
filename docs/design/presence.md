# Presence design

Status: landed for document, plain-text, sheet and presentation pages,
with markers for what is out of view (steps 1 to 4 below).
Part of gate 5 of
[collaborative editing](collaborative-editing.md). Related:
[document editing](document-editing.md), [spreadsheet editing](spreadsheet-editing.md),
[read-aloud](read-aloud.md) (paints with the same API, on a layer of its own).

## Goal

Every participant of a session sees where the others are: a caret or a
selection in their color, with a name label, in the document view; a
highlighted cell or range in a sheet; a marked slide in a presentation.

## Decisions

### 1. Presence is not an edit

- A presence update is never a transaction: no revision, no history, no
  undo, nothing persisted. A lost one is replaced by the next.
- It travels next to transactions on the same `connect` / `receive` stream:

```text
page -> host  {type: "presence", client, seq, base, selection}
host -> page  {type: "presence", client, name, color, seq, base, selection}
              {type: "presence", client, selection: null}   // left or hid
```

- `name` and `color` come from the service, not the page: the page does not
  know who is logged in, and colors must not collide within a session.
- The page sends at most one update per animation frame, only when the
  selection changed, and only while the session has answered all its
  transactions: then its selection is taken at exactly `base`. While it
  types, its transactions move its caret instead (decision 5), and the
  acknowledgement of the last lets the update out. A host may throttle
  further.
- Without a `submit`, an update goes to `odr.onPresence`, which the host
  bridge carries as a `presence` message.
- Core's `HtmlEditSession` does not take presence. It is the host's (the
  server's) to relay. Core only provides the transform of decision 4.

**Why:** a selection changes far more often than the document. Revisions,
acceptance and persistence would cost the service and buy nothing.

### 2. A selection is addressed like an op

The same addresses transactions use, so that the same transform moves them:

```text
document  {ranges: [{anchor: {element, offset}, focus: {element, offset}}]}   // UTF-16, as insertText
          {frame: element}                                                    // a picture or text box
plain     {ranges: [{anchor: {offset}, focus: {offset}}]}                     // into the whole text, as its ops
sheet     {sheet, ranges: [{anchor: {column, row}, focus: {column, row}}], editing}
slides    {slide, ranges?, frame?}                                     // a document's, on that slide
```

- `element` is a `data-odr-id` or a created `"<client>:<n>"` id. A caret is
  a range whose anchor and focus are equal.
- A selection the page cannot address (outside runs) is sent as the nearest
  addressable caret, or as `null`.

### 3. Selections, not only carets

- A range is painted as a tint in its owner's color; the caret sits at its
  focus, so the direction shows. It spans runs, paragraphs and table cells
  as the local selection does.
- Several ranges are allowed: table cells selected together, a sheet
  selection with Ctrl. A whole row or column is a range up to the format's
  last row or column, drawn on the header too.
- A picture or text box selected as a whole is a `frame`: an outline in the
  owner's color, not a tint of its text, with the label on its top edge. A
  document page sends one where its selection covers an addressed element
  that holds no run and no text beside it, which is what a range removes
  whole. Escape selects a slide's text box whole; a caret inside it is a text selection.
- In a sheet, the focus cell is outlined, dashed, and a range wider than it
  tinted. A whole row or column, pinned by its header, spans what the page
  renders. `editing` says the peer has the cell editor open: the border
  turns solid. A caret inside the cell text is not drawn.
- On a presentation or drawing page, a selection carries the `slide` it is
  on. In none of its text, it outlines that slide; a host can mark its
  thumbnail from `peers()`.
- Edges do not grow: text typed at either edge of a remote range lands
  outside it. A range whose text is all deleted collapses to a caret at the
  cut.
- The tint is translucent and drawn under the local selection, so
  overlapping selections stay readable. Where several peers overlap, their
  tints mix; the labels stack.

### 4. A remote selection is moved by the edits that come after it

`base` is the revision the selection was taken at. Between it and what the
receiving page shows lie transactions, possibly its own pending ones.

- An offset moves like an insert position in `internal::transform`: past an
  insert before it, back by a delete before it, onto the cut of a split or
  merge. A cell follows row and column ops, a slide `moveSlide`.
- Each end of a range moves on its own (decision 3 says which way at an
  edge).
- A cell moves with the rows, columns and sheets inserted, deleted and
  moved before it; one in deleted rows or columns lands on what takes their
  place, one on a removed sheet is hidden. A frame or slide stays until an
  op removes it.
- An element that is gone parks the caret at the marker the removal left;
  if that cannot be found, the selection is hidden until the next update.
- The page module's `transformPosition` (`internal::transform_position`)
  moves one end past an op list. The page keeps the last 200 transactions
  the session ordered and moves an update past those after its `base`, then
  past what it has not had answered. An update with a `base` older than
  that is dropped, one with a `base` the page has not reached waits for the
  transaction that gets it there.
- Every local step and every applied transaction moves the selections the
  page shows. A refusal that takes the page's own edits back does not; the
  next update puts them right.
- An end in an element that an op removed is null and the selection hidden.
  One whose element went with a parent, as a run with its paragraph, is
  hidden when it is drawn. The marker the removal left is not used yet.

### 5. A typing peer's caret moves with the text, not with its updates

Presence updates arrive at most once a frame and may lag the transactions or
cross them. A caret that only jumps to each update stutters while its owner
types.

- A pushed transaction may name its author's `client`; the host knows it.
  Such a transaction moves its author's caret too: after `insertText` it
  sits at the end of the inserted text, after `deleteText` at the cut, after
  `splitParagraph` at the start of the new paragraph. The page places the
  caret from the transaction as it applies it, and a presence update then
  only confirms it.
- Each update carries a per-client `seq`, which goes on rising when the client
  reconnects. One older than the last seen is dropped, and one whose `base` precedes the transaction that already moved
  the caret is ignored, so a late update never pulls the caret back.
- Local typing moves every remote caret it passes, through the transform of
  decision 4, in the same frame the local text changes.
- The caret glides: a short CSS `transform` transition (around 80 ms) along
  a line. A move to another line, a far jump, or the reader's
  `prefers-reduced-motion` places it at once. The label follows the caret
  and does not fade while its owner types.
- Layout is read once per frame for all carets (`getClientRects` batched in
  one `requestAnimationFrame`), never per keystroke per peer.

### 6. Drawn on a layer that the editor never sees

- Ranges are painted with the CSS Custom Highlight API, one registered
  highlight per participant (`::highlight(odr-peer-<n>)`), the color set
  through a custom property. It does not touch the DOM, so `beforeinput`,
  the selection, search marks and op recording are undisturbed.
- The caret and the label are absolutely positioned elements in one fixed
  overlay after `<body>`, outside every editable root, placed from
  `Range.getClientRects()`. The label fades after three seconds without
  movement and shows again when the caret moves; it does not take the
  pointer, so hovering does not bring it back.
- `highlight.js` (`odr.highlight`) holds both and the outlines of frames,
  and knows nothing of peers: a mark resolves its ranges, caret and boxes
  each time it draws, so a paginated view that laid its pages out anew
  draws them where they are now. `editing.js` hands it every peer; an
  editor answers only `presence()`, its own selection, and
  `resolveSelection(selection)`, where one shows.
- A sheet's boxes are drawn on the same overlay, from where the rendered
  cells are, past them by the grid's cell size; the label sits on the focus
  cell's top edge. A box is a rectangle with an optional tint and a dashed
  or solid border.
- A selection out of view is a marker on the edge of the view it lies past:
  an arrow and the name in the owner's color. One on a page a single-page
  layout hides points up or down by page order; one in pages a paginated
  view has not laid out yet, or rows a sheet has not filled, points down,
  since both fill from the start. Clicking it turns to the page, lays the
  chunk out (`odr.chunks.show`) and scrolls the selection into view, as
  `follow` does. A sheet tab or slide thumbnail is the host's: `peers()`
  says which sheet or slide.
- Positions are recomputed after every applied transaction, on resize and
  zoom, and when a chunk loads.

### 7. Hosts

- Browser: the collaboration client wires presence to its socket.
- Apps: the native side relays it like transactions. A host that does not
  handle `presence` drops it; nothing else depends on it.
- The page exposes `odr.editing.peers()` (participants with their last
  selection) so a host can list them, and `odr.editing.follow(client)` to
  scroll with one.

## Steps

1. Done: the overlay and the highlight layer (`highlight.js`), checked in
   `test/browser/text/presence.html`.
2. Done for a document page: sending and receiving presence on the stream;
   carets moved by their author's transactions (decision 5).
3. Done: text ranges, frames and plain files (`plaintext/presence.html`),
   sheets (`sheet/presence.html`) and slides (`text/slide-presence.html`).
   Edge markers (`text/presence-edges.html`).
4. Done: `transformPosition` in the page module.

## Open choices

- Whether a peer's selection is shown while the local reader is not in
  editing mode.
- Whether the server derives `base` from the last acknowledged transaction
  instead of trusting the page.
- Showing a remote IME composition before it is committed.
