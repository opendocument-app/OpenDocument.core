# libarchive

Archives read through [libarchive](https://www.libarchive.org/), which only
`libarchive_archive.cpp` includes. Today that is RAR (versions 4 and 5).
Read-only: libarchive does not write RAR, and `save` throws.

- `LibarchiveArchive` lists the entries once. An entry's bytes are
  decompressed each time its stream is opened. A solid archive cannot be
  entered in the middle, so the entries share one reader that continues
  where the last read stopped and starts over only for an earlier entry.
- A name that is not UTF-8 and that libarchive cannot convert without iconv
  (a legacy code page in RAR 4) is kept as its raw bytes.
- An entry that climbs out of the root (`../x`) is dropped. Symlinks and
  other special entries are dropped.
- Encrypted entries are listed; reading one throws `FileEncryptedError`.
  libarchive cannot decrypt RAR, and an archive with encrypted headers does
  not open.

Another libarchive format is a `FileType`, a reader it enables in
`Reader`, and a row in `file_type_table.cpp`. Each compression filter it
needs (gzip, xz, ...) is a conan option of libarchive and a library more.
