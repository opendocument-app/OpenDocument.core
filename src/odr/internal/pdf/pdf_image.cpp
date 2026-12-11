#include <odr/internal/pdf/pdf_image.hpp>

#include <odr/internal/crypto/crypto_util.hpp>
#include <odr/internal/pdf/pdf_color.hpp>
#include <odr/internal/pdf/pdf_filter.hpp>
#include <odr/internal/pdf/pdf_jpeg.hpp>
#include <odr/internal/pdf/pdf_jpx.hpp>
#include <odr/internal/pdf/pdf_object.hpp>
#include <odr/internal/png/png_util.hpp>
#include <odr/internal/util/byte_string.hpp>
#include <odr/internal/util/color_util.hpp>
#include <odr/internal/util/image_util.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

namespace odr::internal::pdf {

namespace {

/// Reads fixed-width big-endian sample values out of a byte buffer, MSB first.
/// Constructed at a row offset; rows are byte-aligned (8.9.5.2). Reads past the
/// end yield zero (lenient for a truncated stream).
class BitReader {
public:
  BitReader(const std::string_view data, const std::size_t byte_offset)
      : m_data{data}, m_byte{byte_offset} {}

  std::uint32_t read(const std::int32_t bits) {
    std::uint32_t value = 0;
    for (std::int32_t i = 0; i < bits; ++i) {
      value = (value << 1) | next_bit();
    }
    return value;
  }

private:
  std::uint32_t next_bit() {
    if (m_byte >= m_data.size()) {
      return 0;
    }
    const std::uint32_t bit =
        (static_cast<std::uint8_t>(m_data[m_byte]) >> (7 - m_bit)) & 1u;
    if (++m_bit == 8) {
      m_bit = 0;
      ++m_byte;
    }
    return bit;
  }

