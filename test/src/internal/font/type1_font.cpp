#include <odr/internal/font/type1_font.hpp>
#include <odr/internal/font/type1_transform.hpp>

#include <odr/internal/font/cff_font.hpp>
#include <odr/internal/font/cff_transform.hpp>
#include <odr/internal/font/sfnt_font.hpp>
#include <odr/internal/util/byte_string.hpp>

#include <internal/font/type1_test_util.hpp>
#include <locale_util.hpp>

#include <gtest/gtest.h>

#include <clocale>
#include <cstdint>
#include <string>

using namespace odr::internal::font::type1;

using odr::test::font::build_type1;

TEST(Type1FontTest, IsType1Magic) {
  EXPECT_TRUE(Type1Font::is_type1(build_type1()));
  EXPECT_FALSE(Type1Font::is_type1("not a font program at all"));
}

TEST(Type1FontTest, ParsesHeaderAndEncoding) {
  const odr::test::LocaleGuard guard;
  if (std::setlocale(LC_NUMERIC, "de_DE.UTF-8") == nullptr) {
    std::setlocale(LC_NUMERIC, "de_DE.utf8");
  }
  const Type1Font font{build_type1()};

  EXPECT_EQ(font.name(), "TestType1");
  EXPECT_FALSE(font.standard_encoding());
  EXPECT_DOUBLE_EQ(font.font_matrix().a, 0.001);
  EXPECT_DOUBLE_EQ(font.font_matrix().d, 0.001);
  EXPECT_EQ(font.font_bbox().y_min, -200);
  EXPECT_EQ(font.font_bbox().x_max, 700);

  EXPECT_EQ(font.encoding().at(65), "A");
  EXPECT_EQ(font.encoding().at(66), "B");
}

TEST(Type1FontTest, DecryptsCharstringsAndSubrs) {
  for (const std::int32_t len_iv : {-1, 0, 4}) {
    const Type1Font font{build_type1(len_iv, std::string("\xd9xyz", 4))};

    ASSERT_EQ(font.glyphs().size(), 2u);
    EXPECT_EQ(font.glyphs()[0].name, "A");
    EXPECT_EQ(font.glyphs()[0].charstring, std::string("\x8b\x8b\x0d\x0e", 4));
    EXPECT_EQ(font.glyphs()[1].name, "B");
    EXPECT_EQ(font.glyphs()[1].charstring, std::string("\xf0\x0d\x0e", 3));

    ASSERT_EQ(font.subrs().size(), 1u);
    EXPECT_EQ(font.subrs()[0], std::string("\x0b", 1)); // return
  }
}

TEST(Type1FontTest, ConvertsToLoadableCff) {
  namespace cff = odr::internal::font::cff;
  namespace sfnt = odr::internal::font::sfnt;

  const Type1Font type1_font{build_type1()};
  const std::string cff_bytes = to_cff(type1_font);

  const cff::CffFont font{cff_bytes};
  EXPECT_EQ(font.format(), odr::FontFormat::cff);
  // .notdef (synthesized, since the test font has none) + A + B.
  EXPECT_EQ(font.glyph_count(), 3);
  EXPECT_EQ(font.glyph_name(1), "A");
  EXPECT_EQ(font.glyph_name(2), "B");

  // The converted CFF wraps into a browser-loadable OTTO (the 3.4 path).
  EXPECT_TRUE(sfnt::SfntFont::is_sfnt(cff::wrap_to_otf(font)));
}

TEST(Type1FontTest, CffKeepsTheFontMatrix) {
  const auto convert = [](const std::string &matrix) {
    std::string program = build_type1();
    const std::string original = "0.001 0 0 0.001 0 0";
    program.replace(program.find(original), original.size(), matrix);
    return odr::internal::font::cff::CffFont(to_cff(Type1Font{program}));
  };
  const auto half = convert("0.0005 0 0 0.0005 0 0");
  EXPECT_EQ(half.units_per_em(), 2000);
  // the shortest real, 0.0005
  EXPECT_TRUE(
      half.data().contains(std::string_view("\x1e\x0a\x00\x05\xff", 5)));
  EXPECT_EQ(convert("0.001 0 0.0002 0.001 0 0").units_per_em(), 1000);
  // a matrix with no extent is no better than the default
  EXPECT_EQ(convert("0 0 0 0 0 0").data(),
            convert("0.001 0 0 0.001 0 0").data());
}

TEST(Type1FontTest, BrokenGlyphBecomesEmptyInCff) {
  // 1 0 div: the translation throws on the division by zero.
  const Type1Font font{
      build_type1(4, "wxyz", std::string("\x8c\x8b\x0c\x0c\x0e", 5))};
  const odr::internal::font::cff::CffFont cff(to_cff(font));
  EXPECT_EQ(cff.glyph_count(), 3);
  EXPECT_EQ(cff.glyph_name(2), "B");
}

TEST(Type1FontTest, RepeatedGlyphNameKeepsTheFirstInCff) {
  const std::string program =
      build_type1(4, "wxyz", std::string("\xf0\x0d\x0e", 3), "A");
  const odr::internal::font::cff::CffFont cff(to_cff(Type1Font{program}));
  EXPECT_EQ(cff.glyph_count(), 2);
  EXPECT_EQ(cff.glyph_name(1), "A");
}

TEST(Type1FontTest, ReadsInvalidNumbersAsZeroAndRejectsBadPfbSegments) {
  for (const std::string_view number : {"nan", "inf", "1oops"}) {
    std::string program = build_type1();
    program.replace(program.find("0.001"), 5, number);
    EXPECT_EQ(Type1Font{program}.glyphs().size(), 2);
  }
  const std::string program = build_type1();
  std::string pfb("\x80\x01", 2);
  odr::internal::util::byte_string::put_u32_le(
      pfb, static_cast<std::uint32_t>(program.size()));
  pfb += program;
  EXPECT_EQ(Type1Font(pfb + std::string("\x80\x03", 2)).glyphs().size(), 2);
  EXPECT_THROW(Type1Font(pfb + std::string("\x80\x02\xff\xff\xff\xff", 6)),
               std::runtime_error);
  pfb[1] = 4;
  EXPECT_THROW(Type1Font{pfb}, std::runtime_error);
}
