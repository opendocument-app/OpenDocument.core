#include <odr/internal/deflate/deflate_util.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <utility>

#include <miniz/miniz.h>

namespace odr::internal::deflate {

namespace {

constexpr std::size_t chunk_size = std::size_t{64} * 1024;
// deflate's most: a 258-byte match per symbol of two bits, about 1032 to 1
constexpr std::uint64_t max_ratio = 1032;
constexpr std::size_t zlib_header_size = 2;
constexpr std::size_t zlib_trailer_size = 4;

/// miniz counts in `mz_uint`; a larger piece goes through in parts.
mz_uint clamp(const std::size_t size) {
  return static_cast<mz_uint>(
      std::min<std::size_t>(size, std::numeric_limits<mz_uint>::max()));
}

const unsigned char *bytes(const std::string_view input) {
  return reinterpret_cast<const unsigned char *>(input.data());
}

/// RFC 1950 2.2: deflate, a header check that divides by 31, no preset
/// dictionary. The window size is the inflater's own.
void check_zlib_header(const std::string_view header) {
  const auto cmf = static_cast<std::uint8_t>(header[0]);
  const auto flg = static_cast<std::uint8_t>(header[1]);
  if ((cmf & 0x0f) != 8 || (cmf * 256 + flg) % 31 != 0) {
    throw std::runtime_error("deflate: not a zlib stream");
  }
  if ((flg & 0x20) != 0) {
    throw std::runtime_error("deflate: zlib preset dictionary unsupported");
  }
}

} // namespace

struct Inflater::State {
  mz_stream stream{};
  Format format;
  std::string header;
  bool finished{false};

  explicit State(const Format f) : format{f} {
    // miniz copies from before the start of a damaged stream, so its window
    // must not hold what the heap did
    stream.zalloc = [](void *, const std::size_t items,
                       const std::size_t size) {
      return std::calloc(items, size);
    };
    stream.zfree = [](void *, void *address) { std::free(address); };
    // Negative window bits: no wrapper. The zlib header is checked here.
    if (mz_inflateInit2(&stream, -MZ_DEFAULT_WINDOW_BITS) != MZ_OK) {
      throw std::runtime_error("deflate: cannot initialise inflater");
    }
  }
  State(const State &) = delete;
  State &operator=(const State &) = delete;
  ~State() { mz_inflateEnd(&stream); }
};

Inflater::Inflater(const Format format)
    : m_state{std::make_unique<State>(format)} {}

Inflater::Inflater(Inflater &&) noexcept = default;

Inflater::~Inflater() = default;

Inflater &Inflater::operator=(Inflater &&) noexcept = default;

bool Inflater::finished() const noexcept { return m_state->finished; }

Inflater::Step Inflater::inflate(std::string_view input) {
  State &state = *m_state;
  Step step;
  if (state.finished) {
    return step;
  }

  if (state.format == Format::zlib && state.header.size() < zlib_header_size) {
    const std::size_t take =
        std::min(input.size(), zlib_header_size - state.header.size());
    state.header.append(input.substr(0, take));
    input.remove_prefix(take);
    step.consumed += take;
    if (state.header.size() < zlib_header_size) {
      return step;
    }
    check_zlib_header(state.header);
  }

  mz_stream &stream = state.stream;
  while (true) {
    stream.next_in = bytes(input);
    stream.avail_in = clamp(input.size());
    const std::size_t offered = stream.avail_in;

    const std::size_t written = step.output.size();
    step.output.resize(written + chunk_size);
    stream.next_out =
        reinterpret_cast<unsigned char *>(step.output.data()) + written;
    stream.avail_out = static_cast<mz_uint>(chunk_size);

    const int status = mz_inflate(&stream, MZ_SYNC_FLUSH);

    step.output.resize(written + chunk_size - stream.avail_out);
    const std::size_t taken = offered - stream.avail_in;
    input.remove_prefix(taken);
    step.consumed += taken;

    if (status == MZ_STREAM_END) {
      state.finished = true;
      return step;
    }
    if (status != MZ_OK && status != MZ_BUF_ERROR) {
      throw std::runtime_error("deflate: corrupt stream");
    }
    // more output than any deflate stream yields for its input: a corrupt
    // stream that miniz would inflate without end
    if (static_cast<std::uint64_t>(stream.total_out) >
        static_cast<std::uint64_t>(stream.total_in) * max_ratio + chunk_size) {
      throw std::runtime_error("deflate: corrupt stream");
    }
    // Room left in the output: the input ran out, or no more of it fits
    // before the next call.
    if (stream.avail_out != 0 && (input.empty() || taken == 0)) {
      return step;
    }
  }
}

struct Deflater::State {
  mz_stream stream{};
  bool finished{false};

