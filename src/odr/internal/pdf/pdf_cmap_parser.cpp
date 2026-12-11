#include <odr/internal/pdf/pdf_cmap_parser.hpp>

#include <odr/internal/pdf/pdf_cmap.hpp>
#include <odr/internal/util/byte_string.hpp>
#include <odr/logger.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>

namespace odr::internal::pdf {

using char_type = std::streambuf::char_type;
using int_type = std::streambuf::int_type;
static constexpr int_type eof = std::streambuf::traits_type::eof();

namespace {

// Character codes are 1-4 bytes wide (ISO 32000-1 9.7.6.2), which is what lets
// one pack losslessly into a `std::uint32_t`. Call sites already skip
// out-of-spec entries, so the guards below only catch a stray new caller.
constexpr std::size_t max_code_width = 4;

// A conforming `bfrange`'s low/high codes differ only in their last byte
// (PDF 32000-1 §9.10.3), so a range spans at most 256 codes, and a longer one
// is taken as malformed.
constexpr std::uint32_t max_bfrange_span = 0xff;

bool valid_code_width(const std::size_t width) {
  return width >= 1 && width <= max_code_width;
}

/// A code (or its destination) arrives as a big-endian byte string, e.g. from a
/// hex string `<0041>`.
std::uint32_t code_to_uint(const std::string &code) {
  if (!valid_code_width(code.size())) {
    throw std::invalid_argument("pdf: CMap code width out of range");
  }
  return util::byte_string::read_uint_be(code, code.size());
}

std::string uint_to_code(std::uint32_t value, const std::size_t width) {
  if (!valid_code_width(width)) {
    throw std::invalid_argument("pdf: CMap code width out of range");
  }
  std::string code(width, '\0');
  for (std::size_t i = 0; i < width; ++i) {
    code[width - 1 - i] = static_cast<char>(value & 0xff);
    value >>= 8;
  }
  return code;
}

/// A `bfchar`/`bfrange` destination is a UTF-16BE byte string, hence an even
/// number of bytes.
std::u16string utf16be_to_u16string(const std::string &bytes) {
  if (bytes.size() % 2 != 0) {
    throw std::invalid_argument("pdf: UTF-16BE byte string of odd length");
  }
  std::u16string result;
  result.reserve(bytes.size() / 2);
  for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
    result.push_back(
        static_cast<char16_t>((static_cast<std::uint8_t>(bytes[i]) << 8) |
                              static_cast<std::uint8_t>(bytes[i + 1])));
  }
  return result;
}

} // namespace

CMapParser::CMapParser(std::istream &in, const Logger &logger)
    : m_parser(in), m_logger{logger} {}

std::istream &CMapParser::in() { return m_parser.in(); }

std::streambuf &CMapParser::sb() { return m_parser.sb(); }

const ObjectParser &CMapParser::parser() { return m_parser; }

std::variant<Object, std::string> CMapParser::read_token() {
  if (m_parser.peek_number()) {
    // a CMap name with spaces (cairo) leaves bare words such as `-`
    try {
      return std::visit([](auto n) { return Object(n); },
                        m_parser.read_integer_or_real());
    } catch (const std::runtime_error &) {
      ODR_WARNING(m_logger, "pdf: skipping a malformed number in a CMap");
      return std::string();
    }
  }
  if (m_parser.peek_string()) {
    return std::visit([](auto s) { return Object(std::move(s)); },
                      m_parser.read_string());
  }
  if (m_parser.peek_name()) {
    return Object(m_parser.read_name());
  }
  // A dictionary is only ever an operand of `def`, which the loop ignores.
  // Acrobat PDFWriter writes PostScript inside it
  // (`/CIDSystemInfo << /Registry (x) def >>`), so it is not parsed.
  if (m_parser.peek_dictionary()) {
    m_parser.expect_characters("<<");
    return std::string("<<");
  }

  std::string token;
  while (true) {
    const int_type i = m_parser.geti();
    if (i == eof) {
      return token;
    }
    const auto c = static_cast<char_type>(i);
    if (ObjectParser::is_whitespace(c)) {
      return token;
    }
    if (ObjectParser::is_delimiter(c)) {
      if (token.empty()) {
        token += m_parser.bumpc();
      }
      return token;
    }
    m_parser.bumpc();
    token += c;
  }
}

