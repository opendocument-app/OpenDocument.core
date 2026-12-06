#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace odr::internal {

/// The first of @p candidates that describes a picture: trimmed, not empty,
/// and not the name of an image file, which Word fills in by itself.
std::optional<std::string>
first_image_description(std::span<const std::string_view> candidates);

} // namespace odr::internal
