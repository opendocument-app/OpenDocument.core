# Deflate implementation

Deflate streams (RFC 1951), bare or in the zlib wrapper (RFC 1950), on
[richgel999/miniz](https://github.com/richgel999/miniz). Used by
[ODF](../odf/README.md) package decryption, the PDF `FlateDecode` filter and
the PNG writer. ZIP entries go through [ZIP](../zip/README.md), which uses
miniz's own archive code.

`deflate_util.cpp` and `zip_util.cpp` are the only sources that include miniz.

- `inflate`, `deflate`: whole buffers. `inflate` reports the bytes after the
  stream end, which ODF checks to tell a right password from a wrong one.
- `Inflater`, `Deflater`: pieces as they arrive.
- `InflatingIstream`, `DeflatingOstream`: the same over `std::istream` and
  `std::ostream`.

Inflating the zlib wrapper checks the header and ignores the window size it
declares and the Adler-32 trailer: producers get both wrong, and zlib itself
decodes such streams.
