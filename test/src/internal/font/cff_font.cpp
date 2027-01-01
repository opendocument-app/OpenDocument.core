#include <odr/internal/font/cff_font.hpp>

#include <odr/font.hpp>
#include <odr/internal/font/cff_builder.hpp>
#include <odr/internal/font/cff_transform.hpp>
#include <odr/internal/font/sfnt_font.hpp>
#include <odr/internal/font/sfnt_transform.hpp>
#include <odr/internal/util/byte_string.hpp>

#include <locale_util.hpp>

#include <gtest/gtest.h>

#include <array>
#include <clocale>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace odr;
using namespace odr::internal::font::cff;

namespace {

namespace bs = odr::internal::util::byte_string;

/// A DICT integer, always in the 5-byte `29 + int32` form so the Top DICT has a
/// fixed size independent of the (offset) values — lets the builder lay the
/// font out in a single pass.
void dict_int(std::string &s, const std::int32_t v) {
  s += static_cast<char>(29);
  s += static_cast<char>((v >> 24) & 0xff);
  s += static_cast<char>((v >> 16) & 0xff);
  s += static_cast<char>((v >> 8) & 0xff);
  s += static_cast<char>(v & 0xff);
}

/// Serialize a CFF INDEX from its members.
std::string build_index(const std::vector<std::string> &members) {
  std::string out;
  bs::put_u16_be(out, static_cast<std::uint16_t>(members.size()));
  if (members.empty()) {
    return out; // count 0: no offSize/offsets
  }
  std::uint32_t total = 1;
  for (const std::string &m : members) {
    total += static_cast<std::uint32_t>(m.size());
  }
  const std::uint8_t off_size = total <= 0xff ? 1 : total <= 0xffff ? 2 : 4;
  out += static_cast<char>(off_size);
  const auto put_off = [&](std::uint32_t off) {
    for (int i = off_size - 1; i >= 0; --i) {
      out += static_cast<char>((off >> (8 * i)) & 0xff);
    }
  };
  std::uint32_t offset = 1;
  put_off(offset);
  for (const std::string &m : members) {
    offset += static_cast<std::uint32_t>(m.size());
    put_off(offset);
  }
  for (const std::string &m : members) {
    out += m;
  }
  return out;
}

/// The bytes of the @p tag table within @p sfnt, via its table directory.
std::string sfnt_table(const std::string &sfnt, const std::string_view tag) {
  const std::string_view d{sfnt};
  const std::uint16_t count = bs::read_u16_be(d.substr(4));
  for (std::uint16_t i = 0; i < count; ++i) {
    const std::string_view entry = d.substr(12 + i * 16);
    if (entry.substr(0, 4) == tag) {
      return sfnt.substr(bs::read_u32_be(entry.substr(8)),
                         bs::read_u32_be(entry.substr(12)));
    }
  }
  return {};
}

/// Glyph 1's charstring in `build_cff`: the width operand 50 (one byte,
/// 50 + 139), then endchar.
const std::string width_50_endchar{static_cast<char>(50 + 139),
                                   static_cast<char>(14)};

/// Build a minimal name-keyed CFF: two glyphs (.notdef + one named glyph). When
/// @p glyph1_sid is a custom SID (>= 391) the name comes from the String INDEX
/// ("myglyph"); a standard SID (< 391) names the glyph via the CFF standard
/// strings (no String INDEX entry needed).
std::string build_cff(const std::uint16_t glyph1_sid = 391,
                      const std::string &font_name = "TestFont",
                      const std::string &glyph1_charstring = width_50_endchar,
                      const std::vector<std::string> &global_subrs = {},
                      const std::vector<std::string> &local_subrs = {},
                      const std::string &encoding = {}) {
  const std::string cs_notdef(1, static_cast<char>(14));
  const std::string charstrings = build_index({cs_notdef, glyph1_charstring});

  // charset format 0: glyph 1 -> the requested SID.
  std::string charset;
  charset += static_cast<char>(0); // format 0
  bs::put_u16_be(charset, glyph1_sid);

  // Private DICT: defaultWidthX 500 (op 20), nominalWidthX 200 (op 21).
  std::string private_dict;
  dict_int(private_dict, 500);
  private_dict += static_cast<char>(20);
  dict_int(private_dict, 200);
  private_dict += static_cast<char>(21);
  if (!local_subrs.empty()) {
    // Subrs (op 19), offset from the Private DICT's start: right after it.
    dict_int(private_dict, static_cast<std::int32_t>(private_dict.size() + 6));
    private_dict += static_cast<char>(19);
  }
  const std::string local_subr_index =
      local_subrs.empty() ? std::string() : build_index(local_subrs);

  const std::string name_index = build_index({font_name});
  const std::string string_index =
      glyph1_sid >= 391 ? build_index({"myglyph"}) : build_index({});
  const std::string global_subr_index = build_index(global_subrs);

  // Top DICT body with placeholder offsets to measure its (fixed) size, then
  // again with the real absolute offsets once the layout is known.
  const auto top_dict = [&](std::uint32_t cs_off, std::uint32_t charset_off,
                            std::uint32_t priv_off) {
    std::string d;
    dict_int(d, 0);
    dict_int(d, -200);
    dict_int(d, 600);
    dict_int(d, 800);
    d += static_cast<char>(5); // FontBBox
    if (!encoding.empty()) {
      // right after the charset, before the Private DICT
      dict_int(d, static_cast<std::int32_t>(charset_off + charset.size()));
      d += static_cast<char>(16); // Encoding
    }
    dict_int(d, static_cast<std::int32_t>(charset_off));
    d += static_cast<char>(15); // charset
    dict_int(d, static_cast<std::int32_t>(cs_off));
    d += static_cast<char>(17); // CharStrings
    dict_int(d, static_cast<std::int32_t>(private_dict.size()));
    dict_int(d, static_cast<std::int32_t>(priv_off));
    d += static_cast<char>(18); // Private [size offset]
    return d;
  };

  const std::string top_dict_index_probe = build_index({top_dict(0, 0, 0)});
  const std::uint32_t header_size = 4;
  const std::uint32_t prefix =
      header_size + static_cast<std::uint32_t>(name_index.size()) +
      static_cast<std::uint32_t>(top_dict_index_probe.size()) +
      static_cast<std::uint32_t>(string_index.size()) +
      static_cast<std::uint32_t>(global_subr_index.size());
  const std::uint32_t cs_off = prefix;
  const std::uint32_t charset_off =
      cs_off + static_cast<std::uint32_t>(charstrings.size());
  const std::uint32_t priv_off = charset_off +
                                 static_cast<std::uint32_t>(charset.size()) +
                                 static_cast<std::uint32_t>(encoding.size());

  const std::string top_dict_index =
      build_index({top_dict(cs_off, charset_off, priv_off)});

  std::string out;
  out += static_cast<char>(1); // major
  out += static_cast<char>(0); // minor
  out += static_cast<char>(4); // hdrSize
  out += static_cast<char>(1); // offSize
  out += name_index;
  out += top_dict_index;
  out += string_index;
  out += global_subr_index;
  out += charstrings;
  out += charset;
  out += encoding;
  out += private_dict;
  out += local_subr_index;
  return out;
}

/// Build a name-keyed CFF with @p glyphs glyphs (`.notdef` + named) whose Top
/// DICT selects a predefined charset rather than laying out a custom one. When
/// @p omit_charset_op is set the `/charset` operator is dropped entirely (the
/// default, which is ISOAdobe); otherwise @p charset_id (0/1/2) is written as
/// the `/charset` operand. No charset table is emitted.
std::string build_cff_predefined_charset(const std::uint32_t charset_id,
                                         const std::uint16_t glyphs = 3,
                                         const bool omit_charset_op = false) {
  std::vector<std::string> cs;
  cs.emplace_back(1, static_cast<char>(14)); // glyph 0: endchar
  for (std::uint16_t g = 1; g < glyphs; ++g) {
    std::string c;
    c += static_cast<char>(50 + 139); // width operand 50
    c += static_cast<char>(14);       // endchar
    cs.push_back(std::move(c));
  }
  const std::string charstrings = build_index(cs);

  std::string private_dict;
  dict_int(private_dict, 500);
  private_dict += static_cast<char>(20);
  dict_int(private_dict, 200);
  private_dict += static_cast<char>(21);

  const std::string name_index = build_index({"TestFont"});
  const std::string string_index = build_index({});
  const std::string global_subrs = build_index({});

  const auto top_dict = [&](std::uint32_t cs_off, std::uint32_t priv_off) {
    std::string d;
    dict_int(d, 0);
    dict_int(d, -200);
    dict_int(d, 600);
    dict_int(d, 800);
    d += static_cast<char>(5); // FontBBox
    if (!omit_charset_op) {
      dict_int(d, static_cast<std::int32_t>(charset_id));
      d += static_cast<char>(15); // charset (predefined id)
    }
    dict_int(d, static_cast<std::int32_t>(cs_off));
    d += static_cast<char>(17); // CharStrings
    dict_int(d, static_cast<std::int32_t>(private_dict.size()));
    dict_int(d, static_cast<std::int32_t>(priv_off));
    d += static_cast<char>(18); // Private [size offset]
    return d;
  };

  const std::string top_dict_index_probe = build_index({top_dict(0, 0)});
  const std::uint32_t header_size = 4;
  const std::uint32_t prefix =
      header_size + static_cast<std::uint32_t>(name_index.size()) +
      static_cast<std::uint32_t>(top_dict_index_probe.size()) +
      static_cast<std::uint32_t>(string_index.size()) +
      static_cast<std::uint32_t>(global_subrs.size());
  const std::uint32_t cs_off = prefix;
  const std::uint32_t priv_off =
      cs_off + static_cast<std::uint32_t>(charstrings.size());

  const std::string top_dict_index = build_index({top_dict(cs_off, priv_off)});

  std::string out;
  out += static_cast<char>(1); // major
  out += static_cast<char>(0); // minor
  out += static_cast<char>(4); // hdrSize
  out += static_cast<char>(1); // offSize
  out += name_index;
  out += top_dict_index;
  out += string_index;
  out += global_subrs;
  out += charstrings;
  out += private_dict;
  return out;
}

/// Build a minimal CID-keyed CFF (Top DICT carries `ROS`): three glyphs whose
/// charset maps glyph -> CID non-identically (glyph 1 -> CID 5, glyph 2 -> CID
/// 9), exercising the CID -> GID map a `CIDFontType0C` font relies on.
std::string build_cid_keyed_cff() {
  std::vector<std::string> cs;
  cs.emplace_back(1, static_cast<char>(14)); // glyph 0: endchar
  for (int g = 1; g < 3; ++g) {
    std::string c;
    c += static_cast<char>(50 + 139);
    c += static_cast<char>(14);
    cs.push_back(std::move(c));
  }
  const std::string charstrings = build_index(cs);

  // charset format 0: glyph 1 -> CID 5, glyph 2 -> CID 9.
  std::string charset;
  charset += static_cast<char>(0); // format 0
  bs::put_u16_be(charset, 5);
  bs::put_u16_be(charset, 9);

  std::string private_dict;
  dict_int(private_dict, 500);
  private_dict += static_cast<char>(20);
  dict_int(private_dict, 200);
  private_dict += static_cast<char>(21);

  const std::string name_index = build_index({"CIDFont"});
  const std::string string_index = build_index({});
  const std::string global_subrs = build_index({});

  const auto top_dict = [&](std::uint32_t cs_off, std::uint32_t charset_off,
                            std::uint32_t priv_off) {
    std::string d;
    // ROS registry/ordering/supplement, operator escape `12 30`.
    dict_int(d, 0);
    dict_int(d, 0);
    dict_int(d, 0);
    d += static_cast<char>(12);
    d += static_cast<char>(30); // ROS
    dict_int(d, 0);
    dict_int(d, -200);
    dict_int(d, 600);
    dict_int(d, 800);
    d += static_cast<char>(5); // FontBBox
    dict_int(d, static_cast<std::int32_t>(charset_off));
    d += static_cast<char>(15); // charset
    dict_int(d, static_cast<std::int32_t>(cs_off));
    d += static_cast<char>(17); // CharStrings
    dict_int(d, static_cast<std::int32_t>(private_dict.size()));
    dict_int(d, static_cast<std::int32_t>(priv_off));
    d += static_cast<char>(18); // Private [size offset]
    return d;
  };

  const std::string top_dict_index_probe = build_index({top_dict(0, 0, 0)});
  const std::uint32_t header_size = 4;
  const std::uint32_t prefix =
      header_size + static_cast<std::uint32_t>(name_index.size()) +
      static_cast<std::uint32_t>(top_dict_index_probe.size()) +
      static_cast<std::uint32_t>(string_index.size()) +
      static_cast<std::uint32_t>(global_subrs.size());
  const std::uint32_t cs_off = prefix;
  const std::uint32_t charset_off =
      cs_off + static_cast<std::uint32_t>(charstrings.size());
  const std::uint32_t priv_off =
      charset_off + static_cast<std::uint32_t>(charset.size());

  const std::string top_dict_index =
      build_index({top_dict(cs_off, charset_off, priv_off)});

  std::string out;
  out += static_cast<char>(1);
  out += static_cast<char>(0);
  out += static_cast<char>(4);
  out += static_cast<char>(1);
  out += name_index;
  out += top_dict_index;
  out += string_index;
  out += global_subrs;
  out += charstrings;
  out += charset;
  out += private_dict;
  return out;
}

std::string cff_with_top_dict(const std::string &dict,
                              const std::vector<std::string> &strings = {}) {
  return std::string("\x01\0\x04\x01", 4) + build_index({"TestFont"}) +
         build_index({dict}) + build_index(strings) + build_index({});
}

} // namespace

