#include <odr/internal/html/document_style.hpp>

#include <odr/document_element.hpp>
#include <odr/style.hpp>

#include <odr/internal/html/common.hpp>
#include <odr/internal/html/font_faces.hpp>
#include <odr/internal/util/number_util.hpp>
#include <odr/internal/util/string_util.hpp>
#include <odr/internal/xml/xml_util.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace odr::internal {

namespace {

/// Whether @p word is in @p family and no letter follows it: "Liberation Mono"
/// and "RobotoMono-Regular", not "Monotype Corsiva".
bool contains_word(const std::string_view family, const std::string_view word) {
  for (std::size_t at = util::string::find_ignore_case(family, word);
       at != std::string_view::npos;
       at = util::string::find_ignore_case(family, word, at + 1)) {
    const std::size_t after = at + word.size();
    if (after == family.size() ||
        !util::string::is_ascii_letter(family[after])) {
      return true;
    }
  }
  return false;
}

const char *generic_font_family(const std::string_view family) {
  static constexpr std::array monospace{
      "mono",   "courier", "consolas",    "lucida console", "menlo",
      "monaco", "cousine", "inconsolata", "source code"};
  static constexpr std::array serif{
      "times",        "georgia",     "cambria",   "garamond",
      "book antiqua", "palatino",    "bookman",   "century schoolbook",
      "constantia",   "baskerville", "thorndale", "tinos",
      "caladea",      "minion",      "didot",     "bodoni"};
  for (const char *name : monospace) {
    if (contains_word(family, name)) {
      return "monospace";
    }
  }
  if (util::string::find_ignore_case(family, "sans") ==
          std::string_view::npos &&
      contains_word(family, "serif")) {
    return "serif";
  }
  for (const char *name : serif) {
    if (util::string::starts_with_ignore_case(family, name)) {
      return "serif";
    }
  }
  return "sans-serif";
}

bool is_generic_font_family(const std::string_view family) {
  static constexpr std::array generic{"serif",   "sans-serif", "monospace",
                                      "cursive", "fantasy",    "system-ui",
                                      "math",    "emoji",      "fangsong"};
  for (const char *name : generic) {
    if (util::string::equals_ignore_case(family, name)) {
      return true;
    }
  }
  return false;
}

/// An ODF `svg:font-family` is a CSS list already; commas inside a quoted
/// name do not separate entries. Empty where it is not a list we can keep.
std::vector<std::string_view> font_family_list(const std::string_view value) {
  std::vector<std::string_view> result;
  std::size_t begin = 0;
  char quote = 0;
  bool escaped = false;
  for (std::size_t at = 0; at <= value.size(); ++at) {
    const char c = at == value.size() ? ',' : value[at];
    if (quote != 0) {
      if (at == value.size() || static_cast<unsigned char>(c) < 0x20) {
        return {};
      }
      if (escaped) {
        escaped = false;
      } else if (c == '\\') {
        escaped = true;
      } else if (c == quote) {
        quote = 0;
      }
    } else if (c == '\'' || c == '"') {
      if (!util::string::trim_view(value.substr(begin, at - begin)).empty()) {
        return {};
      }
      quote = c;
    } else if (c == ',') {
      const std::string_view entry =
          util::string::trim_view(value.substr(begin, at - begin));
      if (entry.empty()) {
        return {};
      }
      if (entry.front() == '\'' || entry.front() == '"') {
        if (entry.back() != entry.front()) {
          return {};
        }
      } else {
        for (const char letter : entry) {
          if (!util::string::is_ascii_letter_or_digit(letter) &&
              letter != ' ' && letter != '-' && letter != '_' &&
              static_cast<unsigned char>(letter) < 0x80) {
            return {};
          }
        }
      }
      result.push_back(entry);
      begin = at + 1;
    }
  }
  return result;
}

/// A header or footer box whose least height holds the @p spacing_side
/// padding toward the body, as in LibreOffice.
std::string page_marginal_style(const std::optional<Measure> &min_height,
                                const std::string_view spacing_side,
                                const std::optional<Measure> &spacing) {
  std::string result = "flex:none;box-sizing:border-box;";
  if (min_height.has_value()) {
    result.append("min-height:")
        .append(html::css_length(*min_height))
        .append(";");
  }
  if (spacing.has_value()) {
    result.append(spacing_side)
        .append(":")
        .append(html::css_length(*spacing))
        .append(";");
  }
  return result;
}

} // namespace

