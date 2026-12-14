#include <odr/internal/deflate/deflate_stream.hpp>
#include <odr/internal/deflate/deflate_util.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace odr::internal::deflate;

namespace {

std::string pseudo_random(const std::size_t size) {
  std::string result;
  std::uint32_t state = 1;
  for (std::size_t i = 0; i < size; ++i) {
    state = state * 1103515245 + 12345;
    result += static_cast<char>(state >> 24);
  }
  return result;
}

std::string text(const std::size_t size) {
  std::string result;
  while (result.size() < size) {
    result += "the quick brown fox jumps over the lazy dog ";
  }
  result.resize(size);
  return result;
}

} // namespace

// The CRC-32 check value (RFC 3720 B.4 lists it for its own polynomial; this
// is the ISO 3309 one every zlib documents).
TEST(Deflate, crc32) {
  EXPECT_EQ(crc32(""), 0x00000000);
  EXPECT_EQ(crc32("123456789"), 0xcbf43926);
  EXPECT_EQ(crc32("IEND"), 0xae426082);
}

TEST(Deflate, round_trips) {
  for (const Format format : {Format::raw, Format::zlib}) {
    for (const std::string &data : {std::string(), std::string("a"),
                                    text(200'000), pseudo_random(70'000)}) {
      const std::string compressed = deflate(data, format);
      const Inflated inflated = inflate(compressed, format);
      EXPECT_EQ(inflated.data, data);
      EXPECT_EQ(inflated.trailing, 0);
    }
  }
}

TEST(Deflate, a_small_stream_keeps_no_spare_room) {
  const Inflated inflated =
      inflate(deflate("small", Format::zlib), Format::zlib);
  EXPECT_EQ(inflated.data, "small");
  EXPECT_LT(inflated.data.capacity(), std::size_t{1024});
}

