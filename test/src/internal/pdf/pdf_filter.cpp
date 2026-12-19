#include <odr/internal/pdf/pdf_filter.hpp>

#include <odr/internal/deflate/deflate_util.hpp>
#include <odr/internal/pdf/pdf_object.hpp>

#include <array>
#include <stdexcept>
#include <string>
#include <utility>

#include <gtest/gtest.h>

using namespace odr::internal::pdf;

namespace {

Object name(const std::string &string) { return Object(Name(string)); }

Object dictionary(Dictionary::Holder holder) {
  return Object(Dictionary(std::move(holder)));
}

Object array(Array::Holder holder) { return Object(Array(std::move(holder))); }

} // namespace

TEST(PdfFilter, ascii_hex_decode) {
  EXPECT_EQ(ascii_hex_decode("48656C6C6F>"), "Hello");
  EXPECT_EQ(ascii_hex_decode("48 65\n6c6C\t6F >"), "Hello");
  // odd digit count: as if a 0 followed (0x70 = 'p')
  EXPECT_EQ(ascii_hex_decode("48656C6C6F7>"), "Hellop");
  EXPECT_EQ(ascii_hex_decode(">"), "");
  EXPECT_THROW(ascii_hex_decode("4G>"), std::runtime_error);
}

TEST(PdfFilter, ascii85_decode) {
  EXPECT_EQ(ascii85_decode("9jqo^~>"), "Man ");
  EXPECT_EQ(ascii85_decode("9j qo\n^~>"), "Man ");
  // partial group: 2 bytes from 3 characters
  EXPECT_EQ(ascii85_decode("9jn~>"), "Ma");
  // z is shorthand for four zero bytes
  EXPECT_EQ(ascii85_decode("z~>"), std::string(4, '\0'));
  // group value above 2^32 - 1
  EXPECT_THROW(ascii85_decode("uuuuu~>"), std::runtime_error);
  // single leftover character is impossible
  EXPECT_THROW(ascii85_decode("9~>"), std::runtime_error);
  EXPECT_THROW(ascii85_decode("9jzo^~>"), std::runtime_error);
}

TEST(PdfFilter, lzw_decode) {
  // ISO 32000-1 7.4.4.2, Examples 1+2: codes for 45 45 45 45 45 65 45 45 45 66
  const std::string encoded = "\x80\x0B\x60\x50\x22\x0C\x0C\x85\x01";
  EXPECT_EQ(lzw_decode(encoded), "-----A---B");
}

TEST(PdfFilter, lzw_full_dictionary_and_reset) {
  for (const Integer early_change : {Integer{0}, Integer{1}}) {
    SCOPED_TRACE(early_change);
    std::string encoded;
    std::size_t bit = 0;
    const auto append = [&](const std::uint32_t code,
                            const std::uint32_t width) {
      for (std::uint32_t i = width; i > 0; --i, ++bit) {
        if (bit % 8 == 0) {
          encoded.push_back('\0');
        }
        encoded.back() =
            static_cast<char>(static_cast<std::uint8_t>(encoded.back()) |
                              (((code >> (i - 1)) & 1u) << (7 - bit % 8)));
      }
    };
    append(256, 9);
    // Literal codes fill entries 258 through 4095, crossing each width
    // boundary.
    const auto first = static_cast<std::size_t>(255 - early_change);
    for (std::size_t i = 0; i < 3839; ++i) {
      const std::uint32_t width = i < first          ? 9
                                  : i < first + 512  ? 10
                                  : i < first + 1536 ? 11
                                                     : 12;
      append('A', width);
    }
    const std::string full = encoded;
    const std::size_t full_bit = bit;
    // Without a clear code, decoding goes on over the full table.
    append('A', 12);
    append(257, 12);
    EXPECT_EQ(lzw_decode(encoded, early_change), std::string(3840, 'A'));

    encoded = full;
    bit = full_bit;
    append(256, 12);
    append('B', 9);
    append(257, 9);
    EXPECT_EQ(lzw_decode(encoded, early_change), std::string(3839, 'A') + 'B');
  }
}

