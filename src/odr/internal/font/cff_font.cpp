#include <odr/internal/font/cff_font.hpp>

#include <odr/internal/font/cff_standard_strings.hpp>
#include <odr/internal/pdf/pdf_encoding.hpp>
#include <odr/internal/util/byte_string.hpp>
#include <odr/internal/util/number_util.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

namespace odr::internal::font::cff {

namespace {

/// Two-byte operators (`escape b`) are folded into the one-byte keyspace as
/// `escape_op_base + b` so a single map keys every operator.
constexpr std::uint16_t escape_op_base = 1200;

/// CFF Top/Private DICT operators we care about. Two-byte (escape `12 b`)
/// operators are encoded as `escape_op_base + b` so they share one keyspace.
enum Operator : std::uint16_t {
  op_charset = 15,
  op_encoding = 16,
  op_char_strings = 17,
  op_private = 18,
  op_subrs = 19,
  op_default_width_x = 20,
  op_nominal_width_x = 21,
  op_font_matrix = 1207,
  op_font_bbox = 5,
  op_ros = 1230,
  op_charstring_type = 1206,
  op_fd_array = 1236,
  op_fd_select = 1237,
};

/// Number-operand byte markers shared by DICT data and Type2 charstrings
/// (Adobe TN #5176 Table 3 / TN #5177). Bytes 32..254 encode small integers
/// directly; these are the out-of-band markers.
enum NumberMarker : std::uint8_t {
  marker_escape = 12,   // two-byte operator escape (DICT/charstring)
  marker_shortint = 28, // big-endian int16 follows
  marker_longint = 29,  // big-endian int32 follows (DICT only)
  marker_real = 30,     // packed-BCD real follows (DICT only)
  marker_int_min = 32,  // first byte of the direct small-integer range
  marker_fixed = 255,   // 16.16 fixed follows (charstring only)
};

/// BCD nibble codes for a DICT real number (Adobe TN #5176 Table 5).
enum RealNibble : std::uint8_t {
  nibble_dot = 0x0a,
  nibble_exp = 0x0b,
  nibble_exp_neg = 0x0c,
  nibble_minus = 0x0e,
  nibble_end = 0x0f,
};

/// Type2 charstring operators relevant to leading-width detection (Adobe
/// TN #5177).
enum CharstringOp : std::uint8_t {
  cs_hstem = 1,
  cs_vstem = 3,
  cs_vmoveto = 4,
  cs_callsubr = 10,
  cs_return = 11,
  cs_endchar = 14,
  cs_hstemhm = 18,
  cs_hintmask = 19,
  cs_cntrmask = 20,
  cs_rmoveto = 21,
  cs_hmoveto = 22,
  cs_vstemhm = 23,
  cs_callgsubr = 29,
};

/// The number a subroutine operand is offset by (Adobe TN #5177 "callsubr").
[[nodiscard]] std::int32_t subr_bias(const std::size_t count) {
  return count < 1240 ? 107 : count < 33900 ? 1131 : 32768;
}

namespace bs = util::byte_string;

/// CFF is offset-addressed, so these adapt `byte_string`'s front-relative reads
/// to an absolute offset @p p into the buffer. An out-of-range @p p yields an
/// empty view, which `byte_string` reports as a (throwing) short read.
[[nodiscard]] std::string_view at(const std::string_view d,
                                  const std::size_t p) {
  return p <= d.size() ? d.substr(p) : std::string_view{};
}

[[nodiscard]] std::uint8_t u8(const std::string_view d, const std::size_t p) {
  return bs::read_u8(at(d, p));
}

/// Read a big-endian unsigned of @p size bytes (1..4) at @p p.
[[nodiscard]] std::uint32_t read_be(const std::string_view d,
                                    const std::size_t p,
                                    const std::uint32_t size) {
  return bs::read_uint_be(at(d, p), size);
}

std::string_view checked_slice(const std::string_view bytes,
                               const std::size_t offset,
                               const std::size_t length) {
  if (offset > bytes.size() || length > bytes.size() - offset) {
    throw std::runtime_error("cff: range exceeds font data");
  }
  return bytes.substr(offset, length);
}

std::uint32_t dict_offset(const double value) {
  const std::optional<std::uint32_t> result =
      util::number::to_integer<std::uint32_t>(value);
  if (!result.has_value()) {
    throw std::runtime_error("cff: invalid DICT offset or length");
  }
  return *result;
}

/// A parsed DICT: operator -> operands. Reals are decoded to double; integers
/// stay exact within double range (CFF integers fit).
using Dict = std::map<std::uint16_t, std::vector<double>>;

/// A DICT operand as an FWord. Clamping keeps an out-of-range operand out of
/// the undefined double -> int16 conversion.
[[nodiscard]] std::int16_t to_fword(const double value) {
  return static_cast<std::int16_t>(std::clamp(value, -32768.0, 32767.0));
}

/// Parse one bounded CFF DICT (Adobe TN #5176 section 4).
[[nodiscard]] Dict parse_dict(const std::string_view d) {
  Dict dict;
  std::vector<double> operands;
  std::size_t p = 0;
  while (p < d.size()) {
    const std::uint8_t b0 = u8(d, p);
    if (b0 <= 21) {
      // operator
      std::uint16_t op = b0;
      ++p;
      if (b0 == marker_escape) {
        op = escape_op_base + u8(d, p);
        ++p;
      }
      dict[op] = operands;
      operands.clear();
    } else if (b0 == marker_shortint) {
      operands.push_back(static_cast<std::int16_t>(read_be(d, p + 1, 2)));
      p += 3;
    } else if (b0 == marker_longint) {
      operands.push_back(static_cast<std::int32_t>(read_be(d, p + 1, 4)));
      p += 5;
    } else if (b0 == marker_real) {
      // real number: packed BCD nibbles, terminated by nibble_end.
      ++p;
      std::string number;
      bool done = false;
      while (!done && p < d.size()) {
        const std::uint8_t byte = u8(d, p++);
        for (const std::uint8_t nibble :
             {static_cast<std::uint8_t>(byte >> 4),
              static_cast<std::uint8_t>(byte & 0x0f)}) {
          if (nibble <= 9) {
            number += static_cast<char>('0' + nibble);
          } else if (nibble == nibble_dot) {
            number += '.';
          } else if (nibble == nibble_exp) {
            number += 'E';
          } else if (nibble == nibble_exp_neg) {
            number += "E-";
          } else if (nibble == nibble_minus) {
            number += '-';
          } else if (nibble == nibble_end) {
            done = true;
            break;
          }
        }
      }
      // An unreadable real reads as zero, so it does not refuse the font.
      const std::optional<double> value = util::number::parse(number);
      operands.push_back(value.has_value() && std::isfinite(*value) ? *value
                                                                    : 0.0);
    } else if (b0 >= 32 && b0 <= 246) {
      operands.push_back(static_cast<std::int32_t>(b0) - 139);
      ++p;
    } else if (b0 >= 247 && b0 <= 250) {
      operands.push_back((static_cast<std::int32_t>(b0) - 247) * 256 +
                         u8(d, p + 1) + 108);
      p += 2;
    } else if (b0 >= 251 && b0 <= 254) {
      operands.push_back(-(static_cast<std::int32_t>(b0) - 251) * 256 -
                         u8(d, p + 1) - 108);
      p += 2;
    } else {
      throw std::runtime_error("cff: invalid DICT byte");
    }
    if (operands.size() > 48) {
      throw std::runtime_error("cff: too many DICT operands");
    }
  }
  return dict;
}

/// Predefined charset ids (Adobe TN #5176 §13). A Top DICT `/charset` of 0/1/2
/// (or an omitted `/charset`, defaulting to 0) selects one of these instead of
/// a charset offset.
enum PredefinedCharset : std::uint32_t {
  predefined_charset_iso_adobe = 0,
  predefined_charset_expert = 1,
  predefined_charset_expert_subset = 2,
};

/// Predefined Expert charset: glyph -> SID (Adobe TN #5176 Appendix C). The
/// ISOAdobe charset is the identity (SID == GID) so it needs no table.
constexpr auto expert_charset = std::to_array<std::uint16_t>(
    {0,   1,   229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 13,  14,
     15,  99,  239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 27,  28,
     249, 250, 251, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262,
     263, 264, 265, 266, 109, 110, 267, 268, 269, 270, 271, 272, 273, 274,
     275, 276, 277, 278, 279, 280, 281, 282, 283, 284, 285, 286, 287, 288,
     289, 290, 291, 292, 293, 294, 295, 296, 297, 298, 299, 300, 301, 302,
     303, 304, 305, 306, 307, 308, 309, 310, 311, 312, 313, 314, 315, 316,
     317, 318, 158, 155, 163, 319, 320, 321, 322, 323, 324, 325, 326, 150,
     164, 169, 327, 328, 329, 330, 331, 332, 333, 334, 335, 336, 337, 338,
     339, 340, 341, 342, 343, 344, 345, 346, 347, 348, 349, 350, 351, 352,
     353, 354, 355, 356, 357, 358, 359, 360, 361, 362, 363, 364, 365, 366,
     367, 368, 369, 370, 371, 372, 373, 374, 375, 376, 377, 378});

/// Predefined ExpertSubset charset: glyph -> SID (Adobe TN #5176 Appendix C).
constexpr auto expert_subset_charset = std::to_array<std::uint16_t>(
    {0,   1,   231, 232, 235, 236, 237, 238, 13,  14,  15,  99,  239, 240, 241,
     242, 243, 244, 245, 246, 247, 248, 27,  28,  249, 250, 251, 253, 254, 255,
     256, 257, 258, 259, 260, 261, 262, 263, 264, 265, 266, 109, 110, 267, 268,
     269, 270, 272, 300, 301, 302, 305, 314, 315, 158, 155, 163, 320, 321, 322,
     323, 324, 325, 326, 150, 164, 169, 327, 328, 329, 330, 331, 332, 333, 334,
     335, 336, 337, 338, 339, 340, 341, 342, 343, 344, 345, 346});

} // namespace

bool CffFont::is_cff(const std::string_view data) {
  // major version 1, header size >= 4, offSize in 1..4.
  return data.size() >= 4 && static_cast<std::uint8_t>(data[0]) == 1 &&
         static_cast<std::uint8_t>(data[2]) >= 4 &&
         static_cast<std::uint8_t>(data[3]) >= 1 &&
         static_cast<std::uint8_t>(data[3]) <= 4;
}

CffFont::CffFont(std::string data, std::map<std::int32_t, std::string> encoding)
    : m_data{std::move(data)}, m_encoding{std::move(encoding)} {
  parse();
}

std::vector<CffFont::Range> CffFont::read_index(const std::uint32_t offset,
                                                std::uint32_t &end) const {
  const std::string_view d = at(m_data, offset);
  const std::uint16_t count = bs::read_u16_be(d);
  if (count == 0) {
    end = offset + 2;
    return {};
  }
  const std::uint8_t off_size = u8(d, 2);
  if (off_size < 1 || off_size > 4) {
    throw std::runtime_error("cff: bad INDEX offSize");
  }
  const std::size_t data_base = 3 + (std::size_t{count} + 1) * off_size;
  (void)checked_slice(d, 0, data_base);
  std::uint32_t prev = read_be(d, 3, off_size);
  std::vector<Range> members;
  members.reserve(count);
  for (std::size_t i = 1; i <= count; ++i) {
    const std::uint32_t next = read_be(d, 3 + i * off_size, off_size);
    if (next < prev || next - 1 > d.size() - data_base) {
      throw std::runtime_error("cff: invalid INDEX member range");
    }
    members.push_back(
        {static_cast<std::uint32_t>(offset + data_base + prev - 1),
         next - prev});
    prev = next;
  }
  end = static_cast<std::uint32_t>(offset + data_base + prev - 1);
  return members;
}

void CffFont::parse() {
  const std::string_view d{m_data};
  if (!is_cff(d) || !std::in_range<std::uint32_t>(d.size())) {
    throw std::runtime_error("cff: not a CFF font");
  }
  const std::uint8_t header_size = u8(d, 2);

  std::uint32_t pos = header_size;
  std::uint32_t end = 0;

  // Name INDEX (one entry per font; we read the first as the font name).
  const std::vector<Range> names = read_index(pos, end);
  if (!names.empty()) {
    m_name = std::string(d.substr(names[0].offset, names[0].length));
  }
  pos = end;

  // Top DICT INDEX (one entry — the font's Top DICT).
  const std::vector<Range> top_dicts = read_index(pos, end);
  if (top_dicts.empty()) {
    throw std::runtime_error("cff: empty Top DICT INDEX");
  }
  pos = end;

  // String INDEX (custom strings, SID >= 391).
  m_strings = read_index(pos, end);
  pos = end;

  m_global_subrs = read_index(pos, end);

  parse_top_dict(top_dicts[0]);
}

void CffFont::parse_top_dict(const Range top_dict) {
  const std::string_view d{m_data};
  const Dict dict =
      parse_dict(checked_slice(d, top_dict.offset, top_dict.length));

  m_cid_keyed = dict.contains(op_ros);

  if (const auto it = dict.find(op_font_matrix);
      it != dict.end() && it->second.size() == 6 && it->second[0] != 0.0) {
    // unitsPerEm = 1 / FontMatrix[0] (design units per em).
    const double upm = 1.0 / it->second[0];
    if (upm >= 0.5 && upm < 65535.5) {
      m_units_per_em = static_cast<std::uint16_t>(std::lround(upm));
    }
  }

  if (const auto it = dict.find(op_font_bbox);
      it != dict.end() && it->second.size() == 4) {
    m_bbox = {to_fword(it->second[0]), to_fword(it->second[1]),
              to_fword(it->second[2]), to_fword(it->second[3])};
  }

  if (const auto it = dict.find(op_char_strings); it != dict.end()) {
    std::uint32_t end = 0;
    m_charstrings = read_index(dict_offset(it->second.at(0)), end);
  }

  if (const auto it = dict.find(op_private);
      it != dict.end() && it->second.size() == 2) {
    const auto size = dict_offset(it->second[0]);
    const auto offset = dict_offset(it->second[1]);
    m_private = parse_private_dict({offset, size});
  }

  // A CID-keyed font keeps its Private DICTs per FD, not in the Top DICT.
  if (const auto it = dict.find(op_fd_array); it != dict.end()) {
    parse_fd_array(dict_offset(it->second.at(0)));
  }
  if (const auto it = dict.find(op_fd_select); it != dict.end()) {
    parse_fd_select(dict_offset(it->second.at(0)));
  }

  // charset: an offset past the predefined ids (0/1/2) is a custom charset;
  // 0/1/2 (or an omitted `/charset`, defaulting to 0 = ISOAdobe) select a
  // predefined charset. CID-keyed fonts always carry a custom (CID) charset, so
  // the predefined name charsets only apply to name-keyed fonts.
  std::uint32_t charset = predefined_charset_iso_adobe;
  if (const auto it = dict.find(op_charset); it != dict.end()) {
    charset = dict_offset(it->second.at(0));
  }
  if (charset > predefined_charset_expert_subset) {
    parse_charset(charset);
  } else if (!m_cid_keyed) {
    load_predefined_charset(charset);
  }

  // 0 is StandardEncoding; the predefined Expert encoding (1) is not modelled.
  // A broken encoding keeps the codes read so far: the glyphs do not need it.
  if (const auto it = dict.find(op_encoding);
      it != dict.end() && !m_cid_keyed) {
    try {
      if (const std::uint32_t encoding = dict_offset(it->second.at(0));
          encoding > 1) {
        parse_encoding(encoding);
      }
    } catch (const std::exception &) { // NOLINT(bugprone-empty-catch)
    }
  }
}

void CffFont::load_predefined_charset(const std::uint32_t id) {
  const std::uint16_t glyphs = glyph_count();
  m_charset.assign(glyphs, 0); // glyph 0 (.notdef) -> SID 0
  if (id == predefined_charset_iso_adobe) {
    // ISOAdobe is the identity: glyph i carries SID i (Adobe TN #5176 App. C).
    for (std::uint16_t gid = 1; gid < glyphs; ++gid) {
      m_charset[gid] = gid;
    }
    return;
  }
  const std::span<const std::uint16_t> table =
      id == predefined_charset_expert
          ? std::span<const std::uint16_t>(expert_charset)
          : std::span<const std::uint16_t>(expert_subset_charset);
  for (std::uint16_t gid = 1; gid < glyphs && gid < table.size(); ++gid) {
    m_charset[gid] = table[gid];
  }
}

CffFont::PrivateDict
CffFont::parse_private_dict(const Range private_dict) const {
  PrivateDict result;
  if (private_dict.length == 0) {
    return result;
  }
  const std::string_view d{m_data};
  const Dict dict =
      parse_dict(checked_slice(d, private_dict.offset, private_dict.length));
  if (const auto it = dict.find(op_default_width_x); it != dict.end()) {
    result.default_width = it->second.at(0);
  }
  if (const auto it = dict.find(op_nominal_width_x); it != dict.end()) {
    result.nominal_width = it->second.at(0);
  }
  // The local Subr INDEX is addressed from the Private DICT's own start. The
  // sum goes through `dict_offset` too, so it cannot wrap.
  if (const auto it = dict.find(op_subrs); it != dict.end()) {
    const double offset = dict_offset(it->second.at(0));
    std::uint32_t end = 0;
    result.subrs = read_index(dict_offset(private_dict.offset + offset), end);
  }
  return result;
}

void CffFont::parse_fd_array(const std::uint32_t offset) {
  const std::string_view d{m_data};
  std::uint32_t end = 0;
  for (const Range font_dict : read_index(offset, end)) {
    const Dict dict =
        parse_dict(checked_slice(d, font_dict.offset, font_dict.length));
    PrivateDict private_dict;
    if (const auto it = dict.find(op_private);
        it != dict.end() && it->second.size() == 2) {
      private_dict = parse_private_dict(
          {dict_offset(it->second[1]), dict_offset(it->second[0])});
    }
    m_fd_private.push_back(std::move(private_dict));
  }
}

void CffFont::parse_fd_select(const std::uint32_t offset) {
  const std::string_view d = at(m_data, offset);
  const std::uint16_t glyphs = glyph_count();
  const std::uint8_t format = u8(d, 0);

  if (format == 0) {
    m_fd_select.reserve(glyphs);
    for (std::uint16_t gid = 0; gid < glyphs; ++gid) {
      m_fd_select.push_back(u8(d, 1 + gid));
    }
    return;
  }
  if (format != 3) {
    throw std::runtime_error("cff: unknown FDSelect format");
  }

  // format 3: ranges of [first, next first) sharing one FD, then a sentinel
  const auto ranges = static_cast<std::uint16_t>(read_be(d, 1, 2));
  m_fd_select.assign(glyphs, 0);
  for (std::uint16_t i = 0; i < ranges; ++i) {
    const std::size_t entry = 3 + 3 * std::size_t{i};
    const auto first = static_cast<std::uint16_t>(read_be(d, entry, 2));
    const std::uint8_t fd = u8(d, entry + 2);
    const auto next = static_cast<std::uint16_t>(read_be(d, entry + 3, 2));
    // An FD index out of range falls back in `private_dict_for_glyph`.
    for (std::uint32_t gid = first; gid < next && gid < glyphs; ++gid) {
      m_fd_select[gid] = fd;
    }
  }
}

const CffFont::PrivateDict &
CffFont::private_dict_for_glyph(const std::uint16_t glyph) const {
  if (!m_fd_private.empty()) {
    const std::size_t fd = glyph < m_fd_select.size() ? m_fd_select[glyph] : 0;
    if (fd < m_fd_private.size()) {
      return m_fd_private[fd];
    }
  }
  return m_private;
}

void CffFont::parse_charset(const std::uint32_t offset) {
  const std::string_view d = at(m_data, offset);
  const std::uint16_t glyphs = glyph_count();
  m_charset.assign(glyphs, 0); // glyph 0 (.notdef) -> SID/CID 0

  const std::uint8_t format = u8(d, 0);
  std::size_t p = 1;
  std::uint16_t gid = 1; // glyph 0 is implicit
  if (format == 0) {
    for (; gid < glyphs; ++gid) {
      m_charset[gid] = static_cast<std::uint16_t>(read_be(d, p, 2));
      p += 2;
    }
  } else if (format == 1 || format == 2) {
    const std::uint32_t n_left_size = (format == 1) ? 1 : 2;
    while (gid < glyphs) {
      const auto first = static_cast<std::uint16_t>(read_be(d, p, 2));
      p += 2;
      const std::uint32_t n_left = read_be(d, p, n_left_size);
      p += n_left_size;
      // A last range past the glyph count is clipped.
      for (std::uint32_t i = 0;
           i <= n_left && gid < glyphs && first + i <= 0xFFFF; ++i, ++gid) {
        m_charset[gid] = static_cast<std::uint16_t>(first + i);
      }
    }
  } else {
    throw std::runtime_error("cff: unknown charset format");
  }
}

void CffFont::parse_encoding(const std::uint32_t offset) {
  const std::string_view d = at(m_data, offset);
  const std::uint8_t format = u8(d, 0);
  const std::uint8_t count = u8(d, 1);
  std::size_t p = 2;
  std::uint16_t gid = 1; // glyph 0 is implicit
  if ((format & 0x7f) == 0) {
    for (; gid <= count; ++gid) {
      m_encoding[u8(d, p++)] = glyph_name(gid);
    }
  } else if ((format & 0x7f) == 1) {
    for (std::uint8_t i = 0; i < count; ++i) {
      const std::uint8_t first = u8(d, p++);
      const std::uint8_t n_left = u8(d, p++);
      for (std::uint32_t j = 0; j <= n_left; ++j, ++gid) {
        m_encoding[first + j] = glyph_name(gid);
      }
    }
  } else {
    throw std::runtime_error("cff: unknown Encoding format");
  }
  if ((format & 0x80) != 0) {
    const std::uint8_t supplements = u8(d, p++);
    for (std::uint8_t i = 0; i < supplements; ++i, p += 3) {
      m_encoding[u8(d, p)] =
          string_for_sid(static_cast<std::uint16_t>(read_be(d, p + 1, 2)));
    }
  }
}

std::string CffFont::string_for_sid(const std::uint16_t sid) const {
  // SID 0..390 index the generated CFF standard strings; 391+ index the font's
  // String INDEX.
  if (sid < cff_standard_strings_size) {
    return std::string(cff_standard_strings[sid]);
  }
  const auto index =
      static_cast<std::uint16_t>(sid - cff_standard_strings_size);
  if (index >= m_strings.size()) {
    return {};
  }
  const std::string_view d{m_data};
  return std::string(
      d.substr(m_strings[index].offset, m_strings[index].length));
}

std::optional<std::uint16_t>
CffFont::sid_for_string(const std::string_view string) const {
  for (std::uint16_t sid = 0; sid < cff_standard_strings_size; ++sid) {
    if (cff_standard_strings[sid] == string) {
      return sid;
    }
  }
  const std::string_view d{m_data};
  for (std::size_t index = 0; index < m_strings.size(); ++index) {
    const std::size_t sid = cff_standard_strings_size + index;
    if (sid > 0xffff) {
      break;
    }
    if (d.substr(m_strings[index].offset, m_strings[index].length) == string) {
      return static_cast<std::uint16_t>(sid);
    }
  }
  return std::nullopt;
}

std::optional<double>
CffFont::charstring_width(const std::uint16_t glyph) const {
  if (glyph >= m_charstrings.size()) {
    return std::nullopt;
  }
  const std::vector<Range> &local_subrs = private_dict_for_glyph(glyph).subrs;
  const auto slice = [&](const Range range) {
    return checked_slice(m_data, range.offset, range.length);
  };

  // Walk operands until the first width-bearing operator, into subroutines
  // too: a width is often pushed before a call whose subroutine holds the first
  // stem. The Type2 width, when present, is the first operand and makes the
  // operand count exceed the operator's nominal arity (Adobe TN #5177,
  // "width").
  constexpr std::size_t max_operands = 48;
  constexpr std::size_t max_call_depth = 10;
  // subroutines that call each other several times multiply
  constexpr std::size_t max_calls = 1000;
  std::size_t calls = 0;
  std::vector<double> operands;
  std::vector<std::pair<std::string_view, std::size_t>> callers;
  std::string_view d = slice(m_charstrings[glyph]);
  std::size_t p = 0;
  while (true) {
    if (p >= d.size()) {
      if (callers.empty()) {
        return std::nullopt;
      }
      std::tie(d, p) = callers.back();
      callers.pop_back();
      continue;
    }
    const std::uint8_t b0 = u8(d, p);
    if (b0 >= marker_int_min || b0 == marker_shortint) {
      double value = 0.0;
      if (b0 == marker_shortint) {
        value = static_cast<std::int16_t>(read_be(d, p + 1, 2));
        p += 3;
      } else if (b0 <= 246) {
        value = static_cast<std::int32_t>(b0) - 139;
        p += 1;
      } else if (b0 <= 250) {
        value =
            (static_cast<std::int32_t>(b0) - 247) * 256 + u8(d, p + 1) + 108;
        p += 2;
      } else if (b0 <= 254) {
        value =
            -(static_cast<std::int32_t>(b0) - 251) * 256 - u8(d, p + 1) - 108;
        p += 2;
      } else { // marker_fixed: 16.16 fixed
        value = static_cast<std::int32_t>(read_be(d, p + 1, 4)) / 65536.0;
        p += 5;
      }
      if (operands.size() == max_operands) {
        return std::nullopt;
      }
      operands.push_back(value);
      continue;
    }

    std::uint16_t op = b0;
    if (b0 == marker_escape) {
      op = escape_op_base + u8(d, p + 1);
      ++p;
    }
    ++p;
    const std::size_t count = operands.size();
    switch (op) {
    case cs_callsubr:
    case cs_callgsubr: {
      const std::vector<Range> &subrs =
          op == cs_callsubr ? local_subrs : m_global_subrs;
      if (operands.empty() || callers.size() == max_call_depth ||
          ++calls > max_calls) {
        return std::nullopt;
      }
      const double index = operands.back() + subr_bias(subrs.size());
      operands.pop_back();
      if (!(index >= 0 && index < static_cast<double>(subrs.size()))) {
        return std::nullopt;
      }
      callers.emplace_back(d, p);
      d = slice(subrs[static_cast<std::size_t>(index)]);
      p = 0;
      continue;
    }
    case cs_return:
      p = d.size();
      continue;
    case cs_hstem:
    case cs_vstem:
    case cs_hstemhm:
    case cs_vstemhm:
    case cs_hintmask:
    case cs_cntrmask:
    case cs_endchar: // 0 args, or 4 for seac
      return count % 2 == 1 ? std::optional<double>(operands.front())
                            : std::nullopt;
    case cs_rmoveto:
      return count > 2 ? std::optional<double>(operands.front()) : std::nullopt;
    case cs_hmoveto:
    case cs_vmoveto:
      return count > 1 ? std::optional<double>(operands.front()) : std::nullopt;
    default:
      // Any other operator before a width-bearing one: no explicit width.
      return std::nullopt;
    }
  }
}

FontFormat CffFont::format() const noexcept { return FontFormat::cff; }

std::string CffFont::name() const { return m_name; }

std::uint16_t CffFont::glyph_count() const noexcept {
  return static_cast<std::uint16_t>(m_charstrings.size());
}

std::uint16_t CffFont::units_per_em() const noexcept { return m_units_per_em; }

bool CffFont::symbolic() const noexcept {
  // A CID-keyed CFF has no name-based encoding; treat it as symbolic. A
  // name-keyed CFF is reported non-symbolic (its charset gives glyph names).
  return m_cid_keyed;
}

FontBBox CffFont::bounding_box() const noexcept { return m_bbox; }

std::uint16_t CffFont::advance_width(const std::uint16_t glyph) const {
  const PrivateDict &private_dict = private_dict_for_glyph(glyph);
  const std::optional<double> width = charstring_width(glyph);
  const double advance = width.has_value() ? private_dict.nominal_width + *width
                                           : private_dict.default_width;
  // An advance is a uFWord; clamping keeps a hostile Private DICT out of the
  // undefined double -> uint16 conversion.
  return static_cast<std::uint16_t>(std::clamp(advance, 0.0, 65535.0));
}

std::uint16_t CffFont::glyph_for_code_point(const char32_t code_point) const {
  // Reverse of code_point_for_glyph over the resolvable (custom) charset.
  for (std::uint16_t glyph = 1; glyph < glyph_count(); ++glyph) {
    if (code_point_for_glyph(glyph) == code_point) {
      return glyph;
    }
  }
  return 0;
}

std::optional<char32_t>
CffFont::code_point_for_glyph(const std::uint16_t glyph) const {
  const std::string name = glyph_name(glyph);
  if (name.empty()) {
    return std::nullopt;
  }
  // Glyph name -> Unicode via the Adobe Glyph List (and the algorithmic
  // `uniXXXX`/`uXXXXXX` forms), reusing the pdf module's AGL. The first code
  // point of a (possibly multi-character) mapping is returned; surrogate pairs
  // are recombined.
  const std::u16string utf16 = pdf::glyph_name_to_unicode(name);
  if (utf16.empty()) {
    return std::nullopt;
  }
  char32_t code_point = utf16[0];
  if (code_point >= 0xd800 && code_point <= 0xdbff && utf16.size() >= 2) {
    code_point = 0x10000 + ((code_point - 0xd800) << 10) + (utf16[1] - 0xdc00);
  }
  return code_point;
}

bool CffFont::is_cid_keyed() const noexcept { return m_cid_keyed; }

std::string CffFont::glyph_name(const std::uint16_t glyph) const {
  if (m_cid_keyed || glyph >= m_charset.size()) {
    return {};
  }
  return string_for_sid(m_charset[glyph]);
}

std::uint16_t CffFont::glyph_for_name(const std::string_view name) const {
  // The charset is glyph -> CID in a CID-keyed font, so it names nothing.
  if (m_cid_keyed || name.empty()) {
    return 0;
  }
  const std::optional<std::uint16_t> sid = sid_for_string(name);
  if (!sid.has_value()) {
    return 0;
  }
  for (std::size_t glyph = 1; glyph < m_charset.size(); ++glyph) {
    if (m_charset[glyph] == *sid) {
      return static_cast<std::uint16_t>(glyph);
    }
  }
  return 0;
}

std::string_view CffFont::encoded_glyph_name(const std::uint8_t code) const {
  if (m_cid_keyed) {
    return {};
  }
  if (m_encoding.empty()) {
    return pdf::base_encoding_table(pdf::BaseEncoding::standard)[code];
  }
  const auto it = m_encoding.find(code);
  return it != m_encoding.end() ? std::string_view(it->second)
                                : std::string_view();
}

std::uint16_t CffFont::cid_for_glyph(const std::uint16_t glyph) const {
  if (!m_cid_keyed || glyph >= m_charset.size()) {
    return 0;
  }
  return m_charset[glyph];
}

std::uint16_t CffFont::glyph_for_cid(const std::uint16_t cid) const {
  if (!m_cid_keyed) {
    return cid; // identity when not CID-keyed
  }
  for (std::size_t glyph = 0; glyph < m_charset.size(); ++glyph) {
    if (m_charset[glyph] == cid) {
      return static_cast<std::uint16_t>(glyph);
    }
  }
  return 0;
}

std::string_view CffFont::data() const noexcept { return m_data; }

} // namespace odr::internal::font::cff
