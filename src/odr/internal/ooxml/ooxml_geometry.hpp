#pragma once

#include <cstdint>
#include <optional>

#include <pugixml.hpp>

namespace odr {
struct DrawingPath;
} // namespace odr

namespace odr::internal::abstract {
struct NewStroke;
} // namespace odr::internal::abstract

namespace odr::internal {
struct StrokeOutline;
} // namespace odr::internal

namespace odr::internal::ooxml {

/// EMUs per point.
inline constexpr double emus_per_point = 12700;

/// The outline of @p geometry, an `a:custGeom` ([ECMA-376] 20.1.9.8), in the
/// box of @p transform, its `a:xfrm`, in EMUs and flipped as that says.
/// Nothing where it names a guide or draws an arc.
[[nodiscard]] std::optional<DrawingPath>
read_custom_geometry(pugi::xml_node geometry, pugi::xml_node transform);

/// Appends to @p shape_properties an `a:xfrm` at @p x and @p y and @p width by
/// @p height EMUs.
void write_transform(pugi::xml_node shape_properties, std::int64_t x,
                     std::int64_t y, std::int64_t width, std::int64_t height);

/// Appends the `a:custGeom`, fill and `a:ln` of @p stroke, drawn as
/// @p outline in EMUs, to @p shape_properties, which hold its `a:xfrm`.
void write_stroke(pugi::xml_node shape_properties, const StrokeOutline &outline,
                  const abstract::NewStroke &stroke);

} // namespace odr::internal::ooxml
