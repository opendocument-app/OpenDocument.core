# ZIP implementation

Used by [ODF](../odf/README.md) and [OOXML](../ooxml/README.md). Built on
[richgel999/miniz](https://github.com/richgel999/miniz), which only
`zip_util.cpp` includes; `zip_reader.hpp` exposes its state to white-box tests.
Bare deflate streams are in [deflate](../deflate/README.md).

- `util::Archive` reads: entries, their paths and methods, each as a stream.
- `util::Writer` writes into a seekable stream.
- `ZipArchive` is the editable archive on top of both.

## Features

- [x] from memory
- [x] from file
- [x] list entries
- [x] read as stream
- [x] write as stream
