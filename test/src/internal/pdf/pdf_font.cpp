#include <odr/internal/abstract/font.hpp>
#include <odr/internal/font/cff_builder.hpp>
#include <odr/internal/font/cff_font.hpp>
#include <odr/internal/font/sfnt_font.hpp>
#include <odr/internal/pdf/pdf_afm.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_encoding.hpp>
#include <odr/internal/util/byte_string.hpp>

#include <internal/font/sfnt_test_util.hpp>

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace odr::internal;
using odr::internal::pdf::Font;

namespace {

using namespace odr::test::font;

namespace bs = odr::internal::util::byte_string;

/// A 5-glyph font whose `cmap` maps 'A','B','C' (U+0041..0043) to gids 1,2,3.
std::shared_ptr<abstract::Font> sample_font() {
  std::string sfnt =
      sfnt_bytes({{"cmap", cmap_table(3, 1, cmap_format4('A', 3))},
                  {"head", head_table()},
                  {"hhea", hhea_table(5)},
                  {"hmtx", hmtx_table(std::vector<std::uint16_t>(5, 500))},
                  {"maxp", maxp_table(5)}});
  return std::make_shared<font::sfnt::SfntFont>(std::move(sfnt));
}

/// Big-endian 2-byte codes, as a composite font's character codes appear.
std::string codes2(const std::vector<std::uint16_t> &cids) {
  std::string s;
  for (const std::uint16_t cid : cids) {
    bs::put_u16_be(s, cid);
  }
  return s;
}

} // namespace

TEST(PdfFont, composite_identity_glyph_for_code) {
  Font font;
  font.composite = true;
  font.embedded_font = sample_font();

  // Identity-H with an Identity /CIDToGIDMap: GID = CID = code.
  EXPECT_EQ(font.glyph_for_code(1), 1);
  EXPECT_EQ(font.glyph_for_code(3), 3);
}

TEST(PdfFont, composite_cid_to_gid_map) {
  Font font;
  font.composite = true;
  font.embedded_font = sample_font();
  // CID 1 -> GID 3, CID 2 -> GID 1.
  font.cid_to_gid = {0, 3, 1};

  EXPECT_EQ(font.glyph_for_code(1), 3);
  EXPECT_EQ(font.glyph_for_code(2), 1);
  EXPECT_EQ(font.glyph_for_code(9), 0); // out of range -> .notdef
}

TEST(PdfFont, embedded_reverse_map_closes_the_gap) {
  // A composite font with no /ToUnicode and no predefined CMap name: extraction
  // was "no Unicode" before stage 3.3; now the embedded font's reverse map
  // recovers it (CID 1 -> GID 1 -> 'A', etc.).
  Font font;
  font.composite = true;
  font.embedded_font = sample_font();

  EXPECT_EQ(font.to_unicode(codes2({1, 2, 3})), "ABC");
  // A glyph the cmap never reaches stays unmapped (gid 4 has no code point).
  EXPECT_EQ(font.to_unicode(codes2({4})), "");
}

TEST(PdfFont, to_unicode_prefers_cmap_over_reverse_map) {
  // An explicit /ToUnicode CMap wins over the embedded reverse map.
  Font font;
  font.composite = true;
  font.embedded_font = sample_font();
  font.cmap.add_codespace_range(codes2({0}), codes2({0xffff}));
  font.cmap.map_single(codes2({1}), u"Z");

  EXPECT_EQ(font.to_unicode(codes2({1})), "Z");
}

TEST(PdfFont, simple_font_to_unicode_ignores_cmap_codespace) {
  Font font;
  font.cmap.add_codespace_range(codes2({0}), codes2({0xffff}));
  font.cmap.map_single("\x41", u"A");
  font.cmap.map_single("\x42", u"B");

  EXPECT_EQ(font.to_unicode("\x41\x42"), "AB");
}

TEST(PdfFont, composite_to_unicode_splits_by_cmap_codespace) {
  Font font;
  font.composite = true;
  font.cmap.add_codespace_range(codes2({0}), codes2({0xffff}));
  font.cmap.map_single(codes2({0x4142}), u"Z");

  EXPECT_EQ(font.to_unicode("\x41\x42"), "Z");
}

