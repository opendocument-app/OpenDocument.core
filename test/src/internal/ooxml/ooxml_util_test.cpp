#include <odr/internal/ooxml/ooxml_util.hpp>

#include <odr/internal/common/file.hpp>
#include <odr/internal/common/filesystem.hpp>
#include <odr/internal/common/path.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

#include <pugixml.hpp>

using namespace odr::internal;
using namespace odr::internal::ooxml;

namespace {

constexpr const char *slide_path = "/ppt/slides/slide1.xml";
constexpr const char *rels_path = "/ppt/slides/_rels/slide1.xml.rels";
constexpr const char *layout_type =
    "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
    "slideLayout";

VirtualFilesystem filesystem_of(const std::string &relationships) {
  VirtualFilesystem result;
  result.copy(std::make_shared<MemoryFile>(std::string()), AbsPath(slide_path));
  if (!relationships.empty()) {
    result.copy(std::make_shared<MemoryFile>(relationships),
                AbsPath(rels_path));
  }
  return result;
}

std::string relationship(const std::string &type, const std::string &target) {
  return R"(<Relationship Id="rId1" Type=")" + type + R"(" Target=")" + target +
         R"("/>)";
}

std::string relationships_of(const std::string &children) {
  return R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)" +
         children + "</Relationships>";
}

std::optional<std::string> layout_of(const std::string &relationships) {
  const VirtualFilesystem filesystem = filesystem_of(relationships);
  const std::optional<AbsPath> result =
      parse_relationship_target(filesystem, AbsPath(slide_path), "slideLayout");
  if (!result.has_value()) {
    return {};
  }
  return result->string();
}

} // namespace

TEST(ooxml_util, relationship_target_resolves_against_the_part) {
  EXPECT_EQ(layout_of(relationships_of(
                relationship(layout_type, "../slideLayouts/slideLayout1.xml"))),
            "/ppt/slideLayouts/slideLayout1.xml");
}

TEST(ooxml_util, relationship_target_of_a_part_without_relationships) {
  EXPECT_FALSE(layout_of("").has_value());
}

TEST(ooxml_util, relationship_type_matches_a_whole_trailing_segment) {
  // ends with the type, but not on a `/` boundary
  EXPECT_FALSE(layout_of(relationships_of(relationship(
                             "http://example.com/relationships/notSlideLayout",
                             "layout.xml")))
                   .has_value());
  // the type is the whole uri, so there is no segment before it
  EXPECT_FALSE(
      layout_of(relationships_of(relationship("slideLayout", "layout.xml")))
          .has_value());
  EXPECT_EQ(layout_of(relationships_of(
                relationship("http://example.com/rel/slideLayout", "l.xml"))),
            "/ppt/slides/l.xml");
}

TEST(ooxml_util, relationship_target_takes_the_first_of_its_type) {
  EXPECT_EQ(layout_of(relationships_of(
                relationship("http://example.com/rel/theme", "theme.xml") +
                relationship(layout_type, "first.xml") +
                relationship(layout_type, "second.xml"))),
            "/ppt/slides/first.xml");
}

TEST(ooxml_util, relationship_target_of_a_type_nothing_relates) {
  EXPECT_FALSE(layout_of(relationships_of(relationship(
                             "http://example.com/rel/theme", "theme.xml")))
                   .has_value());
}

TEST(ooxml_util, an_absolute_relationship_target_names_a_part_from_the_root) {
  EXPECT_EQ(layout_of(relationships_of(relationship(
                layout_type, "/ppt/slideLayouts/slideLayout1.xml"))),
            "/ppt/slideLayouts/slideLayout1.xml");
}

TEST(ooxml_util, a_relationship_target_that_names_nothing_resolves_to_nothing) {
  EXPECT_FALSE(
      layout_of(relationships_of(relationship(layout_type, ""))).has_value());
  EXPECT_FALSE(
      layout_of(relationships_of(relationship(layout_type, "/../../x.xml")))
          .has_value());
  EXPECT_FALSE(
      layout_of(
          relationships_of(
              R"(<Relationship Id="rId1" Type=")" + std::string(layout_type) +
              R"(" Target="/ppt/slides/external.xml" TargetMode="External"/>)"))
          .has_value());
  // climbing out of the package
  EXPECT_FALSE(
      layout_of(relationships_of(relationship(layout_type, "../../../x.xml")))
          .has_value());
}

