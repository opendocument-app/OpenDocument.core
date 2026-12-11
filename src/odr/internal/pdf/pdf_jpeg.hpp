#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace odr::internal::pdf {

/// A JPEG decoded to 8-bit interleaved samples, as its components are stored:
/// an Adobe CMYK image is not inverted.
struct JpegImage {
  std::int32_t width{0};
  std::int32_t height{0};
  std::int32_t components{0};
  std::string samples; ///< `components` bytes per pixel, row-major
};

/// Decode a `DCTDecode` payload (ISO 32000-1 7.4.8). @p color_transform is
/// the filter's `/ColorTransform`, nullopt for the codestream's own choice.
/// `nullopt` for data libjpeg rejects or a component count other than 1, 3
/// or 4.
std::optional<JpegImage> decode_jpeg(std::string_view data,
                                     std::optional<bool> color_transform);

/// @p rgb, three bytes a pixel, as a baseline JPEG; empty if libjpeg fails.
std::string encode_jpeg(std::string_view rgb, std::int32_t width,
                        std::int32_t height);

} // namespace odr::internal::pdf
