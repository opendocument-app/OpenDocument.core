#pragma once

#include <odr/file.hpp>
#include <odr/quantity.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace odr {

/// Collection of font weights.
enum class FontWeight {
  normal,
  bold,
};

/// Collection of font styles.
enum class FontStyle {
  normal,
  italic,
};

/// Collection of vertical font positions (sub/superscript).
enum class FontPosition {
  normal,
  super,
  sub,
};

/// @brief Collection of text alignments.
///
/// @ref TextAlign::start and @ref TextAlign::end name the edge @ref
/// TextDirection decides, as css reads them; the rest name an absolute side.
enum class TextAlign {
  left,
  right,
  center,
  justify,
  start,
  end,
};

/// @brief Collection of base directions a line of text runs in.
///
/// Vertical writing modes have no value here.
enum class TextDirection {
  left_to_right,
  right_to_left,
};

/// Collection of horizontal alignments.
enum class HorizontalAlign {
  left,
  center,
  right,
  /// A cell only: by its value type, as an unstated alignment reads. Only a
  /// write takes it.
  general,
  /// A cell only.
  justify,
};

/// Collection of vertical alignments.
enum class VerticalAlign {
  top,
  middle,
  bottom,
};

/// @brief Collection of manual breaks, as a document sets them; not the
/// automatic ones a layout engine computes.
///
/// @ref BreakType::none is a break turned explicitly off, which an unset
/// @ref ParagraphStyle::break_before is not.
enum class BreakType {
  none,
  page,
  column,
};

/// Collection of print orientations.
enum class PrintOrientation {
  portrait,
  landscape,
};

/// Collection of table layouts.
enum class TableLayout {
  automatic, ///< Columns grow to fit their content.
  fixed,     ///< Columns keep their stated widths; wider content is clipped.
};

/// Collection of text wrapping options.
enum class TextWrap {
  none,
  before,
  after,
  run_through,
};

/// Represents a color.
struct Color final {
  std::uint8_t red{0};
  std::uint8_t green{0};
  std::uint8_t blue{0};
  std::uint8_t alpha{255};

  /// Builds an opaque color from a packed `0xRRGGBB` value.
  static Color from_rgb(std::uint32_t rgb);
  /// Builds a color from a packed `0xAARRGGBB` value.
  static Color from_argb(std::uint32_t argb);

  Color();
  Color(std::uint8_t red, std::uint8_t green, std::uint8_t blue);
  Color(std::uint8_t red, std::uint8_t green, std::uint8_t blue,
        std::uint8_t alpha);

  [[nodiscard]] std::uint32_t rgb() const;
  [[nodiscard]] std::uint32_t argb() const;
};

inline Color operator""_rgb(const unsigned long long rgb) {
  return Color::from_rgb(static_cast<std::uint32_t>(rgb));
}

/// Represents a directional style.
template <typename T> struct DirectionalStyle final {
  std::optional<T> right;
  std::optional<T> top;
  std::optional<T> left;
  std::optional<T> bottom;

  DirectionalStyle() = default;
  explicit DirectionalStyle(const std::optional<T> &all)
      : right{all}, top{all}, left{all}, bottom{all} {}

  void override(const DirectionalStyle &other) {
    if (other.right.has_value()) {
      right = other.right;
    }
    if (other.top.has_value()) {
      top = other.top;
    }
    if (other.left.has_value()) {
      left = other.left;
    }
    if (other.bottom.has_value()) {
      bottom = other.bottom;
    }
  }

  void override(DirectionalStyle &&other) {
    if (other.right.has_value()) {
      right = std::move(other.right);
    }
    if (other.top.has_value()) {
      top = std::move(other.top);
    }
    if (other.left.has_value()) {
      left = std::move(other.left);
    }
    if (other.bottom.has_value()) {
      bottom = std::move(other.bottom);
    }
  }
};

/// Represents a style for text.
struct TextStyle final {
  std::optional<std::string> font_name;
  std::optional<Measure> font_size;
  std::optional<FontWeight> font_weight;
  std::optional<FontStyle> font_style;
  std::optional<bool> font_underline;
  std::optional<bool> font_line_through;
  std::optional<std::string> font_shadow;
  std::optional<Color> font_color; ///< alpha 0 means explicit automatic colour
  std::optional<Color> background_color;
  std::optional<FontPosition> font_position;
  /// Whether the document hides the text; read only, no edit writes it.
  std::optional<bool> hidden;

  void override(const TextStyle &other);
};

/// Represents a style for paragraphs.
struct ParagraphStyle final {
  std::optional<TextAlign> text_align;
  /// The base direction the paragraph's text runs in.
  std::optional<TextDirection> direction;
  DirectionalStyle<Measure> margin;
  std::optional<Measure> line_height;
  std::optional<Measure> text_indent;
  /// A break the author put before or after the paragraph.
  std::optional<BreakType> break_before;
  std::optional<BreakType> break_after;

