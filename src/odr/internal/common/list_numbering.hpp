#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace odr::internal {

enum class ListNumberFormat {
  none,
  bullet,
  decimal,
  decimal_zero,
  letter_lower,
  letter_upper,
  roman_lower,
  roman_upper,
};

/// @brief One level of a list style, in the shape ODF and OOXML both lower to.
///
/// `label` is OOXML's `w:lvlText`: literal text in which `%N` stands for the
/// counter of level N, counted from 1. ODF has no such template — its
/// prefix / suffix / `text:display-levels` compose into one, with
/// `level_placeholder` for its ten levels.
struct ListLevel final {
  ListNumberFormat format{ListNumberFormat::none};
  std::string label;
  std::uint32_t start{1};
};

/// In a `ListLevel::label`, this byte and a byte holding N stand for level N.
/// Well formed XML cannot carry it, so a valid `w:lvlText` never contains it.
inline constexpr char level_placeholder = '\x01';

/// How a list item was counted, so that a page can count again after an edit
/// adds or takes away items.
struct ListCount final {
  /// The items that count together; an empty one counts nothing.
  std::string counter;
  std::uint32_t level{0};
  ListLevel definition;
  /// Whether the counter starts again here, at `definition.start`.
  bool restart{false};
  /// The levels above, which ODF opens at their start where no item has.
  std::vector<ListLevel> above;
};

/// A resolved list item label.
struct ListMarker final {
  std::string text;
  std::optional<std::uint32_t> number;
  ListCount count;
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
