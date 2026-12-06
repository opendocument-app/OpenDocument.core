#include <odr/internal/common/image_description.hpp>

#include <odr/internal/util/string_util.hpp>

#include <array>

namespace odr::internal {

namespace {

bool is_image_file_name(const std::string_view text) {
  static constexpr std::array<std::string_view, 19> extensions{
      ".png",  ".jpg",  ".jpeg", ".jpe",  ".jfif", ".gif", ".bmp",
      ".tif",  ".tiff", ".emf",  ".emz",  ".wmf",  ".wmz", ".svg",
      ".svgz", ".webp", ".heic", ".avif", ".ico"};
  const std::string name = util::string::to_lower(text);
  for (const std::string_view extension : extensions) {
    if (name.ends_with(extension)) {
      return true;
    }
  }
  return false;
}

} // namespace

} // namespace odr::internal

namespace odr {

std::optional<std::string> internal::first_image_description(
    const std::span<const std::string_view> candidates) {
  for (const std::string_view candidate : candidates) {
    const std::string_view text = util::string::trim_view(candidate);
    if (!text.empty() && !is_image_file_name(text)) {
      return std::string(text);
    }
  }
  return std::nullopt;
}

} // namespace odr
