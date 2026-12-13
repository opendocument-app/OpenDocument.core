#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/logger.hpp>
#include <odr/odr.hpp>

#include <odr/internal/ooxml/text/ooxml_text_element_registry.hpp>
#include <odr/internal/ooxml/text/ooxml_text_list.hpp>
#include <odr/internal/ooxml/text/ooxml_text_parser.hpp>

#include <test_util.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

using namespace odr;
using namespace odr::test;

namespace {

struct Marker final {
  std::string text;
  std::optional<std::uint32_t> number;
  ListType type{ListType::unordered};
};

void collect_markers(const Element element, const ListType type,
                     std::vector<Marker> &result) {
  for (const Element child : element.children()) {
    if (child.type() == ElementType::list) {
      collect_markers(child, child.as_list().type(), result);
      continue;
    }
    if (child.type() == ElementType::list_item) {
      const ListItem list_item = child.as_list_item();
      result.push_back({list_item.marker(), list_item.number(), type});
    }
    collect_markers(child, type, result);
  }
}

std::vector<Marker> markers_of(const std::string &short_path) {
  const Logger logger = Logger::create_stdio("odr-test", LogLevel::warning);
  const DocumentFile document_file =
      open(TestData::test_file_path(short_path), {}, logger).as_document_file();

  std::vector<Marker> result;
  collect_markers(document_file.document().root_element(), ListType::unordered,
                  result);
  return result;
}

std::vector<std::string> texts_of(const std::vector<Marker> &markers) {
  std::vector<std::string> result;
  result.reserve(markers.size());
  for (const Marker &marker : markers) {
    result.push_back(marker.text);
  }
  return result;
}

bool contains(const std::vector<std::string> &markers,
              const std::string &text) {
  return std::ranges::find(markers, text) != std::end(markers);
}

} // namespace

TEST(DocumentList, odt_resolves_bullets_and_numbers) {
  const std::vector<Marker> markers =
      markers_of("odr-public/odt/style-various-1.odt");

  EXPECT_EQ((std::vector<std::string>{"•", "•", "◦", "1.", "2.", "1."}),
            texts_of(markers));

  EXPECT_EQ(ListType::unordered, markers[0].type);
  EXPECT_FALSE(markers[0].number.has_value());
  EXPECT_EQ(ListType::ordered, markers[3].type);
  EXPECT_EQ(1, markers[3].number);
}

TEST(DocumentList, docx_resolves_the_same_document_the_same_way) {
  EXPECT_EQ((std::vector<std::string>{"•", "•", "◦", "1.", "2.", "1."}),
            texts_of(markers_of("odr-public/docx/style-various-1.docx")));
}

TEST(DocumentList, docx_resolves_multi_level_labels) {
  const std::vector<std::string> markers =
      texts_of(markers_of("odr-public/docx/sample1.docx"));

  // A `w:lvlText` of "%1.%2.%3." spells the whole path out at the deep level.
  EXPECT_TRUE(contains(markers, "1.1.1."));
  // Roman numerals, and a list that resumes after an interruption.
  EXPECT_TRUE(contains(markers, "iii."));
}

TEST(DocumentList, docx_keeps_counting_across_an_interleaved_list) {
  // `sample3.docx` breaks a numbered list with bullets and then goes on: Word
  // counts per `w:abstractNum`, so the numbering does not restart at 1.
  const std::vector<Marker> markers =
      markers_of("odr-public/docx/sample3.docx");

  EXPECT_EQ(
      (std::vector<std::string>{"1.", "2.", "3.", "4.", "5.", "•", "•", "6."}),
      texts_of(markers));

  EXPECT_EQ(6, markers.back().number);
  EXPECT_FALSE(markers[5].number.has_value());
}

TEST(DocumentList, docx_ignores_invalid_levels) {
  namespace docx = odr::internal::ooxml::text;
  pugi::xml_document document;
  auto body = document.append_child("w:body");
  auto paragraph = body.append_child("w:p");
  const auto level = paragraph.append_child("w:pPr")
                         .append_child("w:numPr")
                         .append_child("w:ilvl")
                         .append_attribute("w:val");
  // an invalid level is ignored, as LibreOffice does: the item stays at 0
  for (const auto value : {"-1", "9", "2147483647", "4294967295", "1x", ""}) {
    SCOPED_TRACE(value);
    auto attribute = level;
    attribute.set_value(value);
    EXPECT_EQ(docx::list_level(paragraph), 0);
    docx::ElementRegistry registry;
    EXPECT_NO_THROW(docx::parse_tree(registry, {}, body));
  }
  auto attribute = level;
  attribute.set_value(" +8 ");
  docx::ElementRegistry registry;
  const auto root = docx::parse_tree(registry, {}, body);
  EXPECT_NO_THROW(docx::resolve_list_numbering(registry, {}, root));
}

