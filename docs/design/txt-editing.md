# Plain-text editing design

`frontend/src/plain-text/` edits a plain-text view on the shared
[`odr.editing`](editing.md) mode. A `TextFile` is lines of text with no
element tree, so it has its own `TextFile::edit` and `TextFile::save`.

## Decisions

### 1. One `setContent` op with the whole text

The coalesced log holds at most one op, the complete text, with the text it
replaces as `from`, its inverse. Core does not check `from`: the page's
lines need not end as the file's did.

**Why not a line at a time:** a line number is a path, which an inserted line
shifts, and a plain file has no registry for ids. If a large file makes the
whole text too costly, a `replaceLines {from, to, text}` hunk stays one op
with no schema change.

### 2. A connected page streams offsets into the whole text

A connected page sends each change as `insertText`/`deleteText` at a UTF-16
offset into the whole text, a line break counting one, naming no element; two
such ops transform as two ops of one run. `TextEditSession` holds the text
joined by `\n`, so `\r\n` becomes `\n` once an edit applies, as a
`setContent` save does. See [collaborative editing](collaborative-editing.md)
decision 3.

### 3. Lines are chunked; numbers are a counter

The view writes lines in chunks of 256 that the browser lays out near the
viewport ([lazy loading](lazy-loading.md) decision 1). A line number is a CSS
counter; the first line of each chunk states where it counts from, and an edit
that adds or removes lines states it again.

### 4. Saves are UTF-8

Only a `text_file` with a decodable or unknown encoding is savable. JSON and
known undecodable encodings (Shift-JIS) are not, because the view hands their
bytes to the browser as they are. Saves write UTF-8, because transcoding
exists only towards UTF-8.

### 5. What the browser writes itself is read back

A composition, and any other input that cannot be cancelled, goes into the
page by the browser. The editor keeps the text from before and records the
difference: at `compositionend`, or earlier for a save, an undo or another
participant's edit. A composition over a selection deletes it first.

## Open work

- Encoding-preserving saves need `from_utf8` and a policy for
  unrepresentable characters.
- Typing over a selection makes two undo steps; it should be one.