TEST(CffFontTest, ParsesFactsFromMinimalFont) {
  const CffFont font{build_cff()};

  EXPECT_EQ(font.format(), FontFormat::cff);
  EXPECT_EQ(font.name(), "TestFont");
  EXPECT_EQ(font.glyph_count(), 2);
  EXPECT_EQ(font.units_per_em(), 1000); // no FontMatrix -> default
  EXPECT_FALSE(font.is_cid_keyed());

  const FontBBox bbox = font.bounding_box();
  EXPECT_EQ(bbox.x_min, 0);
  EXPECT_EQ(bbox.y_min, -200);
  EXPECT_EQ(bbox.x_max, 600);
  EXPECT_EQ(bbox.y_max, 800);
}

TEST(CffFontTest, ResolvesCustomGlyphNameAndWidth) {
  const CffFont font{build_cff()};

  // glyph 1 maps to the first String INDEX entry (SID 391).
  EXPECT_EQ(font.glyph_name(1), "myglyph");
  // explicit charstring width: nominalWidthX (200) + operand (50).
  EXPECT_EQ(font.advance_width(1), 250);
  // glyph 0 has no explicit width: defaultWidthX (500).
  EXPECT_EQ(font.advance_width(0), 500);
}

TEST(CffFontTest, ReadsAWidthPushedBeforeASubroutine) {
  // `50 -107 callgsubr` / `50 -107 callsubr`: the call takes -107 + bias 107,
  // subroutine 0, whose `endchar` is the first operator to see the width.
  const std::string call_global{static_cast<char>(50 + 139),
                                static_cast<char>(-107 + 139),
                                static_cast<char>(29)};
  const std::string call_local{static_cast<char>(50 + 139),
                               static_cast<char>(-107 + 139),
                               static_cast<char>(10)};
  const std::string endchar(1, static_cast<char>(14));

  EXPECT_EQ(CffFont(build_cff(391, "TestFont", call_global, {endchar}))
                .advance_width(1),
            250);
  EXPECT_EQ(CffFont(build_cff(391, "TestFont", call_local, {}, {endchar}))
                .advance_width(1),
            250);
  // A call that reaches no subroutine leaves the default width.
  EXPECT_EQ(CffFont(build_cff(391, "TestFont", call_global)).advance_width(1),
            500);
}