  std::string_view m_data;
  std::size_t m_byte;
  std::int32_t m_bit{0};
};

/// Undo the premultiplication `/SMaskInData 2` declares, leaving the straight
/// colour a PNG carries.
void unpremultiply(std::string &samples, const std::int32_t components,
                   const std::vector<std::uint8_t> &alpha) {
  for (std::size_t pixel = 0; pixel < alpha.size(); ++pixel) {
    const std::uint8_t a = alpha[pixel];
    for (std::int32_t c = 0; c < components; ++c) {
      const std::size_t i = pixel * static_cast<std::size_t>(components) +
                            static_cast<std::size_t>(c);
      if (i >= samples.size()) {
        return;
      }
      const auto value = static_cast<std::uint8_t>(samples[i]);
      samples[i] =
          static_cast<char>(a == 0 ? 0
                                   : util::color::to_byte(std::min(
                                         1.0, value / static_cast<double>(a))));
    }
  }
}

/// A device space of @p components components; `unknown` for another count.
ColorSpaceDef device_space(const std::int32_t components) {
  ColorSpaceDef device;
  device.components = components;
  switch (components) {
  case 1:
    device.kind = ColorSpaceKind::device_gray;
    break;
  case 3:
    device.kind = ColorSpaceKind::device_rgb;
    break;
  case 4:
    device.kind = ColorSpaceKind::device_cmyk;
    break;
  default:
    device.kind = ColorSpaceKind::unknown;
    break;
  }
  return device;
}

/// The `/ColorTransform` of a `DCTDecode` filter's parameters, the last of a
/// filter chain's; nullopt where it is not stated.
std::optional<bool> dct_color_transform(const Object &decode_parms) {
  const Object &parms =
      decode_parms.is_array() && !decode_parms.as_array().empty()
          ? decode_parms.as_array().back()
          : decode_parms;
  if (!parms.is_dictionary()) {
    return std::nullopt;
  }
  const Object &value = parms.as_dictionary().get("ColorTransform");
  if (!value.is_integer()) {
    return std::nullopt;
  }
  return value.as_integer() != 0;
}

/// Whether a browser shows the JPEG as the PDF means it. A browser reads every
/// four-component JPEG as inverted Adobe CMYK, knows no colour space beyond
/// grey and RGB, and ignores `/Decode` and `/ColorTransform`.
bool browser_shows_jpeg(const ColorSpaceDef *color_space,
                        const std::span<const double> decode_array,
                        const Object &decode_parms) {
  if (color_space == nullptr) {
    return true;
  }
  if (dct_color_transform(decode_parms).has_value()) {
    return false;
  }
  for (std::size_t i = 0; i + 1 < decode_array.size(); i += 2) {
    if (decode_array[i] != 0 || decode_array[i + 1] != 1) {
      return false;
    }
  }
  switch (color_space->kind) {
  case ColorSpaceKind::device_gray:
  case ColorSpaceKind::cal_gray:
  case ColorSpaceKind::device_rgb:
  case ColorSpaceKind::cal_rgb:
    return true;
  case ColorSpaceKind::icc_based:
    return color_space->components == 1 || color_space->components == 3;
  default:
    return false;
  }
}

/// @p image's samples in @p space through @p decode, as RGB.
std::string rgb_samples(const JpegImage &image, const ColorSpaceDef &space,
                        const std::span<const double> decode) {
  const auto components = static_cast<std::size_t>(image.components);
  std::vector<std::array<double, 2>> ranges(components);
  for (std::size_t k = 0; k < components; ++k) {
    if (decode.size() >= 2 * (k + 1)) {
      ranges[k] = {decode[2 * k], decode[2 * k + 1]};
    } else if (space.kind == ColorSpaceKind::indexed) {
      // the sample is the palette index (8.6.6.3)
      ranges[k] = {0, 255};
    } else {
      const auto [minimum, maximum] = space.component_range(k);
      ranges[k] = {minimum, maximum};
    }
  }
  const std::size_t pixels = image.samples.size() / components;
  std::string rgb(pixels * 3, '\0');
  std::vector<double> values(components);
  std::string_view previous;
  std::array<char, 3> previous_rgb{};
  for (std::size_t i = 0; i < pixels; ++i) {
    const std::string_view pixel(image.samples.data() + i * components,
                                 components);
    // runs of one colour are common, and `to_rgb` is not cheap
    if (pixel != previous) {
      for (std::size_t k = 0; k < components; ++k) {
        values[k] = std::lerp(ranges[k][0], ranges[k][1],
                              static_cast<std::uint8_t>(pixel[k]) / 255.0);
      }
      const std::array<double, 3> color = space.to_rgb(values);
      for (std::size_t c = 0; c < 3; ++c) {
        previous_rgb[c] = static_cast<char>(util::color::to_byte(color[c]));
      }
      previous = pixel;
    }
    std::copy_n(previous_rgb.begin(), 3, rgb.begin() + i * 3);
  }
  return rgb;
}

/// A decoded JPEG 2000 raster as a PNG, through the image's own colour space
/// when the count matches and a device space of its component count otherwise
/// (ISO 32000-1 8.9.5.1: `/ColorSpace` is optional for `JPXDecode`).
std::optional<EncodedImage>
encode_jpx(const std::string &data, const ColorSpaceDef *color_space,
           const std::span<const std::uint8_t> alpha,
           const std::span<const double> color_key,
           const std::int32_t smask_in_data) {
  std::optional<JpxImage> image = decode_jpx(data);
  if (!image.has_value()) {
    return std::nullopt;
  }
  // Table 89: the codestream's own opacity counts only where the image asks for
  // it, and `2` says the colour is premultiplied by it.
  if (smask_in_data == 0) {
    image->alpha.clear();
  } else if (smask_in_data == 2) {
    unpremultiply(image->samples, image->components, image->alpha);
  }

  const ColorSpaceDef device = device_space(image->components);
  if (device.kind == ColorSpaceKind::unknown) {
    return std::nullopt;
  }
  const ColorSpaceDef &space =
      color_space != nullptr && color_space->components == image->components
          ? *color_space
          : device;

  const std::string png = encode_image_png(
      image->samples, image->width, image->height, 8, space, {},
      alpha.empty() ? std::span<const std::uint8_t>{image->alpha} : alpha,
      color_key);
  if (png.empty()) {
    return std::nullopt;
  }
  return EncodedImage{png, "image/png", {}};
}

/// A space whose red, green and blue each follow only their own component.
bool is_channelwise_rgb(const ColorSpaceDef &space) {
  switch (space.kind) {
  case ColorSpaceKind::device_rgb:
  case ColorSpaceKind::cal_rgb:
    return true;
  case ColorSpaceKind::icc_based:
    return space.components == 3 &&
           (space.alternate == nullptr || is_channelwise_rgb(*space.alternate));
  default:
    return false;
  }
}

} // namespace
} // namespace odr::internal::pdf

