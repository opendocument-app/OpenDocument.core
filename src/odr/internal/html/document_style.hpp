#pragma once

#include <odr/quantity.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace odr {
enum class TextAlign;
enum class TextDirection;
enum class HorizontalAlign;
enum class VerticalAlign;
enum class FontWeight;
enum class FontStyle;
enum class FontPosition;
enum class BreakType;

class Frame;

struct Color;
struct TextStyle;
struct ParagraphStyle;
struct TableStyle;
struct TableColumnStyle;
struct TableRowStyle;
struct TableCellStyle;
struct GraphicStyle;
struct DrawingTransform;
struct PageLayout;
} // namespace odr

namespace odr::internal::html {

/// `nullptr` for a break turned off: the css default already says it.
const char *translate_break(BreakType break_type);
const char *translate_text_align(TextAlign text_align);
const char *translate_text_direction(TextDirection direction);
const char *translate_horizontal_align(HorizontalAlign horizontal_align);
const char *translate_vertical_align(VerticalAlign vertical_align);
const char *translate_font_weight(FontWeight font_weight);
const char *translate_font_style(FontStyle font_style);
const char *translate_font_position(FontPosition font_position);

std::string translate_outer_page_style(const PageLayout &page_layout);
std::string translate_outer_flowing_page_style(const PageLayout &page_layout);
std::string translate_inner_page_style(const PageLayout &page_layout);
std::string translate_page_header_style(const PageLayout &page_layout);
std::string translate_page_footer_style(const PageLayout &page_layout);
/// A bare name is quoted. A generic family follows, unless the value is a
/// list that ends with one already.
std::string translate_font_family(std::string_view font_name);
/// The inherited automatic text colour over a solid background.
std::string translate_automatic_color(const Color &background);
std::string translate_text_style(const TextStyle &text_style);
/// The part of a text style a block may carry: what paints belongs on the run.
std::string translate_block_font_style(const TextStyle &text_style);
/// Ascent and descent of a font over its size, of the tallest script in
/// @p text where that is a notable part of it.
double font_line_height(std::string_view text);
/// Where @p line_height is a percentage, it is of @p font_line_height.
std::string translate_line_height(const Measure &line_height,
                                  double font_line_height);
/// A direction equal to @p base is left unwritten.
std::string translate_paragraph_style(const ParagraphStyle &paragraph_style,
                                      TextDirection base);
std::string translate_table_style(const TableStyle &table_style);
std::string
translate_table_column_style(const TableColumnStyle &table_column_style);
std::string translate_table_row_style(const TableRowStyle &table_row_style);
/// With @p dark_fill a fill also carries `--odr-dark-fill`, the color
/// `document-dark.css` paints the cell with, and `--odr-fill`, the one it
/// hides.
std::string translate_table_cell_style(const TableCellStyle &table_cell_style,
                                       bool dark_fill);
std::string translate_drawing_style(const GraphicStyle &graphic_style);
/// The `background-image` of a gradient or hatch fill; empty for any other.
std::string translate_fill_image(const GraphicStyle &graphic_style,
                                 const std::optional<Measure> &width = {},
                                 const std::optional<Measure> &height = {});
/// The shadow a shape casts: with @p box a box shadow, else a drop shadow of
/// what the element paints. @p transform is the one the element is drawn
/// under, which the offset must not turn with.
std::string translate_shadow(const GraphicStyle &graphic_style, bool box,
                             const std::optional<DrawingTransform> &transform);
/// A css mask that keeps only what @p svg_shape, an svg element in a
/// `preserveAspectRatio="none"` view box @p view_box, covers.
std::string translate_fill_mask(std::string_view view_box,
                                std::string_view svg_shape);
/// Empty for a transform that moves nothing.
std::string
translate_drawing_transform(const std::optional<DrawingTransform> &transform);

std::string translate_frame_properties(const Frame &frame);
/// The absolute box a frame drawing a shape takes, rather than the placement
/// @ref translate_frame_properties gives a plain one.
std::string translate_shape_properties(const Frame &frame);

} // namespace odr::internal::html
