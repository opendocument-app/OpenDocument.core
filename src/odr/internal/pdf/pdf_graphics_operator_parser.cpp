#include <odr/internal/pdf/pdf_graphics_operator_parser.hpp>

#include <odr/internal/pdf/pdf_graphics_operator.hpp>
#include <odr/internal/pdf/pdf_image.hpp>
#include <odr/internal/util/map_util.hpp>

#include <odr/logger.hpp>

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <unordered_map>

namespace odr::internal::pdf {

namespace {

GraphicsOperatorType operator_name_to_type(const std::string &name) {
  static std::unordered_map<std::string, GraphicsOperatorType> mapping = {
      {"q", GraphicsOperatorType::save_state},
      {"Q", GraphicsOperatorType::restore_state},

      {"cm", GraphicsOperatorType::set_matrix},

      {"w", GraphicsOperatorType::set_line_width},
      {"J", GraphicsOperatorType::set_cap_style},
      {"j", GraphicsOperatorType::set_join_style},
      {"M", GraphicsOperatorType::set_miter_limit},
      {"d", GraphicsOperatorType::set_dash_pattern},
      {"ri", GraphicsOperatorType::set_color_rendering_intent},
      {"i", GraphicsOperatorType::set_flatness_tolerance},
      {"gs", GraphicsOperatorType::set_graphics_state_parameters},

      {"Do", GraphicsOperatorType::draw_object},
      {"BI", GraphicsOperatorType::begin_inline_image},
      {"ID", GraphicsOperatorType::begin_inline_image_data},
      {"EI", GraphicsOperatorType::end_inline_image},

      {"m", GraphicsOperatorType::path_move_to},
      {"l", GraphicsOperatorType::path_line_to},
      {"c", GraphicsOperatorType::path_cubic_bezier_to},
      {"v", GraphicsOperatorType::path_cubic_bezier_0eq1_to},
      {"y", GraphicsOperatorType::path_cubic_bezier_2eq3_to},
      {"h", GraphicsOperatorType::close_path},
      {"re", GraphicsOperatorType::rectangle},

      {"W", GraphicsOperatorType::set_clipping_nonzero},
      {"W*", GraphicsOperatorType::set_clipping_evenodd},
      {"sh", GraphicsOperatorType::set_clipping_path_shading},

      {"S", GraphicsOperatorType::stroke},
      {"s", GraphicsOperatorType::close_stroke},
      {"f", GraphicsOperatorType::fill_nonzero},
      {"F", GraphicsOperatorType::fill_nonzero},
      {"f*", GraphicsOperatorType::fill_evenodd},
      {"B", GraphicsOperatorType::fill_nonzero_stroke},
      {"B*", GraphicsOperatorType::fill_evenodd_stroke},
      {"b", GraphicsOperatorType::close_fill_nonzero_stroke},
      {"b*", GraphicsOperatorType::close_fill_evenodd_stroke},
      {"n", GraphicsOperatorType::end_path},

      {"BT", GraphicsOperatorType::begin_text},
      {"ET", GraphicsOperatorType::end_text},

      {"Tc", GraphicsOperatorType::set_text_char_spacing},
      {"Tw", GraphicsOperatorType::set_text_word_spacing},
      {"Tz", GraphicsOperatorType::set_text_horizontal_scaling},
      {"TL", GraphicsOperatorType::set_text_leading},
      {"Tf", GraphicsOperatorType::set_text_font_size},
      {"Tr", GraphicsOperatorType::set_text_rendering_mode},
      {"Ts", GraphicsOperatorType::set_text_rise},

      {"Td", GraphicsOperatorType::text_next_line_relative},
      {"TD", GraphicsOperatorType::text_next_line_relative_leading},
      {"Tm", GraphicsOperatorType::set_text_matrix},
      {"T*", GraphicsOperatorType::text_next_line},

      {"Tj", GraphicsOperatorType::show_text},
      {"TJ", GraphicsOperatorType::show_text_manual_spacing},
      {"'", GraphicsOperatorType::show_text_next_line},
      {"\"", GraphicsOperatorType::show_text_next_line_set_spacing},

      {"CS", GraphicsOperatorType::set_stroke_color_space},
      {"SC", GraphicsOperatorType::set_stroke_color},
      {"SCN", GraphicsOperatorType::set_stroke_color_name},
      {"G", GraphicsOperatorType::set_stroke_grey_color},
      {"RG", GraphicsOperatorType::set_stroke_rgb_color},
      {"K", GraphicsOperatorType::set_stroke_cmyk_color},

      {"cs", GraphicsOperatorType::set_other_color_space},
      {"sc", GraphicsOperatorType::set_other_color},
      {"scn", GraphicsOperatorType::set_other_color_name},
      {"g", GraphicsOperatorType::set_other_grey_color},
      {"rg", GraphicsOperatorType::set_other_rgb_color},
      {"k", GraphicsOperatorType::set_other_cmyk_color},

      {"d0", GraphicsOperatorType::set_glyph_width},
      {"d1", GraphicsOperatorType::set_glyph_width_bounding_box},

      {"MP", GraphicsOperatorType::marked_content_point},
      {"DP", GraphicsOperatorType::point_with_props},
      {"BMC", GraphicsOperatorType::begin_marked_content_seq},
      {"BDC", GraphicsOperatorType::begin_marked_content_seq_props},
      {"EMC", GraphicsOperatorType::end_marked_content_seq},

      {"BX", GraphicsOperatorType::begin_compat_sec},
      {"EX", GraphicsOperatorType::end_compat_sec},
  };

  return util::map::lookup_default(mapping, name,
                                   GraphicsOperatorType::unknown);
}

// Fetch an inline image dictionary entry by either its abbreviated or its long
// key (8.9.7, Table 93), since both spellings are permitted.
const Object &inline_image_entry(const Dictionary &dictionary,
                                 const std::string &abbrev,
                                 const std::string &full) {
  if (const Object &value = dictionary.get(abbrev); !value.is_null()) {
    return value;
  }
  return dictionary.get(full);
}

// Sample components of an inline image's colour space, but only for the device
// spaces that are self-contained in inline content. Named spaces (page
// `/ColorSpace` resources) and `/Indexed` arrays are not resolved here.
std::optional<std::int32_t> inline_color_components(const Object &color_space) {
  if (!color_space.is_name()) {
    return std::nullopt;
  }
  const std::string &name = color_space.as_name();
  if (name == "G" || name == "DeviceGray") {
    return 1;
  }
  if (name == "RGB" || name == "DeviceRGB") {
    return 3;
  }
  if (name == "CMYK" || name == "DeviceCMYK") {
    return 4;
  }
  return std::nullopt;
}

// Byte length of an inline image's raw data from its sample geometry, when
// that is knowable at all: the image must be unfiltered and in a device colour
// space. `nullopt` otherwise, leaving the caller to scan for `EI`.
std::optional<std::size_t>
inline_image_raw_length(const Dictionary &dictionary) {
  if (!inline_image_entry(dictionary, "F", "Filter").is_null()) {
    return std::nullopt;
  }

  std::int32_t components;
  std::int32_t bits_per_component;
  if (inline_image_entry(dictionary, "IM", "ImageMask")
          .as_bool_opt()
          .value_or(false)) {
    // A stencil mask is one bit per sample (8.9.6.2).
    components = 1;
    bits_per_component =
        image_integer(inline_image_entry(dictionary, "BPC", "BitsPerComponent"),
                      1)
            .value_or(0);
    if (bits_per_component != 1) {
      return std::nullopt;
    }
  } else {
    const std::optional<std::int32_t> resolved = inline_color_components(
        inline_image_entry(dictionary, "CS", "ColorSpace"));
    if (!resolved.has_value()) {
      return std::nullopt;
    }
    components = *resolved;
    bits_per_component =
        image_integer(inline_image_entry(dictionary, "BPC", "BitsPerComponent"),
                      8)
            .value_or(0);
  }

  const std::int32_t width =
      image_integer(inline_image_entry(dictionary, "W", "Width"), 0)
          .value_or(0);
  const std::int32_t height =
      image_integer(inline_image_entry(dictionary, "H", "Height"), 0)
          .value_or(0);
  if (width <= 0 || height <= 0 || !valid_image_bit_depth(bits_per_component)) {
    return std::nullopt;
  }

  // Sample rows are byte-aligned (8.9.5.2).
  const auto bits_per_row =
      static_cast<std::uint64_t>(width) * components * bits_per_component;
  const auto bytes_per_row = (bits_per_row + 7) / 8;
  if (bytes_per_row >
      std::string{}.max_size() / static_cast<std::size_t>(height)) {
    return std::nullopt;
  }
  return static_cast<std::size_t>(bytes_per_row) *
         static_cast<std::size_t>(height);
}

} // namespace

using char_type = std::streambuf::char_type;
using int_type = std::streambuf::int_type;
static constexpr int_type eof = std::streambuf::traits_type::eof();

GraphicsOperatorParser::GraphicsOperatorParser(std::istream &in,
                                               const Logger &logger)
    : m_parser(in), m_logger{logger} {}

std::istream &GraphicsOperatorParser::in() { return m_parser.in(); }

std::streambuf &GraphicsOperatorParser::sb() { return m_parser.sb(); }

Array GraphicsOperatorParser::read_operand_array() {
  m_parser.bumpc(); // `[`
  Array::Holder result;
  while (true) {
    m_parser.skip_whitespace_and_comments();
    if (const int_type c = m_parser.geti(); c == ']') {
      m_parser.bumpc();
      return Array(std::move(result));
    }
    if (m_parser.peek_number()) {
      try {
        std::visit([&](auto v) { result.emplace_back(v); },
                   m_parser.read_integer_or_real());
      } catch (const std::runtime_error &) {
        ODR_DEBUG(m_logger, "pdf: skipping a malformed number inside an array");
      }
    } else if (m_parser.peek_name()) {
      result.emplace_back(m_parser.read_name());
    } else if (m_parser.peek_string()) {
      std::visit([&](auto s) { result.emplace_back(std::move(s)); },
                 m_parser.read_string());
    } else if (m_parser.peek_array()) {
      result.emplace_back(m_parser.read_array());
    } else if (m_parser.peek_dictionary()) {
      result.emplace_back(m_parser.read_dictionary());
    } else if (const std::string word = m_parser.read_keyword();
               word == "true" || word == "false") {
      result.emplace_back(Boolean(word == "true"));
    } else if (word == "null") {
      result.emplace_back();
    } else if (word.empty()) {
      // a stray closing delimiter, or the end of the stream
      m_parser.bumpc();
    } else {
      ODR_DEBUG(m_logger, "pdf: skipping " << word << " inside an array");
    }
  }
}

GraphicsOperator GraphicsOperatorParser::read_operator() {
  GraphicsOperator result;

  m_parser.skip_whitespace_and_comments();

  std::string operator_name;
  while (true) {
    if (m_parser.peek_number()) {
      // a malformed number (`.020.594`) is dropped; the operator it belonged
      // to then fails its operand check and is skipped
      try {
        std::visit([&](auto v) { result.arguments.emplace_back(v); },
                   m_parser.read_integer_or_real());
      } catch (const std::runtime_error &) {
        ODR_DEBUG(m_logger, "pdf: skipping a malformed number in a content "
                            "stream");
      }
    } else if (m_parser.peek_name()) {
      result.arguments.emplace_back(m_parser.read_name());
    } else if (m_parser.peek_string()) {
      std::visit([&](auto s) { result.arguments.emplace_back(std::move(s)); },
                 m_parser.read_string());
    } else if (m_parser.peek_array()) {
      // the rest of a malformed array reads as operands of its own
      try {
        result.arguments.emplace_back(read_operand_array());
      } catch (const std::runtime_error &) {
        ODR_DEBUG(m_logger, "pdf: skipping a malformed array in a content "
                            "stream");
      }
    } else if (m_parser.peek_dictionary()) {
      result.arguments.emplace_back(m_parser.read_dictionary());
    } else {
      // A bareword is either a `true`/`false` literal (inline image
      // dictionaries carry them, 8.9.7) or the operator name ending the
      // arguments. `peek_boolean` cannot tell them apart — `f` and `Tj` share
      // their leading character with the keywords — so read the whole word.
      // It ends at a delimiter too: producers write `Tm(text)Tj`.
      operator_name = m_parser.read_keyword();
      if (operator_name == "true") {
        result.arguments.emplace_back(Boolean(true));
      } else if (operator_name == "false") {
        result.arguments.emplace_back(Boolean(false));
      } else {
        // A closing delimiter opens nothing, so no reader above consumes it and
        // an unmatched one would stall the caller's loop. Eat it and go on.
        if (operator_name.empty()) {
          if (const int_type c = m_parser.geti();
              c != eof &&
              ObjectParser::is_delimiter(static_cast<char_type>(c)) &&
              !m_parser.peek_name() && !m_parser.peek_string() &&
              !m_parser.peek_array() && !m_parser.peek_dictionary()) {
            ODR_DEBUG(m_logger, "pdf: skipping stray delimiter '" +
                                    std::string(1, static_cast<char_type>(c)) +
                                    "' in a content stream");
            m_parser.bumpc();
            m_parser.skip_whitespace_and_comments();
            continue;
          }
        }
        break;
      }
    }
    m_parser.skip_whitespace_and_comments();
  }

  result.type = operator_name_to_type(operator_name);
  if (result.type == GraphicsOperatorType::unknown) {
    ODR_DEBUG(m_logger,
              "pdf: unknown graphics operator '" + operator_name + "'");
  }

  // `BI <key val …> ID <bytes> EI` is one inline image (8.9.7). The key/value
  // pairs were just read as this operator's arguments; fold them into a
  // dictionary and capture the raw bytes (also stopping them from being
  // mis-tokenized as operators), so the operator carries `[dict, bytes]`.
  if (result.type == GraphicsOperatorType::begin_inline_image_data) {
    Dictionary dictionary = read_inline_image_dictionary(result.arguments);
    std::string data = read_inline_image_data(dictionary);
    result.arguments.clear();
    result.arguments.emplace_back(std::move(dictionary));
    result.arguments.emplace_back(StandardString(std::move(data)));
  }

  m_parser.skip_whitespace_and_comments();

  return result;
}

Dictionary GraphicsOperatorParser::read_inline_image_dictionary(
    const std::span<const Object> arguments) {
  // The inline dictionary is a flat run of name/value pairs (8.9.7).
  // Abbreviated keys are normalized to their long forms downstream.
  Dictionary dictionary;
  for (std::size_t i = 0; i + 1 < arguments.size(); i += 2) {
    if (arguments[i].is_name()) {
      dictionary[arguments[i].as_name()] = arguments[i + 1];
    }
  }
  return dictionary;
}

std::string
GraphicsOperatorParser::read_inline_image_data(const Dictionary &dictionary) {
  // Exactly one white-space character separates `ID` from the data (8.9.7).
  if (m_parser.geti() != eof) {
    m_parser.bumpc();
  }

  // A knowable byte length is the only reliable terminator: raw samples can
  // contain `E I <white-space>`, which the scan below would mistake for the
  // real `EI`, truncating the image and derailing the rest of the page.
  if (const std::optional<std::size_t> length =
          inline_image_raw_length(dictionary);
      length.has_value()) {
    std::string data;
    for (std::size_t i = 0; i < *length; ++i) {
      const int_type c = m_parser.geti();
      if (c == eof) {
        return data;
      }
      m_parser.bumpc();
      data += static_cast<char_type>(c);
    }
    // Consume the trailing `EI` (and the conventional white-space before it).
    m_parser.skip_whitespace();
    if (m_parser.geti() == 'E') {
      m_parser.bumpc();
      if (m_parser.geti() == 'I') {
        m_parser.bumpc();
      }
    }
    return data;
  }

  // A filtered payload encodes no length, so scan for `EI`. It also occurs
  // inside encoded bytes, so accept it only bracketed by white-space, which
  // makes a false match unlikely. The terminator is left out of the data.
  std::string data;
  while (true) {
    const int_type c = m_parser.geti();
    if (c == eof) {
      return data;
    }
    m_parser.bumpc();
    if (c == 'E') {
      const bool preceded_by_whitespace =
          data.empty() || ObjectParser::is_whitespace(data.back());
      if (preceded_by_whitespace && m_parser.geti() == 'I') {
        m_parser.bumpc();
        const int_type after = m_parser.geti();
        if (after == eof ||
            ObjectParser::is_whitespace(static_cast<char_type>(after))) {
          // Drop the single white-space separator that precedes `EI`: it is the
          // writer's delimiter, not part of the encoded payload, and a stray
          // trailing byte corrupts the filter chain (e.g. extends a Flate
          // stream's inflated length by one).
          if (!data.empty()) {
            data.pop_back();
          }
          return data;
        }
        data += 'E';
        data += 'I';
        continue;
      }
      data += 'E';
      continue;
    }
    data += static_cast<char_type>(c);
  }
}

} // namespace odr::internal::pdf