namespace {

/// The `w:r` @p text is written into, serialised.
std::string written(const std::string &text) {
  pugi::xml_document document;
  pugi::xml_node run = document.append_child("w:r");
  write_text_nodes(run, {}, text, "w");

  std::ostringstream out;
  document.print(out, "", pugi::format_raw);
  return std::move(out).str();
}

} // namespace

// [ECMA-376] Part 1 17.3.3.31: a reader collapses the space at either end of a
// `w:t` unless the node says to keep it.
TEST(ooxml_util, a_run_ending_in_a_space_keeps_it) {
  EXPECT_EQ(written("head "),
            R"(<w:r><w:t xml:space="preserve">head </w:t></w:r>)");
}

TEST(ooxml_util, a_run_starting_with_a_space_keeps_it) {
  EXPECT_EQ(written(" and more"),
            R"(<w:r><w:t xml:space="preserve"> and more</w:t></w:r>)");
}

TEST(ooxml_util, a_run_with_no_space_at_its_ends_says_nothing) {
  EXPECT_EQ(written("head and more"), R"(<w:r><w:t>head and more</w:t></w:r>)");
}

TEST(ooxml_util, a_run_of_spaces_keeps_them) {
  EXPECT_EQ(written("a   b"),
            R"(<w:r><w:t>a</w:t><w:t xml:space="preserve">   </w:t>)"
            R"(<w:t>b</w:t></w:r>)");
}

TEST(ooxml_util, a_tab_is_a_node_and_empty_text_is_still_one) {
  EXPECT_EQ(written("a\tb"), R"(<w:r><w:t>a</w:t><w:tab/><w:t>b</w:t></w:r>)");
  EXPECT_EQ(written(""), R"(<w:r><w:t/></w:r>)");
}

TEST(OoxmlUtil, an_odttf_is_xored_with_its_key_backwards) {
  std::string font(40, '\x00');
  font[39] = 'z';
  // the key's bytes, last to first, cover the first 32 bytes twice
  const std::string obfuscated =
      deobfuscate_font(font, "{00010203-0405-0607-0809-0A0B0C0D0E0F}");
  EXPECT_EQ(static_cast<std::uint8_t>(obfuscated[0]), 0x0f);
  EXPECT_EQ(static_cast<std::uint8_t>(obfuscated[15]), 0x00);
  EXPECT_EQ(static_cast<std::uint8_t>(obfuscated[16]), 0x0f);
  EXPECT_EQ(obfuscated.substr(32), font.substr(32));
  EXPECT_EQ(
      deobfuscate_font(obfuscated, "{00010203-0405-0607-0809-0A0B0C0D0E0F}"),
      font);
  EXPECT_EQ(deobfuscate_font(font, "not a key"), font);
}

namespace {

/// An Embedded OpenType header with @p flags around @p font.
std::string eot(const std::string &font, const std::uint32_t flags) {
  std::string header(82, '\0');
  const auto put = [&](const std::size_t at, const std::uint32_t value,
                       const std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
      header[at + i] = static_cast<char>((value >> (8 * i)) & 0xff);
    }
  };
  put(0, static_cast<std::uint32_t>(header.size() + font.size()), 4);
  put(4, static_cast<std::uint32_t>(font.size()), 4);
  put(8, 0x00020001, 4);
  put(12, flags, 4);
  put(34, 0x504c, 2);
  return header + font;
}

} // namespace

TEST(OoxmlUtil, a_fntdata_gives_the_font_inside) {
  const std::string font = std::string("\x00\x01\x00\x00", 4) + "glyphs";
  EXPECT_EQ(embedded_open_type_font(eot(font, 0)), font);
  std::string xored = font;
  for (char &c : xored) {
    c = static_cast<char>(static_cast<std::uint8_t>(c) ^ 0x50U);
  }
  EXPECT_EQ(embedded_open_type_font(eot(xored, 0x10000000)), font);
  EXPECT_FALSE(embedded_open_type_font(eot(font, 0x4)).has_value());
  EXPECT_EQ(embedded_open_type_font(font), font);
  EXPECT_FALSE(embedded_open_type_font("not a font").has_value());
}
