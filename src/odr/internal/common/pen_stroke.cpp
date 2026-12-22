#include <odr/internal/common/pen_stroke.hpp>

#include <algorithm>
#include <cmath>

namespace odr {

internal::StrokeOutline
internal::stroke_outline(const std::span<const double> points,
                         const double scale) {
  StrokeOutline result;
  for (std::size_t i = 0; i + 1 < points.size(); i += 2) {
    result.points.emplace_back(std::llround(points[i] * scale),
                               std::llround(points[i + 1] * scale));
  }
  // a browser lays a smaller box out as empty, and draws nothing in it
  const std::int64_t least =
      std::max<std::int64_t>(std::llround(scale / 10), 1);
  if (result.points.size() == 1) {
    const auto [x, y] = result.points.front();
    result.points.emplace_back(x + least, y);
  }
  const auto [left, right] = std::ranges::minmax(
      result.points, {}, &std::pair<std::int64_t, std::int64_t>::first);
  const auto [top, bottom] = std::ranges::minmax(
      result.points, {}, &std::pair<std::int64_t, std::int64_t>::second);
  result.x = left.first;
  result.y = top.second;
  result.width = std::max(right.first - left.first, least);
  result.height = std::max(bottom.second - top.second, least);
  for (auto &[x, y] : result.points) {
    x -= result.x;
    y -= result.y;
  }
  return result;
}

} // namespace odr
