#include <odr/internal/crypto/crypto_util.hpp>

#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <stdexcept>
#include <string>

#include <botan/base64.h>
#include <botan/block_cipher.h>
#include <botan/cipher_mode.h>
#include <botan/exceptn.h>
#include <botan/hash.h>
#include <botan/hex.h>
#include <botan/mac.h>
#include <botan/pwdhash.h>
#include <botan/stream_cipher.h>

namespace odr::internal::crypto {

namespace {

using byte = std::uint8_t;

std::span<const byte> bytes(const std::string_view input) {
  return {reinterpret_cast<const byte *>(input.data()), input.size()};
}

std::span<byte> writable(std::string &output) {
  return {reinterpret_cast<byte *>(output.data()), output.size()};
}

template <typename Bytes> std::string to_string(const Bytes &input) {
  return {reinterpret_cast<const char *>(input.data()), input.size()};
}

std::string hash(const std::string_view name, const std::string_view input) {
  return to_string(
      Botan::HashFunction::create_or_throw(name)->process(bytes(input)));
}

std::string hmac(const std::string_view name, const std::string_view key,
                 const std::string_view message) {
  const auto hmac = Botan::MessageAuthenticationCode::create_or_throw(name);
  hmac->set_key(bytes(key));
  hmac->update(bytes(message));
  return to_string(hmac->final());
}

/// "AES-128", "AES-192" or "AES-256" after the key; any other size throws.
std::string aes(const std::string_view key) {
  return "AES-" + std::to_string(key.size() * 8);
}

void check_whole_blocks(const std::string_view input,
                        const std::size_t block_size) {
  if (input.size() % block_size != 0) {
    throw std::invalid_argument("cipher input is not a whole number of blocks");
  }
}

std::string run(const std::string &algorithm, const Botan::Cipher_Dir direction,
                const std::string_view key, const std::string_view iv,
                const std::string_view input) {
  const auto mode = Botan::Cipher_Mode::create_or_throw(algorithm, direction);
  mode->set_key(bytes(key));
  mode->start(bytes(iv));
  // Botan's CBC refuses an empty message, which is a whole number of blocks.
  if (input.empty()) {
    return {};
  }
  Botan::secure_vector<byte> buffer(input.begin(), input.end());
  mode->finish(buffer);
  return to_string(buffer);
}

constexpr std::size_t max_uint32 = std::numeric_limits<std::uint32_t>::max();

} // namespace

// `random_device` reads the system's generator on every platform built for.
std::string util::random_bytes(const std::size_t size) {
  std::random_device device;
  std::string result(size, '\0');
  for (char &c : result) {
    c = static_cast<char>(device() & 0xff);
  }
  return result;
}

std::string util::base64_encode(const std::string_view in) {
  return Botan::base64_encode(bytes(in));
}

std::string util::base64_decode(const std::string_view in) {
  try {
    return to_string(Botan::base64_decode(in));
  } catch (const Botan::Exception &e) {
    throw std::invalid_argument(std::string("base64_decode: ") + e.what());
  }
}

std::string util::hex_encode(const std::string_view in) {
  return Botan::hex_encode(bytes(in), false);
}

std::string util::hex_decode(const std::string_view in) {
  try {
    return to_string(Botan::hex_decode(in, false));
  } catch (const Botan::Exception &e) {
    throw std::invalid_argument(std::string("hex_decode: ") + e.what());
  }
}

std::string util::md5(const std::string_view in) { return hash("MD5", in); }

std::string util::sha1(const std::string_view in) { return hash("SHA-1", in); }

std::string util::hmac_sha1(const std::string_view key,
                            const std::string_view message) {
  return hmac("HMAC(SHA-1)", key, message);
}

std::string util::hmac_sha512(const std::string_view key,
                              const std::string_view message) {
  return hmac("HMAC(SHA-512)", key, message);
}

std::string util::sha256(const std::string_view in) {
  return hash("SHA-256", in);
}

std::string util::sha384(const std::string_view in) {
  return hash("SHA-384", in);
}

std::string util::sha512(const std::string_view in) {
  return hash("SHA-512", in);
}

std::string util::rc4(const std::string_view key,
                      const std::string_view input) {
  const auto rc4 = Botan::StreamCipher::create_or_throw("RC4");
  rc4->set_key(bytes(key));
  std::string result(input);
  rc4->cipher1(writable(result));
  return result;
}

std::string util::pbkdf2(const std::size_t key_size,
                         const std::string_view start_key,
                         const std::string_view salt,
                         const std::size_t iteration_count) {
  if (iteration_count == 0 ||
      iteration_count > std::numeric_limits<unsigned int>::max()) {
    throw std::invalid_argument("PBKDF2 iteration count out of range");
  }
  const auto pbkdf2 =
      Botan::PasswordHashFamily::create_or_throw("PBKDF2(SHA-1)")
          ->from_params(iteration_count);
  std::string result(key_size, '\0');
  pbkdf2->hash(writable(result), start_key, bytes(salt));
  return result;
}

// RFC 9106 3.1 bounds, checked here so a bad manifest fails the same way on
// every Botan version.
std::string util::argon2id(const std::size_t key_size,
                           const std::string_view start_key,
                           const std::string_view salt,
                           const std::size_t iteration_count,
                           const std::size_t memory, const std::size_t lanes) {
  if (key_size < 4 || key_size > max_uint32) {
    throw std::invalid_argument("argon2id: tag size out of range");
  }
  if (salt.size() < 8 || salt.size() > max_uint32 ||
      start_key.size() > max_uint32) {
    throw std::invalid_argument(
        "argon2id: password or salt length out of range");
  }
  if (iteration_count < 1 || iteration_count > max_uint32) {
    throw std::invalid_argument("argon2id: iterations out of range");
  }
  if (lanes < 1 || lanes > 0xffffff) {
    throw std::invalid_argument("argon2id: lanes out of range");
  }
  if (memory < 8 * lanes || memory > max_uint32) {
    throw std::invalid_argument("argon2id: memory out of range");
  }
  const auto argon2 = Botan::PasswordHashFamily::create_or_throw("Argon2id")
                          ->from_params(memory, iteration_count, lanes);
  std::string result(key_size, '\0');
  argon2->hash(writable(result), start_key, bytes(salt));
  return result;
}

std::string util::decrypt_aes_ecb(const std::string_view key,
                                  const std::string_view input) {
  const auto cipher = Botan::BlockCipher::create_or_throw(aes(key));
  check_whole_blocks(input, cipher->block_size());
  cipher->set_key(bytes(key));
  std::string result(input);
  cipher->decrypt(writable(result));
  return result;
}

std::string util::decrypt_aes_cbc(const std::string_view key,
                                  const std::string_view iv,
                                  const std::string_view input) {
  check_whole_blocks(input, 16);
  return run(aes(key) + "/CBC/NoPadding", Botan::Cipher_Dir::Decryption, key,
             iv, input);
}

std::string util::encrypt_aes_cbc(const std::string_view key,
                                  const std::string_view iv,
                                  const std::string_view input) {
  check_whole_blocks(input, 16);
  return run(aes(key) + "/CBC/NoPadding", Botan::Cipher_Dir::Encryption, key,
             iv, input);
}

std::string util::decrypt_aes_gcm(const std::string_view key,
                                  const std::string_view iv,
                                  const std::string_view input) {
  // follows https://www.w3.org/TR/xmlenc-core1/#sec-AES-GCM
  constexpr std::size_t tag_size = 16;

  // The input is IV || ciphertext || tag; anything shorter would wrap.
  // `memcmp`, not `strncmp` — both operands are binary.
  if (input.size() < iv.size() + tag_size) {
    throw std::runtime_error("GCM input too short");
  }
  if (std::memcmp(iv.data(), input.data(), iv.size()) != 0) {
    throw std::runtime_error("IV mismatch");
  }

  try {
    return run(aes(key) + "/GCM(16)", Botan::Cipher_Dir::Decryption, key, iv,
               input.substr(iv.size()));
  } catch (const Botan::Invalid_Authentication_Tag &) {
    throw std::runtime_error("GCM decryption failed");
  }
}

std::string util::decrypt_triple_des(const std::string_view key,
                                     const std::string_view iv,
                                     const std::string_view input) {
  check_whole_blocks(input, 8);
  return run("TripleDES/CBC/NoPadding", Botan::Cipher_Dir::Decryption, key, iv,
             input);
}

std::string util::decrypt_blowfish(const std::string_view key,
                                   const std::string_view iv,
                                   const std::string_view input) {
  return run("Blowfish/CFB", Botan::Cipher_Dir::Decryption, key, iv, input);
}

} // namespace odr::internal::crypto
