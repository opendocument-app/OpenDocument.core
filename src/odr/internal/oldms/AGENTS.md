# Legacy MS Office (`oldms/`): shared conventions

What the three binary legacy-format modules share. Each module's design and
open work is in its own `AGENTS.md`: [`text/`](text/AGENTS.md) (`.doc`),
[`presentation/`](presentation/AGENTS.md) (`.ppt`),
[`spreadsheet/`](spreadsheet/AGENTS.md) (`.xls`, BIFF8).

## Conventions

- Each format is a `[MS-CFB]` compound file. Each module reads its streams
  sequentially.
- Fixed-layout spec structures are `#pragma pack(1)` structs in the
  `*_structs.hpp` headers, with the spec's field names, `[MS-*]` section
  citations and a `static_assert` on the size. The reader copies the file's
  bytes straight in.
- Sub-byte fields are bit-fields in the spec's order, LSB first.
- Fail early on malformed input. Skip records and structures that are not
  modelled.
- The modules are read-only: `is_editable()` is `false` and `save` throws,
  with or without a password.

## Decryption

`LegacyMicrosoftFile::decrypt` lays the module's decrypted streams over the
compound file, so the parsers read plaintext and know nothing of the
encryption. Each module also clears its encryption flag or record in the
decrypted copy, so `password_encrypted()` sees a plain document. A wrong
password returns nothing; an encryption the module cannot read throws
`MsUnsupportedCryptoAlgorithm`. `password_encrypted()` reads the format's own
flag or record, so an encrypted file surfaces as encrypted, not as a parse
error.

`oldms_crypto.*` holds what the formats share ([MS-OFFCRYPTO]): RC4 and RC4
CryptoAPI (2.3.6.1, 2.3.5.1) and XOR obfuscation method 1 (2.3.7.1 to
2.3.7.3). The RC4 keystream runs over the whole stream, plain bytes
included, because the formats change the key per block of stream offset.

A format's default password (`VelvetSweatshop` for `.xls`) is tried on open;
a file that opens with it reads as not encrypted, as in LibreOffice.

The oracles are msoffcrypto-tool and, for `.ppt` pictures, Apache POI.
LibreOffice writes only RC4 (1.1) for `.doc` and `.xls`, and no encrypted
`.ppt`.

## Open work: big-endian hosts

All three modules read multi-byte fields and UTF-16 units in host byte order,
and their bit-fields assume LSB-first allocation. GCC and Clang allocate
bit-fields MSB-first on big-endian targets, so one `std::endian::native`
guard covers both. If a big-endian target matters, each struct needs a
fixup after the byte copy. It has to be per struct: a blind byte swap cannot
fix a bit-field that straddles a byte (`Sprm.ispmd`, `FcCompressed.fc`,
`RkNumber.num`, `RecordHeader.recInstance`).

## References

The spec PDFs are under `offline/documentation/` (not in git).

- [Office file format technical documents](https://docs.microsoft.com/en-us/openspecs/office_file_formats/MS-OFFFFLP/6ae2fd93-51fc-4e75-a54a-1b175c627b51)
- [[MS-DOC]: Word (.doc) Binary File Format](https://docs.microsoft.com/en-us/openspecs/office_file_formats/ms-doc)
- [[MS-PPT]: PowerPoint (.ppt) Binary File Format](https://docs.microsoft.com/en-us/openspecs/office_file_formats/ms-ppt)
- [[MS-XLS]: Excel Binary File Format (.xls) Structure](https://docs.microsoft.com/en-us/openspecs/office_file_formats/ms-xls)
- [[MS-ODRAW]: Office Drawing Binary File Format](https://learn.microsoft.com/en-us/openspecs/office_file_formats/ms-odraw)
- [[MS-CFB]: Compound File Binary File Format](https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-cfb)
- [[MS-OFFCRYPTO]: Office Document Cryptography Structure](https://learn.microsoft.com/en-us/openspecs/office_file_formats/ms-offcrypto)
- [microsoft/compoundfilereader](https://github.com/microsoft/compoundfilereader)