TEST(PdfFilter, lzw_rejects_invalid_early_change) {
  EXPECT_THROW(lzw_decode("", -1), std::runtime_error);
  EXPECT_THROW(lzw_decode("", 2), std::runtime_error);
}

TEST(PdfFilter, run_length_decode) {
  // copy 3 literal bytes, then repeat 'z' 257-254 = 3 times
  EXPECT_EQ(run_length_decode("\x02"
                              "abc\xFEz\x80"),
            "abczzz");
  EXPECT_EQ(run_length_decode("\x80"), "");
  EXPECT_THROW(run_length_decode("\x05"
                                 "ab"),
               std::runtime_error);
}

TEST(PdfFilter, png_predictor_up) {
  // two rows of four bytes, both tagged Up (2)
  const std::string data("\x02\x01\x01\x01\x01"
                         "\x02\x01\x01\x01\x01",
                         10);
  EXPECT_EQ(apply_predictor(data, 12, 1, 8, 4),
            std::string("\x01\x01\x01\x01\x02\x02\x02\x02", 8));
}

TEST(PdfFilter, png_predictor_sub) {
  const std::string data("\x01\x01\x01\x01\x01", 5);
  EXPECT_EQ(apply_predictor(data, 11, 1, 8, 4),
            std::string("\x01\x02\x03\x04", 4));
}

TEST(PdfFilter, png_predictor_packed_pixel_stride) {
  EXPECT_EQ(apply_predictor(std::string("\x01\x01\x02\x03", 4), 11, 3, 4, 2),
            std::string("\x01\x02\x04", 3));
}

TEST(PdfFilter, predictor_rejects_invalid_dimensions) {
  for (const Integer predictor : {Integer{2}, Integer{12}}) {
    for (const auto dimensions : {std::array<Integer, 3>{0, 8, 1},
                                  {-1, 8, -1},
                                  {1, 8, 0},
                                  {1, 0, 1},
                                  {1, 3, 1},
                                  {1, 32, 1},
                                  {4, 8, (Integer{1} << 62) + 1}}) {
      SCOPED_TRACE(predictor);
      SCOPED_TRACE(::testing::PrintToString(dimensions));
      EXPECT_THROW(apply_predictor("", predictor, dimensions[0], dimensions[1],
                                   dimensions[2]),
                   std::runtime_error);
    }
  }
  EXPECT_THROW(
      apply_predictor(std::string(8, '\0'), 2, (Integer{1} << 62) + 1, 16, 4),
      std::runtime_error);
  EXPECT_THROW(
      apply_predictor(std::string(3, '\0'), 12, 1, 16, (Integer{1} << 60) + 1),
      std::runtime_error);
}

TEST(PdfFilter, png_predictor_paeth) {
  // row 1 unfiltered (None), row 2 Paeth against row 1
  const std::string data("\x00\x0A\x14\x1E\x28"
                         "\x04\x05\x05\x05\x05",
                         10);
  EXPECT_EQ(apply_predictor(data, 14, 1, 8, 4),
            std::string("\x0A\x14\x1E\x28\x0F\x19\x23\x2D", 8));
}

// A short last row decodes as far as it goes; a `/Columns` far wider than the
// data allocates nothing for the columns that are not there.
TEST(PdfFilter, predictor_partial_row) {
  EXPECT_EQ(apply_predictor(std::string("\x00\x01\x02\x03\x04"
                                        "\x02\x01\x01",
                                        8),
                            12, 1, 8, 4),
            std::string("\x01\x02\x03\x04\x02\x03", 6));
  EXPECT_EQ(apply_predictor(std::string("\x02\x01", 2), 12, 1, 8, 4),
            std::string("\x01", 1));
  EXPECT_EQ(apply_predictor(std::string("\x01\x01\x01", 3), 12, 1, 8,
                            Integer{1} << 40),
            std::string("\x01\x02", 2));
  EXPECT_EQ(apply_predictor(std::string("\x01\x01\x01\x01\x05", 5), 2, 1, 8, 2),
            std::string("\x01\x02\x01\x02\x05", 5));
}

