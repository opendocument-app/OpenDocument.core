# AGENTS.md — `internal/svg`

Read the root [`AGENTS.md`](../../../../AGENTS.md) first. This file covers what
svg does differently, and why.

## An svg is xml

`SvgFile` is an `abstract::ImageFile` over an `xml::XmlFile`. The
[xml module](../xml/AGENTS.md) parses, rejects what is not well formed and
resolves the encoding. `is_svg_file` only asks whether the root element is
`svg`, on the tree already built, so detection costs one parse. pugixml does
not process namespaces, so the prefix of `<s:svg>` comes off by hand.

`is_svg_file` is a predicate, not a throwing check, because `open_strategy`
hands a non-svg on as the `XmlFile` it already built. Every layer stays
reachable. `text()` decodes by the declared encoding, `text_file()->text()`
by the one detected over the bytes.

## It renders as an image, like every other image

The markup goes into the page as an `<img>` with a data url, the same path as
png and jpeg and as an svg inside a document. Nothing in this module renders.

Do not inline the markup, even though it would scale and make text
selectable:

- Inside an `<img>` the browser renders svg in secure static mode: no
  scripts, no external fetches, frozen animation.
- Inlined, the input file authors the output DOM: `<script>`, `onload=`,
  remote `<image href>`, `<foreignObject>` html, in a WebView with a bridge
  to native.
- A hand-written scrub also removes harmless content such as a local image,
  a webfont or an animation.

If a scalable, selectable svg is wanted later, serve the file as its own
resource in a sandboxed iframe.

## Writing svg goes through `SvgWriter`

`svg_writer.*` is the counterpart of `html/html_writer.*` for generated svg
(today `svm/svm_to_svg.cpp`). Never write markup to a stream directly:

- Escape with `xml::escape_attribute` and `xml::escape_text`. One unescaped
  `&` costs the whole image. `html::escape_text` is wrong: it emits
  `&nbsp;`, which xml does not define.
- Numbers go through `util::number::to_string_significant`, never the
  stream, which carries the host locale. A non-finite value is written as
  `0`, because `nan` in an attribute drops the element.