std::string html::translate_font_family(const std::string_view font_name) {
  const std::string_view value = util::string::trim_view(font_name);
  // a keyword, which quotes would turn into the name of a font no one has
  if (is_generic_font_family(value)) {
    return std::string(value);
  }
  const std::vector<std::string_view> families =
      value.find_first_of("'\",") == std::string_view::npos
          ? std::vector<std::string_view>{}
          : font_family_list(value);
  if (families.empty()) {
    std::string result = "'";
    for (const char c : value) {
      if (static_cast<unsigned char>(c) < 0x20) {
        // a raw line break ends a CSS string
        result += fmt::format("\\{:x} ", static_cast<unsigned char>(c));
        continue;
      }
      if (c == '\\' || c == '\'') {
        result += '\\';
      }
      result += c;
    }
    result += "'";
    for (const std::string_view stand_in : font_stand_ins(value)) {
      result.append(",'").append(stand_in).append("'");
    }
    return result.append(",").append(generic_font_family(value));
  }

  if (is_generic_font_family(families.back())) {
    return std::string(value);
  }
  std::string_view first = families.front();
  if (first.front() == '\'' || first.front() == '"') {
    first = first.substr(1, first.size() - 2);
  }
  return std::string(value).append(",").append(generic_font_family(first));
}

const char *html::translate_text_align(const TextAlign text_align) {
  switch (text_align) {
  case TextAlign::left:
    return "left";
  case TextAlign::right:
    return "right";
  case TextAlign::center:
    return "center";
  case TextAlign::justify:
    return "justify";
  case TextAlign::start:
    return "start";
  case TextAlign::end:
    return "end";
  default:
    return ""; // TODO log
  }
}

const char *html::translate_text_direction(const TextDirection direction) {
  switch (direction) {
  case TextDirection::left_to_right:
    return "ltr";
  case TextDirection::right_to_left:
    return "rtl";
  default:
    return ""; // TODO log
  }
}

const char *
html::translate_horizontal_align(const HorizontalAlign horizontal_align) {
  switch (horizontal_align) {
  case HorizontalAlign::left:
    return "left";
  case HorizontalAlign::center:
    return "center";
  case HorizontalAlign::right:
    return "right";
  case HorizontalAlign::justify:
    return "justify";
  default:
    return ""; // TODO log
  }
}

const char *html::translate_vertical_align(const VerticalAlign vertical_align) {
  switch (vertical_align) {
  case VerticalAlign::top:
    return "top";
  case VerticalAlign::middle:
    return "middle";
  case VerticalAlign::bottom:
    return "bottom";
  default:
    return ""; // TODO log
  }
}

const char *html::translate_break(const BreakType break_type) {
  switch (break_type) {
  case BreakType::page:
    return "page";
  case BreakType::column:
    return "column";
  case BreakType::none:
    // The css initial value; the model needs it only for style inheritance.
    return nullptr;
  }
  return nullptr;
}

const char *html::translate_font_weight(const FontWeight font_weight) {
  switch (font_weight) {
  case FontWeight::normal:
    return "normal";
  case FontWeight::bold:
    return "bold";
  default:
    return ""; // TODO log
  }
}

const char *html::translate_font_style(const FontStyle font_style) {
  switch (font_style) {
  case FontStyle::normal:
    return "normal";
  case FontStyle::italic:
    return "italic";
  default:
    return ""; // TODO log
  }
}

const char *html::translate_font_position(const FontPosition font_position) {
  switch (font_position) {
  case FontPosition::normal:
    return "baseline";
  case FontPosition::super:
    return "super";
  case FontPosition::sub:
    return "sub";
  default:
    return ""; // TODO log
  }
}

std::string html::translate_outer_page_style(const PageLayout &page_layout) {
  std::string result;
  if (const std::optional<Measure> width = page_layout.width;
      width.has_value()) {
    result.append("width:").append(css_length(*width)).append(";");
  }
  if (const std::optional<Measure> height = page_layout.height;
      height.has_value()) {
    result.append("height:").append(css_length(*height)).append(";");
  }
  if (const std::optional<Color> background_color =
          page_layout.background_color;
      background_color.has_value()) {
    result.append("background-color:")
        .append(color(*background_color))
        .append(";")
        .append(translate_automatic_color(*background_color));
  }
  return result;
}

std::string
html::translate_outer_flowing_page_style(const PageLayout &page_layout) {
  PageLayout flowing_page_layout = page_layout;
  flowing_page_layout.height = {};

  std::string result = translate_outer_page_style(flowing_page_layout);
  if (const std::optional<Measure> height = page_layout.height;
      height.has_value()) {
    result.append("min-height:").append(css_length(*height)).append(";");
  }
  return result;
}

std::string html::translate_page_header_style(const PageLayout &page_layout) {
  return page_marginal_style(page_layout.header_min_height, "padding-bottom",
                             page_layout.header_spacing);
}

std::string html::translate_page_footer_style(const PageLayout &page_layout) {
  std::string result = page_marginal_style(
      page_layout.footer_min_height, "padding-top", page_layout.footer_spacing);
  if (page_layout.footer_at_bottom) {
    result += "align-content:end;";
  }
  return result;
}

