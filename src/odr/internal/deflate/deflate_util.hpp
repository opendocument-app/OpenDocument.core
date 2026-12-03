#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace odr::internal::deflate {

/// `raw` is a bare deflate stream (RFC 1951), `zlib` one in the zlib wrapper
/// (RFC 1950). Inflating `zlib` ignores the window size the header declares
/// and the Adler-32 trailer, which producers get wrong.
enum class Format {
  raw,
  zlib,
};

/// zlib's default: the balance of size and speed producers use.
constexpr std::int32_t default_level = 6;

struct Inflated {
  std::string data;
  /// Input bytes after the end of the stream (after its trailer, for `zlib`).
  std::size_t trailing{0};
};

/// CRC-32 as zlib, gzip, ZIP and PNG use it (ISO 3309, polynomial 0xEDB88320).
[[nodiscard]] std::uint32_t crc32(std::string_view input);

/// Throws `std::runtime_error` if @p input is corrupt or ends early.
[[nodiscard]] Inflated inflate(std::string_view input, Format format);
[[nodiscard]] std::string deflate(std::string_view input, Format format,
                                  std::int32_t level = default_level);

/// Inflates a stream that arrives in pieces.
class Inflater final {
public:
  struct Step {
    /// Bytes of the input taken; less than all of it only once `finished`.
    std::size_t consumed{0};
    std::string output;
  };

  explicit Inflater(Format format);
  Inflater(const Inflater &) = delete;
  Inflater(Inflater &&) noexcept;
  ~Inflater();
  Inflater &operator=(const Inflater &) = delete;
  Inflater &operator=(Inflater &&) noexcept;

  /// Throws `std::runtime_error` on corrupt input.
  [[nodiscard]] Step inflate(std::string_view input);
  [[nodiscard]] bool finished() const noexcept;

private:
  struct State;
  std::unique_ptr<State> m_state;
};

/// Deflates input that arrives in pieces.
class Deflater final {
public:
  explicit Deflater(Format format, std::int32_t level = default_level);
  Deflater(const Deflater &) = delete;
  Deflater(Deflater &&) noexcept;
  ~Deflater();
  Deflater &operator=(const Deflater &) = delete;
  Deflater &operator=(Deflater &&) noexcept;

  /// The output so far; a stream is only complete with what `finish` returns.
  [[nodiscard]] std::string deflate(std::string_view input);
  [[nodiscard]] std::string finish();

private:
  struct State;
  std::unique_ptr<State> m_state;
};

} // namespace odr::internal::deflate
