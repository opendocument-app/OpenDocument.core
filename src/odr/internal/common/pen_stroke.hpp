#pragma once

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace odr::internal {

/// A pen stroke on a grid of whole units: its box, at least a tenth of a point
/// each way, and its points from the box's corner.
struct StrokeOutline final {
  std::int64_t x{0};
  std::int64_t y{0};
  std::int64_t width{1};
  std::int64_t height{1};
  std::vector<std::pair<std::int64_t, std::int64_t>> points;
};

/// The outline of @p points (`x0, y0, x1, y1, ...`, at least one pair) in
/// points, on a grid of @p scale units per point. A single point
/// becomes the shortest line: LibreOffice draws none without a length.
[[nodiscard]] StrokeOutline stroke_outline(std::span<const double> points,
                                           double scale);

} // namespace odr::internal