std::string html::translate_inner_page_style(const PageLayout &page_layout) {
  std::string result;
  if (const std::optional<Quantity<double>> margin_right =
          page_layout.margin.right;
      margin_right.has_value()) {
    result.append("margin-right:")
        .append(css_length(*margin_right))
        .append(";");
  }
  if (const std::optional<Quantity<double>> margin_top = page_layout.margin.top;
      margin_top.has_value()) {
    result.append("margin-top:").append(css_length(*margin_top)).append(";");
  }
  if (const std::optional<Quantity<double>> margin_left =
          page_layout.margin.left;
      margin_left.has_value()) {
    result.append("margin-left:").append(css_length(*margin_left)).append(";");
  }
  if (const std::optional<Quantity<double>> margin_bottom =
          page_layout.margin.bottom;
      margin_bottom.has_value()) {
    result.append("margin-bottom:")
        .append(css_length(*margin_bottom))
        .append(";");
  }
  return result;
}

std::string html::translate_automatic_color(const Color &background) {
  if (background.alpha != 255) {
    return {};
  }
  // ODF 1.3, 20.395: the light/dark threshold is implementation-defined.
  const bool dark =
      299 * background.red + 587 * background.green + 114 * background.blue <
      128000;
  return dark ? "--odr-auto-color:#ffffff;" : "--odr-auto-color:initial;";
}

std::string html::translate_text_style(const TextStyle &text_style) {
  std::string result;
  if (const std::optional<std::string> &font_name = text_style.font_name;
      font_name.has_value() && !font_name->empty()) {
    result.append("font-family:")
        .append(xml::escape_attribute(translate_font_family(*font_name)))
        .append(";");
  }
  if (const std::optional<Measure> font_size = text_style.font_size;
      font_size.has_value()) {
    result.append("font-size:").append(css_length(*font_size)).append(";");
  }
  if (const std::optional<FontWeight> font_weight = text_style.font_weight;
      font_weight.has_value()) {
    result.append("font-weight:")
        .append(translate_font_weight(*font_weight))
        .append(";");
  }
  if (const std::optional<FontStyle> font_style = text_style.font_style;
      font_style.has_value()) {
    result.append("font-style:")
        .append(translate_font_style(*font_style))
        .append(";");
  }
  // one declaration: a second `text-decoration` replaces the first
  const bool underline =
      text_style.font_underline.has_value() && *text_style.font_underline;
  const bool line_through =
      text_style.font_line_through.has_value() && *text_style.font_line_through;
  if (underline || line_through) {
    result += "text-decoration:";
    if (underline) {
      result += "underline";
    }
    if (underline && line_through) {
      result += " ";
    }
    if (line_through) {
      result += "line-through";
    }
    result += ";";
  }
  if (const std::optional<std::string> font_shadow = text_style.font_shadow;
      font_shadow.has_value()) {
    result.append("text-shadow:")
        .append(xml::escape_attribute(*font_shadow))
        .append(";");
  }
  if (const std::optional<Color> font_color = text_style.font_color;
      font_color.has_value()) {
    result.append("color:")
        .append(font_color->alpha == 0 ? "var(--odr-auto-color,initial)"
                                       : color(*font_color))
        .append(";");
  }
  if (const std::optional<Color> background_color = text_style.background_color;
      background_color.has_value()) {
    result.append("background-color:")
        .append(color(*background_color))
        .append(";")
        .append(translate_automatic_color(*background_color));
  }
  if (const std::optional<FontPosition> font_position =
          text_style.font_position;
      font_position.has_value()) {
    result.append("vertical-align:")
        .append(translate_font_position(*font_position))
        .append(";");
  }
  return result;
}

std::string html::translate_block_font_style(const TextStyle &text_style) {
  std::string result;
  if (const std::optional<std::string> &font_name = text_style.font_name;
      font_name.has_value() && !font_name->empty()) {
    result.append("font-family:")
        .append(xml::escape_attribute(translate_font_family(*font_name)))
        .append(";");
  }
  if (const std::optional<Measure> font_size = text_style.font_size;
      font_size.has_value()) {
    result.append("font-size:").append(css_length(*font_size)).append(";");
  }
  return result;
}

