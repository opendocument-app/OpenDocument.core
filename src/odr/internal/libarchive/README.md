# libarchive

Archives read through [libarchive](https://www.libarchive.org/), which only
`libarchive_archive.cpp` includes: RAR (versions 4 and 5), tar, and gzip.
A gzip holds a tar, listed as its entries, or one file, listed as itself and
named after the archive less `.gz`. Read-only: `save` throws.

- `LibarchiveArchive` lists the entries once. An entry's stream
  decompresses as it is read, so a large entry is never held whole. A solid
  RAR or a gzip cannot be entered in the middle, so a stream read to its end
  hands its reader on to the next entry; an earlier one starts over.
- Listing a solid RAR 5 decompresses it, because libarchive skips an entry
  there by decompressing it.
- A name that is not UTF-8 and that libarchive cannot convert without iconv
  (a legacy code page in RAR 4) is kept as its raw bytes.
- An entry that climbs out of the root (`../x`) is dropped. Symlinks and
  other special entries are dropped. A hard link reads its target, if that
  came earlier. Of two entries with one path the later wins, as `tar -r`
  appends.
- A read or seek callback catches what the input stream throws and the
  reader rethrows it once libarchive has returned: nothing unwinds through
  its C frames.
- Encrypted entries are listed; reading one throws `FileEncryptedError`.
  libarchive cannot decrypt RAR, and an archive with encrypted headers does
  not open.

Another libarchive format is a `FileType`, a case in `support`, a row in
`file_type_table.cpp` and `LibarchiveFile::reads`. Each compression filter
(bzip2, xz, zstd) is a conan option of libarchive and a library more: without
its library libarchive runs an external program, which an app cannot.