TEST(PdfFilter, tiff_predictor) {
  // one row, three colour components, two columns
  const std::string data("\x01\x02\x03\x01\x02\x03", 6);
  EXPECT_EQ(apply_predictor(data, 2, 3, 8, 2),
            std::string("\x01\x02\x03\x02\x04\x06", 6));
}

TEST(PdfFilter, tiff_predictor_packed_components) {
  // Each row starts fresh; unused low bits stay untouched.
  EXPECT_EQ(apply_predictor(std::string("\xEB\xEB", 2), 2, 1, 1, 5),
            std::string("\xB3\xB3", 2));
  // RGB components straddle bytes: (1,2,3), (3,1,2), (0,3,1).
  EXPECT_EQ(apply_predictor(std::string("\x6E\xF6\xFF", 3), 2, 3, 2, 3),
            std::string("\x6F\x63\x7F", 3));
  // Four-bit addition wraps independently of adjacent components.
  EXPECT_EQ(apply_predictor(std::string("\xF2\x1A", 2), 2, 1, 4, 3),
            std::string("\xF1\x2A", 2));
  EXPECT_EQ(apply_predictor("", 2, 1, 2, 3), "");
  // a row shorter than three 4-bit pairs stays as it is
  EXPECT_EQ(apply_predictor("x", 2, 3, 4, 2), "x");
}

TEST(PdfFilter, decode_no_filter) {
  const DecodeResult result = decode(Object(), Object(), "hello");
  EXPECT_EQ(result.data, "hello");
  EXPECT_FALSE(result.stopped_at_filter.has_value());
}

TEST(PdfFilter, decode_flate) {
  std::string deflated = odr::internal::deflate::deflate(
      "hello", odr::internal::deflate::Format::zlib);
  // a short result may stay in the memory of the input
  deflated.shrink_to_fit();
  const DecodeResult result =
      decode(name("FlateDecode"), Object(), std::move(deflated));
  EXPECT_EQ(result.data, "hello");
  EXPECT_LT(result.data.capacity(), std::size_t{1024});
}

// A zlib stream with no final block, as a sync flush leaves it: a non-final
// stored block (RFC 1951 3.2.4) and no Adler-32. Empty and header-only ones
// decode to nothing.
TEST(PdfFilter, decode_flate_ends_early) {
  const std::string stored("\x78\x01\x00\x05\x00\xfa\xff"
                           "hello",
                           12);
  EXPECT_EQ(decode(name("FlateDecode"), Object(), stored).data, "hello");
  EXPECT_EQ(decode(name("FlateDecode"), Object(), "").data, "");
  EXPECT_EQ(decode(name("FlateDecode"), Object(), "\x78").data, "");
  EXPECT_EQ(decode(name("FlateDecode"), Object(), "\x78\x9c").data, "");
}

TEST(PdfFilter, decode_flate_abbreviation) {
  const DecodeResult result =
      decode(name("Fl"), Object(),
             odr::internal::deflate::deflate(
                 "hello", odr::internal::deflate::Format::zlib));
  EXPECT_EQ(result.data, "hello");
}

TEST(PdfFilter, decode_flate_with_png_predictor) {
  // the layout every xref stream uses: Flate around PNG Up rows
  const std::string predicted("\x02\x01\x01\x01\x01"
                              "\x02\x01\x01\x01\x01",
                              10);
  const DecodeResult result =
      decode(name("FlateDecode"),
             dictionary({{"Predictor", Object(Integer(12))},
                         {"Columns", Object(Integer(4))}}),
             odr::internal::deflate::deflate(
                 predicted, odr::internal::deflate::Format::zlib));
  EXPECT_EQ(result.data, std::string("\x01\x01\x01\x01\x02\x02\x02\x02", 8));
}

TEST(PdfFilter, decode_chain) {
  // [ /AHx /RL ]: hex encoding of the run-length example above
  const DecodeResult result =
      decode(array({name("AHx"), name("RL")}), Object(), "02616263FE7A80>");
  EXPECT_EQ(result.data, "abczzz");
}