double html::font_line_height(std::string_view text) {
  struct Script final {
    char32_t first;
    char32_t last;
    double line_height;
  };
  // The browser picks the font: values between those of Apple's and of Noto.
  static constexpr std::array scripts{
      Script{0x0b80, 0x0bff, 1.25},   // Tamil, before the range around it
      Script{0x0900, 0x0fff, 1.4},    // Devanagari to Tibetan
      Script{0x1000, 0x109f, 2.15},   // Myanmar
      Script{0x1780, 0x17ff, 1.65},   // Khmer
      Script{0xac00, 0xd7ff, 1.3},    // Hangul
      Script{0x2e80, 0xabff, 1.4},    // Chinese and Japanese
      Script{0xf900, 0xfaff, 1.4},    // Chinese and Japanese
      Script{0xff00, 0xffef, 1.4},    // fullwidth forms
      Script{0x20000, 0x3ffff, 1.4}}; // Chinese and Japanese
  // Arial, Times New Roman and their metric-compatible stand-ins
  constexpr double latin = 1.15;

  const bool may_be_tall = std::ranges::any_of(text, [](const char c) {
    return static_cast<unsigned char>(c) >= 0xe0; // from U+0800 on
  });
  if (!may_be_tall || !util::string::is_valid_utf8(text)) {
    return latin;
  }
  double tallest = latin;
  std::size_t tall = 0;
  std::size_t all = 0;
  while (!text.empty()) {
    const char32_t c = util::string::next_utf8(text);
    ++all;
    const auto script =
        std::ranges::find_if(scripts, [c](const Script &candidate) {
          return c >= candidate.first && c <= candidate.last;
        });
    if (script != scripts.end()) {
      tallest = std::max(tallest, script->line_height);
      ++tall;
    }
  }
  // a word in a long Latin text is on few of its lines
  return tall * 10 >= all ? tallest : latin;
}

std::string html::translate_line_height(const Measure &line_height,
                                        const double font_line_height) {
  if (line_height.unit().known() != KnownUnit::percent) {
    return "line-height:" + css_length(line_height) + ";";
  }
  // a ratio and `normal` inherit per element, so they follow the nested text
  // spans, which carry the font
  const double ratio = line_height.magnitude_in(KnownUnit::none);
  return "line-height:" +
         (ratio == 1 ? "normal"
                     : util::number::to_string_significant(
                           ratio * font_line_height, 4)) +
         ";";
}

std::string
html::translate_paragraph_style(const ParagraphStyle &paragraph_style,
                                const TextDirection base) {
  std::string result;
  if (const std::optional<TextDirection> direction = paragraph_style.direction;
      direction.has_value() && *direction != base) {
    result.append("direction:")
        .append(translate_text_direction(*direction))
        .append(";");
  }
  if (const std::optional<TextAlign> text_align = paragraph_style.text_align;
      text_align.has_value()) {
    result.append("text-align:")
        .append(translate_text_align(*text_align))
        .append(";");
  }
  if (const std::optional<Quantity<double>> margin_right =
          paragraph_style.margin.right;
      margin_right.has_value()) {
    result.append("margin-right:")
        .append(css_length(*margin_right))
        .append(";");
  }
  if (const std::optional<Quantity<double>> margin_top =
          paragraph_style.margin.top;
      margin_top.has_value()) {
    result.append("margin-top:").append(css_length(*margin_top)).append(";");
  }
  if (const std::optional<Quantity<double>> margin_left =
          paragraph_style.margin.left;
      margin_left.has_value()) {
    result.append("margin-left:").append(css_length(*margin_left)).append(";");
  }
  if (const std::optional<Quantity<double>> margin_bottom =
          paragraph_style.margin.bottom;
      margin_bottom.has_value()) {
    result.append("margin-bottom:")
        .append(css_length(*margin_bottom))
        .append(";");
  }
  if (const std::optional<Measure> line_height = paragraph_style.line_height;
      line_height.has_value()) {
    result += translate_line_height(*line_height, font_line_height({}));
  }
  if (const std::optional<Measure> text_indent = paragraph_style.text_indent;
      text_indent.has_value()) {
    result.append("text-indent:").append(css_length(*text_indent)).append(";");
  }
  // Paged media only; the sheet it starts is `TextHtmlFragment`'s business.
  if (const std::optional<BreakType> break_before =
          paragraph_style.break_before;
      break_before.has_value()) {
    if (const char *value = translate_break(*break_before); value != nullptr) {
      result.append("break-before:").append(value).append(";");
    }
  }
  if (const std::optional<BreakType> break_after = paragraph_style.break_after;
      break_after.has_value()) {
    if (const char *value = translate_break(*break_after); value != nullptr) {
      result.append("break-after:").append(value).append(";");
    }
  }
  return result;
}

std::string html::translate_table_style(const TableStyle &table_style) {
  std::string result;
  if (const std::optional<Measure> width = table_style.width;
      width.has_value()) {
    result.append("width:").append(css_length(*width)).append(";");
  }
  if (table_style.layout == TableLayout::fixed) {
    // a word wider than its column breaks, as in LibreOffice and Word
    result.append("table-layout:fixed;overflow-wrap:break-word;");
  }
  return result;
}

std::string
html::translate_table_column_style(const TableColumnStyle &table_column_style) {
  std::string result;
  if (const std::optional<Measure> width = table_column_style.width;
      width.has_value()) {
    result.append("width:").append(css_length(*width)).append(";");
    result.append("min-width:").append(css_length(*width)).append(";");
  }
  return result;
}

