# Markdown plan

The open work, in order. The module's rules are in [`AGENTS.md`](AGENTS.md).
CommonMark plus GFM (tables, strikethrough, task lists, permissive autolinks)
is the scope. Every other dialect stays out.

## Images and frontmatter

- Images stay external: a frame plus an image with `image_is_internal()`
  false and the href passed through. No filesystem, no relative-path
  resolution, no fetching; only the viewer knows where the document came from.
- Sizing blocks it. The renderer draws an image at 100% of its frame, so a
  frame with no size renders nothing, and markdown carries no dimensions.
  Until that has an answer, the alt text flows through.
- YAML or TOML frontmatter: md4c does not know it. Strip a leading `---`
  fence and expose the flat scalars (`title`, `author`, `date`) through
  `FileMeta`. Take no YAML dependency.

## Two model gaps shared with odf

Both are api changes shared with the other engines, so they come together.

- Heading level. `ElementType` has no heading, and odf maps `text:h` to a
  paragraph too. A level on `ParagraphStyle` is the smaller option and lets
  the renderer emit `<h1>` to `<h6>` for odt and markdown at once.
- Code-block language. This is what lets a frontend syntax-highlight, and
  what makes a mermaid, graphviz or plantuml fence work: odr keeps the fence
  with its language and the frontend renders it. A graph layout engine in C++
  is out of scope.

## Deferred

- Raw html passthrough; inline SVG is blocked behind the same decision.
- Named entities (`AGENTS.md`, known gaps).
- Footnotes, definition lists.
