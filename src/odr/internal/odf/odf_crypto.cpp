#include <odr/internal/odf/odf_crypto.hpp>

#include <odr/exceptions.hpp>

#include <odr/internal/abstract/file.hpp>
#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/crypto/crypto_util.hpp>
#include <odr/internal/deflate/deflate_util.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/xml/xml_util.hpp>
#include <odr/internal/zip/zip_archive.hpp>
#include <odr/internal/zip/zip_file.hpp>

#include <iterator>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <unordered_map>

#include <pugixml.hpp>

namespace odr::internal {

bool odf::can_decrypt(const Manifest::Entry &entry) noexcept {
  return (!entry.checksum.has_value() ||
          entry.checksum->type != ChecksumType::UNKNOWN) &&
         entry.algorithm.type != AlgorithmType::UNKNOWN &&
         entry.key_derivation.type != KeyDerivationType::UNKNOWN &&
         entry.start_key_generation.type != ChecksumType::UNKNOWN;
}

std::string odf::hash(const std::string &input,
                      const ChecksumType checksum_type) {
  switch (checksum_type) {
  case ChecksumType::SHA256:
    return crypto::util::sha256(input);
  case ChecksumType::SHA1:
    return crypto::util::sha1(input);
  case ChecksumType::SHA256_1K:
    return crypto::util::sha256(input.substr(0, 1024));
  case ChecksumType::SHA1_1K:
    return crypto::util::sha1(input.substr(0, 1024));
  default:
    throw std::invalid_argument("checksum type");
  }
}

std::string odf::decrypt(const std::string &input,
                         const std::string &derived_key,
                         const std::string &initialisation_vector,
                         const AlgorithmType algorithm) {
  switch (algorithm) {
  case AlgorithmType::AES256_CBC:
    return crypto::util::decrypt_aes_cbc(derived_key, initialisation_vector,
                                         input);
  case AlgorithmType::TRIPLE_DES_CBC:
    return crypto::util::decrypt_triple_des(derived_key, initialisation_vector,
                                            input);
  case AlgorithmType::BLOWFISH_CFB:
    return crypto::util::decrypt_blowfish(derived_key, initialisation_vector,
                                          input);
  case AlgorithmType::AES256_GCM:
    return crypto::util::decrypt_aes_gcm(derived_key, initialisation_vector,
                                         input);
  default:
    throw std::invalid_argument("algorithm");
  }
}

std::string odf::start_key(const Manifest::Entry &entry,
                           const std::string &password) {
  const std::string result = hash(password, entry.start_key_generation.type);
  if (result.size() < entry.start_key_generation.size) {
    throw std::invalid_argument("hash too small");
  }
  return result.substr(0, entry.start_key_generation.size);
}

std::string odf::derive_key(const Manifest::Entry &entry,
                            const std::string &start_key) {
  switch (entry.key_derivation.type) {
  case KeyDerivationType::PBKDF2:
    return crypto::util::pbkdf2(entry.key_derivation.size, start_key,
                                entry.key_derivation.salt,
                                entry.key_derivation.iteration_count);
  case KeyDerivationType::ARGON2ID:
    return crypto::util::argon2id(
        entry.key_derivation.size, start_key, entry.key_derivation.salt,
        entry.key_derivation.iteration_count,
        entry.key_derivation.argon2_memory, entry.key_derivation.argon2_lanes);
  default:
    throw std::invalid_argument("key derivation type");
  }
}

std::string odf::derive_key_and_decrypt(const Manifest::Entry &entry,
                                        const std::string &start_key,
                                        const std::string &input) {
  const std::string derived_key = derive_key(entry, start_key);
  return decrypt(input, derived_key, entry.algorithm.initialisation_vector,
                 entry.algorithm.type);
}

bool odf::validate_password(const Manifest::Entry &entry,
                            std::string decrypted) noexcept {
  if (!entry.checksum.has_value()) {
    return false;
  }

  try {
    const std::size_t padding =
        deflate::inflate(decrypted, deflate::Format::raw).trailing;
    decrypted = decrypted.substr(0, decrypted.size() - padding);
    const std::string checksum = hash(decrypted, entry.checksum->type);
    return checksum == entry.checksum->value;
  } catch (...) {
    // TODO why catch all?
    return false;
  }
}

namespace odf {
namespace {

constexpr std::string_view manifest_path = "META-INF/manifest.xml";

std::string print_manifest(const pugi::xml_document &manifest) {
  std::ostringstream out;
  out << R"(<?xml version="1.0" encoding="UTF-8"?>)";
  xml::print_document(manifest, out);
  return out.str();
}

/// The manifest as it reads once its files are decrypted.
std::string decrypted_manifest(const abstract::File &file) {
  const pugi::xml_document manifest = xml::parse(file);
  for (pugi::xml_node entry :
       manifest.document_element().children("manifest:file-entry")) {
    if (entry.remove_child("manifest:encryption-data")) {
      entry.remove_attribute("manifest:size");
    }
  }
  return print_manifest(manifest);
}

class DecryptedFilesystem final : public abstract::ReadableFilesystem {
public:
  DecryptedFilesystem(std::shared_ptr<ReadableFilesystem> parent,
                      Manifest manifest, std::string start_key)
      : m_parent(std::move(parent)), m_manifest(std::move(manifest)),
        m_start_key(std::move(start_key)) {}