  void override(const ParagraphStyle &other);
};

/// Represents a style for tables.
struct TableStyle final {
  std::optional<Measure> width;
  std::optional<TableLayout> layout;
  /// The frame around the table, and the rules between its rows and columns.
  /// @note What the table states; the cells are what draws it, through
  /// @ref TableCellStyle::border.
  DirectionalStyle<std::string> border;
  std::optional<std::string> border_inside_horizontal;
  std::optional<std::string> border_inside_vertical;

  void override(const TableStyle &other);
};

/// Represents a style for table columns.
struct TableColumnStyle final {
  std::optional<Measure> width;

  void override(const TableColumnStyle &other);
};

/// Represents a style for table rows.
struct TableRowStyle final {
  std::optional<Measure> height;

  void override(const TableRowStyle &other);
};

/// Represents a style for table cells.
struct TableCellStyle final {
  std::optional<HorizontalAlign> horizontal_align;
  std::optional<VerticalAlign> vertical_align;
  std::optional<Color> background_color;
  DirectionalStyle<Measure> padding;
  DirectionalStyle<std::string> border;
  std::optional<double> text_rotation;
  /// Whether the cell breaks its text into lines. Off in every spreadsheet
  /// format unless the file turns it on.
  std::optional<bool> wrap_text;

  void override(const TableCellStyle &other);
};

/// Collection of gradient shapes.
enum class GradientStyle {
  linear,
  axial,
  radial,
  ellipsoid,
  square,
  rectangular,
};

/// A gradient fill.
struct GradientFill final {
  GradientStyle style{GradientStyle::linear};
  /// The colors with their intensities applied.
  Color start_color;
  Color end_color;
  /// Degrees, counterclockwise. At 0 a linear gradient runs from the start
  /// color at the top to the end color at the bottom.
  double angle{0};
  /// The fraction of the gradient painted in the start color only.
  double border{0};
  /// The center as fractions of the width and height; 0 where unstated, as
  /// in LibreOffice.
  double center_x{0};
  double center_y{0};
};

/// Collection of hatch patterns.
enum class HatchStyle {
  single,  ///< parallel lines
  crossed, ///< the lines and their perpendicular
  triple,  ///< crossed, plus the diagonal between them
};

/// A hatch fill.
struct HatchFill final {
  HatchStyle style{HatchStyle::single};
  Color color;
  /// The distance between two lines.
  Measure distance{0, DynamicUnit()};
  /// Degrees, counterclockwise. At 0 the lines run horizontally.
  double rotation{0};
};

/// How a bitmap fills its area.
enum class BitmapRepeat {
  repeat,    ///< tiled at its own size
  stretch,   ///< scaled to the area
  no_repeat, ///< once, at its own size, in the center
};

/// A bitmap fill.
struct BitmapFill final {
  File file;
  /// Where the document holds the image; empty where it is embedded.
  std::string href;
  BitmapRepeat repeat{BitmapRepeat::repeat};
};

/// The shadow a shape casts.
struct Shadow final {
  Measure offset_x{0, DynamicUnit()};
  Measure offset_y{0, DynamicUnit()};
  /// The color, with the opacity in its alpha.
  Color color;
  Measure blur{0, DynamicUnit()};
};

/// How a line ends.
enum class LineCap {
  butt,
  round,
  square,
};

/// Represents a style for graphics.
struct GraphicStyle final {
  std::optional<Measure> stroke_width;
  /// An alpha of 0 is no stroke, as it is no fill for @ref fill_color. Whether
  /// there is one and its color cascade independently.
  std::optional<Color> stroke_color;
  std::optional<LineCap> stroke_cap;
  /// Also behind a solid hatch. The alpha, 0 or 255, says whether it paints.
  std::optional<Color> fill_color;
  std::optional<VerticalAlign> vertical_align;
  std::optional<TextWrap> text_wrap;
  /// The side a frame sits on; unset where its offset decides instead.
  std::optional<HorizontalAlign> horizontal_position;
  /// Paints over @ref fill_color.
  std::optional<GradientFill> fill_gradient;
  std::optional<HatchFill> fill_hatch;
  std::optional<BitmapFill> fill_bitmap;
  /// Unset where the shape casts none.
  std::optional<Shadow> shadow;

  /// Takes what @p other sets; any fill it sets replaces gradient, hatch and
  /// bitmap. The shadow does not pass down the element tree: it is @p other's,
  /// set or not.
  void override(const GraphicStyle &other);
};

