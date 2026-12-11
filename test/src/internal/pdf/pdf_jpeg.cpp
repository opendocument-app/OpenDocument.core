#include <odr/internal/pdf/pdf_color.hpp>
#include <odr/internal/pdf/pdf_image.hpp>
#include <odr/internal/pdf/pdf_jpeg.hpp>
#include <odr/internal/pdf/pdf_object.hpp>

#include <array>
#include <cstddef>
#include <string>

#include <gtest/gtest.h>

using namespace odr::internal::pdf;

namespace {

/// 8x8, every pixel stored as C=255 M=0 Y=0 K=0, with an Adobe marker.
const std::string cmyk_jpeg(
    "\xff\xd8\xff\xee\x00\x0e\x41\x64\x6f\x62\x65\x00\x64\x00\x00\x00\x00\x00"
    "\xff\xdb\x00\x43\x00\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\xff\xc0\x00"
    "\x14\x08\x00\x08\x00\x08\x04\x43\x11\x00\x4d\x11\x00\x59\x11\x00\x4b\x11"
    "\x00\xff\xc4\x00\x15\x00\x01\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x0b\x0a\xff\xc4\x00\x14\x10\x01\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\xff\xda\x00\x0e\x04\x43\x00\x4d"
    "\x00\x59\x00\x4b\x00\x00\x3f\x00\xbf\x81\xff\x00\x8f\xfc\x7f\xef\xff\xd9",
    180);

/// 8x8, every pixel grey 50.
const std::string gray_jpeg(
    "\xff\xd8\xff\xe0\x00\x10\x4a\x46\x49\x46\x00\x01\x01\x00\x00\x01\x00\x01"
    "\x00\x00\xff\xdb\x00\x43\x00\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01"
    "\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\x01\xff"
    "\xc0\x00\x0b\x08\x00\x08\x00\x08\x01\x01\x11\x00\xff\xc4\x00\x14\x00\x01"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x0a\xff\xc4"
    "\x00\x14\x10\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\xff\xda\x00\x08\x01\x01\x00\x00\x3f\x00\x31\xef\xff\xd9",
    160);

ColorSpaceDef device(const ColorSpaceKind kind, const std::int32_t components) {
  ColorSpaceDef def;
  def.kind = kind;
  def.components = components;
  return def;
}

const Object dct_decode{Name("DCTDecode")};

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
  const auto image = decode_jpeg(cmyk_jpeg, std::nullopt);

  ASSERT_TRUE(image.has_value());
  EXPECT_EQ(image->width, 8);
  EXPECT_EQ(image->height, 8);
  ASSERT_EQ(image->components, 4);
  EXPECT_EQ(image->samples.substr(0, 4), std::string("\xff\x00\x00\x00", 4));
}

TEST(PdfJpeg, rejects_what_is_no_jpeg) {
  EXPECT_FALSE(decode_jpeg("not a jpeg", std::nullopt).has_value());
  EXPECT_FALSE(decode_jpeg(cmyk_jpeg.substr(0, 60), std::nullopt).has_value());
}

// A browser would read the samples as inverted Adobe CMYK and paint red.
TEST(PdfJpeg, a_cmyk_image_is_drawn_as_its_samples_say) {
  const ColorSpaceDef cmyk = device(ColorSpaceKind::device_cmyk, 4);

  const auto encoded =
      encode_image(cmyk_jpeg, dct_decode, Object(), 8, 8, 8, &cmyk, {});

  ASSERT_TRUE(encoded.has_value());
  const std::string rgb = first_rgb(*encoded);
  EXPECT_LT(channel(rgb, 0), 64);
  EXPECT_GT(channel(rgb, 2), 192);
}

TEST(PdfJpeg, a_gray_image_passes_through) {
  const ColorSpaceDef gray = device(ColorSpaceKind::device_gray, 1);

  const auto encoded =
      encode_image(gray_jpeg, dct_decode, Object(), 8, 8, 8, &gray, {});

  ASSERT_TRUE(encoded.has_value());
  EXPECT_EQ(encoded->mime, "image/jpeg");
  EXPECT_EQ(encoded->data, gray_jpeg);
}

TEST(PdfJpeg, an_inverting_decode_array_applies) {
  const ColorSpaceDef gray = device(ColorSpaceKind::device_gray, 1);
  const std::array<double, 2> decode{1, 0};

  const auto encoded =
      encode_image(gray_jpeg, dct_decode, Object(), 8, 8, 8, &gray, decode);

  ASSERT_TRUE(encoded.has_value());
  const std::string rgb = first_rgb(*encoded);
  for (std::size_t c = 0; c < 3; ++c) {
    EXPECT_NEAR(channel(rgb, c), 205, 2);
  }
}