  [[nodiscard]] bool exists(const AbsPath &path) const override {
    return m_parent->exists(path);
  }

  [[nodiscard]] bool is_file(const AbsPath &path) const override {
    return m_parent->is_file(path);
  }

  [[nodiscard]] bool is_directory(const AbsPath &path) const override {
    return m_parent->is_directory(path);
  }

  [[nodiscard]] std::unique_ptr<abstract::FileWalker>
  file_walker(const AbsPath &path) const override {
    return m_parent->file_walker(path);
  }

  [[nodiscard]] std::shared_ptr<abstract::File>
  open(const AbsPath &path) const override {
    if (path == AbsPath("/").join(RelPath(manifest_path))) {
      return std::make_shared<MemoryFile>(
          decrypted_manifest(*m_parent->open(path)));
    }
    const auto it = m_manifest.entries.find(path);
    if (it == std::end(m_manifest.entries)) {
      return m_parent->open(path);
    }
    if (!can_decrypt(it->second)) {
      throw UnsupportedCryptoAlgorithm();
    }
    const auto source = m_parent->open(path)->stream();
    const std::string input = util::stream::read(*source);
    std::string result =
        deflate::inflate(decrypt(input, derived_key(it->second),
                                 it->second.algorithm.initialisation_vector,
                                 it->second.algorithm.type),
                         deflate::Format::raw)
            .data;
    return std::make_shared<MemoryFile>(std::move(result));
  }

private:
  /// The files of a package can share a salt, and deriving a key is slow by
  /// design, so each is derived once.
  [[nodiscard]] std::string derived_key(const Manifest::Entry &entry) const {
    const Manifest::Entry::KeyDerivation &from = entry.key_derivation;
    const std::lock_guard lock(m_derived_keys_mutex);
    const auto [it, inserted] = m_derived_keys.try_emplace(
        {from.type, from.size, from.iteration_count, from.salt,
         from.argon2_memory, from.argon2_lanes});
    if (inserted) {
      try {
        it->second = derive_key(entry, m_start_key);
      } catch (...) {
        m_derived_keys.erase(it);
        throw;
      }
    }
    return it->second;
  }