namespace odr::internal {

std::optional<std::int32_t> pdf::image_integer(const Object &value,
                                               const std::int32_t fallback) {
  if (value.is_null()) {
    return fallback;
  }
  if (!value.is_integer() || !std::in_range<std::int32_t>(value.as_integer())) {
    return std::nullopt;
  }
  return static_cast<std::int32_t>(value.as_integer());
}

bool pdf::valid_image_bit_depth(const std::int32_t bits) {
  return bits > 0 && bits <= 16 &&
         std::has_single_bit(static_cast<std::uint32_t>(bits));
}

std::string pdf::encode_image_png(const std::string &samples,
                                  const std::int32_t width,
                                  const std::int32_t height,
                                  const std::int32_t bits_per_component,
                                  const ColorSpaceDef &color_space,
                                  const std::span<const double> decode,
                                  const std::span<const std::uint8_t> alpha,
                                  const std::span<const double> color_key) {
  const std::int32_t components = color_space.components;
  if (width <= 0 || height <= 0 || components <= 0 ||
      !valid_image_bit_depth(bits_per_component)) {
    return {};
  }

  const std::uint32_t max_sample =
      (1u << static_cast<std::uint32_t>(bits_per_component)) - 1u;
  const bool indexed = color_space.kind == ColorSpaceKind::indexed;

  const auto row_samples = static_cast<std::uint64_t>(width) * components;
  if (row_samples > (std::numeric_limits<std::uint64_t>::max() - 7) /
                        static_cast<std::uint32_t>(bits_per_component)) {
    return {};
  }
  const auto row_bytes_wide = (row_samples * bits_per_component + 7) / 8;
  if (row_bytes_wide >
      std::string{}.max_size() / static_cast<std::size_t>(height)) {
    return {};
  }
  const auto row_bytes = static_cast<std::size_t>(row_bytes_wide);
  const auto pixel_count = static_cast<std::uint64_t>(width) * height;
  // A colour-key array (8.9.6.4) or an alpha plane (an SMask / stencil /Mask)
  // makes the output RGBA; otherwise it stays the compact 3-byte RGB.
  const bool has_color_key =
      color_key.size() >= 2 * static_cast<std::size_t>(components);
  const bool has_alpha = alpha.size() == pixel_count || has_color_key;
  const std::size_t channels = has_alpha ? 4 : 3;
  const auto output_size = util::image::buffer_size(width, height, channels);
  if (!output_size.has_value()) {
    return {};
  }

  const auto component_value = [&](const std::uint32_t sample,
                                   const std::size_t k) -> double {
    if (decode.size() >= 2 * (k + 1)) {
      const double d_min = decode[2 * k];
      const double d_max = decode[2 * k + 1];
      return std::lerp(d_min, d_max, static_cast<double>(sample) / max_sample);
    }
    if (indexed) {
      // Default Indexed /Decode is [0, 2^bpc-1]: the sample is the palette
      // index, which `to_rgb` looks up directly (8.6.6.3).
      return sample;
    }
    const auto [minimum, maximum] = color_space.component_range(k);
    return std::lerp(minimum, maximum,
                     static_cast<double>(sample) / max_sample);
  };

  if (bits_per_component == 1 && components == 1 && !has_alpha) {
    // The samples are already the rows of a two-colour palette png.
    std::string palette;
    for (const std::uint32_t sample : {0u, 1u}) {
      const std::array<double, 1> value{component_value(sample, 0)};
      const std::array<double, 3> rgb = color_space.to_rgb(value);
      for (const double c : rgb) {
        palette.push_back(static_cast<char>(util::color::to_byte(c)));
      }
    }
    const std::size_t size = row_bytes * static_cast<std::size_t>(height);
    if (samples.size() >= size) {
      return png::write_indexed(samples, width, height, 1, palette);
    }
    std::string padded = samples; // a short stream reads as zero, as below
    padded.resize(size, '\0');
    return png::write_indexed(padded, width, height, 1, palette);
  }

  std::string out;
  out.resize(*output_size);

  // one component of at most 8 bits takes at most 256 values: each is
  // converted once rather than per pixel
  std::vector<std::array<char, 3>> rgb_by_sample;
  if (components == 1 && bits_per_component <= 8) {
    rgb_by_sample.reserve(max_sample + 1);
    for (std::uint32_t sample = 0; sample <= max_sample; ++sample) {
      const std::array<double, 1> value{component_value(sample, 0)};
      const std::array<double, 3> rgb = color_space.to_rgb(value);
      rgb_by_sample.push_back(
          {static_cast<char>(util::color::to_byte(rgb[0])),
           static_cast<char>(util::color::to_byte(rgb[1])),
           static_cast<char>(util::color::to_byte(rgb[2]))});
    }
  }

  // in RGB each channel depends only on its own component: one table each
  std::array<std::vector<char>, 3> channel_by_sample;
  if (rgb_by_sample.empty() && bits_per_component <= 8 &&
      is_channelwise_rgb(color_space)) {
    for (std::size_t k = 0; k < 3; ++k) {
      channel_by_sample[k].reserve(max_sample + 1);
      for (std::uint32_t sample = 0; sample <= max_sample; ++sample) {
        std::array<double, 3> value{};
        value[k] = component_value(sample, k);
        channel_by_sample[k].push_back(static_cast<char>(
            util::color::to_byte(color_space.to_rgb(value)[k])));
      }
    }
  }

  std::vector<double> component_values(static_cast<std::size_t>(components));
  std::vector<std::uint32_t> raw_samples(static_cast<std::size_t>(components));
  std::size_t out_index = 0;
  std::size_t pixel_index = 0;
  for (std::int32_t y = 0; y < height; ++y) {
    BitReader reader(samples, static_cast<std::size_t>(y) * row_bytes);
    for (std::int32_t x = 0; x < width; ++x) {
      if (!rgb_by_sample.empty()) {
        raw_samples[0] = reader.read(bits_per_component);
        const std::array<char, 3> &rgb = rgb_by_sample[raw_samples[0]];
        out[out_index++] = rgb[0];
        out[out_index++] = rgb[1];
        out[out_index++] = rgb[2];
      } else if (!channel_by_sample[0].empty()) {
        for (std::size_t k = 0; k < 3; ++k) {
          raw_samples[k] = reader.read(bits_per_component);
          out[out_index++] = channel_by_sample[k][raw_samples[k]];
        }
      } else {
        for (std::int32_t j = 0; j < components; ++j) {
          const std::uint32_t sample = reader.read(bits_per_component);
          const auto k = static_cast<std::size_t>(j);
          raw_samples[k] = sample;
          component_values[k] = component_value(sample, k);
        }
        const std::array<double, 3> pixel =
            color_space.to_rgb(component_values);
        out[out_index++] = static_cast<char>(util::color::to_byte(pixel[0]));
        out[out_index++] = static_cast<char>(util::color::to_byte(pixel[1]));
        out[out_index++] = static_cast<char>(util::color::to_byte(pixel[2]));
      }
      if (has_alpha) {
        std::uint8_t a =
            alpha.size() == pixel_count ? alpha[pixel_index] : 0xFF;
        if (has_color_key) {
          bool keyed = true;
          for (std::int32_t j = 0; j < components && keyed; ++j) {
            const auto k = static_cast<std::size_t>(j);
            if (raw_samples[k] < color_key[2 * k] ||
                raw_samples[k] > color_key[2 * k + 1]) {
              keyed = false;
            }
          }
          if (keyed) {
            a = 0;
          }
        }
        out[out_index++] = static_cast<char>(a);
      }
      ++pixel_index;
    }
  }

  return png::write(out, width, height, has_alpha ? 4 : 3);
}

std::vector<std::uint8_t> pdf::decode_mask_alpha(
    const std::string &samples, const std::int32_t width,
    const std::int32_t height, const std::int32_t bits_per_component,
    const std::span<const double> decode, const bool stencil,
    const std::int32_t base_width, const std::int32_t base_height) {
  if (width <= 0 || height <= 0 || base_width <= 0 || base_height <= 0 ||
      !valid_image_bit_depth(bits_per_component) ||
      (stencil && bits_per_component != 1)) {
    return {};
  }
  const std::uint32_t max_sample =
      (1u << static_cast<std::uint32_t>(bits_per_component)) - 1u;
  const auto native_size = util::image::buffer_size(width, height);
  const auto output_size = util::image::buffer_size(base_width, base_height);
  const auto row_bytes_wide =
      (static_cast<std::uint64_t>(width) * bits_per_component + 7) / 8;
  if (!native_size.has_value() || !output_size.has_value() ||
      row_bytes_wide >
          std::string{}.max_size() / static_cast<std::size_t>(height)) {
    return {};
  }
  const auto row_bytes = static_cast<std::size_t>(row_bytes_wide);
  // A malformed /Decode falls back to the default [0 1], so the mask stays.
  const bool decodes = decode.size() >= 2 && std::isfinite(decode[0]) &&
                       std::isfinite(decode[1]);
  const double low = decodes ? decode[0] : 0;
  const double high = decodes ? decode[1] : 1;

  // Decode the mask at its native resolution first, then resample.
  std::vector<std::uint8_t> native(*native_size);
  std::size_t i = 0;
  for (std::int32_t y = 0; y < height; ++y) {
    BitReader reader(samples, static_cast<std::size_t>(y) * row_bytes);
    for (std::int32_t x = 0; x < width; ++x) {
      const std::uint32_t sample = reader.read(bits_per_component);
      // ISO 32000-1, 8.9.5.2: map samples through the Decode interval.
      const double value =
          std::lerp(low, high, static_cast<double>(sample) / max_sample);
      if (stencil) {
        // An explicit stencil /Mask: a decoded 1 masks the base pixel out.
        native[i++] = value >= 0.5 ? 0x00 : 0xFF;
      } else {
        // A soft mask: the grey level is the coverage directly.
        native[i++] = util::color::to_byte(value);
      }
    }
  }

  if (width == base_width && height == base_height) {
    return native;
  }
  std::vector<std::uint8_t> out(*output_size);
  std::size_t o = 0;
  for (std::int32_t by = 0; by < base_height; ++by) {
    const auto my = static_cast<std::size_t>(static_cast<std::uint64_t>(by) *
                                             height / base_height);
    for (std::int32_t bx = 0; bx < base_width; ++bx) {
      const auto mx = static_cast<std::size_t>(static_cast<std::uint64_t>(bx) *
                                               width / base_width);
      out[o++] = native[my * width + mx];
    }
  }
  return out;
}

std::string pdf::encode_stencil_png(const std::string &samples,
                                    const std::int32_t width,
                                    const std::int32_t height,
                                    const std::array<double, 3> &color,
                                    const std::span<const double> decode) {
  const auto output_size = util::image::buffer_size(width, height, 4);
  if (!output_size.has_value()) {
    return {};
  }
  // 1 bpc, one component; rows byte-aligned (8.9.5.2).
  const std::size_t row_bytes = (static_cast<std::size_t>(width) + 7) / 8;
  // Default /Decode is [0 1]: a sample of 0 paints, 1 is transparent. A /Decode
  // of [1 0] swaps that — paint when the decoded value rounds to 0.
  const bool invert = decode.size() >= 2 && decode[0] > decode[1];

  const std::uint8_t r = util::color::to_byte(color[0]);
  const std::uint8_t g = util::color::to_byte(color[1]);
  const std::uint8_t b = util::color::to_byte(color[2]);

  std::string rgba;
  rgba.resize(*output_size);
  std::size_t out_index = 0;
  for (std::int32_t y = 0; y < height; ++y) {
    BitReader reader(samples, static_cast<std::size_t>(y) * row_bytes);
    for (std::int32_t x = 0; x < width; ++x) {
      const bool one = reader.read(1) != 0;
      const bool paint = invert ? one : !one;
      rgba[out_index++] = static_cast<char>(r);
      rgba[out_index++] = static_cast<char>(g);
      rgba[out_index++] = static_cast<char>(b);
      rgba[out_index++] = static_cast<char>(paint ? 0xFF : 0x00);
    }
  }
  return png::write(rgba, width, height, 4);
}

std::optional<pdf::EncodedImage> pdf::encode_image(
    std::string raw, const Object &filter, const Object &decode_parms,
    const std::int32_t width, const std::int32_t height,
    const std::int32_t bits_per_component, const ColorSpaceDef *color_space,
    const std::span<const double> decode_array,
    const std::span<const std::uint8_t> alpha,
    const std::span<const double> color_key, const std::int32_t smask_in_data,
    const DecodeOptions &options, const Logger &logger) {
  const std::optional<std::string> terminal = terminal_image_codec(filter);

  if (terminal == "DCTDecode") {
    // A JPEG the browser decodes itself: hand back its bytes undecoded.
    DecodeResult result =
        decode(filter, decode_parms, std::move(raw), {}, logger);
    if (result.stopped_at_filter != "DCTDecode") {
      return std::nullopt;
    }
    if (!browser_shows_jpeg(color_space, decode_array, decode_parms)) {
      const std::optional<JpegImage> jpeg =
          decode_jpeg(result.data, dct_color_transform(decode_parms));
      if (!jpeg.has_value()) {
        return std::nullopt;
      }
      const ColorSpaceDef device = device_space(jpeg->components);
      const ColorSpaceDef &space =
          color_space->components == jpeg->components ? *color_space : device;
      result.data = encode_jpeg(rgb_samples(*jpeg, space, decode_array),
                                jpeg->width, jpeg->height);
      if (result.data.empty()) {
        return std::nullopt;
      }
    }
    EncodedImage image{std::move(result.data), "image/jpeg", {}};
    if (width > 0 && height > 0 &&
        alpha.size() == static_cast<std::size_t>(width) * height) {
      std::string rgba(alpha.size() * 4, '\0');
      for (std::size_t i = 0; i < alpha.size(); ++i) {
        rgba[i * 4 + 3] = static_cast<char>(alpha[i]);
      }
      image.alpha_png = png::write(rgba, width, height, 4);
    }
    return image;
  }
  if (terminal == "JPXDecode") {
    DecodeResult result =
        decode(filter, decode_parms, std::move(raw), {}, logger);
    if (result.stopped_at_filter != "JPXDecode") {
      return std::nullopt;
    }
    return encode_jpx(result.data, color_space, alpha, color_key,
                      smask_in_data);
  }
  // A fully decodable raster: decode, assemble samples and PNG-encode.
  if (color_space == nullptr) {
    return std::nullopt;
  }
  DecodeResult result =
      decode(filter, decode_parms, std::move(raw), options, logger);
  if (result.stopped_at_filter.has_value()) {
    return std::nullopt;
  }
  std::string png =
      encode_image_png(result.data, width, height, bits_per_component,
                       *color_space, decode_array, alpha, color_key);
  if (png.empty()) {
    return std::nullopt;
  }
  return EncodedImage{std::move(png), "image/png", {}};
}

} // namespace odr::internal
