# JSON plan

Today `JsonFile` is detection only (`is_decodable() == false`,
`FileCategory::text`) and a json renders like a `.txt`. Detection decodes the
text first, so a UTF-16 json is a json and an undecodable encoding is not
(RFC 8259 §8.1). It parses the whole file, without building a tree.

## Target

A json opens on its value tree: indented, foldable, keys distinct from values,
and a collapsed subtree that says how much it hides. Read-only. The text view
stays reachable.

## Decisions

- **Render the parsed tree, not the bytes.** Folding and structure make a
  large json readable, not colour.
- **Not a document.** `ElementType` has no key/value pair, and a mapping onto
  `list` drops the keys. So json stays `FileCategory::text` and gets a
  hand-written html service like `html/text_file.cpp`, deviating from
  "Adding a document format" in the root `AGENTS.md`. A json data API, if
  ever wanted, is a small value API, not an `ElementAdapter`.
- **The service parses; the file detects.** The dom stays off `JsonFile`, so
  nlohmann stays out of the headers. The service parses once and owns the dom.
- **The text view is the floor.** A bounded probe can accept a file whose
  full parse fails, so the text html path builds the json service in a `try`
  and falls back to the text service.
- **Dispatch by narrowing on file type in the text overload**, not by a new
  handle. csv needed one for `options()` and `document()`; json has neither.
- **Detection is a discriminator.** RFC 8259 allows a bare scalar, but `42`
  is also a valid txt, so detection requires `{` or `[` first. Opening by
  type accepts what RFC 8259 accepts.
- **Number spelling is not preserved** (`1.50` renders as `1.5`). The text
  view shows the file.
- **Folding is `<details>`/`<summary>`**: native, scriptless, static. The
  summary says what it hides: `"users": [ … 128 items ]`.
- **Truncation is loud.** The browser's node budget is the real limit, and a
  folded subtree is still in the DOM. Cap the emitted values and close with a
  visible `… N more values, not rendered`, like `spreadsheet_limit`.

## Stage 2: bounded detection

Detection reads the whole file today, so a 200 MB json is read in full to be
called a json. Probe a 64 KiB prefix with a SAX parse that keeps nothing:
`{` or `[` first, and no syntax error before the end of the probe. Running
out of input is not a rejection.

## Stage 3: the tree view

A json html service with one view, per the decisions above, with key, string,
number and literal classes and the node budget. Then drop json from the skip
list in `html_output_test.cpp`.

## Stage 4: only if wanted

Auto-expand depth and node budget as `HtmlConfig` fields, expand-all,
collapse-all and search (script), a json pointer per row, NDJSON as a separate
file type.