TEST(DocumentList, docx_counts_per_abstract_numbering) {
  // every `w:numId` of one `w:abstractNum` counts on, as Word and LibreOffice
  // count; a `w:startOverride` starts its level again where it is first used
  namespace docx = odr::internal::ooxml::text;
  const auto item = [](const char *num_id, const char *level) {
    return std::string(R"(<w:p><w:pPr><w:numPr><w:ilvl w:val=")") + level +
           R"("/><w:numId w:val=")" + num_id + R"("/></w:numPr></w:pPr></w:p>)";
  };
  const auto start = [](const char *level, const char *value) {
    return std::string(R"(<w:lvlOverride w:ilvl=")") + level +
           R"("><w:startOverride w:val=")" + value + R"("/></w:lvlOverride>)";
  };
  const std::string source =
      R"(<w:document><w:numbering><w:abstractNum w:abstractNumId="0">)"
      R"(<w:lvl w:ilvl="0"><w:start w:val="1"/><w:numFmt w:val="decimal"/>)"
      R"(<w:lvlText w:val="%1."/></w:lvl><w:lvl w:ilvl="1">)"
      R"(<w:start w:val="1"/><w:numFmt w:val="lowerLetter"/>)"
      R"(<w:lvlText w:val="%2."/></w:lvl></w:abstractNum>)"
      R"(<w:num w:numId="1"><w:abstractNumId w:val="0"/></w:num>)"
      R"(<w:num w:numId="2"><w:abstractNumId w:val="0"/></w:num>)"
      R"(<w:num w:numId="3"><w:abstractNumId w:val="0"/>)" +
      start("0", "10") +
      R"(</w:num><w:num w:numId="4"><w:abstractNumId w:val="0"/>)" +
      start("1", "5") + R"(</w:num></w:numbering><w:body>)" + item("1", "0") +
      item("2", "0") + R"(<w:p/>)" + item("2", "0") + item("3", "0") +
      item("1", "0") + item("4", "1") + item("4", "1") + item("1", "0") +
      item("4", "1") + R"(</w:body></w:document>)";
  pugi::xml_document document;
  ASSERT_TRUE(document.load_string(source.c_str()));
  const pugi::xml_node root = document.first_child();
  const docx::NumberingRegistry numbering(root.child("w:numbering"), {});
  docx::ElementRegistry registry;
  const ElementIdentifier root_id =
      docx::parse_tree(registry, numbering, root.child("w:body"));
  docx::resolve_list_numbering(registry, numbering, root_id);

  std::vector<std::string> markers;
  std::vector<ElementIdentifier> pending{root_id};
  while (!pending.empty()) {
    const ElementIdentifier id = pending.back();
    pending.pop_back();
    const auto &element = registry.element_at(id);
    if (element.type == ElementType::list_item) {
      markers.push_back(registry.list_marker(id).text);
    }
    if (element.next_sibling_id != null_element_id) {
      pending.push_back(element.next_sibling_id);
    }
    if (element.first_child_id != null_element_id) {
      pending.push_back(element.first_child_id);
    }
  }
  EXPECT_EQ((std::vector<std::string>{"1.", "2.", "3.", "10.", "11.", "e.",
                                      "f.", "12.", "a."}),
            markers);
}

