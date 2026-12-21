# Deflate implementation

Deflate streams (RFC 1951), bare or in the zlib wrapper (RFC 1950), on
[richgel999/miniz](https://github.com/richgel999/miniz), and CRC-32. Used by
[ODF](../odf/AGENTS.md) package encryption, the PDF `FlateDecode` filter and
the PNG writer. ZIP entries go through [ZIP](../zip/README.md), which uses
miniz's own archive code. Only this module and `zip/` include miniz.

- `inflate` reports the bytes after the stream end; ODF checks them to tell a
  right password from a wrong one.
- The zlib wrapper's header is checked, but the window is always 32 KiB and
  the Adler-32 trailer is ignored, tolerating producers that write either
  wrong.
- Whole-buffer reads reject truncated data. PDF alone keeps the decoded
  prefix, through `Inflater`.
