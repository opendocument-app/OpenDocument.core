#include <odr/internal/ooxml/ooxml_crypto.hpp>

#include <odr/exceptions.hpp>

#include <odr/internal/cfb/cfb_writer.hpp>
#include <odr/internal/crypto/crypto_util.hpp>
#include <odr/internal/util/byte_string.hpp>
#include <odr/internal/util/byte_util.hpp>
#include <odr/internal/util/number_util.hpp>
#include <odr/internal/util/string_util.hpp>
#include <odr/internal/xml/xml_util.hpp>

#include <cstdint>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

#include <pugixml.hpp>

namespace odr::internal::ooxml::crypto {

namespace {

/// [MS-OFFCRYPTO] 2.3.4.11 and 2.3.4.12: pads with 0x36 or truncates.
std::string fit(std::string bytes, const std::size_t size) {
  bytes.resize(size, '\x36');
  return bytes;
}

/// The child element whose name without its namespace prefix is `name`.
pugi::xml_node child_by_local_name(const pugi::xml_node parent,
                                   const std::string_view name) {
  for (const pugi::xml_node child : parent.children()) {
    const std::string_view child_name = child.name();
    const std::size_t colon = child_name.find(':');
    if ((colon == std::string_view::npos
             ? child_name
             : child_name.substr(colon + 1)) == name) {
      return child;
    }
  }
  return {};
}

std::uint32_t read_uint(const pugi::xml_node node, const char *name) {
  const pugi::xml_attribute attribute = node.attribute(name);
  if (attribute.empty()) {
    throw std::runtime_error("ooxml agile encryption lacks an attribute");
  }
  const std::optional<std::uint32_t> value =
      util::number::parse_integer<std::uint32_t>(
          util::string::trim_view(attribute.value()), {.allow_plus = true});
  if (!value.has_value()) {
    throw std::runtime_error("bad ooxml agile integer attribute");
  }
  return *value;
}

std::string read_base64(const pugi::xml_node node, const char *name) {
  const pugi::xml_attribute attribute = node.attribute(name);
  if (attribute.empty()) {
    throw std::runtime_error("ooxml agile encryption lacks an attribute");
  }
  return internal::crypto::util::base64_decode(attribute.value());
}

/// [MS-OFFCRYPTO] 2.3.4.10 `CT_KeyData` and `CT_PasswordKeyEncryptor`.
ECMA376Agile::CipherParameters
read_cipher_parameters(const pugi::xml_node node) {
  if (std::string_view(node.attribute("cipherAlgorithm").value()) != "AES" ||
      std::string_view(node.attribute("cipherChaining").value()) !=
          "ChainingModeCBC") {
    throw MsUnsupportedCryptoAlgorithm();
  }
  const std::string_view hash_algorithm =
      node.attribute("hashAlgorithm").value();
  ECMA376Agile::CipherParameters result;
  std::uint32_t expected_hash_size = 0;
  if (hash_algorithm == "SHA1" || hash_algorithm == "SHA-1") {
    result.hash = internal::crypto::util::sha1;
    expected_hash_size = 20;
  } else if (hash_algorithm == "SHA256") {
    result.hash = internal::crypto::util::sha256;
    expected_hash_size = 32;
  } else if (hash_algorithm == "SHA384") {
    result.hash = internal::crypto::util::sha384;
    expected_hash_size = 48;
  } else if (hash_algorithm == "SHA512") {
    result.hash = internal::crypto::util::sha512;
    expected_hash_size = 64;
  } else {
    throw MsUnsupportedCryptoAlgorithm();
  }

  result.salt = read_base64(node, "saltValue");
  result.block_size = read_uint(node, "blockSize");
  result.key_bits = read_uint(node, "keyBits");
  result.hash_size = read_uint(node, "hashSize");
  if (result.block_size != 16 ||
      (result.key_bits != 128 && result.key_bits != 192 &&
       result.key_bits != 256)) {
    throw MsUnsupportedCryptoAlgorithm();
  }
  if (result.hash_size != expected_hash_size ||
      result.salt.size() != read_uint(node, "saltSize") ||
      result.salt.empty() || result.salt.size() > 65536) {
    throw std::runtime_error("bad ooxml agile encryption parameters");
  }
  return result;
}

/// [MS-OFFCRYPTO] 2.3.4.13.
constexpr std::string_view verifier_hash_input_block_key =
    "\xfe\xa7\xd2\x76\x3b\x4b\x9e\x79";
constexpr std::string_view verifier_hash_value_block_key =
    "\xd7\xaa\x0f\x6d\x30\x61\x34\x4e";
constexpr std::string_view encrypted_key_value_block_key =
    "\x14\x6e\x0b\xe7\xab\xac\xd0\xd6";

/// [MS-OFFCRYPTO] 2.3.4.14.
constexpr std::string_view hmac_key_block_key =
    "\x5f\xb2\xad\x01\x0c\xb9\xe1\xf6";
constexpr std::string_view hmac_value_block_key =
    "\xa0\x67\x7f\x02\xb2\x2c\x84\x33";

/// [MS-OFFCRYPTO] 2.3.4.15.
constexpr std::size_t segment_size = 4096;

/// [MS-OFFCRYPTO] 2.3.4.10 `ST_SpinCount`.
constexpr std::uint32_t max_spin_count = 10000000;

constexpr std::string_view password_key_encryptor_uri =
    "http://schemas.microsoft.com/office/2006/keyEncryptor/password";

/// [MS-OFFCRYPTO] 2.1.2 `UNICODE-LP-P4`, for ASCII.
void put_unicode_lp_p4(std::string &out, const std::string_view string) {
  const std::string data = util::string::string_to_utf16le(string);
  util::byte_string::put_u32_le(out, static_cast<std::uint32_t>(data.size()));
  out += data;
  out.append((4 - data.size() % 4) % 4, '\0');
}

/// The reader, updater and writer version, each 1.0.
void put_versions(std::string &out) {
  for (int i = 0; i < 3; ++i) {
    util::byte_string::put_u16_le(out, 1);
    util::byte_string::put_u16_le(out, 0);
  }
}

/// [MS-OFFCRYPTO] 2.2: the storage that names the transform of the package.
cfb::WriteEntry data_spaces() {
  constexpr std::string_view data_space = "StrongEncryptionDataSpace";
  constexpr std::string_view transform = "StrongEncryptionTransform";
  const auto put_u32 = util::byte_string::put_u32_le;

  std::string version;
  put_unicode_lp_p4(version, "Microsoft.Container.DataSpaces");
  put_versions(version);

  std::string map_entry;
  put_u32(map_entry, 1); // reference components
  put_u32(map_entry, 0); // the first is a stream
  put_unicode_lp_p4(map_entry, "EncryptedPackage");
  put_unicode_lp_p4(map_entry, data_space);
  std::string map;
  put_u32(map, 8); // header length
  put_u32(map, 1); // entries
  put_u32(map, static_cast<std::uint32_t>(map_entry.size() + 4));
  map += map_entry;

  std::string definition;
  put_u32(definition, 8); // header length
  put_u32(definition, 1); // transforms
  put_unicode_lp_p4(definition, transform);

  std::string transform_id;
  put_unicode_lp_p4(transform_id, "{FF9A3F03-56EF-4613-BDD5-5A41C1D07246}");
  std::string primary;
  put_u32(primary, static_cast<std::uint32_t>(transform_id.size() + 8));
  put_u32(primary, 1); // transform type
  primary += transform_id;
  put_unicode_lp_p4(primary, "Microsoft.Container.EncryptionTransform");
  put_versions(primary);
  put_u32(primary, 0); // no encryption name; `EncryptionInfo` states it
  put_u32(primary, 0); // block size
  put_u32(primary, 0); // cipher mode
  put_u32(primary, 4); // reserved

  using cfb::WriteEntry;
  return WriteEntry::storage(
      "\x06"
      "DataSpaces",
      {WriteEntry::stream("Version", std::move(version)),
       WriteEntry::stream("DataSpaceMap", std::move(map)),
       WriteEntry::storage("DataSpaceInfo",
                           {WriteEntry::stream(std::string(data_space),
                                               std::move(definition))}),
       WriteEntry::storage(
           "TransformInfo",
           {WriteEntry::storage(
               std::string(transform),
               {WriteEntry::stream("\x06Primary", std::move(primary))})})});
}

} // namespace

ECMA376Standard::ECMA376Standard(const EncryptionHeader &encryption_header,
                                 const EncryptionVerifier &encryption_verifier,
                                 std::string encrypted_verifier_hash)
    : m_encryption_header{encryption_header},
      m_encryption_verifier{encryption_verifier},
      m_encrypted_verifier_hash{std::move(encrypted_verifier_hash)} {
  validate_();
}

ECMA376Standard::ECMA376Standard(const std::string_view encryption_info) {
  util::byte_string::Reader reader(encryption_info);
  reader.seek(sizeof(VersionInfo));

  StandardHeader standard_header{};
  reader.read(standard_header);

  // [MS-OFFCRYPTO] 2.3.4.5: `encryption_header_size` spans the header plus the
  // trailing CSP name, which is not needed to derive the key.
  if (standard_header.encryption_header_size < sizeof(EncryptionHeader)) {
    throw std::runtime_error("bad ooxml crypto header size");
  }
  reader.read(m_encryption_header);
  reader.skip(standard_header.encryption_header_size -
              sizeof(EncryptionHeader));

  reader.read(m_encryption_verifier);

  // [MS-OFFCRYPTO] 2.3.3: an AES verifier hash is 32 bytes; bytes after it
  // carry nothing, so they do not refuse the file.
  m_encrypted_verifier_hash = reader.rest().substr(0, 32);
  validate_();
}

void ECMA376Standard::validate_() const {
  // [MS-OFFCRYPTO] 2.3.4.5 and 2.3.4.9.
  const auto &header = m_encryption_header;
  if ((header.flags & 0x3cU) != 0x24U || header.alg_id < 0x660eU ||
      header.alg_id > 0x6610U || header.alg_id_hash != 0x8004U ||
      header.key_size != 128U + (header.alg_id - 0x660eU) * 64U) {
    throw MsUnsupportedCryptoAlgorithm();
  }
  if (header.size_extra != 0 || m_encryption_verifier.salt_size != 16 ||
      m_encryption_verifier.verifier_hash_size != 20 ||
      m_encrypted_verifier_hash.size() != 32) {
    throw std::runtime_error("bad ooxml crypto verifier");
  }
}

std::string ECMA376Standard::derive_key(const std::string_view password) const {
  // [MS-OFFCRYPTO] 2.3.4.7.
  std::string hash;
  {
    hash = internal::crypto::util::sha1(
        std::string(m_encryption_verifier.salt.data(),
                    m_encryption_verifier.salt_size) +
        util::string::string_to_utf16le(password));
    std::string ibytes(4, ' ');
    for (std::uint32_t i = 0; i < iteration_count; ++i) {
      util::byte::to_little_endian(i, ibytes);
      std::string ih = ibytes;
      ih += hash;
      hash = internal::crypto::util::sha1(ih);
    }
    util::byte::to_little_endian(static_cast<std::uint32_t>(0), ibytes);
    hash = internal::crypto::util::sha1(hash + ibytes);
  }

  std::string result;
  {
    const std::uint32_t cb_required_key_length =
        m_encryption_header.key_size / 8;
    constexpr std::uint32_t cb_hash = 20;

    std::string buf1(64, '\x36');
    buf1 = util::byte::xor_bytes(hash, buf1.substr(0, cb_hash)) +
           buf1.substr(cb_hash);
    const auto x1 = internal::crypto::util::sha1(buf1);
    std::string buf2(64, '\x5c');
    buf2 = util::byte::xor_bytes(hash, buf2.substr(0, cb_hash)) +
           buf2.substr(cb_hash);
    const auto x2 = internal::crypto::util::sha1(buf2);
    const auto x3 = x1 + x2;
    result = x3.substr(0, cb_required_key_length);
  }

  return result;
}

bool ECMA376Standard::verify(const std::string_view key) const {
  // [MS-OFFCRYPTO] 2.3.4.9.

  const std::string verifier = internal::crypto::util::decrypt_aes_ecb(
      key, std::string_view(m_encryption_verifier.encrypted_verifier.data(),
                            sizeof(m_encryption_verifier.encrypted_verifier)));
  const std::string hash = internal::crypto::util::sha1(verifier);
  const std::string verifier_hash =
      internal::crypto::util::decrypt_aes_ecb(key, m_encrypted_verifier_hash)
          .substr(0, hash.size());

  return hash == verifier_hash;
}

std::string ECMA376Standard::decrypt(const std::string_view encrypted_package,
                                     const std::string_view key) const {
  util::byte_string::Reader reader(encrypted_package);
  // [MS-OFFCRYPTO] 2.3.4.4: the stream opens with the plaintext size.
  const auto total_size = reader.read<std::uint64_t>();

  if (total_size > reader.remaining()) {
    throw std::runtime_error("truncated ooxml encrypted package");
  }
  std::string result =
      internal::crypto::util::decrypt_aes_ecb(key, reader.rest());
  result.resize(static_cast<std::size_t>(total_size));
  return result;
}

ECMA376Agile::ECMA376Agile(const std::string_view encryption_info) {
  util::byte_string::Reader reader(encryption_info);
  reader.seek(sizeof(VersionInfo));
  if (reader.read<std::uint32_t>() != 0x40) {
    throw std::runtime_error("bad ooxml agile encryption header");
  }

  const pugi::xml_document document = xml::parse(std::string(reader.rest()));
  const pugi::xml_node encryption = child_by_local_name(document, "encryption");
  if (encryption.empty()) {
    throw std::runtime_error("bad ooxml agile encryption descriptor");
  }
  const pugi::xml_node key_data = child_by_local_name(encryption, "keyData");
  const pugi::xml_node key_encryptors =
      child_by_local_name(encryption, "keyEncryptors");
  if (key_data.empty() || key_encryptors.empty()) {
    throw std::runtime_error("bad ooxml agile encryption descriptor");
  }
  m_key_data = read_cipher_parameters(key_data);

  pugi::xml_node encrypted_key;
  for (const pugi::xml_node key_encryptor : key_encryptors.children()) {
    if (key_encryptor.attribute("uri").value() == password_key_encryptor_uri) {
      encrypted_key = child_by_local_name(key_encryptor, "encryptedKey");
      break;
    }
  }
  if (encrypted_key.empty()) {
    // a certificate key encryptor alone needs a private key, not a password
    throw MsUnsupportedCryptoAlgorithm();
  }

  m_password = read_cipher_parameters(encrypted_key);
  m_spin_count = read_uint(encrypted_key, "spinCount");
  if (m_spin_count > max_spin_count) {
    throw std::runtime_error("bad ooxml agile encryption spin count");
  }
  m_encrypted_verifier_hash_input =
      read_base64(encrypted_key, "encryptedVerifierHashInput");
  m_encrypted_verifier_hash_value =
      read_base64(encrypted_key, "encryptedVerifierHashValue");
  m_encrypted_key_value = read_base64(encrypted_key, "encryptedKeyValue");
  // [MS-OFFCRYPTO] 2.3.4.13: each value is padded to a whole cipher block.
  const auto padded = [this](const std::size_t size) {
    return (size + m_password.block_size - 1) / m_password.block_size *
           m_password.block_size;
  };
  if (m_encrypted_verifier_hash_input.size() !=
          padded(m_password.salt.size()) ||
      m_encrypted_verifier_hash_value.size() != padded(m_password.hash_size) ||
      m_encrypted_key_value.size() != padded(m_key_data.key_bits / 8)) {
    throw std::runtime_error("bad ooxml agile encrypted value size");
  }
}

std::string ECMA376Agile::derive_key(const std::string_view password) const {
  // [MS-OFFCRYPTO] 2.3.4.11, up to the block key.
  std::string hash = m_password.hash(m_password.salt +
                                     util::string::string_to_utf16le(password));
  for (std::uint32_t i = 0; i < m_spin_count; ++i) {
    std::string input = util::byte_string::u32_le(i);
    input += hash;
    hash = m_password.hash(input);
  }
  return hash;
}

std::string
ECMA376Agile::decrypt_with_block_key(const std::string_view key,
                                     const std::string_view block_key,
                                     const std::string_view input) const {
  // [MS-OFFCRYPTO] 2.3.4.13: the salt is the IV, without a block key.
  const std::string block_cipher_key =
      fit(m_password.hash(std::string(key) + std::string(block_key)),
          m_password.key_bits / 8);
  return internal::crypto::util::decrypt_aes_cbc(
      block_cipher_key, fit(m_password.salt, m_password.block_size), input);
}

bool ECMA376Agile::verify(const std::string_view key) const {
  // [MS-OFFCRYPTO] 2.3.4.13.
  const std::string verifier =
      decrypt_with_block_key(key, verifier_hash_input_block_key,
                             m_encrypted_verifier_hash_input)
          .substr(0, m_password.salt.size());
  const std::string verifier_hash =
      decrypt_with_block_key(key, verifier_hash_value_block_key,
                             m_encrypted_verifier_hash_value)
          .substr(0, m_password.hash_size);
  return m_password.hash(verifier) == verifier_hash;
}

std::string ECMA376Agile::decrypt(const std::string_view encrypted_package,
                                  const std::string_view key) const {
  const std::string secret_key =
      decrypt_with_block_key(key, encrypted_key_value_block_key,
                             m_encrypted_key_value)
          .substr(0, m_key_data.key_bits / 8);
  if (secret_key.size() != m_key_data.key_bits / 8) {
    throw std::runtime_error("bad ooxml agile encrypted key");
  }

  util::byte_string::Reader reader(encrypted_package);
  // [MS-OFFCRYPTO] 2.3.4.4: the stream opens with the plaintext size.
  const auto total_size = reader.read<std::uint64_t>();
  const std::string_view ciphertext = reader.rest();
  if (total_size > ciphertext.size() ||
      ciphertext.size() % m_key_data.block_size != 0) {
    throw std::runtime_error("truncated ooxml encrypted package");
  }

  // [MS-OFFCRYPTO] 2.3.4.15.
  std::string result;
  result.reserve(ciphertext.size());
  for (std::size_t offset = 0; offset < ciphertext.size();
       offset += segment_size) {
    const auto segment = static_cast<std::uint32_t>(offset / segment_size);
    const std::string iv = fit(
        m_key_data.hash(m_key_data.salt + util::byte_string::u32_le(segment)),
        m_key_data.block_size);
    result += internal::crypto::util::decrypt_aes_cbc(
        secret_key, iv, ciphertext.substr(offset, segment_size));
  }
  result.resize(static_cast<std::size_t>(total_size));
  return result;
}

Util::Util(const std::string_view encryption_info) {
  {
    // big endian is not supported
    constexpr std::uint16_t num = 1;
    if (*reinterpret_cast<const std::uint8_t *>(&num) != 1) {
      throw UnsupportedEndian();
    }
  }

  util::byte_string::Reader reader(encryption_info);
  const auto version_info = reader.read<VersionInfo>();
  if ((version_info.major == 2 || version_info.major == 3 ||
       version_info.major == 4) &&
      version_info.minor == 2) {
    impl = std::make_unique<ECMA376Standard>(encryption_info);
  } else if (version_info.major == 4 && version_info.minor == 4) {
    impl = std::make_unique<ECMA376Agile>(encryption_info);
  } else {
    // extensible (3.3/4.3) and unknown variants
    throw MsUnsupportedCryptoAlgorithm();
  }
}

Util::~Util() = default;

std::string Util::derive_key(const std::string_view password) const {
  return impl->derive_key(password);
}

bool Util::verify(const std::string_view key) const {
  return impl->verify(key);
}

std::string Util::decrypt(const std::string_view encrypted_package,
                          const std::string_view key) const {
  return impl->decrypt(encrypted_package, key);
}

EncryptedStreams encrypt_agile(const std::string_view package,
                               const std::string_view password) {
  namespace algorithms = internal::crypto::util;
  constexpr std::size_t block_size = 16;
  constexpr std::size_t key_size = 32;
  constexpr std::size_t hash_size = 64;
  constexpr std::uint32_t spin_count = 100000;

  const std::string data_salt = algorithms::random_bytes(block_size);
  const std::string password_salt = algorithms::random_bytes(block_size);
  const std::string secret_key = algorithms::random_bytes(key_size);

  EncryptedStreams result;

  // [MS-OFFCRYPTO] 2.3.4.15
  const std::uint64_t size = package.size();
  util::byte_string::put_u32_le(result.package,
                                static_cast<std::uint32_t>(size));
  util::byte_string::put_u32_le(result.package,
                                static_cast<std::uint32_t>(size >> 32));
  result.package.reserve(result.package.size() + package.size() + block_size);
  const auto data_iv = [&](const std::string_view block_key) {
    return fit(algorithms::sha512(data_salt + std::string(block_key)),
               block_size);
  };
  std::uint32_t segment = 0;
  for (std::size_t offset = 0; offset < package.size();
       offset += segment_size, ++segment) {
    std::string plain(package.substr(offset, segment_size));
    plain.resize((plain.size() + block_size - 1) / block_size * block_size,
                 '\0');
    result.package += algorithms::encrypt_aes_cbc(
        secret_key, data_iv(util::byte_string::u32_le(segment)), plain);
  }

  // [MS-OFFCRYPTO] 2.3.4.14
  const std::string hmac_key = algorithms::random_bytes(hash_size);
  const std::string encrypted_hmac_key = algorithms::encrypt_aes_cbc(
      secret_key, data_iv(hmac_key_block_key), hmac_key);
  const std::string encrypted_hmac_value = algorithms::encrypt_aes_cbc(
      secret_key, data_iv(hmac_value_block_key),
      algorithms::hmac_sha512(hmac_key, result.package));

  // [MS-OFFCRYPTO] 2.3.4.11 and 2.3.4.13
  std::string password_hash = algorithms::sha512(
      password_salt + util::string::string_to_utf16le(password));
  for (std::uint32_t i = 0; i < spin_count; ++i) {
    std::string input = util::byte_string::u32_le(i);
    input += password_hash;
    password_hash = algorithms::sha512(input);
  }
  const auto encrypt_with_password = [&](const std::string_view block_key,
                                         const std::string &input) {
    const std::string key = fit(
        algorithms::sha512(password_hash + std::string(block_key)), key_size);
    return algorithms::encrypt_aes_cbc(key, password_salt, input);
  };
  const std::string verifier = algorithms::random_bytes(block_size);

  // [MS-OFFCRYPTO] 2.3.4.10
  pugi::xml_document document;
  pugi::xml_node declaration = document.append_child(pugi::node_declaration);
  declaration.append_attribute("version").set_value("1.0");
  declaration.append_attribute("encoding").set_value("UTF-8");
  declaration.append_attribute("standalone").set_value("yes");
  pugi::xml_node encryption = document.append_child("encryption");
  encryption.append_attribute("xmlns").set_value(
      "http://schemas.microsoft.com/office/2006/encryption");
  encryption.append_attribute("xmlns:p").set_value(
      std::string(password_key_encryptor_uri).c_str());
  const auto set = [](pugi::xml_node node, const char *name,
                      const std::string &data) {
    node.append_attribute(name).set_value(
        algorithms::base64_encode(data).c_str());
  };
  const auto set_cipher = [&](pugi::xml_node node, const std::string &salt) {
    node.append_attribute("saltSize").set_value(salt.size());
    node.append_attribute("blockSize").set_value(block_size);
    node.append_attribute("keyBits").set_value(key_size * 8);
    node.append_attribute("hashSize").set_value(hash_size);
    node.append_attribute("cipherAlgorithm").set_value("AES");
    node.append_attribute("cipherChaining").set_value("ChainingModeCBC");
    node.append_attribute("hashAlgorithm").set_value("SHA512");
    set(node, "saltValue", salt);
  };
  set_cipher(encryption.append_child("keyData"), data_salt);
  pugi::xml_node integrity = encryption.append_child("dataIntegrity");
  set(integrity, "encryptedHmacKey", encrypted_hmac_key);
  set(integrity, "encryptedHmacValue", encrypted_hmac_value);
  pugi::xml_node encryptor =
      encryption.append_child("keyEncryptors").append_child("keyEncryptor");
  encryptor.append_attribute("uri").set_value(
      std::string(password_key_encryptor_uri).c_str());
  pugi::xml_node key = encryptor.append_child("p:encryptedKey");
  key.append_attribute("spinCount").set_value(spin_count);
  set_cipher(key, password_salt);
  set(key, "encryptedVerifierHashInput",
      encrypt_with_password(verifier_hash_input_block_key, verifier));
  set(key, "encryptedVerifierHashValue",
      encrypt_with_password(verifier_hash_value_block_key,
                            algorithms::sha512(verifier)));
  set(key, "encryptedKeyValue",
      encrypt_with_password(encrypted_key_value_block_key, secret_key));

  // version 4.4, and 2.3.4.10's reserved value
  util::byte_string::put_u16_le(result.info, 4);
  util::byte_string::put_u16_le(result.info, 4);
  util::byte_string::put_u32_le(result.info, 0x40);
  std::ostringstream xml;
  document.save(xml, "", pugi::format_raw);
  result.info += xml.str();
  return result;
}

void save_encrypted(std::ostream &out, const std::string_view password,
                    const std::function<void(std::ostream &)> &write_package) {
  EncryptedStreams streams;
  {
    std::ostringstream package;
    write_package(package);
    streams = encrypt_agile(package.view(), password);
  }
  std::vector<cfb::WriteEntry> entries;
  entries.push_back(data_spaces());
  entries.push_back(
      cfb::WriteEntry::stream("EncryptionInfo", std::move(streams.info)));
  entries.push_back(
      cfb::WriteEntry::stream("EncryptedPackage", std::move(streams.package)));
  cfb::write(out, entries);
}

} // namespace odr::internal::ooxml::crypto