TEST(DocumentList, docx_counts_on_through_a_list_style) {
  // a `w:numStyleLink` numbers with the list style's `w:abstractNum`, and
  // counts on with it, as LibreOffice counts
  namespace docx = odr::internal::ooxml::text;
  const auto item = [](const char *num_id) {
    return std::string(R"(<w:p><w:pPr><w:numPr><w:ilvl w:val="0"/>)") +
           R"(<w:numId w:val=")" + num_id + R"("/></w:numPr></w:pPr></w:p>)";
  };
  const std::string source =
      R"(<w:document><w:styles><w:style w:type="numbering" w:styleId="S">)"
      R"(<w:pPr><w:numPr><w:numId w:val="1"/></w:numPr></w:pPr></w:style>)"
      R"(</w:styles><w:numbering><w:abstractNum w:abstractNumId="0">)"
      R"(<w:styleLink w:val="S"/><w:lvl w:ilvl="0"><w:start w:val="1"/>)"
      R"(<w:numFmt w:val="decimal"/><w:lvlText w:val="%1."/></w:lvl>)"
      R"(</w:abstractNum><w:abstractNum w:abstractNumId="1">)"
      R"(<w:numStyleLink w:val="S"/></w:abstractNum>)"
      R"(<w:num w:numId="1"><w:abstractNumId w:val="0"/></w:num>)"
      R"(<w:num w:numId="2"><w:abstractNumId w:val="1"/></w:num>)"
      R"(</w:numbering><w:body>)" +
      item("1") + item("1") + R"(<w:p/>)" + item("2") + item("2") +
      R"(</w:body></w:document>)";
  pugi::xml_document document;
  ASSERT_TRUE(document.load_string(source.c_str()));
  const pugi::xml_node root = document.first_child();
  const docx::NumberingRegistry numbering(root.child("w:numbering"),
                                          root.child("w:styles"));
  EXPECT_EQ(numbering.counter("2"), numbering.counter("1"));
  docx::ElementRegistry registry;
  const ElementIdentifier root_id =
      docx::parse_tree(registry, numbering, root.child("w:body"));
  docx::resolve_list_numbering(registry, numbering, root_id);

  std::vector<std::string> markers;
  for (ElementIdentifier list = registry.element_at(root_id).first_child_id;
       list != null_element_id;
       list = registry.element_at(list).next_sibling_id) {
    for (ElementIdentifier id = registry.element_at(list).first_child_id;
         id != null_element_id; id = registry.element_at(id).next_sibling_id) {
      if (registry.element_at(id).type == ElementType::list_item) {
        markers.push_back(registry.list_marker(id).text);
      }
    }
  }
  EXPECT_EQ((std::vector<std::string>{"1.", "2.", "3.", "4."}), markers);
}

TEST(DocumentList, docx_reads_zero_starts_and_ignores_invalid_values) {
  namespace docx = odr::internal::ooxml::text;
  pugi::xml_document document;
  ASSERT_TRUE(document.load_string(
      R"(<w:numbering><w:abstractNum w:abstractNumId="1"><w:lvl w:ilvl="0">)"
      R"(<w:numFmt w:val="decimal"/><w:lvlText w:val="%1."/>)"
      R"(</w:lvl></w:abstractNum><w:num w:numId="1">)"
      R"(<w:abstractNumId w:val="1"/></w:num></w:numbering>)"));
  auto level = document.first_child().first_child().first_child();
  const docx::NumberingRegistry numbering(document.first_child(), {});
  EXPECT_EQ(0, numbering.level("1", 0).start());
  auto start = level.append_child("w:start").append_attribute("w:val");
  start.set_value("0");
  EXPECT_EQ(0, numbering.level("1", 0).start());
  start.set_value("4294967296");
  EXPECT_EQ(0, numbering.level("1", 0).start());
  start.set_value("1");
  level.child("w:numFmt").attribute("w:val").set_value("bullet");
  level.child("w:lvlText").attribute("w:val").set_value("\xf0");
  EXPECT_EQ("\xe2\x80\xa2", numbering.level("1", 0).label());
}

namespace {

std::string docx_bullet(const std::string &fonts) {
  const std::string numbering =
      R"(<w:numbering><w:abstractNum w:abstractNumId="1"><w:lvl w:ilvl="0">)"
      R"(<w:numFmt w:val="bullet"/><w:lvlText w:val="&#xF0A7;"/>)"
      R"(<w:rPr><w:rFonts )" +
      fonts +
      R"(/></w:rPr></w:lvl></w:abstractNum><w:num w:numId="1">)"
      R"(<w:abstractNumId w:val="1"/></w:num></w:numbering>)";
  pugi::xml_document document;
  EXPECT_TRUE(document.load_string(numbering.c_str()));
  return odr::internal::ooxml::text::NumberingRegistry(document.first_child(),
                                                       {})
      .level("1", 0)
      .label();
}

} // namespace

TEST(DocumentList, docx_maps_a_bullet_by_its_font) {
  EXPECT_EQ("♣", docx_bullet(R"(w:ascii="Symbol")"));
  EXPECT_EQ("▪", docx_bullet(R"(w:ascii="Wingdings")"));
}

TEST(DocumentList, docx_falls_back_to_the_hansi_then_the_cs_font) {
  EXPECT_EQ("▪", docx_bullet(R"(w:hAnsi="Wingdings")"));
  EXPECT_EQ("▪", docx_bullet(R"(w:cs="Wingdings")"));
  EXPECT_EQ("♣", docx_bullet(R"(w:ascii="Symbol" w:hAnsi="Wingdings")"));
  EXPECT_EQ("▪", docx_bullet(R"(w:hAnsi="Wingdings" w:cs="Symbol")"));
}