TEST(PdfFont, identity_encoding_ignores_tounicode_codespace) {
  Font font;
  font.composite = true;
  font.cmap.add_codespace_range(codes2({0x00e0}), codes2({0x028c}));
  font.cmap.map_single(codes2({0x00fc}), u"\u0107");
  font.cmap.map_single(codes2({0x0105}), u"\u0105");
  const std::string bytes = codes2({0x00fc, 0x0105}) + '\0';

  for (const auto *encoding : {"Identity-H", "Identity-V"}) {
    font.cid_encoding_name = encoding;
    EXPECT_EQ(font.to_unicode(bytes), "ćą");
    std::vector<std::uint32_t> codes;
    for (const std::uint32_t code : font.codes(bytes)) {
      codes.push_back(code);
    }
    EXPECT_EQ(codes, (std::vector<std::uint32_t>{0x00fc, 0x0105}));
  }
}

TEST(PdfFont, simple_font_glyph_for_code_via_cmap) {
  // A simple (1-byte) TrueType font: the code's Unicode reaches the glyph
  // through the embedded (3,1) cmap.
  Font font;
  font.embedded_font = sample_font();

  EXPECT_EQ(font.glyph_for_code('A'), 1);
  EXPECT_EQ(font.glyph_for_code('C'), 3);
}

TEST(PdfFont, simple_font_glyph_for_code_via_encoding_name) {
  // The name picks the glyph in a Unicode cmap, also where the byte itself is a
  // character the font has (ISO 32000-1 9.6.6.4).
  Font font;
  font.embedded_font = sample_font();
  font.encoding.emplace(pdf::BaseEncoding::standard);
  font.encoding->set_difference('A', "C");

  EXPECT_EQ(font.glyph_for_code('A'), 3);
  EXPECT_EQ(font.glyph_for_code('B'), 2);
}

TEST(PdfFont, simple_font_glyph_for_code_via_mac_cmap) {
  // A Mac Roman cmap is keyed on the byte, whatever the encoding names.
  Font font;
  font.embedded_font = std::make_shared<font::sfnt::SfntFont>(
      sfnt_bytes({{"cmap", cmap_table(1, 0, cmap_format4('A', 3))},
                  {"head", head_table()},
                  {"hhea", hhea_table(5)},
                  {"hmtx", hmtx_table(std::vector<std::uint16_t>(5, 500))},
                  {"maxp", maxp_table(5)}}));
  font.encoding.emplace(pdf::BaseEncoding::standard);
  font.encoding->set_difference('A', "C");

  EXPECT_EQ(font.glyph_for_code('A'), 1);
}

TEST(PdfFont, simple_font_glyph_for_code_via_symbol_cmap) {
  // A (3,0) subtable keys byte code c at U+F000 + c (ISO 32000-1 9.6.6.4).
  Font font;
  font.embedded_font = std::make_shared<font::sfnt::SfntFont>(
      sfnt_bytes({{"cmap", cmap_table(3, 0, cmap_format4(0xf003, 2))},
                  {"head", head_table()},
                  {"hhea", hhea_table(5)},
                  {"hmtx", hmtx_table(std::vector<std::uint16_t>(5, 500))},
                  {"maxp", maxp_table(5)}}));

  EXPECT_EQ(font.glyph_for_code(3), 1);
  EXPECT_EQ(font.glyph_for_code(4), 2);
}

TEST(PdfFont, simple_font_glyph_for_code_via_font_charset) {
  // A subset producer names its glyphs `gidNNNNN`: only the font program's
  // own charset reaches them (ISO 32000-1 9.6.6.2).
  const std::string endchar("\x0e", 1);
  const std::array<font::cff::BuilderGlyph, 3> glyphs = {
      font::cff::BuilderGlyph{".notdef", endchar},
      font::cff::BuilderGlyph{"gid00046", endchar},
      font::cff::BuilderGlyph{"gid00133", endchar}};
  Font font;
  font.embedded_font =
      std::make_shared<font::cff::CffFont>(font::cff::build_cff(
          "Subset", glyphs, /*default_width=*/0, /*nominal_width=*/0,
          odr::FontBBox{0, -200, 600, 800}));

  font.encoding.emplace(pdf::BaseEncoding::standard);
  font.encoding->set_difference(30, "gid00133");

  EXPECT_EQ(font.glyph_for_code(30), 2);
  // `A` in StandardEncoding, which the font does not carry: the code-as-GID
  // fallback stands.
  EXPECT_EQ(font.glyph_for_code(65), 65);
}

