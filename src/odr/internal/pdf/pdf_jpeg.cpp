#include <odr/internal/pdf/pdf_jpeg.hpp>

#include <odr/internal/util/image_util.hpp>

#include <csetjmp>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include <jpeglib.h>

namespace odr::internal {

namespace {

struct ErrorManager {
  jpeg_error_mgr base{};
  std::jmp_buf jump{};
};

// libjpeg's own handler calls `exit`.
[[noreturn]] void error_exit(const j_common_ptr info) {
  std::longjmp(reinterpret_cast<ErrorManager *>(info->err)->jump, 1);
}

void output_message(j_common_ptr /*info*/) {}

/// A header can claim 65500 x 65500 in a few hundred bytes, and libjpeg fills
/// what the data lacks, so the size is capped before anything is allocated.
constexpr std::uint64_t max_pixels = 200'000'000;

/// High enough that re-encoding a photo loses nothing visible.
constexpr int quality = 92;

/// Every local here is trivial, as `longjmp` out of libjpeg demands; what
/// outlives an error is in the caller.
bool decode(jpeg_decompress_struct &info, ErrorManager &error,
            const std::string_view data,
            const std::optional<bool> color_transform, pdf::JpegImage &out) {
  if (setjmp(error.jump) != 0) {
    return false;
  }
  jpeg_create_decompress(&info);
  jpeg_mem_src(&info, reinterpret_cast<const unsigned char *>(data.data()),
               static_cast<unsigned long>(data.size()));
  if (jpeg_read_header(&info, TRUE) != JPEG_HEADER_OK ||
      static_cast<std::uint64_t>(info.image_width) * info.image_height >
          max_pixels) {
    return false;
  }
  // the marker wins over `/ColorTransform` (ISO 32000-1 table 13)
  const std::optional<bool> transform =
      info.saw_Adobe_marker ? std::nullopt : color_transform;
  switch (info.num_components) {
  case 1:
    info.out_color_space = JCS_GRAYSCALE;
    break;
  case 3:
    if (transform.has_value()) {
      info.jpeg_color_space = *transform ? JCS_YCbCr : JCS_RGB;
    }
    info.out_color_space = JCS_RGB;
    break;
  case 4:
    if (transform.has_value()) {
      info.jpeg_color_space = *transform ? JCS_YCCK : JCS_CMYK;
    }
    info.out_color_space = JCS_CMYK;
    break;
  default:
    return false;
  }
  jpeg_start_decompress(&info);
  out.width = static_cast<std::int32_t>(info.output_width);
  out.height = static_cast<std::int32_t>(info.output_height);
  out.components = info.output_components;
  const std::optional<std::size_t> size = util::image::buffer_size(
      out.width, out.height, static_cast<std::size_t>(out.components));
  if (!size.has_value()) {
    return false;
  }
  out.samples.resize(*size);
  const std::size_t row_bytes =
      static_cast<std::size_t>(out.width) * out.components;
  while (info.output_scanline < info.output_height) {
    JSAMPROW row = reinterpret_cast<JSAMPROW>(out.samples.data()) +
                   info.output_scanline * row_bytes;
    jpeg_read_scanlines(&info, &row, 1);
  }
  jpeg_finish_decompress(&info);
  return true;
}

/// As `decode`: trivial locals only. @p buffer is libjpeg's to allocate and
/// the caller's to free, error or not.
bool encode(jpeg_compress_struct &info, ErrorManager &error,
            const std::string_view rgb, const std::int32_t width,
            const std::int32_t height, unsigned char *&buffer,
            unsigned long &size) {
  if (setjmp(error.jump) != 0) {
    return false;
  }
  jpeg_create_compress(&info);
  jpeg_mem_dest(&info, &buffer, &size);
  info.image_width = static_cast<JDIMENSION>(width);
  info.image_height = static_cast<JDIMENSION>(height);
  info.input_components = 3;
  info.in_color_space = JCS_RGB;
  jpeg_set_defaults(&info);
  jpeg_set_quality(&info, quality, TRUE);
  jpeg_start_compress(&info, TRUE);
  const std::size_t row_bytes = static_cast<std::size_t>(width) * 3;
  while (info.next_scanline < info.image_height) {
    // libjpeg's API takes rows as mutable but only reads them
    JSAMPROW row =
        const_cast<JSAMPROW>(reinterpret_cast<const JSAMPLE *>(rgb.data()) +
                             info.next_scanline * row_bytes);
    jpeg_write_scanlines(&info, &row, 1);
  }
  jpeg_finish_compress(&info);
  return true;
}

} // namespace

std::optional<pdf::JpegImage>
pdf::decode_jpeg(const std::string_view data,
                 const std::optional<bool> color_transform) {
  if (data.empty()) {
    return std::nullopt;
  }
  jpeg_decompress_struct info{};
  ErrorManager error;
  info.err = jpeg_std_error(&error.base);
  error.base.error_exit = error_exit;
  error.base.output_message = output_message;
  const std::unique_ptr<jpeg_decompress_struct,
                        decltype(&jpeg_destroy_decompress)>
      cleanup(&info, &jpeg_destroy_decompress);
  JpegImage result;
  const bool decoded = decode(info, error, data, color_transform, result);
  if (!decoded) {
    return std::nullopt;
  }
  return result;
}

std::string pdf::encode_jpeg(const std::string_view rgb,
                             const std::int32_t width,
                             const std::int32_t height) {
  const std::optional<std::size_t> expected =
      width > 0 && height > 0 ? util::image::buffer_size(width, height, 3)
                              : std::nullopt;
  if (!expected.has_value() || rgb.size() < *expected) {
    return {};
  }
  jpeg_compress_struct info{};
  ErrorManager error;
  info.err = jpeg_std_error(&error.base);
  error.base.error_exit = error_exit;
  error.base.output_message = output_message;
  unsigned char *buffer = nullptr;
  unsigned long size = 0;
  const bool encoded = encode(info, error, rgb, width, height, buffer, size);
  jpeg_destroy_compress(&info);
  const std::unique_ptr<unsigned char, decltype(&std::free)> owned(buffer,
                                                                   &std::free);
  if (!encoded || buffer == nullptr) {
    return {};
  }
  return {reinterpret_cast<const char *>(buffer), size};
}

} // namespace odr::internal
