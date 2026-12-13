#pragma once

#include <odr/style.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace odr::internal {

/// @p format as the page and the ops spell it, `letter_lower`.
const char *list_number_format_name(ListNumberFormat format);
/// The format @p name spells, none where it spells no format.
std::optional<ListNumberFormat> parse_list_number_format(std::string_view name);

/// A resolved list item label.
struct ListMarker final {
  std::string text;
  std::optional<std::uint32_t> number;
  std::optional<ListCount> count;
};

std::string format_list_number(ListNumberFormat format, std::uint32_t number);

/// The bullet @p text, set in @p font_family (empty if unknown), in Unicode,
/// or the default for @p level (counted from 0) where it would show wrong.
std::string resolve_bullet(const std::string &text, std::uint32_t level,
                           std::string_view font_family = {});

/// The counters of one list, indexed by level.
class ListCounter final {
public:
  /// Advances `level` (counted from 0), resets the levels below it, and expands
  /// that level's label against the resulting counters.
  std::string advance(std::uint32_t level, const ListLevel &list_level);

  /// The counter `advance` last produced for `level`.
  [[nodiscard]] std::uint32_t number(std::uint32_t level) const;

  void restart(std::uint32_t level, std::uint32_t number);

  [[nodiscard]] bool is_open(std::uint32_t level) const;

  /// Opens `level` at its start, unless it is open already, without counting
  /// an item on it.
  void start(std::uint32_t level, const ListLevel &list_level);

private:
  std::vector<std::optional<std::uint32_t>> m_numbers;
  std::vector<ListNumberFormat> m_formats;

  void grow_(std::uint32_t level);
};

} // namespace odr::internal
