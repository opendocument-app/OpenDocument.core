#pragma once

#include <odr/internal/deflate/deflate_util.hpp>

#include <array>
#include <istream>
#include <memory>
#include <ostream>
#include <streambuf>
#include <string>

namespace odr::internal::deflate {

/// The inflated content of another stream. A corrupt or truncated source sets
/// `badbit`, or throws `std::runtime_error` under `exceptions(badbit)`.
class InflatingIstream final : public std::istream {
public:
  InflatingIstream(std::unique_ptr<std::istream> source, Format format);

private:
  class Buffer final : public std::streambuf {
  public:
    Buffer(std::unique_ptr<std::istream> source, Format format);

  protected:
    int_type underflow() override;

  private:
    std::unique_ptr<std::istream> m_source;
    Inflater m_inflater;
    std::array<char, std::size_t{64} * 1024> m_input{};
    std::string_view m_pending;
    std::string m_output;
  };

  Buffer m_buffer;
};

/// Deflates what is written into @p sink, which has to outlive it. The stream
/// is only complete after `finish`, which a destructor does not call.
class DeflatingOstream final : public std::ostream {
public:
  DeflatingOstream(std::ostream &sink, Format format,
                   std::int32_t level = default_level);

  /// Writes the end of the stream; the stream takes no more input after it.
  void finish();

private:
  class Buffer final : public std::streambuf {
  public:
    Buffer(std::ostream &sink, Format format, std::int32_t level);

    void finish();

  protected:
    int_type overflow(int_type c) override;
    int sync() override;

  private:
    void drain();
    void write(const std::string &output);

    std::ostream *m_sink{nullptr};
    Deflater m_deflater;
    std::array<char, std::size_t{64} * 1024> m_input{};
  };

  Buffer m_buffer;
};

} // namespace odr::internal::deflate