TEST(PdfFont, simple_font_without_encoding_uses_the_built_in_one) {
  const std::string endchar("\x0e", 1);
  const std::array<font::cff::BuilderGlyph, 3> glyphs = {
      font::cff::BuilderGlyph{".notdef", endchar},
      font::cff::BuilderGlyph{"fi", endchar},
      font::cff::BuilderGlyph{"quoteright", endchar}};
  const std::string cff = font::cff::build_cff(
      "Subset", glyphs, /*default_width=*/0, /*nominal_width=*/0,
      odr::FontBBox{0, -200, 600, 800});
  Font font;
  font.embedded_font = std::make_shared<font::cff::CffFont>(cff);
  EXPECT_EQ(font.glyph_for_code(39), 2); // StandardEncoding
  EXPECT_EQ(font.to_unicode("'"), "’");

  font.embedded_font = std::make_shared<font::cff::CffFont>(
      cff, std::map<std::int32_t, std::string>{{12, "fi"}});
  EXPECT_EQ(font.glyph_for_code(12), 1);
  EXPECT_EQ(font.to_unicode("\x0c"), "ﬁ");
}

TEST(PdfFont, no_font_yields_no_glyph) {
  Font font;
  font.composite = true;
  EXPECT_EQ(font.glyph_for_code(1), 0);
}

TEST(PdfAfm, resolve_substitute_by_name) {
  using pdf::resolve_font_substitute;
  using pdf::StandardFont;

  const pdf::FontSubstitute helv =
      resolve_font_substitute("Helvetica", 0, 0, 0);
  EXPECT_EQ(helv.metrics, StandardFont::helvetica);
  EXPECT_FALSE(helv.bold);
  EXPECT_FALSE(helv.italic);
  EXPECT_NE(helv.css_family.find("sans-serif"), std::string::npos);

  const pdf::FontSubstitute tbi =
      resolve_font_substitute("Times-BoldItalic", 0, 0, 0);
  EXPECT_EQ(tbi.metrics, StandardFont::times_bold_italic);
  EXPECT_TRUE(tbi.bold);
  EXPECT_TRUE(tbi.italic);
  EXPECT_NE(tbi.css_family.find("serif"), std::string::npos);

  // A subset prefix (`ABCDEF+`) is stripped before matching.
  const pdf::FontSubstitute sub =
      resolve_font_substitute("ABCDEF+Courier-Bold", 0, 0, 0);
  EXPECT_EQ(sub.metrics, StandardFont::courier_bold);
  EXPECT_TRUE(sub.bold);
  EXPECT_NE(sub.css_family.find("monospace"), std::string::npos);
}

TEST(PdfAfm, resolve_substitute_by_flags) {
  using pdf::resolve_font_substitute;
  using pdf::StandardFont;

  // No recognizable name: the descriptor flags pick the family (serif bit 2,
  // fixed-pitch bit 1).
  EXPECT_EQ(resolve_font_substitute("CustomFont", 1U << 1, 0, 0).metrics,
            StandardFont::times_roman);
  EXPECT_EQ(resolve_font_substitute("CustomFont", 1U << 0, 0, 0).metrics,
            StandardFont::courier);

  // Italic flag (bit 7) + force-bold flag (bit 19).
  const pdf::FontSubstitute flagged =
      resolve_font_substitute("CustomFont", (1U << 6) | (1U << 18), 0, 0);
  EXPECT_TRUE(flagged.bold);
  EXPECT_TRUE(flagged.italic);
  EXPECT_EQ(flagged.metrics, StandardFont::helvetica_bold_oblique);

  // FontWeight >= 600 and a non-zero ItalicAngle also imply bold/italic.
  const pdf::FontSubstitute weighted =
      resolve_font_substitute("CustomFont", 0, 700, -12.0);
  EXPECT_TRUE(weighted.bold);
  EXPECT_TRUE(weighted.italic);
}