TEST(CffFontTest, ResolvesStandardStringAndReverseMap) {
  // CFF standard string SID 34 is "A"; the glyph -> name -> Unicode reverse map
  // goes through the AGL (pdf module).
  const CffFont font{build_cff(/*glyph1_sid=*/34)};

  EXPECT_EQ(font.glyph_name(1), "A");
  // reverse map: glyph 1 ("A") -> U+0041 via the AGL.
  ASSERT_TRUE(font.code_point_for_glyph(1).has_value());
  EXPECT_EQ(font.code_point_for_glyph(1), U'A');
  // forward: U+0041 -> glyph 1.
  EXPECT_EQ(font.glyph_for_code_point(U'A'), 1);
}

TEST(CffFontTest, SelectsGlyphByName) {
  // A custom name resolves through the String INDEX, a standard one through
  // the generated table, and an absent one answers 0.
  const CffFont custom{build_cff()};
  EXPECT_EQ(custom.glyph_for_name("myglyph"), 1);
  EXPECT_EQ(custom.glyph_for_name("A"), 0); // SID 34, but no glyph carries it
  EXPECT_EQ(custom.glyph_for_name(""), 0);

  const CffFont standard{build_cff(/*glyph1_sid=*/34)};
  EXPECT_EQ(standard.glyph_for_name("A"), 1);

  // A CID-keyed charset holds CIDs, so it names nothing.
  const CffFont cid_keyed{build_cid_keyed_cff()};
  EXPECT_EQ(cid_keyed.glyph_for_name("A"), 0);
}

