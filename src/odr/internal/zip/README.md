# ZIP implementation

Used by [ODF](../odf/AGENTS.md) and [OOXML](../ooxml/AGENTS.md). Built on
[richgel999/miniz](https://github.com/richgel999/miniz), which only
`zip_util.cpp` and `zip_reader.hpp` include; the latter exposes miniz's state
to white-box tests. Bare deflate streams are in [deflate](../deflate/README.md).

`util::Archive` reads, `util::Writer` writes into a seekable stream, and
`ZipArchive` is the editable archive on top of both.

## Features

- [x] from memory
- [x] from file
- [x] list entries
- [x] read as stream
- [x] write as stream
