# Office Open XML (`ooxml/`)

Reader and editor for `.docx`, `.pptx` and `.xlsx`, on [zip](../zip/) and,
for an encrypted package, [cfb](../cfb/). The element-adapter pattern, the build
loop and the conventions are in the top-level [`AGENTS.md`](../../../../AGENTS.md).

The formats share packaging, encryption, type detection and the XML value
readers (`ooxml_util`). Text and presentation also share list grouping
(`link_list`). Each keeps its own parser, registry and editing adapter:

| Module | Format | Edits |
|---|---|---|
| [`text/`](text/AGENTS.md) | `.docx` | text, text and paragraph style, lists, structure, comments |
| [`presentation/`](presentation/AGENTS.md) | `.pptx` | text, text and paragraph style, lists, slides, text boxes, images, frame geometry |
| [`spreadsheet/`](spreadsheet/AGENTS.md) | `.xlsx` | cell values and styles, rows and columns, sheets |

## Element model

As in [`odf/`](../odf/), the parsed XML parts stay resident and the registry
indexes live `pugi::xml_node`s. An unknown tag is skipped with its children, so
a tag that only wraps content is a `group`; a simple field is one that is not
editable. Text runs coalesce into one `text` element over a node span.
Edits splice the live nodes. `save` re-serialises the parts that can have
changed and byte-copies the rest.

A relationship target resolves relative to the part that references it, not
the package root.

The engines match qualified names (`w:p`, `sheet`), and a file is free to
choose its prefixes. So every part is parsed with `parse_part`, which renames
the known namespaces to the prefixes we look for (`ooxml_namespace`), and a
saved part carries those. Add a namespace to its table before matching on it.

## Encryption

The encrypted container is a CFB file with `/EncryptionInfo` and
`/EncryptedPackage`; `decrypt()` reopens the plain zip in memory.

- Standard (version 2–4.2, [MS-OFFCRYPTO] 2.3.4.5) and agile (4.4, 2.3.4.10)
  are read. Agile reads only the password key encryptor. `SHA-1` (spec) and
  `SHA1` (Office) are both accepted. The `dataIntegrity` HMAC (2.3.4.14) is
  not checked on read.
- Extensible encryption (3.3, 4.3), other ciphers or chaining modes, and a
  certificate-only agile file throw `MsUnsupportedCryptoAlgorithm`.
- A big-endian host throws `UnsupportedEndian`: the crypto structs are
  `#pragma pack(1)` and read by `memcpy`.
- Agile numeric attributes and padded lengths are validated before password
  hashing, so a crafted file cannot make it expensive.
- A save with a password always writes agile AES-256/SHA-512 with a
  `dataIntegrity` HMAC, whatever the source used. A decrypted document refuses
  a save without a password until `remove_password()`. The password is not
  kept; the caller has it.

## Open work

- Big-endian hosts.
- Document statistics (page and table counts).
- `decrypt()` holds the whole package decrypted in memory and rebuilds
  `crypto::Util` per call.

## References

- http://officeopenxml.com/
- https://github.com/nolze/msoffcrypto-tool