TEST(CffFontTest, ReadsTheBuiltInEncoding) {
  const auto font = [](const std::string &encoding) {
    return CffFont(
        build_cff(391, "TestFont", width_50_endchar, {}, {}, encoding));
  };
  EXPECT_EQ(font("").encoded_glyph_name(39), "quoteright"); // StandardEncoding
  // format 0: one code for glyph 1
  const CffFont codes = font(std::string("\x00\x01\x0c", 3));
  EXPECT_EQ(codes.encoded_glyph_name(12), "myglyph");
  EXPECT_EQ(codes.encoded_glyph_name(39), "");
  // format 1 with a range past the glyphs, and a supplement: 65 is SID 391
  const CffFont ranges =
      font(std::string("\x81\x01\x0c\x05\x01\x41\x01\x87", 8));
  EXPECT_EQ(ranges.encoded_glyph_name(12), "myglyph");
  EXPECT_EQ(ranges.encoded_glyph_name(13), "");
  EXPECT_EQ(ranges.encoded_glyph_name(65), "myglyph");
}

TEST(CffFontTest, ABrokenEncodingKeepsTheFont) {
  const auto font = [](const std::string &encoding) {
    return CffFont(
        build_cff(391, "TestFont", width_50_endchar, {}, {}, encoding));
  };
  const CffFont unknown = font("\x02");
  EXPECT_EQ(unknown.glyph_for_name("myglyph"), 1);
  EXPECT_EQ(unknown.encoded_glyph_name(39), "quoteright"); // StandardEncoding
  // more ranges than the file holds
  const CffFont cut = font(std::string("\x01\xff\x0c\x00", 4));
  EXPECT_EQ(cut.glyph_for_name("myglyph"), 1);
  EXPECT_EQ(cut.encoded_glyph_name(12), "myglyph");
}

