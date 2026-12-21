# source/view editing checks

The text editor through `document-view.js` with a projection connected, which
the text checks never do. This is a script, not a page: native typing and IME
composition need trusted input, which only a browser driver can send
(`Input.imeSetComposition` over CDP).

```bash
test/browser/document-view/serve
node test/browser/document-view/check.cjs
```

`BROWSER=firefox` runs every check but composition (see
[`../README.md`](../README.md) for the Playwright variables).

`fixture.html` splits each paragraph into fragments at a fixed UTF-16 offset,
so the checks pin the editor/adapter contract without a paginator. Each check
compares the source run's text, the projected text and the exported
operations: typing, directional selection, Unicode deletion, paragraph split
and merge, formatting, undo/redo, and composition at paragraph edges and in
empty runs and paragraphs.
