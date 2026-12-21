# Crypto implementation

Thin wrappers over [Botan 3](https://botan.randombit.net/) in `crypto_util.*`:
the ciphers, hashes, key derivations and randomness that the encrypted
formats need to open, and that ODF and OOXML need to save with a password.
Deflate and CRC-32 are in [deflate](../deflate/README.md).

`conanfile.py` builds Botan with only the modules these wrappers use, each
with its CPU-specific variants. A new algorithm needs its module added there,
or `create_or_throw` throws at run time.

Legacy algorithms the formats still need: RC4 and MD5 (PDF standard security
handler R 2 to 4, legacy Office), Blowfish (ODF before 1.2), 3DES (legacy
Office). Botan marks RC4 and MD5 deprecated, so a major release may drop them.

Argon2id ([RFC 9106], version `0x13`, no secret or associated data) is
LibreOffice's package key derivation (ODF 1.5). The wrapper checks the
parameters against the RFC's bounds, so a bad manifest fails with
`std::invalid_argument`.

[RFC 9106]: https://www.rfc-editor.org/rfc/rfc9106