std::string
html::translate_table_row_style(const TableRowStyle &table_row_style) {
  std::string result;
  // html takes a row height as a minimum; capping one would have to go on the
  // cells
  if (const std::optional<Measure> height = table_row_style.height;
      height.has_value()) {
    result.append("height:").append(css_length(*height)).append(";");
  }
  return result;
}

std::string
html::translate_table_cell_style(const TableCellStyle &table_cell_style,
                                 const bool dark_fill) {
  std::string result;
  if (const std::optional<HorizontalAlign> horizontal_align =
          table_cell_style.horizontal_align;
      horizontal_align.has_value() &&
      *horizontal_align != HorizontalAlign::general) {
    result.append("text-align:")
        .append(translate_horizontal_align(*horizontal_align))
        .append(";");
  }
  if (const std::optional<VerticalAlign> vertical_align =
          table_cell_style.vertical_align;
      vertical_align.has_value()) {
    result.append("vertical-align:")
        .append(translate_vertical_align(*vertical_align))
        .append(";");
  }
  if (const std::optional<Color> background_color =
          table_cell_style.background_color;
      background_color.has_value()) {
    result.append("background-color:")
        .append(color(*background_color))
        .append(";")
        .append(translate_automatic_color(*background_color));
    if (dark_fill) {
      result.append("--odr-dark-fill:")
          .append(color(html::dark_fill(*background_color)))
          .append(";--odr-fill:")
          .append(color(*background_color))
          .append(";");
    }
  }
  if (const std::optional<Quantity<double>> padding_right =
          table_cell_style.padding.right;
      padding_right.has_value()) {
    result.append("padding-right:")
        .append(css_length(*padding_right))
        .append(";");
  }
  if (const std::optional<Quantity<double>> padding_top =
          table_cell_style.padding.top;
      padding_top.has_value()) {
    result.append("padding-top:").append(css_length(*padding_top)).append(";");
  }
  if (const std::optional<Quantity<double>> padding_left =
          table_cell_style.padding.left;
      padding_left.has_value()) {
    result.append("padding-left:")
        .append(css_length(*padding_left))
        .append(";");
  }
  if (const std::optional<Quantity<double>> padding_bottom =
          table_cell_style.padding.bottom;
      padding_bottom.has_value()) {
    result.append("padding-bottom:")
        .append(css_length(*padding_bottom))
        .append(";");
  }
  if (const std::optional<std::string> border_right =
          table_cell_style.border.right;
      border_right.has_value()) {
    result.append("border-right:")
        .append(xml::escape_attribute(*border_right))
        .append(";");
  }
  if (const std::optional<std::string> border_top = table_cell_style.border.top;
      border_top.has_value()) {
    result.append("border-top:")
        .append(xml::escape_attribute(*border_top))
        .append(";");
  }
  if (const std::optional<std::string> border_left =
          table_cell_style.border.left;
      border_left.has_value()) {
    result.append("border-left:")
        .append(xml::escape_attribute(*border_left))
        .append(";");
  }
  if (const std::optional<std::string> border_bottom =
          table_cell_style.border.bottom;
      border_bottom.has_value()) {
    result.append("border-bottom:")
        .append(xml::escape_attribute(*border_bottom))
        .append(";");
  }
  if (const std::optional<double> text_rotation =
          table_cell_style.text_rotation;
      text_rotation.has_value() && *text_rotation != 0) {
    // TODO covers only the -90° case
    result.append("writing-mode:vertical-lr;");
  }
  return result;
}

std::string html::translate_drawing_style(const GraphicStyle &graphic_style) {
  std::string result;
  if (const std::optional<Measure> stroke_width = graphic_style.stroke_width;
      stroke_width.has_value()) {
    // a zero width is a hairline; svg would draw nothing
    result.append("stroke-width:")
        .append(stroke_width->magnitude() == 0 ? "1px"
                                               : css_length(*stroke_width))
        .append(";");
  }
  if (const std::optional<Color> stroke_color = graphic_style.stroke_color;
      stroke_color.has_value()) {
    result.append("stroke:")
        .append(stroke_color->alpha == 0 ? "none" : color(*stroke_color))
        .append(";");
  }
  if (graphic_style.stroke_cap == LineCap::round) {
    result.append("stroke-linecap:round;stroke-linejoin:round;");
  } else if (graphic_style.stroke_cap == LineCap::square) {
    result.append("stroke-linecap:square;");
  }
  if (const std::optional<Color> fill_color = graphic_style.fill_color;
      fill_color.has_value()) {
    result.append("fill:").append(color(*fill_color)).append(";");
    result.append(translate_automatic_color(*fill_color));
  }
  if (const std::optional<VerticalAlign> vertical_align =
          graphic_style.vertical_align;
      vertical_align.has_value()) {
    if (vertical_align == VerticalAlign::middle) {
      result += "display:flex;justify-content:center;flex-direction:column;";
    }
    // TODO else log
  }
  return result;
}

