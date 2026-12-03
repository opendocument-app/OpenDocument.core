# Crypto implementation

Thin wrappers over [Botan 3](https://botan.randombit.net/) in `crypto_util.*`:
the ciphers, hashes and key derivations of the encrypted formats. Deflate and
CRC-32 are in [deflate](../deflate/README.md).

`conanfile.py` builds Botan with only the modules these wrappers use, each with
its CPU-specific variants; Botan's configure drops the variants a target cannot
run. A new algorithm needs its module added there, or `create_or_throw` throws
at run time.

Legacy algorithms the formats still need: RC4 and MD5 (PDF standard security
handler, R 2-4; legacy Office), Blowfish (ODF before 1.2), 3DES (legacy Office).
Botan marks RC4 and MD5 deprecated, so a major release may drop them.

## Argon2id

LibreOffice's package encryption (LibreOffice 24.8+, ODF 1.5) derives its key
with Argon2id per [RFC 9106], version `0x13`, without secret or associated data:
it writes `t=3`, `m=65536` KiB and `p=4`. Botan's `Argon2id` computes it; the
wrapper checks the parameters against the RFC's bounds first, so a bad manifest
fails with `std::invalid_argument`.

`crypto_util_test.cpp` checks the output against the reference implementation's
published vectors, and vectors for more lanes generated with it.

[RFC 9106]: https://www.rfc-editor.org/rfc/rfc9106