/// Represents a layout for a page.
struct PageLayout final {
  std::optional<Measure> width;
  std::optional<Measure> height;
  std::optional<PrintOrientation> print_orientation;
  DirectionalStyle<Measure> margin;
  /// The ground the page is painted on; unset leaves it to the viewer.
  std::optional<Color> background_color;
  /// The base direction, inherited by paragraphs stating none of their own.
  std::optional<TextDirection> direction;
  /// The least height of the header.
  std::optional<Measure> header_min_height;
  /// The space between the header and the body.
  std::optional<Measure> header_spacing;
  /// The least height of the footer.
  std::optional<Measure> footer_min_height;
  /// The space between the body and the footer.
  std::optional<Measure> footer_spacing;
  /// Whether the footer stands at the foot of its least height, not the head.
  bool footer_at_bottom{false};
};

/// How a list level numbers its items.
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
/// `label` is literal text in which `%N`, N from 1 to 9, stands for the
/// counter of level N, as in OOXML's `w:lvlText`. `level_placeholder` followed
/// by a byte holding N does too, for the ten levels of ODF.
class ListLevel final {
public:
  /// Well formed XML cannot carry it, so a valid `w:lvlText` never does.
  static constexpr char level_placeholder = '\x01';

  /// A level that numbers nothing and has no label.
  ListLevel() = default;
  ListLevel(ListNumberFormat format, std::string label, std::uint32_t start);

  [[nodiscard]] ListLevel with_start(std::uint32_t start) const;

  [[nodiscard]] ListNumberFormat format() const noexcept;
  [[nodiscard]] const std::string &label() const noexcept;
  /// The number the first item on this level counts as.
  [[nodiscard]] std::uint32_t start() const noexcept;

private:
  ListNumberFormat m_format{ListNumberFormat::none};
  std::string m_label;
  std::uint32_t m_start{1};
};

/// How a list item was counted, so that a page can count again after an edit
/// adds or takes away items.
class ListCount final {
public:
  /// Items naming the same @p counter count together; this one on @p level,
  /// counted from 0, as @p definition says, below the levels @p above, which
  /// open at their start where no item has.
  ListCount(std::string counter, std::uint32_t level, ListLevel definition,
            std::vector<ListLevel> above);

  /// A copy whose counter starts again here, at `definition().start()`.
  [[nodiscard]] ListCount with_restart() const;

  [[nodiscard]] const std::string &counter() const noexcept;
  [[nodiscard]] std::uint32_t level() const noexcept;
  [[nodiscard]] const ListLevel &definition() const noexcept;
  [[nodiscard]] bool restarts() const noexcept;
  [[nodiscard]] const std::vector<ListLevel> &above() const noexcept;

private:
  std::string m_counter;
  std::uint32_t m_level{0};
  ListLevel m_definition;
  bool m_restarts{false};
  std::vector<ListLevel> m_above;
};

/// A list style and every level of it, so that a page can mark an item at a
/// level no item of the list showed yet.
class ListDefinition final {
public:
  /// @p style is an ODF list style's name, a docx `w:numId` or a pptx text
  /// body.
  ListDefinition(std::string style, std::vector<ListLevel> levels);

  /// This definition, reaching the lists of @p family as well.
  [[nodiscard]] ListDefinition with_family(std::string family) const;
  /// This definition, of a list no item of which can start the numbering
  /// again.
  [[nodiscard]] ListDefinition without_restarts() const;
  /// This definition, of a list whose items are all headings.
  [[nodiscard]] ListDefinition of_headings() const;
  /// This definition, with every level moved in by @p indent.
  [[nodiscard]] ListDefinition with_indent(Measure indent) const;

  [[nodiscard]] const std::string &style() const noexcept;
  /// Whether a change of a level's label reaches more lists than those of
  /// `style`: in docx, every `w:numId` of one `w:abstractNum`.
  [[nodiscard]] bool has_family() const noexcept;
  /// @throws ValueNotStated where it has none.
  [[nodiscard]] const std::string &family() const;
  /// From level 0.
  [[nodiscard]] const std::vector<ListLevel> &levels() const noexcept;
  /// Whether an item of the list can start the numbering again, as
  /// `Paragraph::set_list_start` does; drawingml cannot say so where a
  /// scheme would count on.
  [[nodiscard]] bool can_restart() const noexcept;
  /// Whether the items of the list are all headings, as docx states them; a new
  /// item next to such a list opens one of its own.
  [[nodiscard]] bool numbers_headings() const noexcept;
  /// Whether every level is moved in, as a `ParagraphList::indent` made it; not
  /// known of any other list.
  [[nodiscard]] bool has_indent() const noexcept;
  /// @throws ValueNotStated where it has none.
  [[nodiscard]] Measure indent() const;

private:
  std::string m_style;
  std::optional<std::string> m_family;
  std::vector<ListLevel> m_levels;
  bool m_can_restart{true};
  bool m_numbers_headings{false};
  std::optional<Measure> m_indent;
};

} // namespace odr