TEST(PdfFilter, decode_stops_at_image_codec) {
  const Object parms = dictionary({{"ColorTransform", Object(Integer(0))}});
  const DecodeResult result = decode(
      array({name("FlateDecode"), name("DCTDecode")}), array({Object(), parms}),
      odr::internal::deflate::deflate("jpeg payload",
                                      odr::internal::deflate::Format::zlib));
  ASSERT_TRUE(result.stopped_at_filter.has_value());
  EXPECT_EQ(*result.stopped_at_filter, "DCTDecode");
  EXPECT_EQ(result.data, "jpeg payload");
  ASSERT_TRUE(result.stopped_at_parms.is_dictionary());
  EXPECT_EQ(
      result.stopped_at_parms.as_dictionary()["ColorTransform"].as_integer(),
      0);
}

// A Group 4 ring, 16 columns (see the pdf_ccitt tests), inside a Flate
// wrapper and read through its /DecodeParms.
TEST(PdfFilter, decode_ccitt_fax) {
  const std::string g4("\x9b\x16\x8f\xce\x91\x76\xdf\xfb\x62\x95\x8a"
                       "\x93\x54\x2a\x00\x20\x02",
                       17);
  const Object parms = dictionary({{"K", Object(Integer(-1))},
                                   {"Columns", Object(Integer(16))},
                                   {"BlackIs1", Object(Boolean(true))}});
  const DecodeResult result = decode(
      array({name("FlateDecode"), name("CCF")}), array({Object(), parms}),
      odr::internal::deflate::deflate(g4,
                                      odr::internal::deflate::Format::zlib));
  EXPECT_FALSE(result.stopped_at_filter.has_value());
  EXPECT_EQ(result.data, std::string("\x00\x00\x0f\xf0\x18\x18\x33\xcc"
                                     "\x33\xcc\x18\x18\x0f\xf0\x80\x01",
                                     16));
}

TEST(PdfFilter, decode_stops_at_undecodable_ccitt_fax) {
  const DecodeResult result =
      decode(name("CCITTFaxDecode"), Object(), std::string("\x02\xff", 2));
  ASSERT_TRUE(result.stopped_at_filter.has_value());
  EXPECT_EQ(*result.stopped_at_filter, "CCITTFaxDecode");
  EXPECT_EQ(result.data, std::string("\x02\xff", 2));
}

TEST(PdfFilter, terminal_image_codec_identifies_passthrough) {
  // The codec a chain terminates in, recognised without decoding — its last
  // entry when that is an image codec (abbreviations canonicalised).
  EXPECT_EQ(terminal_image_codec(name("DCTDecode")), "DCTDecode");
  EXPECT_EQ(terminal_image_codec(name("DCT")), "DCTDecode");
  EXPECT_EQ(terminal_image_codec(array({name("ASCII85Decode"), name("DCT")})),
            "DCTDecode");
  EXPECT_EQ(terminal_image_codec(name("JPXDecode")), "JPXDecode");
}

TEST(PdfFilter, terminal_image_codec_none_for_decodable_chain) {
  // A chain with no image codec (or none last) decodes fully: no pass-through.
  EXPECT_FALSE(terminal_image_codec(Object()).has_value());
  EXPECT_FALSE(terminal_image_codec(name("FlateDecode")).has_value());
  EXPECT_FALSE(terminal_image_codec(array({})).has_value());
  EXPECT_FALSE(
      terminal_image_codec(array({name("DCTDecode"), name("FlateDecode")}))
          .has_value());
}

TEST(PdfFilter, decode_crypt_identity_passes_through) {
  const DecodeResult result =
      decode(name("Crypt"), dictionary({{"Name", name("Identity")}}), "data");
  EXPECT_EQ(result.data, "data");
}

TEST(PdfFilter, decode_crypt_other_throws) {
  EXPECT_THROW(
      decode(name("Crypt"), dictionary({{"Name", name("StdCF")}}), "data"),
      std::runtime_error);
}

TEST(PdfFilter, decode_unknown_filter_throws) {
  EXPECT_THROW(decode(name("NoSuchDecode"), Object(), "data"),
               std::runtime_error);
}
