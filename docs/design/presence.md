# Presence design

Status: plan, not implemented. Part of gate 5 of
[collaborative editing](collaborative-editing.md). Related:
[document editing](document-editing.md), [spreadsheet editing](spreadsheet-editing.md),
[read-aloud](read-aloud.md) (shares the highlight layer).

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
page -> host  {type: "presence", seq, base, selection}
host -> page  {type: "presence", client, name, color, seq, base, selection}
              {type: "presence", client, selection: null}   // left or hid
```

- `name` and `color` come from the service, not the page: the page does not
  know who is logged in, and colors must not collide within a session.
- The page sends at most one update per animation frame, and only when the
  selection changed. A host may throttle further.
- Core's `HtmlEditSession` does not take presence. It is the host's (the
  server's) to relay. Core only provides the transform of decision 4.

**Why:** a selection changes far more often than the document. Revisions,
acceptance and persistence would cost the service and buy nothing.

### 2. A selection is addressed like an op

The same addresses transactions use, so that the same transform moves them:

```text
document  {ranges: [{anchor: {element, offset}, focus: {element, offset}}]}   // UTF-16, as insertText
          {frame: element}                                                    // a picture or text box
sheet     {sheet, ranges: [{anchor: {column, row}, focus: {column, row}}], editing}
slides    {slide, frame?: element}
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
  owner's color, not a tint of its text.
- In a sheet, `editing` says the peer has the cell editor open: the cell
  border turns solid and shows a caret inside the cell text once the
  peer's typing reaches the cell.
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
- An element that is gone parks the caret at the marker the removal left;
  if that cannot be found, the selection is hidden until the next update.
- The page needs this transform itself. It is the same open question as
  pending work (collaborative editing decision 5: wasm module or a bridge
  call); presence adds a `transformPosition` entry point to whichever wins.
  Until then the page drops a presence update whose `base` is not the
  revision it shows, and waits for the next.

### 5. A typing peer's caret moves with the text, not with its updates

Presence updates arrive at most once a frame and may lag the transactions or
cross them. A caret that only jumps to each update stutters while its owner
types.

- A remote transaction moves its author's caret too: after `insertText` it
  sits at the end of the inserted text, after `deleteText` at the cut, after
  `splitParagraph` at the start of the new paragraph. The page places the
  caret from the transaction as it applies it, and a presence update then
  only confirms it.
- Each update carries a per-client `seq`. One older than the last seen is
  dropped, and one whose `base` precedes the transaction that already moved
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
- The caret and the label are absolutely positioned elements in one
  overlay, outside every editable root, placed from
  `Range.getClientRects()`. The label fades after a few seconds without
  movement and shows again on hover.
- A sheet draws a colored cell border and a tinted range on its existing
  selection layer; the label sits on the cell's top edge.
- A selection inside a chunk that has not loaded, or on another page or
  sheet, is shown as a marker on the edge of the view, or on the sheet tab
  or slide thumbnail.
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

1. The overlay and the highlight layer, fed by a test page with fake peers
   (shared with read-aloud's highlight).
2. Sending and receiving presence on the stream, dropping stale `base`;
   carets moved by their author's transactions (decision 5).
3. Ranges and frames (decision 3), then sheets and slides.
4. `transformPosition`, with the op algebra in the page.

## Open choices

- Whether a peer's selection is shown while the local reader is not in
  editing mode.
- Whether the server derives `base` from the last acknowledged transaction
  instead of trusting the page.
- Showing a remote IME composition before it is committed.