TEST(CffFontTest, MaterializesIsoAdobePredefinedCharset) {
  // `/charset 0` (and an omitted `/charset`) selects the ISOAdobe charset, the
  // identity SID == GID; without materializing it the glyphs would be
  // unresolved and fall back to code-as-GID.
  for (const CffFont &font :
       {CffFont{build_cff_predefined_charset(0)},
        CffFont{build_cff_predefined_charset(0, /*glyphs=*/3,
                                             /*omit_charset_op=*/true)}}) {
    EXPECT_EQ(font.glyph_name(1), "space");  // SID 1
    EXPECT_EQ(font.glyph_name(2), "exclam"); // SID 2
    EXPECT_EQ(font.code_point_for_glyph(1), U' ');
    EXPECT_EQ(font.code_point_for_glyph(2), U'!');
    EXPECT_EQ(font.glyph_for_code_point(U'!'), 2);
  }
}

TEST(CffFontTest, MaterializesExpertPredefinedCharsets) {
  // The Expert / ExpertSubset predefined charsets are explicit SID sequences;
  // glyph 2 distinguishes them (ISOAdobe SID 2, Expert SID 229, ExpertSubset
  // SID 231).
  const CffFont expert{build_cff_predefined_charset(1)};
  EXPECT_EQ(expert.glyph_name(2), "exclamsmall"); // SID 229

  const CffFont expert_subset{build_cff_predefined_charset(2)};
  EXPECT_EQ(expert_subset.glyph_name(2), "dollaroldstyle"); // SID 231
}

TEST(CffFontTest, MapsCidToGlyphThroughCharset) {
  // CID-keyed CFF: the charset is the CID -> GID map (CIDFontType0C). The PDF
  // composite-font path resolves a CID to its local glyph through this.
  const CffFont font{build_cid_keyed_cff()};

  EXPECT_TRUE(font.is_cid_keyed());
  EXPECT_EQ(font.glyph_name(1), ""); // CID-keyed: no names
  EXPECT_EQ(font.cid_for_glyph(1), 5);
  EXPECT_EQ(font.cid_for_glyph(2), 9);
  EXPECT_EQ(font.glyph_for_cid(5), 1);
  EXPECT_EQ(font.glyph_for_cid(9), 2);
  EXPECT_EQ(font.glyph_for_cid(0), 0); // .notdef
  EXPECT_EQ(font.glyph_for_cid(7), 0); // unmapped CID
}

TEST(CffFontTest, IsCffMagic) {
  EXPECT_TRUE(CffFont::is_cff(build_cff()));
  EXPECT_FALSE(CffFont::is_cff(std::string("\x00\x01\x00\x00", 4)));
  EXPECT_FALSE(CffFont::is_cff("not a font"));
}

