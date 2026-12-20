---
title: How it works
description: From the bytes of a file to a page in the browser.
---

```
bytes ─▶ detection ─▶ DecodedFile ─▶ Document ─▶ HtmlService ─▶ HtmlView ─▶ HTML
```

## Detection

`odr::open` reads the first bytes of a file to find its type, then picks the
engine for it. The file name only helps where the bytes allow several types, as
with Markdown, which looks like any other text. A caller that knows better can
name the type.

## Decoded files

The result is a `DecodedFile`. It knows its type, its metadata, whether it is
encrypted, and what can be done with it. Depending on the type it can be turned
into a more specific handle:

- A **document file** holds a `Document`: text documents, spreadsheets,
  presentations and drawings.
- A **PDF file** holds a `PdfDocument`, with pages, annotations, fonts and
  objects. PDF does not use the element model below.
- **Archives, images, fonts, text and media** have handles of their own.

## The element model

Every office format, and Markdown, is presented through one tree of
elements: paragraphs, spans, text, lists, tables, frames, sheets, slides. The
same code walks an `.odt` and a `.docx`. Handles are cheap to copy and share
the state of their document, so an edit is visible through all of them.

Each element has an identifier that edits keep. A removed element, and what it
contained, can no longer be used.

Two things are worth knowing when you walk a tree:

- Every drawing is a `Frame`. Its shape type tells a plain box from a
  rectangle, an ellipse, a line or a custom path.
- A manual page break is a paragraph style in OpenDocument and Office Open XML,
  and an element of its own in RTF and `.doc`.

## Rendering

`odr::html::translate` returns an `HtmlService`. Nothing is rendered yet. The
service lists the views of the file, such as the whole document, one sheet or
one slide, and renders a view when asked for it. There are three ways to take
the result:

- **Write it to disk** with `bring_offline`.
- **Write one view** to a stream or a string.
- **Serve it** with `HttpServer`, which renders on request.

`HtmlConfig` decides what the HTML looks like: what is embedded and what is
linked, the color scheme, the page layout, the zoom, and whether the page can be
edited.

## Editing and saving

There are two ways to change a document:

- **In code**, through the methods of `Document` and its elements.
- **In the browser**, on a page rendered as editable. The page records each edit
  as an operation, and the library replays the operations on the document.

Saving writes the document back into its own format. In the office formats, what
was not touched stays as it was in the file. The [editing design](/internals/editing/) has the details.

Not every engine can write. [Supported formats](/formats/) lists which do, and
`capabilities_by_file_type` answers the same question in code.