  const std::shared_ptr<ReadableFilesystem> m_parent;
  const Manifest m_manifest;
  const std::string m_start_key;
  mutable std::mutex m_derived_keys_mutex;
  mutable std::map<std::tuple<KeyDerivationType, std::uint64_t, std::uint64_t,
                              std::string, std::uint64_t, std::uint64_t>,
                   std::string>
      m_derived_keys;
};
} // namespace
} // namespace odf

std::shared_ptr<abstract::ReadableFilesystem>
odf::decrypt(const std::shared_ptr<abstract::ReadableFilesystem> &filesystem,
             const Manifest &manifest, const std::string &password) {
  if (!manifest.encrypted) {
    throw NotEncryptedError();
  }

  if (const auto it = manifest.entries.find(AbsPath("/encrypted-package"));
      it != std::end(manifest.entries)) {
    try {
      const std::string start_key = odf::start_key(it->second, password);
      const std::string input =
          util::stream::read(*filesystem->open(it->first)->stream());
      std::string decrypt =
          deflate::inflate(derive_key_and_decrypt(it->second, start_key, input),
                           deflate::Format::raw)
              .data;

      const auto memory_file = std::make_shared<MemoryFile>(std::move(decrypt));
      return zip::ZipFile(memory_file).archive()->as_filesystem();
    } catch (...) {
      throw WrongPasswordError();
    }
  }

  try {
    const auto &smallest_file_path = manifest.smallest_file_path;
    const auto &smallest_file_entry = manifest.smallest_file_entry();
    if (!can_decrypt(smallest_file_entry)) {
      throw UnsupportedCryptoAlgorithm();
    }
    const std::string start_key = odf::start_key(smallest_file_entry, password);
    const std::string input =
        util::stream::read(*filesystem->open(smallest_file_path)->stream());
    const std::string decrypt =
        derive_key_and_decrypt(smallest_file_entry, start_key, input);
    if (!validate_password(smallest_file_entry, decrypt)) {
      throw WrongPasswordError();
    }
    return std::make_shared<DecryptedFilesystem>(filesystem, manifest,
                                                 start_key);
  } catch (const UnsupportedCryptoAlgorithm &) {
    throw;
  } catch (const WrongPasswordError &) {
    throw;
  } catch (...) {
    throw DecryptionFailed();
  }
}

namespace odf {
namespace {

constexpr std::uint32_t key_size = 32;
constexpr std::uint32_t iteration_count = 100000;

/// The file entries of the manifest by path.
std::unordered_map<std::string, pugi::xml_node>
file_entries(const pugi::xml_node manifest) {
  std::unordered_map<std::string, pugi::xml_node> result;
  for (const pugi::xml_node entry : manifest.children("manifest:file-entry")) {
    result.emplace(entry.attribute("manifest:full-path").value(), entry);
  }
  return result;
}

pugi::xml_node append_file_entry(pugi::xml_node manifest,
                                 const std::string &path,
                                 const std::string &media_type) {
  pugi::xml_node entry = manifest.append_child("manifest:file-entry");
  entry.append_attribute("manifest:full-path").set_value(path.c_str());
  entry.append_attribute("manifest:media-type").set_value(media_type.c_str());
  return entry;
}

pugi::xml_document read_manifest(const zip::ZipArchive &package) {
  if (const auto it = package.find(RelPath(manifest_path));
      it != package.end()) {
    return xml::parse(util::stream::read(*it->file()->stream()));
  }
  pugi::xml_document result;
  pugi::xml_node manifest = result.append_child("manifest:manifest");
  manifest.append_attribute("xmlns:manifest")
      .set_value("urn:oasis:names:tc:opendocument:xmlns:manifest:1.0");
  manifest.append_attribute("manifest:version").set_value("1.2");
  if (const auto it = package.find(RelPath("mimetype")); it != package.end()) {
    append_file_entry(manifest, "/", util::stream::read(*it->file()->stream()));
  }
  return result;
}

/// Encrypts a file and states how in its manifest entry.
std::string encrypt_file(const std::string &input, const std::string &key,
                         const std::string &salt, pugi::xml_node entry) {
  constexpr std::size_t block_size = 16;
  const std::string iv = crypto::util::random_bytes(block_size);

  std::string data = deflate::deflate(input, deflate::Format::raw);
  const std::string checksum = hash(data, ChecksumType::SHA256_1K);
  // [XMLENC] 5.2: the last byte counts the padding
  const std::size_t padding = block_size - data.size() % block_size;
  data.append(padding, static_cast<char>(padding));

  const auto set = [](pugi::xml_node node, const char *name,
                      const std::string &value) {
    node.append_attribute(name).set_value(value.c_str());
  };
  xml::set_attribute(entry, "manifest:size",
                     std::to_string(input.size()).c_str());
  pugi::xml_node encryption = entry.append_child("manifest:encryption-data");
  set(encryption, "manifest:checksum-type",
      "urn:oasis:names:tc:opendocument:xmlns:manifest:1.0#sha256-1k");
  set(encryption, "manifest:checksum", crypto::util::base64_encode(checksum));
  pugi::xml_node algorithm = encryption.append_child("manifest:algorithm");
  set(algorithm, "manifest:algorithm-name",
      "http://www.w3.org/2001/04/xmlenc#aes256-cbc");
  set(algorithm, "manifest:initialisation-vector",
      crypto::util::base64_encode(iv));
  pugi::xml_node start_key =
      encryption.append_child("manifest:start-key-generation");
  set(start_key, "manifest:start-key-generation-name",
      "http://www.w3.org/2000/09/xmldsig#sha256");
  set(start_key, "manifest:key-size", std::to_string(key_size));
  pugi::xml_node derivation =
      encryption.append_child("manifest:key-derivation");
  set(derivation, "manifest:key-derivation-name", "PBKDF2");
  set(derivation, "manifest:key-size", std::to_string(key_size));
  set(derivation, "manifest:iteration-count", std::to_string(iteration_count));
  set(derivation, "manifest:salt", crypto::util::base64_encode(salt));

  return crypto::util::encrypt_aes_cbc(key, iv, data);
}

} // namespace
} // namespace odf

zip::ZipArchive odf::encrypt(const zip::ZipArchive &package,
                             const std::string &password) {
  const RelPath manifest_file(manifest_path);
  pugi::xml_document manifest_xml = read_manifest(package);
  pugi::xml_node manifest = manifest_xml.document_element();
  std::unordered_map<std::string, pugi::xml_node> entries =
      file_entries(manifest);

  // one key for the package, so that a save derives it once; each file has an
  // initialisation vector of its own
  const std::string salt = crypto::util::random_bytes(16);
  const std::string key = crypto::util::pbkdf2(
      key_size, crypto::util::sha256(password), salt, iteration_count);

  zip::ZipArchive result;
  for (const zip::ZipArchive::Entry &file : package) {
    const std::string path = file.path().string();
    if (file.is_directory()) {
      result.insert_directory(result.end(), file.path());
      continue;
    }
    if (file.path() == manifest_file) {
      continue;
    }
    if (path == "mimetype" || path.starts_with("META-INF/")) {
      result.insert_file(result.end(), file.path(), file.file(),
                         file.compression_level());
      continue;
    }
    auto entry = entries.find(path);
    if (entry == entries.end()) {
      entry =
          entries.emplace(path, append_file_entry(manifest, path, "")).first;
    }
    result.insert_file(result.end(), file.path(),
                       std::make_shared<MemoryFile>(encrypt_file(
                           util::stream::read(*file.file()->stream()), key,
                           salt, entry->second)),
                       0);
  }

  result.insert_file(
      result.end(), manifest_file,
      std::make_shared<MemoryFile>(print_manifest(manifest_xml)));
  return result;
}

} // namespace odr::internal
