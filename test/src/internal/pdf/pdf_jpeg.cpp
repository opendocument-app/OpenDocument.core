#include <odr/internal/pdf/pdf_color.hpp>
#include <odr/internal/pdf/pdf_image.hpp>
#include <odr/internal/pdf/pdf_jpeg.hpp>
#include <odr/internal/pdf/pdf_object.hpp>

#include <array>
#include <cstddef>
#include <memory>
#include <string>

#include <gtest/gtest.h>

using namespace odr::internal::pdf;

namespace {

/// 8x8, every pixel stored as C=255 M=0 Y=0 K=0, with an Adobe marker.
std::string cmyk_jpeg() {
  return {
      "\xff\xd8\xff\xee\x00\x0e\x41\x64\x6f\x62\x65\x00\x64\x00\x00\x00\x00\x00"
      "\xff\xdb\x00\x43\x00\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
      "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
      "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
      "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\xff\xc0\x00"
      "\x14\x08\x00\x08\x00\x08\x04\x43\x11\x00\x4d\x11\x00\x59\x11\x00\x4b\x11"
      "\x00\xff\xc4\x00\x15\x00\x01\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
      "\x00\x00\x00\x00\x0b\x0a\xff\xc4\x00\x14\x10\x01\x00\x00\x00\x00\x00\x00"
      "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\xff\xda\x00\x0e\x04\x43\x00\x4d"
      "\x00\x59\x00\x4b\x00\x00\x3f\x00\xbf\x81\xff\x00\x8f\xfc\x7f\xef\xff"
      "\xd9",
      180};
}

/// 8x8, every pixel grey 50.
std::string gray_jpeg() {
  return {
      "\xff\xd8\xff\xe0\x00\x10\x4a\x46\x49\x46\x00\x01\x01\x00\x00\x01\x00\x01"
      "\x00\x00\xff\xdb\x00\x43\x00\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
      "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
      "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
      "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\xff"
      "\xc0\x00\x0b\x08\x00\x08\x00\x08\x01\x01\x11\x00\xff\xc4\x00\x14\x00\x01"
      "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x0a\xff\xc4"
      "\x00\x14\x10\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
      "\x00\x00\xff\xda\x00\x08\x01\x01\x00\x00\x3f\x00\x31\xef\xff\xd9",
      160};
}

ColorSpaceDef device(const ColorSpaceKind kind, const std::int32_t components) {
  ColorSpaceDef def;
  def.kind = kind;
  def.components = components;
  return def;
}

Object dct_decode() { return Object(Name("DCTDecode")); }

/// The first pixel of a JPEG `encode_image` wrote, as RGB.
std::string first_rgb(const EncodedImage &encoded) {
  EXPECT_EQ(encoded.mime, "image/jpeg");
  const auto image = decode_jpeg(encoded.data, std::nullopt);
  if (!image.has_value() || image->components != 3) {
    ADD_FAILURE() << "not an RGB JPEG";
    return {};
  }
  return image->samples.substr(0, 3);
}

int channel(const std::string &rgb, const std::size_t c) {
  return c < rgb.size() ? static_cast<unsigned char>(rgb[c]) : -1;
}

} // namespace

TEST(PdfJpeg, cmyk_reads_as_stored) {
  const auto image = decode_jpeg(cmyk_jpeg(), std::nullopt);

  ASSERT_TRUE(image.has_value());
  EXPECT_EQ(image->width, 8);
  EXPECT_EQ(image->height, 8);
  ASSERT_EQ(image->components, 4);
  EXPECT_EQ(image->samples.substr(0, 4), std::string("\xff\x00\x00\x00", 4));
}

TEST(PdfJpeg, rejects_what_is_no_jpeg) {
  EXPECT_FALSE(decode_jpeg("not a jpeg", std::nullopt).has_value());
  EXPECT_FALSE(
      decode_jpeg(cmyk_jpeg().substr(0, 60), std::nullopt).has_value());
}

// A header that claims 65500 x 65500 is refused before its samples are
// allocated.
TEST(PdfJpeg, rejects_a_huge_image) {
  std::string huge = cmyk_jpeg();
  const std::size_t sof = huge.find("\xff\xc0");
  ASSERT_NE(sof, std::string::npos);
  huge.replace(sof + 5, 4, "\xff\xdc\xff\xdc");
  EXPECT_FALSE(decode_jpeg(huge, std::nullopt).has_value());
}

// A browser would read the samples as inverted Adobe CMYK and paint red.
TEST(PdfJpeg, a_cmyk_image_is_drawn_as_its_samples_say) {
  const ColorSpaceDef cmyk = device(ColorSpaceKind::device_cmyk, 4);

  const auto encoded =
      encode_image(cmyk_jpeg(), dct_decode(), Object(), 8, 8, 8, &cmyk, {});

  ASSERT_TRUE(encoded.has_value());
  const std::string rgb = first_rgb(*encoded);
  EXPECT_LT(channel(rgb, 0), 64);
  EXPECT_GT(channel(rgb, 2), 192);
}

TEST(PdfJpeg, a_gray_image_passes_through) {
  const ColorSpaceDef gray = device(ColorSpaceKind::device_gray, 1);

  const auto encoded =
      encode_image(gray_jpeg(), dct_decode(), Object(), 8, 8, 8, &gray, {});

  ASSERT_TRUE(encoded.has_value());
  EXPECT_EQ(encoded->mime, "image/jpeg");
  EXPECT_EQ(encoded->data, gray_jpeg());
}

// An Indexed JPEG's sample is its palette index.
TEST(PdfJpeg, an_indexed_image_looks_up_its_palette) {
  ColorSpaceDef indexed = device(ColorSpaceKind::indexed, 1);
  indexed.base =
      std::make_shared<ColorSpaceDef>(device(ColorSpaceKind::device_rgb, 3));
  indexed.hival = 255;
  indexed.lookup.assign(std::size_t{256} * 3, '\0');
  indexed.lookup[std::size_t{50} * 3 + 2] = '\xff';

  const auto encoded =
      encode_image(gray_jpeg(), dct_decode(), Object(), 8, 8, 8, &indexed, {});

  ASSERT_TRUE(encoded.has_value());
  const std::string rgb = first_rgb(*encoded);
  EXPECT_LT(channel(rgb, 0), 64);
  EXPECT_GT(channel(rgb, 2), 192);
}

TEST(PdfJpeg, an_inverting_decode_array_applies) {
  const ColorSpaceDef gray = device(ColorSpaceKind::device_gray, 1);
  const std::array<double, 2> decode{1, 0};

  const auto encoded =
      encode_image(gray_jpeg(), dct_decode(), Object(), 8, 8, 8, &gray, decode);

  ASSERT_TRUE(encoded.has_value());
  const std::string rgb = first_rgb(*encoded);
  for (std::size_t c = 0; c < 3; ++c) {
    EXPECT_NEAR(channel(rgb, c), 205, 2);
  }
}

TEST(PdfJpeg, the_adobe_marker_wins_over_color_transform) {
  const auto image = decode_jpeg(cmyk_jpeg(), 1);
  ASSERT_TRUE(image.has_value());
  EXPECT_EQ(image->samples.substr(0, 4), std::string("\xff\x00\x00\x00", 4));
}