TEST(Deflate, compresses) {
  EXPECT_LT(deflate(text(100'000), Format::raw).size(), 2'000);
  EXPECT_LT(deflate(text(100'000), Format::raw, 9).size(),
            deflate(text(100'000), Format::raw, 1).size());
}

// RFC 1950 2.2: CMF 0x78, FLG 0x9c, and the Adler-32 at the end.
TEST(Deflate, zlib_wrapper) {
  const std::string stream = deflate("hello", Format::zlib);
  EXPECT_EQ(static_cast<std::uint8_t>(stream[0]), 0x78);
  EXPECT_EQ(static_cast<std::uint8_t>(stream[1]), 0x9c);
  EXPECT_EQ(stream.substr(stream.size() - 4), std::string("\x06\x2c\x02\x15"));
}

// What ODF decryption checks: bytes after the stream end, a block cipher's
// padding.
TEST(Deflate, counts_trailing_bytes) {
  const std::string data = text(10'000);
  const Inflated raw = inflate(deflate(data, Format::raw) + "pad", Format::raw);
  EXPECT_EQ(raw.data, data);
  EXPECT_EQ(raw.trailing, 3);
  const Inflated zlib =
      inflate(deflate(data, Format::zlib) + "pad", Format::zlib);
  EXPECT_EQ(zlib.data, data);
  EXPECT_EQ(zlib.trailing, 3);
}

// A truncated Adler-32 is no error: producers cut it.
TEST(Deflate, zlib_ignores_the_trailer) {
  const std::string data = text(1'000);
  std::string stream = deflate(data, Format::zlib);
  stream.resize(stream.size() - 4);
  EXPECT_EQ(inflate(stream, Format::zlib).data, data);
  stream += "\0\0\0\0";
  EXPECT_EQ(inflate(stream, Format::zlib).data, data);
}

// A stream may reach back farther than the window its header declares; zlib
// decodes it with its full window regardless.
TEST(Deflate, zlib_ignores_the_declared_window) {
  const std::string block = pseudo_random(300);
  const std::string data = block + block;

  std::string stream = deflate(data, Format::zlib);
  // CINFO 0, a 256-byte window; FCHECK makes the header a multiple of 31.
  constexpr std::uint8_t cmf = 0x08;
  auto flg = static_cast<std::uint8_t>(stream[1] & 0xc0);
  flg = static_cast<std::uint8_t>(flg + (31 - (cmf * 256 + flg) % 31) % 31);
  stream[0] = static_cast<char>(cmf);
  stream[1] = static_cast<char>(flg);

  EXPECT_EQ(inflate(stream, Format::zlib).data, data);
}

TEST(Deflate, rejects_corrupt_input) {
  EXPECT_THROW((void)inflate("", Format::raw), std::runtime_error);
  EXPECT_THROW((void)inflate("", Format::zlib), std::runtime_error);
  EXPECT_THROW((void)inflate("\x78", Format::zlib), std::runtime_error);
  // Header check fails.
  EXPECT_THROW((void)inflate("\x78\x9d\x03\x00", Format::zlib),
               std::runtime_error);
  // Reserved block type 3.
  EXPECT_THROW((void)inflate("\x07", Format::raw), std::runtime_error);
  const std::string stream = deflate(text(10'000), Format::raw);
  EXPECT_THROW((void)inflate(stream.substr(0, stream.size() / 2), Format::raw),
               std::runtime_error);
}

// A fuzzed stream whose code lengths are invalid (zlib: "invalid code lengths
// set") fails rather than inflating without end.
TEST(Deflate, rejects_invalid_code_lengths) {
  const std::string stream("\x78\x9c\x5c\x00\x20\x00\x85\x29\x86\x5c\x00\x20"
                           "\xb9\x03\x74\x78\xa5\x60",
                           18);
  Inflater inflater(Format::zlib);
  EXPECT_THROW((void)inflater.inflate(stream), std::runtime_error);
}

// The densest real stream, a long run of one byte, stays within the bound,
// whole and fed one byte at a time.
TEST(Deflate, inflates_a_maximally_compressed_run) {
  std::string data;
  data.resize(50'000'000, 'a');
  const std::string stream = deflate(data, Format::zlib);
  EXPECT_EQ(inflate(stream, Format::zlib).data, data);

  Inflater inflater(Format::zlib);
  std::string output;
  std::size_t consumed = 0;
  while (!inflater.finished() && consumed < stream.size()) {
    const Inflater::Step step = inflater.inflate(stream.substr(consumed, 1));
    output += step.output;
    consumed += step.consumed;
  }
  EXPECT_TRUE(inflater.finished());
  EXPECT_EQ(output.size(), data.size());
  EXPECT_EQ(output, data);
}

TEST(Deflate, inflates_in_pieces) {
  const std::string data = text(50'000) + pseudo_random(50'000);
  for (const Format format : {Format::raw, Format::zlib}) {
    const std::string stream = deflate(data, format) + "tail";
    Inflater inflater(format);
    std::string output;
    std::size_t consumed = 0;
    // One byte at a time: every state boundary, the zlib header included.
    while (!inflater.finished() && consumed < stream.size()) {
      const Inflater::Step step = inflater.inflate(stream.substr(consumed, 1));
      output += step.output;
      consumed += step.consumed;
    }
    EXPECT_TRUE(inflater.finished());
    EXPECT_EQ(output, data);
    const std::size_t trailer = format == Format::zlib ? 4 : 0;
    EXPECT_EQ(stream.size() - consumed, 4 + trailer);
  }
}

TEST(Deflate, deflates_in_pieces) {
  const std::string data = text(300'000);
  Deflater deflater(Format::zlib);
  std::string stream;
  for (std::size_t i = 0; i < data.size(); i += 7'000) {
    stream += deflater.deflate(std::string_view(data).substr(i, 7'000));
  }
  stream += deflater.finish();
  EXPECT_EQ(inflate(stream, Format::zlib).data, data);
  EXPECT_THROW((void)deflater.deflate("more"), std::logic_error);
}

TEST(DeflateStream, inflates_a_stream) {
  const std::string data = text(200'000) + pseudo_random(100'000);
  auto source = std::make_unique<std::istringstream>(
      deflate(data, Format::zlib) + "tail");
  InflatingIstream in(std::move(source), Format::zlib);
  const std::string result((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
  EXPECT_EQ(result, data);
}

TEST(DeflateStream, rejects_a_truncated_stream) {
  const std::string stream = deflate(text(100'000), Format::raw);
  InflatingIstream in(
      std::make_unique<std::istringstream>(stream.substr(0, stream.size() / 2)),
      Format::raw);
  in.exceptions(std::ios::badbit);
  EXPECT_THROW((std::string((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>())),
               std::exception);
}

TEST(DeflateStream, deflates_into_a_stream) {
  const std::string data = text(200'000) + pseudo_random(100'000);
  std::ostringstream sink;
  DeflatingOstream out(sink, Format::raw);
  for (std::size_t i = 0; i < data.size(); i += 999) {
    out << std::string_view(data).substr(i, 999);
  }
  out.put('!');
  out.finish();
  EXPECT_EQ(inflate(sink.str(), Format::raw).data, data + "!");
}

TEST(DeflateStream, refuses_input_and_another_finish_after_finishing) {
  std::ostringstream sink;
  DeflatingOstream out(sink, Format::raw);
  out << "done";
  out.finish();
  EXPECT_THROW(out.finish(), std::logic_error);
  out.exceptions(std::ios::badbit);
  EXPECT_THROW(out.put('!'), std::logic_error);
  EXPECT_EQ(inflate(sink.str(), Format::raw).data, "done");
}