TEST(CffFontTest, BuildCffRoundTripsThroughReader) {
  using odr::internal::font::cff::build_cff;
  using odr::internal::font::cff::BuilderGlyph;

  // Type2 charstrings: .notdef = endchar; "A" = width-operand 50 then endchar
  // (50 -> single byte 50 + 139 = 0xBD; endchar = 0x0E).
  std::vector<BuilderGlyph> glyphs = {
      {".notdef", std::string("\x0e", 1)},
      {"A", std::string("\xbd\x0e", 2)},
  };
  const std::string cff_bytes =
      build_cff("MyType1", glyphs, /*default_width=*/0, /*nominal_width=*/100,
                FontBBox{0, -200, 700, 800});

  const CffFont font{cff_bytes};
  EXPECT_EQ(font.format(), FontFormat::cff);
  EXPECT_EQ(font.name(), "MyType1");
  EXPECT_EQ(font.glyph_count(), 2);
  EXPECT_FALSE(font.is_cid_keyed());
  EXPECT_EQ(font.glyph_name(1), "A");
  EXPECT_EQ(font.bounding_box().x_max, 700);
  // explicit charstring width: nominalWidthX (100) + 50.
  EXPECT_EQ(font.advance_width(1), 150);
  // no explicit width: defaultWidthX (0).
  EXPECT_EQ(font.advance_width(0), 0);

  // The built CFF wraps into a loadable OTTO (3.4 path) end to end.
  const std::string otf = odr::internal::font::cff::wrap_to_otf(font);
  EXPECT_TRUE(odr::internal::font::sfnt::SfntFont::is_sfnt(otf));
}

TEST(CffFontTest, WrapsToLoadableOtf) {
  using namespace odr::internal::font;
  const CffFont cff{build_cff()};
  const std::string otf = cff::wrap_to_otf(cff);

  // The wrap is a valid OTTO that parses back as an SFNT carrying the CFF as a
  // pass-through table and a uniform PUA cmap over every glyph.
  ASSERT_TRUE(sfnt::SfntFont::is_sfnt(otf));
  const sfnt::SfntFont wrapped{otf};
  EXPECT_EQ(wrapped.format(), FontFormat::opentype_cff);
  EXPECT_EQ(wrapped.glyph_count(), cff.glyph_count());
  // PUA code point U+E000+glyph maps back to that glyph.
  EXPECT_EQ(wrapped.glyph_for_code_point(pua_code_point(1)), 1);
  EXPECT_EQ(wrapped.glyph_for_code_point(pua_code_point(0)), 0);
  // The synthesized hmtx carries the CFF advance widths.
  EXPECT_EQ(wrapped.advance_width(1), 250);
}

TEST(CffFontTest, WrapSanitizesTheFontName) {
  using namespace odr::internal::font;
  // PDF producers emit names with spaces and other PostScript delimiters; the
  // OpenType Sanitizer discards the whole `CFF ` table over them.
  const CffFont cff{build_cff(391, "*Test Font (3111)")};
  ASSERT_EQ(cff.name(), "*Test Font (3111)");

  const std::string otf = cff::wrap_to_otf(cff);
  ASSERT_TRUE(sfnt::SfntFont::is_sfnt(otf));

  // Same-length patch: the pass-through CFF still parses against its own
  // absolute offsets.
  const CffFont patched{sfnt_table(otf, "CFF ")};
  EXPECT_EQ(patched.name(), "*Test-Font--3111-");
  EXPECT_EQ(patched.glyph_count(), cff.glyph_count());
  EXPECT_EQ(patched.glyph_name(1), cff.glyph_name(1));
  EXPECT_EQ(patched.advance_width(1), cff.advance_width(1));
}

TEST(CffFontTest, WrapRejectsAFontOfOnlyNotdef) {
  using namespace odr::internal::font;
  const std::vector<cff::BuilderGlyph> glyphs = {
      {".notdef", std::string("\x0e", 1)}};
  const cff::CffFont font{
      cff::build_cff("Hidden", glyphs, 0, 0, FontBBox{0, 0, 1000, 1000})};
  ASSERT_EQ(font.glyph_count(), 1);
  EXPECT_THROW((void)cff::wrap_to_otf(font), std::runtime_error);
}

