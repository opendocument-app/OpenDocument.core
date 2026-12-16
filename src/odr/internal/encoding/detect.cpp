#include <odr/internal/encoding/detect.hpp>

#include <odr/internal/encoding/detect_data.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/util/string_util.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <istream>
#include <optional>
#include <string_view>

namespace odr::internal {

namespace {

using namespace std::string_view_literals;

using encoding::detect_data::HighByte;
using encoding::detect_data::Kind;
using encoding::detect_data::Script;
using encoding::detect_data::SingleByteModel;

std::uint8_t byte_at(const std::string_view probe, const std::size_t i) {
  return static_cast<std::uint8_t>(probe[i]);
}

bool in(const std::uint32_t code, const std::uint32_t first,
        const std::uint32_t last) {
  return code >= first && code <= last;
}

/// Whether @p code, a lead byte followed by a trail byte, lies in the rows
/// @p first_lead to @p last_lead and the columns @p first_trail to
/// @p last_trail.
bool in_rows(const std::uint32_t code, const std::uint32_t first_lead,
             const std::uint32_t last_lead, const std::uint32_t first_trail,
             const std::uint32_t last_trail) {
  return in(code >> 8, first_lead, last_lead) &&
         in(code & 0xff, first_trail, last_trail);
}

/// The encoding a byte-order mark names, `unknown` when there is none.
TextEncoding encoding_by_bom(const std::string_view probe) {
  const auto starts_with = [&](const std::string_view bom) {
    return probe.substr(0, bom.size()) == bom;
  };

  // utf-32le opens with the utf-16le mark, so it has to be tested first
  if (starts_with("\xff\xfe\x00\x00"sv)) {
    return TextEncoding::utf32le;
  }
  if (starts_with("\x00\x00\xfe\xff"sv)) {
    return TextEncoding::utf32be;
  }
  if (starts_with("\xef\xbb\xbf"sv)) {
    return TextEncoding::utf8;
  }
  if (starts_with("\xff\xfe"sv)) {
    return TextEncoding::utf16le;
  }
  if (starts_with("\xfe\xff"sv)) {
    return TextEncoding::utf16be;
  }
  return TextEncoding::unknown;
}

/// Whether @p probe is well formed utf-8. A trailing partial sequence of a
/// @p cut_off probe is ignored.
bool is_utf8(std::string_view probe, const bool cut_off) {
  if (cut_off) {
    const std::size_t tail = std::min<std::size_t>(4, probe.size());
    for (std::size_t back = 1; back <= tail; ++back) {
      const std::uint8_t byte = byte_at(probe, probe.size() - back);
      if (byte < 0x80) {
        break;
      }
      if (byte >= 0xc0) {
        const auto length =
            static_cast<std::size_t>(std::min(std::countl_one(byte), 4));
        if (byte >= 0xc2 && byte <= 0xf4 && length > back) {
          if (back > 1) {
            const std::uint8_t second = byte_at(probe, probe.size() - back + 1);
            if ((byte == 0xe0 && second < 0xa0) ||
                (byte == 0xed && second >= 0xa0) ||
                (byte == 0xf0 && second < 0x90) ||
                (byte == 0xf4 && second >= 0x90)) {
              return false;
            }
          }
          probe.remove_suffix(back);
        }
        break;
      }
    }
  }
  return util::string::is_valid_utf8(probe);
}

/// Whether a code point is one text uses: no control but tab and line breaks,
/// and for UTF-16 only from the blocks of the scripts we detect elsewhere, so
/// binary data with zero bytes in it is not taken for text.
bool is_text_code_point(const std::uint32_t c, const bool any_block) {
  if (c < 0x20) {
    return c == '\t' || c == '\n' || c == '\r';
  }
  if (c == 0x7f || in(c, 0x80, 0x9f) || in(c, 0xd800, 0xdfff) || c > 0x10ffff) {
    return false;
  }
  const std::uint32_t block = c >> 8;
  return any_block || block <= 0x06 || block == 0x0e || block == 0x1e ||
         block == 0x20 || block == 0x21 || block == 0x30 ||
         in(block, 0x4e, 0x9f) || in(block, 0xac, 0xd7) || block == 0xff;
}

/// UTF-16 or UTF-32 without a mark: the probe holds zero bytes, and read in
/// that width almost every unit is a code point text uses.
TextEncoding encoding_by_zeros(const std::string_view probe) {
  const auto reads_as = [&](const std::size_t width, const bool little) {
    const std::size_t units = probe.size() / width;
    std::size_t first_block = 0;
    std::size_t beyond = 0;
    std::size_t bad = 0;
    for (std::size_t unit = 0; unit < units; ++unit) {
      std::uint32_t c = 0;
      for (std::size_t i = 0; i < width; ++i) {
        const std::size_t shift = little ? i : width - 1 - i;
        c |= std::uint32_t{byte_at(probe, unit * width + i)} << (8 * shift);
      }
      first_block += c < 0x100 ? 1 : 0;
      beyond += c > 0xffff ? 1 : 0;
      // UTF-16 spells a code point beyond the blocks checked as a pair of these
      const bool surrogate = width == 2 && in(c, 0xd800, 0xdfff);
      bad += is_text_code_point(c, width == 4) || surrogate ? 0 : 1;
    }
    // UTF-16 holds zeros only for code points below 256, so those must be
    // common; UTF-32 holds two for every code point below 65536, which are
    // nearly all of any text
    return units >= 2 && bad * 100 <= units &&
           (width == 4 ? beyond * 10 <= units : first_block * 10 >= units);
  };

  if (probe.find('\0') == std::string_view::npos) {
    return TextEncoding::unknown;
  }
  if (reads_as(4, true)) {
    return TextEncoding::utf32le;
  }
  if (reads_as(4, false)) {
    return TextEncoding::utf32be;
  }
  if (reads_as(2, true)) {
    return TextEncoding::utf16le;
  }
  if (reads_as(2, false)) {
    return TextEncoding::utf16be;
  }
  return TextEncoding::unknown;
}

/// Whether more than 2% of @p probe are control characters text does not use.
/// @p separators lets those pass that logs and exports put between fields.
bool is_binary(const std::string_view probe, const bool separators) {
  const auto controls = std::ranges::count_if(probe, [&](const char c) {
    const auto byte = static_cast<std::uint8_t>(c);
    if (separators && (byte == 0x01 || in(byte, 0x1c, 0x1f))) {
      return false;
    }
    return in(byte, 0x00, 0x06) || in(byte, 0x0e, 0x19) ||
           in(byte, 0x1c, 0x1f) || byte == 0x7f;
  });
  return static_cast<std::size_t>(controls) * 50 > probe.size();
}

/// ISO-2022 is 7-bit and switches character sets with escape sequences.
TextEncoding encoding_by_escapes(const std::string_view probe) {
  for (const std::string_view escape : {"\x1b$B"sv, "\x1b$@"sv, "\x1b(J"sv}) {
    if (probe.find(escape) != std::string_view::npos) {
      return TextEncoding::iso_2022_jp;
    }
  }
  if (probe.find("\x1b$)C"sv) != std::string_view::npos) {
    return TextEncoding::iso_2022_kr;
  }
  return TextEncoding::unknown;
}

/// How the characters of a multi-byte reading fall: `common` ones are in the
/// set every text of the language uses, `kana` are counted apart since only
/// Japanese has them, and everything else valid is rare.
struct Tally final {
  std::size_t characters{};
  std::size_t common{};
  std::size_t kana{};
  std::size_t invalid{};
};

enum class Class { invalid, common, kana, rare };

/// Counts the characters of @p probe read as a multi-byte encoding, with
/// @p length telling how many bytes the sequence opening @p rest takes (0 for
/// an invalid lead byte) and @p classify judging a whole sequence.
template <typename Length, typename Classify>
Tally tally(const std::string_view probe, const bool cut_off,
            const Length &length, const Classify &classify) {
  Tally result;
  std::size_t i = 0;
  while (i < probe.size()) {
    if (byte_at(probe, i) < 0x80) {
      ++i;
      continue;
    }
    const std::size_t size = length(probe.substr(i));
    if (i + size > probe.size()) {
      result.invalid += cut_off ? 0 : 1;
      break;
    }
    std::uint32_t code = 0;
    for (std::size_t j = 0; j < size; ++j) {
      code = code << 8 | byte_at(probe, i + j);
    }
    const Class c = size == 0 ? Class::invalid : classify(code);
    if (c == Class::invalid) {
      ++result.invalid;
      ++i;
      continue;
    }
    ++result.characters;
    result.common += c == Class::common ? 1 : 0;
    result.kana += c == Class::kana ? 1 : 0;
    i += size;
  }
  return result;
}

Tally tally_shift_jis(const std::string_view probe, const bool cut_off) {
  return tally(
      probe, cut_off,
      [](const std::string_view rest) -> std::size_t {
        const auto lead = static_cast<std::uint8_t>(rest[0]);
        if (in(lead, 0xa1, 0xdf)) {
          return 1;
        }
        return in(lead, 0x81, 0x9f) || in(lead, 0xe0, 0xfc) ? 2 : 0;
      },
      [](const std::uint32_t code) {
        if (code <= 0xff) {
          return Class::rare;
        }
        const auto trail = static_cast<std::uint8_t>(code);
        if (!in(trail, 0x40, 0x7e) && !in(trail, 0x80, 0xfc)) {
          return Class::invalid;
        }
        if (in(code, 0x829f, 0x82f1) || in(code, 0x8340, 0x8396)) {
          return Class::kana;
        }
        if (in(code, 0x8140, 0x81ac) || in(code, 0x824f, 0x829a) ||
            in(code, 0x889f, 0x9872)) {
          return Class::common;
        }
        return Class::rare;
      });
}

Tally tally_euc_jp(const std::string_view probe, const bool cut_off) {
  return tally(
      probe, cut_off,
      [](const std::string_view rest) -> std::size_t {
        const auto lead = static_cast<std::uint8_t>(rest[0]);
        if (lead == 0x8f) {
          return 3;
        }
        return lead == 0x8e || in(lead, 0xa1, 0xfe) ? 2 : 0;
      },
      [](const std::uint32_t code) {
        const auto trail = static_cast<std::uint8_t>(code);
        const auto middle = static_cast<std::uint8_t>(code >> 8);
        if (code > 0xffff) {
          return in(middle, 0xa1, 0xfe) && in(trail, 0xa1, 0xfe)
                     ? Class::rare
                     : Class::invalid;
        }
        if (middle == 0x8e) {
          return in(trail, 0xa1, 0xdf) ? Class::rare : Class::invalid;
        }
        if (!in(trail, 0xa1, 0xfe)) {
          return Class::invalid;
        }
        if (in(code, 0xa4a1, 0xa4f3) || in(code, 0xa5a1, 0xa5f6)) {
          return Class::kana;
        }
        if (in(code, 0xa1a1, 0xa2fe) || in(code, 0xa3b0, 0xa3fa) ||
            in(code, 0xb0a1, 0xcfd3)) {
          return Class::common;
        }
        return Class::rare;
      });
}

Tally tally_gb18030(const std::string_view probe, const bool cut_off) {
  return tally(
      probe, cut_off,
      [](const std::string_view rest) -> std::size_t {
        if (!in(static_cast<std::uint8_t>(rest[0]), 0x81, 0xfe)) {
          return 0;
        }
        return rest.size() > 1 &&
                       in(static_cast<std::uint8_t>(rest[1]), 0x30, 0x39)
                   ? 4
                   : 2;
      },
      [](const std::uint32_t code) {
        if (code > 0xffff) {
          return in(static_cast<std::uint8_t>(code >> 8), 0x81, 0xfe) &&
                         in(static_cast<std::uint8_t>(code), 0x30, 0x39)
                     ? Class::rare
                     : Class::invalid;
        }
        const auto trail = static_cast<std::uint8_t>(code);
        if (!in(trail, 0x40, 0x7e) && !in(trail, 0x80, 0xfe)) {
          return Class::invalid;
        }
        // GB2312 copies the kana rows from JIS; Chinese text does not use them
        if (in_rows(code, 0xa4, 0xa5, 0xa1, 0xfe)) {
          return Class::rare;
        }
        if (in_rows(code, 0xa1, 0xa9, 0xa1, 0xfe) ||
            in_rows(code, 0xb0, 0xd7, 0xa1, 0xfe)) {
          return Class::common;
        }
        return Class::rare;
      });
}

Tally tally_big5(const std::string_view probe, const bool cut_off) {
  return tally(
      probe, cut_off,
      [](const std::string_view rest) -> std::size_t {
        const auto lead = static_cast<std::uint8_t>(rest[0]);
        return in(lead, 0x81, 0xfe) ? 2 : 0;
      },
      [](const std::uint32_t code) {
        const auto trail = static_cast<std::uint8_t>(code);
        if (!in(trail, 0x40, 0x7e) && !in(trail, 0xa1, 0xfe)) {
          return Class::invalid;
        }
        if (in(code, 0xa140, 0xa3bf) || in(code, 0xa440, 0xc67e)) {
          return Class::common;
        }
        return Class::rare;
      });
}

Tally tally_euc_kr(const std::string_view probe, const bool cut_off) {
  return tally(
      probe, cut_off,
      [](const std::string_view rest) -> std::size_t {
        const auto lead = static_cast<std::uint8_t>(rest[0]);
        return in(lead, 0x81, 0xfe) ? 2 : 0;
      },
      [](const std::uint32_t code) {
        const auto trail = static_cast<std::uint8_t>(code);
        // windows-949 extends the trail bytes only for leads up to 0xc6
        const bool extended = code >> 8 <= 0xc6 &&
                              (in(trail, 0x41, 0x5a) || in(trail, 0x61, 0x7a) ||
                               in(trail, 0x81, 0xa0));
        if (!extended && !in(trail, 0xa1, 0xfe)) {
          return Class::invalid;
        }
        if (in_rows(code, 0xa1, 0xa3, 0xa1, 0xfe) ||
            in_rows(code, 0xb0, 0xc8, 0xa1, 0xfe)) {
          return Class::common;
        }
        return Class::rare;
      });
}

struct MultiByteCandidate final {
  TextEncoding encoding{TextEncoding::unknown};
  Tally tally;
  bool japanese{};
};

/// The multi-byte encoding @p probe reads as, if one fits well: almost no
/// invalid sequences and mostly characters every text of the language uses.
std::optional<MultiByteCandidate>
encoding_by_multi_byte(const std::string_view probe, const bool cut_off) {
  using Candidate = MultiByteCandidate;
  const std::array candidates{
      Candidate{TextEncoding::shift_jis, tally_shift_jis(probe, cut_off), true},
      Candidate{TextEncoding::euc_jp, tally_euc_jp(probe, cut_off), true},
      Candidate{TextEncoding::gb18030, tally_gb18030(probe, cut_off), false},
      Candidate{TextEncoding::big5, tally_big5(probe, cut_off), false},
      Candidate{TextEncoding::euc_kr, tally_euc_kr(probe, cut_off), false},
  };

  const auto share = [](const Candidate &candidate) {
    const Tally &t = candidate.tally;
    if (t.characters == 0 || t.invalid * 50 > t.characters) {
      return 0.0;
    }
    // Japanese prose is about half kana; Chinese has none
    if (candidate.japanese && t.kana * 20 < t.characters) {
      return 0.0;
    }
    const std::size_t hits = t.common + (candidate.japanese ? t.kana : 0);
    return static_cast<double>(hits) / static_cast<double>(t.characters);
  };

  const Candidate *best = nullptr;
  double best_share = 0.8;
  for (const Candidate &candidate : candidates) {
    if (const double s = share(candidate); s > best_share) {
      best = &candidate;
      best_share = s;
    }
  }
  if (best == nullptr) {
    return std::nullopt;
  }
  // KS X 1001 hangul sits where GB2312 has its first half of common hanzi, so
  // Korean reads as Chinese too; Chinese uses the second half just as much
  const Candidate &korean = candidates[4];
  if (best->encoding == TextEncoding::gb18030 &&
      share(korean) >= 0.95 * best_share) {
    best = &korean;
  }
  return *best;
}

/// What a single byte reads as under @p model.
HighByte read_as(const SingleByteModel &model, const std::uint8_t byte) {
  if (byte >= 0x80) {
    return model.high[byte - 0x80];
  }
  if (in(byte, 'a', 'z')) {
    return {Kind::lower, Script::latin, 0};
  }
  if (in(byte, 'A', 'Z')) {
    return {Kind::upper, Script::latin, 0};
  }
  return {Kind::neutral, Script::none, 0};
}

bool is_letter(const HighByte &c) {
  return c.kind == Kind::lower || c.kind == Kind::upper ||
         c.kind == Kind::caseless || c.kind == Kind::mark;
}

/// How well @p probe reads under @p model, per byte beyond ASCII. Letters of
/// the language most of them belong to score, a rare letter of it half, and
/// punctuation a little. Undefined bytes, symbols inside words, a capital
/// after a small letter and words mixing scripts cost. Capitals cost a little
/// and cased text without any capital more, so of two readings that only swap
/// case the one reading like prose wins.
double score(const std::string_view probe, const SingleByteModel &model) {
  // twice the letters each language holds, as a rare one counts half
  std::array<std::size_t, encoding::detect_data::language_count> languages{};
  std::size_t high = 0;
  std::size_t letters = 0;
  std::size_t cased = 0;
  std::size_t upper = 0;
  double total = 0;

  const auto is_word = [&](const std::size_t i) {
    return i < probe.size() && is_letter(read_as(model, byte_at(probe, i)));
  };

  HighByte previous = read_as(model, ' ');
  for (std::size_t i = 0; i < probe.size(); ++i) {
    const std::uint8_t byte = byte_at(probe, i);
    const HighByte current = read_as(model, byte);
    if (byte >= 0x80) {
      ++high;
      switch (current.kind) {
      case Kind::invalid:
        total -= 10;
        break;
      case Kind::neutral:
        total += 0.5;
        break;
      case Kind::punctuation:
      case Kind::symbol:
        if (is_letter(previous) && is_word(i + 1)) {
          total -= 3;
        } else if (current.kind == Kind::punctuation) {
          total += 0.5;
        }
        break;
      case Kind::lower:
      case Kind::upper:
      case Kind::caseless:
        ++letters;
        cased += current.kind != Kind::caseless ? 1 : 0;
        upper += current.kind == Kind::upper ? 1 : 0;
        for (std::uint64_t bits = current.common | current.rare; bits != 0;
             bits &= bits - 1) {
          const auto l = static_cast<std::size_t>(std::countr_zero(bits));
          languages[l] += (current.common >> l & 1) != 0 ? 2 : 1;
        }
        break;
      case Kind::mark:
        break;
      }
    }
    if (is_letter(previous) && is_letter(current) &&
        (byte >= 0x80 || byte_at(probe, i - 1) >= 0x80)) {
      if (previous.kind == Kind::lower && current.kind == Kind::upper) {
        total -= 2;
      }
      if (previous.script != current.script &&
          previous.script != Script::none && current.script != Script::none) {
        total -= 3;
      }
    }
    previous = current;
  }

  if (high == 0) {
    return 0;
  }
  const double fit = static_cast<double>(std::ranges::max(languages)) / 2;
  total += fit - 0.5 * (static_cast<double>(letters) - fit) -
           0.25 * static_cast<double>(upper);
  if (cased >= 30 && upper == 0) {
    total -= 0.3 * static_cast<double>(high);
  }
  return total / static_cast<double>(high);
}

struct SingleByteCandidate final {
  TextEncoding encoding{TextEncoding::unknown};
  double score{};
};

/// The single-byte encoding @p probe reads best as, `unknown` if every reading
/// is mostly undefined bytes.
SingleByteCandidate encoding_by_single_byte(const std::string_view probe) {
  SingleByteCandidate result{TextEncoding::unknown, -2};
  for (const SingleByteModel &model :
       encoding::detect_data::single_byte_models) {
    if (const double s = score(probe, model); s > result.score) {
      result = {model.encoding, s};
    }
  }
  return result;
}

/// Whether NUL bytes are ordinary characters in @p encoding.
bool encoding_holds_nul(const TextEncoding encoding) {
  return encoding == TextEncoding::utf16le ||
         encoding == TextEncoding::utf16be ||
         encoding == TextEncoding::utf32le || encoding == TextEncoding::utf32be;
}

} // namespace

std::string encoding::read_probe(std::istream &in,
                                 const std::size_t max_bytes) {
  return util::stream::read(in, max_bytes);
}

TextEncoding encoding::detect(const std::string_view probe,
                              const bool cut_off) {
  if (const TextEncoding by_bom = encoding_by_bom(probe);
      by_bom != TextEncoding::unknown) {
    return by_bom;
  }
  if (const TextEncoding by_zeros = encoding_by_zeros(probe);
      by_zeros != TextEncoding::unknown) {
    return by_zeros;
  }
  const bool utf8 = is_utf8(probe, cut_off);
  if (is_binary(probe, utf8)) {
    return TextEncoding::unknown;
  }
  if (std::ranges::none_of(probe, [](const char c) {
        return static_cast<std::uint8_t>(c) >= 0x80;
      })) {
    const TextEncoding by_escapes = encoding_by_escapes(probe);
    return by_escapes == TextEncoding::unknown ? TextEncoding::utf8
                                               : by_escapes;
  }
  if (utf8) {
    return TextEncoding::utf8;
  }
  const std::optional<MultiByteCandidate> by_multi_byte =
      encoding_by_multi_byte(probe, cut_off);
  // a few bytes beyond ascii read as a couple of common hanzi as easily as
  // they read as the letters they are
  if (by_multi_byte.has_value() && by_multi_byte->tally.characters >= 8) {
    return by_multi_byte->encoding;
  }
  const SingleByteCandidate by_single_byte = encoding_by_single_byte(probe);
  if (by_multi_byte.has_value() && by_single_byte.score < 0.5) {
    return by_multi_byte->encoding;
  }
  return by_single_byte.encoding;
}

bool encoding::is_text(const std::string_view probe,
                       const TextEncoding encoding) {
  // an empty file is an empty text file
  if (probe.empty()) {
    return true;
  }
  if (encoding == TextEncoding::unknown) {
    return false;
  }
  return encoding_holds_nul(encoding) ||
         probe.find('\0') == std::string_view::npos;
}

} // namespace odr::internal