namespace {

std::string css_number(const double value) {
  return util::number::to_string_significant(value, 7);
}

std::string css_percent(const double fraction) {
  return css_number(fraction * 100) + "%";
}

/// [OpenDocument] turns counterclockwise from top-to-bottom, css clockwise
/// from bottom-to-top.
std::string css_gradient_angle(const double angle) {
  return css_number(std::fmod(std::fmod(180 - angle, 360) + 360, 360)) + "deg";
}

/// LibreOffice's geometry (`basegfx/source/tools/gradienttools.cxx`); a
/// radial gradient reaches half the diagonal of @p box_pixels.
std::string
translate_gradient(const GradientFill &gradient,
                   const std::optional<std::pair<double, double>> &box_pixels) {
  const std::string start = html::color(gradient.start_color);
  const std::string end = html::color(gradient.end_color);
  const double border = gradient.border;
  switch (gradient.style) {
  case GradientStyle::linear:
    return "linear-gradient(" + css_gradient_angle(gradient.angle) + "," +
           start + " " + css_percent(border) + "," + end + " 100%)";
  case GradientStyle::axial:
    return "linear-gradient(" + css_gradient_angle(gradient.angle) + "," + end +
           " " + css_percent(border / 2) + "," + start + " 50%," + end + " " +
           css_percent(1 - (border / 2)) + ")";
  case GradientStyle::radial:
  case GradientStyle::ellipsoid:
  case GradientStyle::square:
  case GradientStyle::rectangular: {
    const std::string stops =
        "," + end + " 0%," + start + " " + css_percent(1 - border) + ")";
    const std::string at = " at " + css_percent(gradient.center_x) + " " +
                           css_percent(gradient.center_y);
    if (gradient.style == GradientStyle::radial && box_pixels.has_value()) {
      return "radial-gradient(circle " +
             css_number(std::hypot(box_pixels->first, box_pixels->second) / 2) +
             "px" + at + stops;
    }
    // css has no square or rectangular gradient
    return "radial-gradient(70.711% 70.711%" + at + stops;
  }
  }
  return {};
}

/// @p svg as a percent-encoded data url, so nothing in it can end the url or
/// the attribute it sits in.
std::string svg_data_url(const std::string_view svg) {
  std::string result = "url('data:image/svg+xml,";
  for (const char c : svg) {
    if (util::string::is_ascii_letter_or_digit(c) || c == ' ' || c == '.' ||
        c == '-' || c == '/' || c == ':' || c == '=') {
      result += c;
    } else {
      result += fmt::format("%{:02X}", static_cast<std::uint8_t>(c));
    }
  }
  return result + "')";
}

/// An svg pattern, as a css stripe a fraction of a pixel wide flickers. The
/// sets turn as in LibreOffice's `fillhatchprimitive2d.cxx`: 90°, then -45°.
std::string translate_hatch(const HatchFill &hatch) {
  // closer lines blur into a fill
  constexpr double minimum_pixels = 2;
  const std::optional<double> pixels = html::css_pixels(hatch.distance);
  const std::string distance = !pixels.has_value() || *pixels < minimum_pixels
                                   ? css_number(minimum_pixels) + "px"
                                   : html::css_length(hatch.distance);
  const std::string stroke = html::color(hatch.color);
  std::string patterns;
  std::string layers;
  std::size_t count = 0;
  const auto layer = [&](const double angle) {
    const std::string id = fmt::format("h{}", count++);
    patterns += fmt::format(
        R"svg(<pattern id="{}" patternUnits="userSpaceOnUse" width="{}" height="{}" patternTransform="rotate({})"><line x1="0" y1="0.5" x2="100000" y2="0.5" stroke="{}" stroke-width="1"/></pattern>)svg",
        id, distance, distance, css_number(-angle), stroke);
    layers += fmt::format(
        R"svg(<rect width="100%" height="100%" fill="url(#{})"/>)svg", id);
  };
  layer(hatch.rotation);
  if (hatch.style != HatchStyle::single) {
    layer(hatch.rotation + 90);
  }
  if (hatch.style == HatchStyle::triple) {
    layer(hatch.rotation - 45);
  }
  return svg_data_url(
      R"(<svg xmlns="http://www.w3.org/2000/svg" width="100%" height="100%"><defs>)" +
      patterns + "</defs>" + layers + "</svg>");
}

/// @p measure in css pixels, signed; zero where it has no absolute unit.
double shadow_pixels(const Measure &measure) {
  const double magnitude = measure.magnitude();
  const std::optional<double> pixels =
      html::css_pixels(Measure(std::abs(magnitude), measure.unit()));
  return magnitude < 0 ? -pixels.value_or(0) : pixels.value_or(0);
}

/// Rounded, so a turn by a rounded angle leaves no residue on the other axis.
std::string pixel_length(const double pixels) {
  // `+ 0.0` turns a rounded -0 into 0
  return util::number::to_string_significant(
             std::round(pixels * 1000) / 1000 + 0.0, 7) +
         "px";
}

/// A shadow length; a `%` or a font-relative one reads as nothing in a shadow,
/// so it is zero.
std::string shadow_length(const Measure &measure) {
  if (measure.magnitude() != 0 && shadow_pixels(measure) == 0) {
    return "0";
  }
  return html::css_length(measure);
}

} // namespace

std::string html::translate_fill_image(const GraphicStyle &graphic_style,
                                       const std::optional<Measure> &width,
                                       const std::optional<Measure> &height) {
  if (graphic_style.fill_gradient.has_value()) {
    std::optional<std::pair<double, double>> box_pixels;
    if (const std::optional<double> w = css_pixels(width),
        h = css_pixels(height);
        w.has_value() && h.has_value()) {
      box_pixels = std::pair{*w, *h};
    }
    return "background-image:" +
           translate_gradient(*graphic_style.fill_gradient, box_pixels) + ";";
  }
  if (graphic_style.fill_hatch.has_value()) {
    return "background-image:" + translate_hatch(*graphic_style.fill_hatch) +
           ";";
  }
  return {};
}

std::string
html::translate_shadow(const GraphicStyle &graphic_style, const bool box,
                       const std::optional<DrawingTransform> &transform) {
  const std::optional<Shadow> &shadow = graphic_style.shadow;
  if (!shadow.has_value()) {
    return {};
  }
  // LibreOffice blurs as `box-shadow` does; `drop-shadow` takes the standard
  // deviation, half the blur radius
  const Measure blur =
      box ? shadow->blur
          : Measure(shadow->blur.magnitude() / 2, shadow->blur.unit());
  std::string offset_x = shadow_length(shadow->offset_x);
  std::string offset_y = shadow_length(shadow->offset_y);
  // css shadows the element before it transforms it, and LibreOffice offsets
  // the shadow on the page, so the offset goes through the inverse
  if (transform.has_value() && (transform->a != 1 || transform->b != 0 ||
                                transform->c != 0 || transform->d != 1)) {
    const double determinant =
        transform->a * transform->d - transform->b * transform->c;
    if (std::isfinite(determinant) && determinant != 0) {
      const double x = shadow_pixels(shadow->offset_x);
      const double y = shadow_pixels(shadow->offset_y);
      offset_x =
          pixel_length((transform->d * x - transform->c * y) / determinant);
      offset_y =
          pixel_length((transform->a * y - transform->b * x) / determinant);
    }
  }
  const std::string offsets = offset_x + " " + offset_y + " " +
                              shadow_length(blur) + " " + color(shadow->color);
  return box ? "box-shadow:" + offsets + ";"
             : "filter:drop-shadow(" + offsets + ");";
}

std::string html::translate_fill_mask(const std::string_view view_box,
                                      const std::string_view svg_shape) {
  const std::string svg =
      R"(<svg xmlns="http://www.w3.org/2000/svg" preserveAspectRatio="none" viewBox=")" +
      std::string(view_box) + "\">" + std::string(svg_shape) + "</svg>";
  const std::string url = svg_data_url(svg);
  std::string result;
  for (const std::string_view prefix : {"-webkit-", ""}) {
    result.append(prefix).append("mask-image:").append(url).append(";");
    result.append(prefix).append("mask-size:100% 100%;");
    result.append(prefix).append("mask-repeat:no-repeat;");
    result.append(prefix).append("mask-origin:content-box;");
  }
  return result;
}

std::string html::translate_drawing_transform(
    const std::optional<DrawingTransform> &transform) {
  if (!transform.has_value()) {
    return "";
  }

  const auto number = [](const double value) {
    return util::number::to_string_significant(value, 7);
  };

  // Css applies the list right to left, so the linear part goes last.
  std::string result;
  if (transform->e.magnitude() != 0 || transform->f.magnitude() != 0) {
    result.append("translate(")
        .append(css_length(transform->e))
        .append(",")
        .append(css_length(transform->f))
        .append(")");
  }
  if (transform->a != 1 || transform->b != 0 || transform->c != 0 ||
      transform->d != 1) {
    result.append(result.empty() ? "" : " ")
        .append("matrix(")
        .append(number(transform->a))
        .append(",")
        .append(number(transform->b))
        .append(",")
        .append(number(transform->c))
        .append(",")
        .append(number(transform->d))
        .append(",0,0)");
  }
  if (result.empty()) {
    return "";
  }
  // Css would otherwise turn the box about its centre.
  return "transform:" + result + ";transform-origin:0 0;";
}

std::string html::translate_frame_properties(const Frame &frame) {
  const GraphicStyle style = frame.style();

  auto text_wrap = TextWrap::run_through;
  if (style.text_wrap.has_value()) {
    text_wrap = *style.text_wrap;
  }

  // a side, but only where no offset already places the frame
  auto horizontal_position = HorizontalAlign::left;
  if (!frame.x().has_value() && style.horizontal_position.has_value()) {
    horizontal_position = *style.horizontal_position;
  }

  // Only a frame anchored in the text takes its place from the wrap. Text does
  // not flow around a page-anchored one: css cannot place a box away from where
  // it sits in the flow and still have the flow react to it.
  const AnchorType anchor_type = frame.anchor_type();
  const bool in_text = anchor_type != AnchorType::at_page;

  // The frame is what its image sizes against.
  std::string result;
  if (anchor_type == AnchorType::as_char) {
    result += "position:relative;";
    result += "display:inline-block;";
  } else if (in_text && text_wrap == TextWrap::before) {
    result += "position:relative;";
    result += "display:block;";
    result += "float:right;clear:both;";
    result += "shape-outside:content-box;";
    const std::optional<Measure> x = frame.x();
    if (x.has_value()) {
      result += "margin-left:" + css_length(*x) + ";";
    }
    if (const std::optional<Measure> y = frame.y(); y.has_value()) {
      result += "margin-top:" + css_length(*y) + ";";
    }
    // holds the frame at its offset; with no offset it would pin it left
    if (const std::optional<Measure> width = frame.width();
        width.has_value() && x.has_value()) {
      result += "margin-right:calc(100% - ";
      result += css_length(*x);
      result += " - ";
      result += css_length(*width);
      result += ");";
    }
  } else if (in_text && text_wrap == TextWrap::after) {
    result += "position:relative;";
    result += "display:block;";
    result += "float:left;clear:both;";
    result += "shape-outside:content-box;";
    if (const std::optional<Measure> x = frame.x(); x.has_value()) {
      result += "margin-left:" + css_length(*x) + ";";
    }
    if (const std::optional<Measure> y = frame.y(); y.has_value()) {
      result += "margin-top:" + css_length(*y) + ";";
    }
  } else if (in_text && text_wrap == TextWrap::none) {
    result += "position:relative;";
    result += "display:block;";
    if (const std::optional<Measure> x = frame.x(); x.has_value()) {
      result += "margin-left:" + css_length(*x) + ";";
    }
    if (horizontal_position == HorizontalAlign::center) {
      result += "margin-left:auto;margin-right:auto;";
    } else if (horizontal_position == HorizontalAlign::right) {
      result += "margin-left:auto;";
    }
    if (const std::optional<Measure> y = frame.y(); y.has_value()) {
      result += "margin-top:" + css_length(*y) + ";";
    }
  } else {
    result += "display:block;";
    result += "position:absolute;";
    if (const std::optional<Measure> x = frame.x(); x.has_value()) {
      result += "left:" + css_length(*x) + ";";
    }
    if (horizontal_position == HorizontalAlign::center) {
      result += "left:0;right:0;margin-left:auto;margin-right:auto;";
    } else if (horizontal_position == HorizontalAlign::right) {
      result += "right:0;";
    }
    if (const std::optional<Measure> y = frame.y(); y.has_value()) {
      result += "top:" + css_length(*y) + ";";
    }
  }
  if (const std::optional<Measure> width = frame.width(); width.has_value()) {
    result += "width:" + css_length(*width) + ";";
  }
  if (const std::optional<Measure> height = frame.height();
      height.has_value()) {
    result += "height:" + css_length(*height) + ";";
  }
  if (const std::optional<std::int32_t> z_index = frame.z_index();
      z_index.has_value()) {
    result += "z-index:" + std::to_string(*z_index) + ";";
  }
  result += translate_drawing_transform(frame.transform());
  return result;
}

std::string html::translate_shape_properties(const Frame &frame) {
  std::string result;
  result += "position:absolute;";
  if (const std::optional<Measure> x = frame.x(); x.has_value()) {
    result += "left:" + css_length(*x) + ";";
  } else {
    result += "left:0;";
  }
  if (const std::optional<Measure> y = frame.y(); y.has_value()) {
    result += "top:" + css_length(*y) + ";";
  } else {
    result += "top:0;";
  }
  if (const std::optional<Measure> width = frame.width(); width.has_value()) {
    result += "width:" + css_length(*width) + ";";
  } else {
    result += "width:0;";
  }
  if (const std::optional<Measure> height = frame.height();
      height.has_value()) {
    result += "height:" + css_length(*height) + ";";
  } else {
    result += "height:0;";
  }
  result += translate_drawing_transform(frame.transform());
  return result;
}

} // namespace odr::internal
