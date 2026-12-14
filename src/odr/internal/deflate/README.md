# Deflate implementation

Deflate streams (RFC 1951), bare or in the zlib wrapper (RFC 1950), on
[richgel999/miniz](https://github.com/richgel999/miniz). Used by
[ODF](../odf/README.md) package decryption, the PDF `FlateDecode` filter and
the PNG writer. ZIP entries go through [ZIP](../zip/README.md), which uses
miniz's own archive code.

Only this module and `zip/` include miniz; their public headers hide its types.

- `inflate`, `deflate`: whole buffers. `inflate` reports the bytes after the
  stream end, which ODF checks to tell a right password from a wrong one.
- `Inflater`, `Deflater`: pieces as they arrive.
- `InflatingIstream`, `DeflatingOstream`: the same over `std::istream` and
  `std::ostream`.

Inflating the zlib wrapper checks the header but uses a full 32 KiB window
and ignores the Adler-32 trailer, tolerating producers that write either
incorrectly. Whole-buffer and stream reads reject truncated deflate data;
PDF alone keeps the decoded prefix through `Inflater`.