  State(const Format format, const std::int32_t level) {
    const int window = format == Format::zlib ? MZ_DEFAULT_WINDOW_BITS
                                              : -MZ_DEFAULT_WINDOW_BITS;
    if (mz_deflateInit2(&stream, level, MZ_DEFLATED, window, 9,
                        MZ_DEFAULT_STRATEGY) != MZ_OK) {
      throw std::runtime_error("deflate: cannot initialise deflater");
    }
  }
  State(const State &) = delete;
  State &operator=(const State &) = delete;
  ~State() { mz_deflateEnd(&stream); }

  /// Runs @p flush over all of @p input; MZ_FINISH runs until the end.
  std::string run(std::string_view input, const int flush) {
    if (finished) {
      throw std::logic_error("deflate: deflater already finished");
    }
    std::string output;
    while (true) {
      stream.next_in = bytes(input);
      stream.avail_in = clamp(input.size());
      const std::size_t offered = stream.avail_in;

      const std::size_t written = output.size();
      output.resize(written + chunk_size);
      stream.next_out =
          reinterpret_cast<unsigned char *>(output.data()) + written;
      stream.avail_out = static_cast<mz_uint>(chunk_size);

      const int status = mz_deflate(&stream, flush);

      output.resize(written + chunk_size - stream.avail_out);
      input.remove_prefix(offered - stream.avail_in);

      if (status == MZ_STREAM_END) {
        finished = true;
        return output;
      }
      if (status != MZ_OK && status != MZ_BUF_ERROR) {
        throw std::runtime_error("deflate: cannot deflate");
      }
      if (flush != MZ_FINISH && input.empty() && stream.avail_out != 0) {
        return output;
      }
    }
  }
};

Deflater::Deflater(const Format format, const std::int32_t level)
    : m_state{std::make_unique<State>(format, level)} {}

Deflater::Deflater(Deflater &&) noexcept = default;

Deflater::~Deflater() = default;

Deflater &Deflater::operator=(Deflater &&) noexcept = default;

std::string Deflater::deflate(const std::string_view input) {
  return m_state->run(input, MZ_NO_FLUSH);
}

std::string Deflater::finish() { return m_state->run({}, MZ_FINISH); }

} // namespace odr::internal::deflate

namespace odr::internal {

std::uint32_t deflate::crc32(std::string_view input) {
  mz_ulong crc = MZ_CRC32_INIT;
  while (!input.empty()) {
    const std::size_t size = clamp(input.size());
    crc = mz_crc32(crc, bytes(input), size);
    input.remove_prefix(size);
  }
  return static_cast<std::uint32_t>(crc);
}

deflate::Inflated deflate::inflate(const std::string_view input,
                                   const Format format) {
  Inflater inflater(format);
  Inflater::Step step = inflater.inflate(input);
  if (!inflater.finished()) {
    throw std::runtime_error("deflate: stream ends early");
  }
  std::size_t trailing = input.size() - step.consumed;
  if (format == Format::zlib) {
    trailing -= std::min(trailing, zlib_trailer_size);
  }
  // the output grew by doubling, at least one 64 KiB chunk; a pdf keeps
  // thousands of decoded streams
  step.output.shrink_to_fit();
  return {std::move(step.output), trailing};
}

std::string deflate::deflate(const std::string_view input, const Format format,
                             const std::int32_t level) {
  Deflater deflater(format, level);
  std::string result = deflater.deflate(input);
  result += deflater.finish();
  return result;
}

} // namespace odr::internal
