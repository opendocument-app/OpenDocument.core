# PDF page editing design

A pdf view removes, moves, turns and adds pages, as a presentation does its
slides. The page side is in `frontend/src/pdf-annotation/pages/` beside the
marks, and the save is the one `PdfFile::annotate` writes.

## Decisions

### 1. The payload states the result, not the ops

`getAnnotations()` answers version 2 with `pages` once a page op has run:
the pages to keep, in order, each a source index or blank, with a rotation
added to the page's own. Core rebuilds the page tree from that list; it
replays nothing.

**Why:** a pdf has no edit session to replay ops into, and no identity for a
page but its index in the source. Annotations keep naming source pages, so
the order of ops and marks does not matter. Version 2 makes an older build
refuse the payload rather than drop the arrangement and save the marks alone;
version 3, with pages of other files, does the same for a build of version 2.

### 2. One flat root, in the same incremental update

`arrange_pages` rewrites the root `/Pages` to hold the kept pages. A page
moved from under another node takes its inherited attributes as its own. A
blank page copies the box and rotation of the page before it. The marks go on
first, so that a copy of a page has them too.

Outlines, links, named destinations and page labels that name a removed or
moved page stay as they are, as a viewer's own page deletion leaves them.

### 3. The view shows the arrangement

Page ops share the marks' history, so undo, redo, `clear` and the change
count cover both. A blank page has no `data-odr-space`, so no tool marks it.
A point on a turned page is turned back before it is stored, so a mark made
before a turn still lands where it was made.

### 4. Pages as a new file

`PdfFile::export_pages` takes the same payload and writes a file of its own.
`FileWriter` writes each object as soon as it is copied, so a large file does
not have to fit in memory. `PageCopier` starts at a page and follows its
references; streams go over as they are stored, decrypted.

- What names another part of the document is not followed: other pages, the
  page tree, the structure tree. Page keys are a list of what is taken, so the
  outline, scripts, article threads and private data stay behind.
- A form field needs the form of its document. It becomes a locked stamp with
  the same appearance; one without an appearance showed nothing and goes.
- Links between copied pages are rewritten to a direct destination, since the
  table of names stays behind. Any other link into the document goes.
- Layers come with the part of the default configuration that names them.
- It reads what the parser reads, so an encrypted or repaired source works,
  where the incremental update of `annotate` does not.

### 5. Pages again, and pages of other files

A payload that names a page twice asks for a copy: the first slot is the page
itself, any other a new page object. The copy shares contents, resources and
appearances with its page. Its annotations are its own, as a form field or a
reply cannot be on two pages.

A slot with `source` is a page of another file, by a name the host picks in
`insertPages` and passes the file under to `annotate` or `export_pages`. A name
and not an index, so that the two calls need not agree on an order.
`PageCopier` brings it, as in a new file. Its layers are added to the catalog,
each named under `/ON` or `/OFF`, since the two files may differ in
`/BaseState`.

The view shows both before the save:

- A copy is a clone with ids of its own. It mirrors the marks of its page and
  has no `data-odr-space`, so no tool marks it: a mark names a page, and
  a copy has no index until it is saved.
- A page of another file comes from the fragment core renders of that file. It
  keeps its scoped styles, so its `name_suffix` has to differ from that of any
  other view. Links into its document go.

### 6. Two ways to name a page

The JSON is for what comes out of a browser, which cannot hold a page: it names
the page by index, and another file by the name the host picked. A host that has
the documents open names pages by their `PdfPage` handles in `write_pdf`, where
there is no index or name to get wrong. Both end in the same writer.

`write_pdf` takes no marks, as those come from the browser, and has no page of
its "own" document: the first page's document gives the document information.

## API

`odr.annotation.getPages`, `removePage`, `movePage`, `rotatePage`, `copyPage`,
`insertPage` and `insertPages`. `removePage`, `movePage`, `rotatePage` and
`copyPage` also take a list of pages, as one undo step; moved pages land
together, in their order. Each op answers whether it changed anything and throws
a `RangeError` out of range; the last page of the document's own cannot go.
`getAnnotations` takes the pages to state, for `export_pages`. The viewport
re-reads the pages on `odr-pages-change`.