void CMapParser::read_codespacerange(const std::uint32_t n, CMap &cmap) {
  m_parser.skip_whitespace_and_comments();
  for (std::uint32_t i = 0; i < n; ++i) {
    std::string low = m_parser.read_object().as_string();
    m_parser.skip_whitespace_and_comments();
    std::string high = m_parser.read_object().as_string();
    m_parser.skip_whitespace_and_comments();

    if (low.size() != high.size() || !valid_code_width(low.size())) {
      ODR_WARNING(m_logger, "pdf: skipping out-of-spec codespace range (low "
                                << low.size() << " bytes, high " << high.size()
                                << " bytes)");
      continue; // skip an out-of-spec range, keep parsing the rest
    }
    cmap.add_codespace_range(low, high);
  }
}

void CMapParser::read_bfchar(const std::uint32_t n, CMap &cmap) {
  m_parser.skip_whitespace_and_comments();
  for (std::uint32_t i = 0; i < n; ++i) {
    std::string code = m_parser.read_object().as_string();
    m_parser.skip_whitespace_and_comments();
    std::string destination = m_parser.read_object().as_string();
    m_parser.skip_whitespace_and_comments();

    if (!valid_code_width(code.size()) || destination.size() % 2 != 0) {
      ODR_WARNING(m_logger, "pdf: skipping malformed bfchar entry (code "
                                << code.size() << " bytes, destination "
                                << destination.size() << " bytes)");
      continue; // skip a malformed mapping, keep the rest of the CMap
    }
    cmap.map_single(std::move(code), utf16be_to_u16string(destination));
  }
}

void CMapParser::read_bfrange(const std::uint32_t n, CMap &cmap) {
  m_parser.skip_whitespace_and_comments();
  for (std::uint32_t i = 0; i < n; ++i) {
    std::string low = m_parser.read_object().as_string();
    m_parser.skip_whitespace_and_comments();
    std::string high = m_parser.read_object().as_string();
    m_parser.skip_whitespace_and_comments();
    Object destination = m_parser.read_object();
    m_parser.skip_whitespace_and_comments();

    if (low.size() != high.size() || !valid_code_width(low.size())) {
      ODR_WARNING(m_logger, "pdf: skipping out-of-spec bfrange (low "
                                << low.size() << " bytes, high " << high.size()
                                << " bytes)");
      continue; // skip an out-of-spec range, keep parsing the rest
    }
    const std::size_t width = low.size();
    const std::uint32_t low_code = code_to_uint(low);
    const std::uint32_t high_code = code_to_uint(high);
    if (high_code < low_code) {
      ODR_WARNING(m_logger, "pdf: skipping reversed bfrange (low 0x"
                                << std::hex << low_code << ", high 0x"
                                << high_code << ")");
      continue; // a reversed range would otherwise wrap `code` below
    }
    if (high_code - low_code > max_bfrange_span) {
      ODR_WARNING(m_logger, "pdf: skipping oversized bfrange (0x"
                                << std::hex << low_code << "-0x" << high_code
                                << " spans more than " << std::dec
                                << (max_bfrange_span + 1) << " codes)");
      continue;
    }
    // The span fits in 32 bits without wrapping, so the loop below can count.
    const std::uint32_t span = high_code - low_code;

    if (destination.is_array()) {
      // `<lo> <hi> [ <dst0> <dst1> … ]`: one destination per code, in order.
      const Array &destinations = destination.as_array();
      for (std::uint32_t offset = 0;
           offset <= span && offset < destinations.size(); ++offset) {
        const Object &element = destinations[offset];
        if (!element.is_string()) {
          ODR_WARNING(m_logger,
                      "pdf: skipping non-string bfrange array destination");
          continue;
        }
        const std::string &dst = element.as_string();
        if (dst.size() % 2 != 0) {
          ODR_WARNING(m_logger,
                      "pdf: skipping odd-length bfrange array destination ("
                          << dst.size() << " bytes)");
          continue;
        }
        cmap.map_single(uint_to_code(low_code + offset, width),
                        utf16be_to_u16string(dst));
      }
    } else if (destination.is_string()) {
      // `<lo> <hi> <dst>`: the destination's last UTF-16 unit increments across
      // the code range (7.9.3).
      const std::string &dst = destination.as_string();
      if (dst.size() % 2 != 0) {
        ODR_WARNING(m_logger,
                    "pdf: skipping bfrange with odd-length destination ("
                        << dst.size() << " bytes)");
        continue;
      }
      cmap.map_range(low_code, high_code, width, utf16be_to_u16string(dst));
    }
  }
}