TEST(CffFontTest, WrapDropsExtraEntriesPastGlyphCount) {
  using namespace odr::internal::font;
  const CffFont cff{build_cff()}; // 2 glyphs: valid ids 0..1
  // 'A' -> 1 is in range; 'B' -> 5 is past the glyph count. An out-of-range
  // glyph reference makes the OTS sanitizer reject the whole cmap (and the
  // font), so it must be dropped rather than written into the cmap.
  const std::string otf = cff::wrap_to_otf(cff, {{U'A', 1}, {U'B', 5}});

  ASSERT_TRUE(sfnt::SfntFont::is_sfnt(otf));
  const sfnt::SfntFont wrapped{otf};
  EXPECT_EQ(wrapped.glyph_for_code_point('A'), 1);
  EXPECT_EQ(wrapped.glyph_for_code_point('B'), 0); // dropped: not mapped
  EXPECT_EQ(wrapped.glyph_for_code_point(pua_code_point(1)), 1);
}

TEST(CffFontTest, IndexCountAndRangesAreBounded) {
  EXPECT_EQ(
      CffFont(cff_with_top_dict({}, std::vector<std::string>(65535))).name(),
      "TestFont");
  const std::string valid = cff_with_top_dict({});
  for (const std::uint8_t offset : {0, 255}) {
    std::string bytes = valid;
    bytes[8] = static_cast<char>(offset);
    EXPECT_THROW(CffFont{bytes}, std::runtime_error);
  }
  std::string past_the_data = valid;
  past_the_data[7] = static_cast<char>(255);
  EXPECT_THROW(CffFont{past_the_data}, std::runtime_error);
  const std::string oversized(
      "\x01\0\x04\x04\0\x01\x04\0\0\0\x01\xff\xff\xff\xff", 15);
  EXPECT_THROW(CffFont{oversized}, std::runtime_error);
}

TEST(CffFontTest, DictOperandsStayWithinTheirDeclaredRange) {
  const std::array<std::string, 5> invalid{
      std::string("\x1d", 1), std::string("\x0c", 1),
      std::string("\x1e\x1a\x5f\x11", 4), // fractional CharStrings offset
      std::string("\x8a\x11", 2),         // negative CharStrings offset
      std::string(49, static_cast<char>(139)) + static_cast<char>(5)};
  for (const std::string &dict : invalid) {
    EXPECT_THROW(CffFont(cff_with_top_dict(dict)), std::runtime_error);
  }

  const std::vector<BuilderGlyph> glyphs{{".notdef", "\x1c"}, {"A", "\x0e"}};
  const CffFont font(
      odr::internal::font::cff::build_cff("Short", glyphs, 0, 0, {}));
  EXPECT_THROW((void)font.advance_width(0), std::runtime_error);
}

TEST(CffFontTest, RealOperandsIgnoreNumericLocale) {
  const odr::test::LocaleGuard guard;
  if (std::setlocale(LC_NUMERIC, "de_DE.UTF-8") == nullptr &&
      std::setlocale(LC_NUMERIC, "de_DE.utf8") == nullptr) {
    GTEST_SKIP() << "German locale unavailable";
  }
  const std::string scale("\x1e\x0a\x00\x05\xff", 5); // 0.0005
  const std::string zero(1, static_cast<char>(139));
  const CffFont font(cff_with_top_dict(scale + zero + zero + scale + zero +
                                       zero + std::string("\x0c\x07", 2)));
  EXPECT_EQ(font.units_per_em(), 2000);
}

TEST(CffFontTest, QuirkyDictOperandsDoNotRefuseTheFont) {
  const std::string zero(1, static_cast<char>(139));
  const auto units_per_em = [&](const std::string &scale) {
    return CffFont(cff_with_top_dict(scale + zero + zero + scale + zero + zero +
                                     std::string("\x0c\x07", 2)))
        .units_per_em();
  };
  // A reserved nibble is skipped: 0.0005 gives 2000 units per em.
  EXPECT_EQ(units_per_em(std::string("\x1e\x0a\x00\x0d\x5f", 5)), 2000);
  // An overflowing real reads as zero, so the default stays.
  EXPECT_EQ(units_per_em(std::string("\x1e\x1b\x99\x9f", 4)), 1000);
  EXPECT_EQ(CffFont(cff_with_top_dict(zero)).name(), "TestFont");
}