TEST(PdfAfm, glyph_and_code_widths) {
  using pdf::afm_code_width;
  using pdf::afm_width;
  using pdf::StandardFont;

  EXPECT_EQ(afm_width(StandardFont::helvetica, "A"), 667.0);
  EXPECT_EQ(afm_width(StandardFont::helvetica, "space"), 278.0);
  EXPECT_EQ(afm_width(StandardFont::times_roman, "A"), 722.0);
  EXPECT_EQ(afm_width(StandardFont::courier, "A"), 600.0);
  EXPECT_FALSE(afm_width(StandardFont::helvetica, "nonexistent").has_value());

  // Built-in-encoding fallback: Symbol code 32 is space = 250; an empty slot
  // (code 0) has no width.
  EXPECT_EQ(afm_code_width(StandardFont::symbol, 32), 250.0);
  EXPECT_FALSE(afm_code_width(StandardFont::symbol, 0).has_value());
}

TEST(PdfFont, advance_width_afm_fallback_via_encoding) {
  // A non-embedded Helvetica with no /Widths: the advance comes from the AFM
  // table via the /Encoding glyph name.
  Font font;
  font.substitute = pdf::resolve_font_substitute("Helvetica", 0, 0, 0);
  font.encoding.emplace(pdf::BaseEncoding::standard);

  EXPECT_NEAR(font.advance_width('A'), 0.667, 1e-9);
  EXPECT_NEAR(font.advance_width(' '), 0.278, 1e-9);
}

TEST(PdfFont, advance_width_afm_fallback_builtin_encoding) {
  // No /Encoding: fall back to the substitute font's built-in code->width
  // table (the Symbol / ZapfDingbats case).
  Font font;
  font.substitute = pdf::resolve_font_substitute("Symbol", 1U << 2, 0, 0);

  EXPECT_NEAR(font.advance_width(32), 0.25, 1e-9);
}

TEST(PdfFont, advance_width_explicit_widths_win_over_afm) {
  // An explicit /Widths entry takes precedence; a code outside its range still
  // falls back to the AFM table.
  Font font;
  font.substitute = pdf::resolve_font_substitute("Helvetica", 0, 0, 0);
  font.encoding.emplace(pdf::BaseEncoding::standard);
  font.first_char = 'A';
  font.widths = {1000.0};

  EXPECT_NEAR(font.advance_width('A'), 1.0, 1e-9);   // from /Widths
  EXPECT_NEAR(font.advance_width('B'), 0.667, 1e-9); // out of range -> AFM
}

TEST(PdfFont, advance_width_explicit_encoding_miss_uses_missing_width) {
  // An explicit /Encoding names a glyph absent from the AFM table. The built-in
  // code->width table assumes the font's own encoding, which the /Differences
  // override replaces, so it must not be consulted — the advance is
  // /MissingWidth, not the width of whatever glyph sits at the same code.
  Font font;
  font.substitute = pdf::resolve_font_substitute("Helvetica", 0, 0, 0);
  font.encoding.emplace(pdf::BaseEncoding::standard);
  font.encoding->set_difference('C', "customglyph"); // code 67, AFM 'C' = 722
  font.missing_width = 250.0;

  EXPECT_NEAR(font.advance_width('C'), 0.25, 1e-9);
}

TEST(PdfFont, mixed_codespaces_match_every_byte) {
  Font font;
  font.composite = true;
  font.cmap.add_codespace_range("\x81\x30\x81\x30", "\xfe\x39\xfe\x39");
  font.cmap.add_codespace_range("\x81\x40", "\xfe\xfe");
  font.cmap.map_single("\x81\x40", u"A");
  font.cmap.map_single("\x81\x30\x81\x30", u"B");
  const std::string bytes = "\x81\x40\x81\x30\x81\x30\x81\x40";

  EXPECT_EQ(font.to_unicode(bytes), "ABA");
  std::vector<std::uint32_t> codes;
  for (const std::uint32_t code : font.codes(bytes)) {
    codes.push_back(code);
  }
  EXPECT_EQ(codes, (std::vector<std::uint32_t>{0x8140, 0x81308130, 0x8140}));
}