void CMapParser::read_cidchar(const std::uint32_t n, CMap &cmap) {
  m_parser.skip_whitespace_and_comments();
  for (std::uint32_t i = 0; i < n; ++i) {
    std::string code = m_parser.read_object().as_string();
    m_parser.skip_whitespace_and_comments();
    const Object cid = m_parser.read_object();
    m_parser.skip_whitespace_and_comments();

    const auto value = cid.as_integer_opt();
    if (!valid_code_width(code.size()) || !value.has_value() || *value < 0 ||
        *value > 65535) {
      ODR_WARNING(m_logger, "pdf: skipping malformed cidchar entry (code "
                                << code.size() << " bytes)");
      continue; // skip a malformed mapping, keep the rest of the CMap
    }
    cmap.map_cid_char(std::move(code), static_cast<std::uint32_t>(*value));
  }
}

void CMapParser::read_cidrange(const std::uint32_t n, CMap &cmap) {
  m_parser.skip_whitespace_and_comments();
  for (std::uint32_t i = 0; i < n; ++i) {
    std::string low = m_parser.read_object().as_string();
    m_parser.skip_whitespace_and_comments();
    std::string high = m_parser.read_object().as_string();
    m_parser.skip_whitespace_and_comments();
    const Object cid = m_parser.read_object();
    m_parser.skip_whitespace_and_comments();

    const auto value = cid.as_integer_opt();
    if (low.size() != high.size() || !valid_code_width(low.size()) ||
        !value.has_value() || *value < 0 || *value > 65535) {
      ODR_WARNING(m_logger, "pdf: skipping out-of-spec cidrange (low "
                                << low.size() << " bytes, high " << high.size()
                                << " bytes)");
      continue; // skip an out-of-spec range, keep parsing the rest
    }
    const std::uint32_t low_code = code_to_uint(low);
    const std::uint32_t high_code = code_to_uint(high);
    if (high_code < low_code) {
      ODR_WARNING(m_logger, "pdf: skipping reversed cidrange (low 0x"
                                << std::hex << low_code << ", high 0x"
                                << high_code << ")");
      continue; // a reversed range would map codes to nonsense CIDs
    }
    // CID values are limited to 65535 (ISO 32000-1 Annex C, Table C.1).
    if (high_code - low_code > 65535 - static_cast<std::uint32_t>(*value)) {
      ODR_WARNING(m_logger, "pdf: skipping CID range past 65535");
      continue;
    }
    cmap.add_cid_range(low_code, high_code, static_cast<std::uint32_t>(*value),
                       low.size());
  }
}

CMap CMapParser::parse_cmap() {
  CMap cmap;

  std::optional<std::int64_t> last_int;
  while (true) {
    m_parser.skip_whitespace_and_comments();
    if (m_parser.geti() == eof) {
      break;
    }
    const Token token = read_token();
    if (const auto *object = std::get_if<Object>(&token)) {
      last_int = object->as_integer_opt();
    } else {
      // A bad count loses only its own block: the records then pass through
      // this loop as operands.
      const auto read_records =
          [&](void (CMapParser::*read)(std::uint32_t, CMap &)) {
            if (!last_int.has_value() || *last_int < 0 ||
                *last_int > std::numeric_limits<std::uint32_t>::max()) {
              ODR_WARNING(m_logger, "pdf: skipping CMap block with an invalid "
                                    "record count");
              return;
            }
            (this->*read)(static_cast<std::uint32_t>(*last_int), cmap);
          };
      if (const std::string &command = std::get<std::string>(token);
          command == "begincodespacerange") {
        read_records(&CMapParser::read_codespacerange);
      } else if (command == "beginbfchar") {
        read_records(&CMapParser::read_bfchar);
      } else if (command == "beginbfrange") {
        read_records(&CMapParser::read_bfrange);
      } else if (command == "begincidchar") {
        read_records(&CMapParser::read_cidchar);
      } else if (command == "begincidrange") {
        read_records(&CMapParser::read_cidrange);
      } else if (command == "endcmap") {
        break;
      } else if (command == "usecmap") {
        // `/BaseCMap usecmap` inherits another CMap (ISO 32000-1 9.7.5.3).
        // We do not resolve the base, so what is declared locally may be an
        // override-only subset; flagging it stops callers from splitting the
        // inherited (e.g. 2-byte) codes by an incomplete codespace.
        cmap.mark_inherits_external_cmap();
        ODR_WARNING(m_logger,
                    "pdf: unresolved 'usecmap'; local codespace not treated as "
                    "authoritative");
      }
      last_int.reset();
    }
  }

  return cmap;
}

} // namespace odr::internal::pdf
