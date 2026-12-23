#include <odr/style.hpp>

#include <odr/exceptions.hpp>

#include <utility>

namespace odr {

namespace {

template <typename T>
void override_if_set(std::optional<T> &property,
                     const std::optional<T> &other) {
  if (other.has_value()) {
    property = other;
  }
}

} // namespace

Color Color::from_rgb(const std::uint32_t rgb) {
  return {static_cast<std::uint8_t>(rgb >> 16),
          static_cast<std::uint8_t>(rgb >> 8),
          static_cast<std::uint8_t>(rgb >> 0)};
}

Color Color::from_argb(const std::uint32_t argb) {
  return {static_cast<std::uint8_t>(argb >> 16),
          static_cast<std::uint8_t>(argb >> 8),
          static_cast<std::uint8_t>(argb >> 0),
          static_cast<std::uint8_t>(argb >> 24)};
}

Color::Color() = default;

Color::Color(const std::uint8_t red, const std::uint8_t green,
             const std::uint8_t blue)
    : red{red}, green{green}, blue{blue} {}

Color::Color(const std::uint8_t red, const std::uint8_t green,
             const std::uint8_t blue, const std::uint8_t alpha)
    : red{red}, green{green}, blue{blue}, alpha{alpha} {}

std::uint32_t Color::rgb() const {
  return static_cast<std::uint32_t>(red) << 16 |
         static_cast<std::uint32_t>(green) << 8 |
         static_cast<std::uint32_t>(blue);
}

std::uint32_t Color::argb() const {
  // `alpha` promotes to `int`, so it has to be widened before the shift
  return static_cast<std::uint32_t>(alpha) << 24 | rgb();
}

void TextStyle::override(const TextStyle &other) {
  override_if_set(font_name, other.font_name);
  override_if_set(font_size, other.font_size);
  override_if_set(font_weight, other.font_weight);
  override_if_set(font_style, other.font_style);
  override_if_set(font_underline, other.font_underline);
  override_if_set(font_line_through, other.font_line_through);
  override_if_set(font_shadow, other.font_shadow);
  override_if_set(font_color, other.font_color);
  override_if_set(background_color, other.background_color);
  override_if_set(font_position, other.font_position);
  override_if_set(hidden, other.hidden);
}

void ParagraphStyle::override(const ParagraphStyle &other) {
  override_if_set(text_align, other.text_align);
  override_if_set(direction, other.direction);
  margin.override(other.margin);
  override_if_set(line_height, other.line_height);
  override_if_set(text_indent, other.text_indent);
  override_if_set(break_before, other.break_before);
  override_if_set(break_after, other.break_after);
}

void TableStyle::override(const TableStyle &other) {
  override_if_set(width, other.width);
  override_if_set(layout, other.layout);
  border.override(other.border);
  override_if_set(border_inside_horizontal, other.border_inside_horizontal);
  override_if_set(border_inside_vertical, other.border_inside_vertical);
}

void TableColumnStyle::override(const TableColumnStyle &other) {
  override_if_set(width, other.width);
}

void TableRowStyle::override(const TableRowStyle &other) {
  override_if_set(height, other.height);
}

void TableCellStyle::override(const TableCellStyle &other) {
  override_if_set(horizontal_align, other.horizontal_align);
  override_if_set(vertical_align, other.vertical_align);
  override_if_set(background_color, other.background_color);
  padding.override(other.padding);
  border.override(other.border);
  override_if_set(text_rotation, other.text_rotation);
  override_if_set(wrap_text, other.wrap_text);
}

void GraphicStyle::override(const GraphicStyle &other) {
  override_if_set(stroke_width, other.stroke_width);
  override_if_set(stroke_color, other.stroke_color);
  override_if_set(stroke_cap, other.stroke_cap);
  override_if_set(fill_color, other.fill_color);
  if (other.fill_color.has_value() || other.fill_gradient.has_value() ||
      other.fill_hatch.has_value() || other.fill_bitmap.has_value()) {
    fill_gradient = other.fill_gradient;
    fill_hatch = other.fill_hatch;
    fill_bitmap = other.fill_bitmap;
  }
  shadow = other.shadow;
  override_if_set(vertical_align, other.vertical_align);
  override_if_set(text_wrap, other.text_wrap);
  override_if_set(horizontal_position, other.horizontal_position);
}

ListLevel::ListLevel(const ListNumberFormat format, std::string label,
                     const std::uint32_t start)
    : m_format{format}, m_label{std::move(label)}, m_start{start} {}

ListLevel ListLevel::with_start(const std::uint32_t start) const {
  ListLevel result = *this;
  result.m_start = start;
  return result;
}

ListNumberFormat ListLevel::format() const noexcept { return m_format; }

const std::string &ListLevel::label() const noexcept { return m_label; }

std::uint32_t ListLevel::start() const noexcept { return m_start; }

ListCount::ListCount(std::string counter, const std::uint32_t level,
                     ListLevel definition, std::vector<ListLevel> above)
    : m_counter{std::move(counter)}, m_level{level},
      m_definition{std::move(definition)}, m_above{std::move(above)} {}

ListCount ListCount::with_restart() const {
  ListCount result = *this;
  result.m_restarts = true;
  return result;
}

const std::string &ListCount::counter() const noexcept { return m_counter; }

std::uint32_t ListCount::level() const noexcept { return m_level; }

const ListLevel &ListCount::definition() const noexcept { return m_definition; }

bool ListCount::restarts() const noexcept { return m_restarts; }

const std::vector<ListLevel> &ListCount::above() const noexcept {
  return m_above;
}

ListDefinition::ListDefinition(std::string style, std::vector<ListLevel> levels)
    : m_style{std::move(style)}, m_levels{std::move(levels)} {}

ListDefinition ListDefinition::with_family(std::string family) const {
  ListDefinition result = *this;
  result.m_family = std::move(family);
  return result;
}

ListDefinition ListDefinition::without_restarts() const {
  ListDefinition result = *this;
  result.m_can_restart = false;
  return result;
}

ListDefinition ListDefinition::of_headings() const {
  ListDefinition result = *this;
  result.m_numbers_headings = true;
  return result;
}

ListDefinition ListDefinition::with_indent(const Measure indent) const {
  ListDefinition result = *this;
  result.m_indent = indent;
  return result;
}

const std::string &ListDefinition::style() const noexcept { return m_style; }

bool ListDefinition::has_family() const noexcept {
  return m_family.has_value();
}

const std::string &ListDefinition::family() const {
  if (!m_family.has_value()) {
    throw ValueNotStated();
  }
  return *m_family;
}

const std::vector<ListLevel> &ListDefinition::levels() const noexcept {
  return m_levels;
}

bool ListDefinition::can_restart() const noexcept { return m_can_restart; }

bool ListDefinition::numbers_headings() const noexcept {
  return m_numbers_headings;
}

bool ListDefinition::has_indent() const noexcept {
  return m_indent.has_value();
}

Measure ListDefinition::indent() const {
  if (!m_indent.has_value()) {
    throw ValueNotStated();
  }
  return *m_indent;
}

} // namespace odr