TEST(CffFontTest, FontDictionarySelectionToleratesQuirkyRanges) {
  const auto font_bytes = [](const std::string &selection) {
    const std::string glyphs = build_index({"\x0e", "\x0e", "\x0e"});
    const std::string dictionaries = build_index({""});
    const auto dict = [&](const std::int32_t base) {
      std::string out;
      dict_int(out, base);
      out += static_cast<char>(17);
      dict_int(out, base + static_cast<std::int32_t>(glyphs.size()));
      out += std::string("\x0c\x24", 2);
      dict_int(out, base + static_cast<std::int32_t>(glyphs.size() +
                                                     dictionaries.size()));
      out += std::string("\x0c\x25", 2);
      return out;
    };
    const auto base =
        static_cast<std::int32_t>(cff_with_top_dict(dict(0)).size());
    return cff_with_top_dict(dict(base)) + glyphs + dictionaries + selection;
  };
  const std::string ranges("\x03\0\x01\0\0\0\0\x03", 8);
  EXPECT_EQ(CffFont(font_bytes(ranges)).glyph_count(), 3);
  EXPECT_EQ(CffFont(font_bytes(std::string(4, '\0'))).advance_width(2), 0);
  // A range past the glyphs, a missing sentinel or an unknown FD is tolerated.
  for (const std::size_t index : {2, 4, 5, 7}) {
    std::string quirky = ranges;
    quirky[index] = index == 2 ? 0 : 1;
    EXPECT_EQ(CffFont(font_bytes(quirky)).advance_width(2), 0);
  }
  EXPECT_EQ(CffFont(font_bytes(std::string("\0\0\x01\0", 4))).advance_width(1),
            0);
}

TEST(CffFontTest, BuilderPreservesFractionalWidthsAndReusesStandardNames) {
  const std::vector<BuilderGlyph> glyphs{
      {".notdef", "\x0e"},
      {"A", std::string("\xff\0\0\x80\0\x0e", 6)}}; // explicit width 0.5
  const std::string bytes =
      odr::internal::font::cff::build_cff("Widths", glyphs, 25.75, 100.75, {});
  const CffFont font(bytes);
  EXPECT_EQ(font.advance_width(0), 25);
  EXPECT_EQ(font.advance_width(1), 101);
  EXPECT_EQ(font.glyph_name(1), "A");
  const std::size_t name_index_end = 4 + build_index({"Widths"}).size();
  const auto offset_size = static_cast<std::uint8_t>(bytes[name_index_end + 2]);
  const std::size_t top_dict_end =
      name_index_end + 3 + 2 * offset_size - 1 +
      bs::read_uint_be(
          std::string_view(bytes).substr(name_index_end + 3 + offset_size),
          offset_size);
  EXPECT_EQ(bs::read_u16_be(std::string_view(bytes).substr(top_dict_end)),
            0); // no custom names
  for (const auto &[width, expected] :
       std::array<std::pair<double, std::uint16_t>, 3>{
           {{1e20, 65535}, {1e-20, 0}, {-0.5, 0}}}) {
    const CffFont sized(
        odr::internal::font::cff::build_cff("Widths", glyphs, width, 0, {}));
    EXPECT_EQ(sized.advance_width(0), expected);
  }
  for (const double invalid : {std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN()}) {
    EXPECT_THROW((void)odr::internal::font::cff::build_cff("Widths", glyphs,
                                                           invalid, 0, {}),
                 std::runtime_error);
  }
}

TEST(CffFontTest, BuilderRejectsInvalidGlyphSets) {
  using odr::internal::font::cff::build_cff;
  EXPECT_THROW((void)build_cff("Empty", {}, 0, 0, {}), std::runtime_error);
  const std::vector<BuilderGlyph> missing{{"A", "\x0e"}};
  EXPECT_THROW((void)build_cff("Missing", missing, 0, 0, {}),
               std::runtime_error);
  const std::vector<BuilderGlyph> duplicate{
      {".notdef", "\x0e"}, {"A", "\x0e"}, {"A", "\x0e"}};
  EXPECT_THROW((void)build_cff("Duplicate", duplicate, 0, 0, {}),
               std::runtime_error);
  std::vector<BuilderGlyph> too_many(65001);
  too_many.front().name = ".notdef";
  EXPECT_THROW((void)build_cff("TooMany", too_many, 0, 0, {}),
               std::runtime_error);
}

TEST(CffFontTest, SubroutinesThatMultiplyEnd) {
  // each but the last calls the next 32 times: 32^9 calls
  std::vector<std::string> subroutines;
  for (int i = 0; i < 9; ++i) {
    std::string body;
    for (int call = 0; call < 32; ++call) {
      body += static_cast<char>(i + 1 - 107 + 139);
      body += static_cast<char>(29);
    }
    subroutines.push_back(body);
  }
  subroutines.emplace_back(1, static_cast<char>(11));
  const std::string glyph{static_cast<char>(-107 + 139), static_cast<char>(29)};
  EXPECT_EQ(
      CffFont(build_cff(391, "TestFont", glyph, subroutines)).advance_width(1),
      500);
}
