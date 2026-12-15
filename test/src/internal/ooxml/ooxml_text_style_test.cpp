#include <odr/internal/ooxml/text/ooxml_text_style.hpp>

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/filesystem.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/ooxml/text/ooxml_text_document.hpp>
#include <odr/odr.hpp>
#include <odr/style.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>

#include <gtest/gtest.h>

#include <pugixml.hpp>

using namespace odr;
using namespace odr::internal::ooxml::text;

namespace {

/// `count` styles, `s0` based on `s1` and so on; only the last names a font
/// size, so reading it off `s0` proves the whole chain resolved.
std::string based_on_chain(const std::size_t count) {
  std::string result = "<w:styles>";
  for (std::size_t i = 0; i < count; ++i) {
    result += R"(<w:style w:styleId="s)" + std::to_string(i) + R"(">)";
    if (i + 1 < count) {
      result += R"(<w:basedOn w:val="s)" + std::to_string(i + 1) + R"("/>)";
    } else {
      result += R"(<w:rPr><w:sz w:val="48"/></w:rPr>)";
    }
    result += "</w:style>";
  }
  result += "</w:styles>";
  return result;
}

StyleRegistry registry_of(const std::string &xml,
                          pugi::xml_document &document) {
  EXPECT_TRUE(document.load_string(xml.c_str()));
  return StyleRegistry(document.child("w:styles"));
}

pugi::xml_node node_of(const char *xml, pugi::xml_document &document) {
  EXPECT_TRUE(document.load_string(xml));
  return document.first_child();
}

} // namespace

/// [ECMA-376] 17.3.1.23. `w:val="0"` clears an inherited break, so off has to
/// be told from unsaid. `sample1.docx`'s `TOCHeading` is such a style.
TEST(ooxml_text_style,
     page_break_before_is_inherited_until_a_style_turns_it_off) {
  pugi::xml_document document;
  const StyleRegistry registry = registry_of(
      R"(<w:styles>)"
      R"(<w:style w:styleId="head"><w:pPr><w:pageBreakBefore/></w:pPr></w:style>)"
      R"(<w:style w:styleId="derived"><w:basedOn w:val="head"/></w:style>)"
      R"(<w:style w:styleId="toc"><w:basedOn w:val="head"/>)"
      R"(<w:pPr><w:pageBreakBefore w:val="0"/></w:pPr></w:style>)"
      R"(<w:style w:styleId="plain"/>)"
      R"(</w:styles>)",
      document);

  const auto break_before = [&](const char *name) {
    const Style *style = registry.style(name);
    EXPECT_NE(nullptr, style);
    return style->resolved().paragraph_style.break_before;
  };

  EXPECT_EQ(BreakType::page, break_before("head"));
  EXPECT_EQ(BreakType::page, break_before("derived"));
  EXPECT_EQ(BreakType::none, break_before("toc"));
  EXPECT_FALSE(break_before("plain").has_value());
}

TEST(ooxml_text_style, based_on_chain_inherits) {
  pugi::xml_document document;
  const StyleRegistry registry = registry_of(based_on_chain(3), document);

  const Style *style = registry.style("s0");
  ASSERT_NE(nullptr, style);
  ASSERT_NE(nullptr, style->parent());
  EXPECT_EQ("s1", style->parent()->name());
  EXPECT_EQ("s2", style->parent()->parent()->name());
  EXPECT_EQ(nullptr, style->parent()->parent()->parent());

  ASSERT_TRUE(style->resolved().text_style.font_size.has_value());
  EXPECT_EQ(Measure(24, DynamicUnit("pt")),
            *style->resolved().text_style.font_size);
}

/// On a thread, whose stack is the small one an http worker gets.
TEST(ooxml_text_style, deep_based_on_chain_resolves) {
  constexpr std::size_t count = 100000;

  std::optional<Measure> font_size;
  bool last_is_root = false;

  std::thread worker([&font_size, &last_is_root] {
    pugi::xml_document document;
    const StyleRegistry registry = registry_of(based_on_chain(count), document);

    if (const Style *style = registry.style("s0"); style != nullptr) {
      font_size = style->resolved().text_style.font_size;
    }
    if (const Style *last = registry.style("s" + std::to_string(count - 1));
        last != nullptr) {
      last_is_root = last->parent() == nullptr;
    }
  });
  worker.join();

  ASSERT_TRUE(font_size.has_value());
  EXPECT_EQ(Measure(24, DynamicUnit("pt")), *font_size);
  EXPECT_TRUE(last_is_root);
}

/// A `w:basedOn` cycle resolves to styles that exist and end somewhere.
TEST(ooxml_text_style, cyclic_based_on_chain_terminates) {
  pugi::xml_document document;
  const StyleRegistry registry =
      registry_of(R"(<w:styles>)"
                  R"(<w:style w:styleId="a"><w:basedOn w:val="b"/></w:style>)"
                  R"(<w:style w:styleId="b"><w:basedOn w:val="c"/></w:style>)"
                  R"(<w:style w:styleId="c"><w:basedOn w:val="a"/></w:style>)"
                  R"(</w:styles>)",
                  document);

  for (const char *name : {"a", "b", "c"}) {
    const Style *style = registry.style(name);
    ASSERT_NE(nullptr, style) << name;
    for (std::size_t depth = 0; style != nullptr; ++depth) {
      ASSERT_LT(depth, 3u) << name;
      style = style->parent();
    }
  }
}

/// An unknown `w:basedOn` target leaves the style parentless.
TEST(ooxml_text_style, unknown_based_on_target) {
  pugi::xml_document document;
  const StyleRegistry registry = registry_of(
      R"(<w:styles><w:style w:styleId="a"><w:basedOn w:val="gone"/></w:style></w:styles>)",
      document);

  const Style *style = registry.style("a");
  ASSERT_NE(nullptr, style);
  EXPECT_EQ(nullptr, style->parent());
  EXPECT_EQ(nullptr, registry.style("gone"));
}

TEST(ooxml_text_style, paragraph_spacing) {
  pugi::xml_document document;
  const pugi::xml_node paragraph = node_of(
      R"(<w:p><w:pPr><w:spacing w:before="240" w:after="120" w:line="360"/></w:pPr></w:p>)",
      document);

  const ParagraphStyle style =
      StyleRegistry().partial_paragraph_style(paragraph).paragraph_style;

  ASSERT_TRUE(style.margin.top.has_value());
  EXPECT_EQ(Measure(240 / 1440.0, DynamicUnit("in")), *style.margin.top);
  ASSERT_TRUE(style.margin.bottom.has_value());
  EXPECT_EQ(Measure(120 / 1440.0, DynamicUnit("in")), *style.margin.bottom);
  // `w:line` without a rule is `auto`: 240ths of a line
  ASSERT_TRUE(style.line_height.has_value());
  EXPECT_EQ(Measure(150, DynamicUnit("%")), *style.line_height);
}

TEST(ooxml_text_style, paragraph_spacing_exact_line) {
  pugi::xml_document document;
  const pugi::xml_node paragraph = node_of(
      R"(<w:p><w:pPr><w:spacing w:line="480" w:lineRule="exact"/></w:pPr></w:p>)",
      document);

  const ParagraphStyle style =
      StyleRegistry().partial_paragraph_style(paragraph).paragraph_style;

  ASSERT_TRUE(style.line_height.has_value());
  EXPECT_EQ(Measure(480 / 1440.0, DynamicUnit("in")), *style.line_height);
}

/// An autospacing flag makes word ignore the value written next to it.
TEST(ooxml_text_style, paragraph_spacing_autospacing) {
  pugi::xml_document document;
  const pugi::xml_node paragraph = node_of(
      R"(<w:p><w:pPr><w:spacing w:before="100" w:after="100")"
      R"( w:beforeAutospacing="1" w:afterAutospacing="on"/></w:pPr></w:p>)",
      document);

  const ParagraphStyle style =
      StyleRegistry().partial_paragraph_style(paragraph).paragraph_style;

  EXPECT_FALSE(style.margin.top.has_value());
  EXPECT_FALSE(style.margin.bottom.has_value());
}

TEST(ooxml_text_style, table_row_height) {
  pugi::xml_document document;
  const pugi::xml_node row = node_of(
      R"(<w:tr><w:trPr><w:trHeight w:val="720"/></w:trPr></w:tr>)", document);

  const TableRowStyle style =
      StyleRegistry().partial_table_row_style(row).table_row_style;

  ASSERT_TRUE(style.height.has_value());
  EXPECT_EQ(Measure(720 / 1440.0, DynamicUnit("in")), *style.height);
}

/// `auto` lets the row grow with its content, which html does on its own.
TEST(ooxml_text_style, table_row_height_auto) {
  pugi::xml_document document;
  const pugi::xml_node row = node_of(
      R"(<w:tr><w:trPr><w:trHeight w:val="720" w:hRule="auto"/></w:trPr></w:tr>)",
      document);

  const TableRowStyle style =
      StyleRegistry().partial_table_row_style(row).table_row_style;

  EXPECT_FALSE(style.height.has_value());
}

/// `w:contextualSpacing` drops the spacing towards a neighbour of the same
/// style, and only towards one.
TEST(ooxml_text_style, paragraph_contextual_spacing) {
  pugi::xml_document document;
  const pugi::xml_node body = node_of(
      R"(<w:body>)"
      R"(<w:p><w:pPr><w:pStyle w:val="list"/><w:spacing w:before="240" w:after="240"/><w:contextualSpacing/></w:pPr></w:p>)"
      R"(<w:p><w:pPr><w:pStyle w:val="list"/><w:spacing w:before="240" w:after="240"/><w:contextualSpacing/></w:pPr></w:p>)"
      R"(<w:p><w:pPr><w:pStyle w:val="other"/></w:pPr></w:p>)"
      R"(</w:body>)",
      document);

  const ParagraphStyle style =
      StyleRegistry()
          .partial_paragraph_style(body.last_child().previous_sibling())
          .paragraph_style;

  // the paragraph above is a `list` too, the one below is not
  ASSERT_TRUE(style.margin.top.has_value());
  EXPECT_EQ(Measure(0, DynamicUnit("in")), *style.margin.top);
  ASSERT_TRUE(style.margin.bottom.has_value());
  EXPECT_EQ(Measure(240 / 1440.0, DynamicUnit("in")), *style.margin.bottom);
}

/// A table style also carries the properties of the paragraphs in the table.
TEST(ooxml_text_style, table_style_reference) {
  pugi::xml_document document;
  const StyleRegistry registry = registry_of(
      R"(<w:styles><w:style w:styleId="grid">)"
      R"(<w:pPr><w:spacing w:after="0"/><w:jc w:val="center"/></w:pPr>)"
      R"(</w:style></w:styles>)",
      document);

  pugi::xml_document table_document;
  const pugi::xml_node table =
      node_of(R"(<w:tbl><w:tblPr><w:tblStyle w:val="grid"/></w:tblPr></w:tbl>)",
              table_document);

  const ParagraphStyle style =
      registry.partial_table_style(table).paragraph_style;

  ASSERT_TRUE(style.margin.bottom.has_value());
  EXPECT_EQ(Measure(0, DynamicUnit("in")), *style.margin.bottom);
  ASSERT_TRUE(style.text_align.has_value());
  EXPECT_EQ(TextAlign::center, *style.text_align);
}

/// A `w:sdt` renders as nothing but its children, and a marker element is not
/// content either, so neither breaks the neighbourhood.
TEST(ooxml_text_style, paragraph_contextual_spacing_through_wrappers) {
  pugi::xml_document document;
  const pugi::xml_node body = node_of(
      R"(<w:body>)"
      R"(<w:sdt><w:sdtContent>)"
      R"(<w:p><w:pPr><w:pStyle w:val="list"/><w:spacing w:after="240"/><w:contextualSpacing/></w:pPr></w:p>)"
      R"(</w:sdtContent></w:sdt>)"
      R"(<w:bookmarkEnd w:id="1"/>)"
      R"(<w:p><w:pPr><w:pStyle w:val="list"/><w:spacing w:before="240" w:after="240"/><w:contextualSpacing/></w:pPr></w:p>)"
      R"(<w:tbl/>)"
      R"(</w:body>)",
      document);

  const StyleRegistry registry;
  const ParagraphStyle inside_wrapper =
      registry
          .partial_paragraph_style(
              body.child("w:sdt").child("w:sdtContent").child("w:p"))
          .paragraph_style;
  const ParagraphStyle after_wrapper =
      registry.partial_paragraph_style(body.child("w:p")).paragraph_style;

  // the paragraph below reaches out of the wrapper and past the marker
  ASSERT_TRUE(inside_wrapper.margin.bottom.has_value());
  EXPECT_EQ(Measure(0, DynamicUnit("in")), *inside_wrapper.margin.bottom);
  // and is seen from the other side too, while the table below is not a
  // paragraph of the same style
  ASSERT_TRUE(after_wrapper.margin.top.has_value());
  EXPECT_EQ(Measure(0, DynamicUnit("in")), *after_wrapper.margin.top);
  ASSERT_TRUE(after_wrapper.margin.bottom.has_value());
  EXPECT_EQ(Measure(240 / 1440.0, DynamicUnit("in")),
            *after_wrapper.margin.bottom);
}

/// [ECMA-376] 17.4.39; `w:sz` is in eighths of a point.
TEST(ooxml_text_style, table_borders) {
  pugi::xml_document document;
  const pugi::xml_node table =
      node_of(R"(<w:tbl><w:tblPr><w:tblBorders>)"
              R"(<w:top w:val="single" w:sz="8" w:color="000000"/>)"
              R"(<w:left w:val="single" w:sz="8" w:color="000000"/>)"
              R"(<w:bottom w:val="single" w:sz="8" w:color="000000"/>)"
              R"(<w:right w:val="single" w:sz="8" w:color="000000"/>)"
              R"(<w:insideH w:val="single" w:sz="4" w:color="808080"/>)"
              R"(<w:insideV w:val="single" w:sz="4" w:color="808080"/>)"
              R"(</w:tblBorders></w:tblPr></w:tbl>)",
              document);

  const TableStyle style =
      StyleRegistry().partial_table_style(table).table_style;

  EXPECT_EQ("1pt solid #000000", style.border.top);
  EXPECT_EQ("1pt solid #000000", style.border.left);
  EXPECT_EQ("1pt solid #000000", style.border.bottom);
  EXPECT_EQ("1pt solid #000000", style.border.right);
  EXPECT_EQ("0.5pt solid #808080", style.border_inside_horizontal);
  EXPECT_EQ("0.5pt solid #808080", style.border_inside_vertical);
}

/// A `w:tblStyle` carries the borders down as it carries the rest.
TEST(ooxml_text_style, table_borders_through_the_style_reference) {
  pugi::xml_document document;
  const StyleRegistry registry = registry_of(
      R"(<w:styles><w:style w:styleId="grid"><w:tblPr><w:tblBorders>)"
      R"(<w:top w:val="single" w:sz="8" w:color="000000"/>)"
      R"(<w:insideH w:val="single" w:sz="8" w:color="000000"/>)"
      R"(</w:tblBorders></w:tblPr></w:style></w:styles>)",
      document);

  pugi::xml_document table_document;
  const pugi::xml_node table =
      node_of(R"(<w:tbl><w:tblPr><w:tblStyle w:val="grid"/><w:tblBorders>)"
              R"(<w:top w:val="single" w:sz="24" w:color="FF0000"/>)"
              R"(</w:tblBorders></w:tblPr></w:tbl>)",
              table_document);

  const TableStyle style = registry.partial_table_style(table).table_style;

  // the table's own beats the style's, side by side
  EXPECT_EQ("3pt solid #ff0000", style.border.top);
  EXPECT_EQ("1pt solid #000000", style.border_inside_horizontal);
}

/// [ECMA-376] 17.4.53
TEST(ooxml_text_style, table_layout) {
  const auto layout = [](const char *xml) {
    pugi::xml_document document;
    return StyleRegistry()
        .partial_table_style(node_of(xml, document))
        .table_style.layout;
  };

  EXPECT_EQ(TableLayout::fixed,
            layout(R"(<w:tbl><w:tblPr><w:tblLayout w:type="fixed"/>)"
                   R"(</w:tblPr></w:tbl>)"));
  EXPECT_EQ(TableLayout::automatic,
            layout(R"(<w:tbl><w:tblPr><w:tblLayout w:type="autofit"/>)"
                   R"(</w:tblPr></w:tbl>)"));
  EXPECT_FALSE(layout(R"(<w:tbl><w:tblPr/></w:tbl>)").has_value());
}

/// A table wider than the fixed cell it sits in must not widen that column.
TEST(ooxml_text_style, a_fixed_table_clips_a_nested_table_in_html) {
  using namespace odr::internal;
  auto files = std::make_shared<VirtualFilesystem>();
  files->copy(
      std::make_shared<MemoryFile>(
          R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body>)"
          R"(<w:tbl><w:tblPr><w:tblW w:w="1440" w:type="dxa"/><w:tblLayout w:type="fixed"/></w:tblPr>)"
          R"(<w:tblGrid><w:gridCol w:w="720"/><w:gridCol w:w="720"/></w:tblGrid><w:tr>)"
          R"(<w:tc><w:tbl><w:tblPr><w:tblW w:w="9000" w:type="dxa"/></w:tblPr>)"
          R"(<w:tblGrid><w:gridCol w:w="9000"/></w:tblGrid>)"
          R"(<w:tr><w:tc><w:p/></w:tc></w:tr></w:tbl><w:p/></w:tc>)"
          R"(<w:tc><w:p/></w:tc></w:tr></w:tbl></w:body></w:document>)"),
      AbsPath("/word/document.xml"));
  const odr::Document document(
      std::make_shared<odr::internal::ooxml::text::Document>(
          files, EncryptionState::not_encrypted));

  std::ostringstream out;
  html::translate(document, {}).list_views().at(0).write_html(out);
  const std::string html = out.str();

  const std::size_t outer =
      html.find("<table style=\"width:1in;table-layout:fixed;"
                "overflow-wrap:break-word;\"");
  ASSERT_NE(std::string::npos, outer);
  const std::size_t inner = html.find("<table", outer + 1);
  ASSERT_NE(std::string::npos, inner);
  // a wrapper clips the nested table; no cell is clipped
  const std::string wrapper = R"(<div style="overflow:hidden;">)";
  const std::size_t clip = html.find(wrapper, outer);
  ASSERT_NE(std::string::npos, clip);
  EXPECT_LT(clip, inner);
  const std::size_t end = html.rfind("</table>");
  ASSERT_NE(std::string::npos, end);
  const std::string tables = html.substr(outer, end - outer);
  EXPECT_EQ(tables.find("overflow:hidden"), tables.rfind("overflow:hidden"));
  EXPECT_EQ(std::string::npos, html.find("table-layout:fixed", inner));
}

/// `nil` and `none` draw nothing, `auto` leaves the colour to the text.
TEST(ooxml_text_style, a_cell_border_of_nil_is_not_silence) {
  pugi::xml_document document;
  const pugi::xml_node cell =
      node_of(R"(<w:tc><w:tcPr><w:tcBorders>)"
              R"(<w:top w:val="nil"/>)"
              R"(<w:bottom w:val="none" w:sz="4"/>)"
              R"(<w:right w:val="single" w:sz="8" w:color="auto"/>)"
              R"(</w:tcBorders></w:tcPr></w:tc>)",
              document);

  const TableCellStyle style =
      StyleRegistry().partial_table_cell_style(cell).table_cell_style;

  EXPECT_EQ("0 none", style.border.top);
  EXPECT_EQ("0 none", style.border.bottom);
  EXPECT_EQ("1pt solid", style.border.right);
  EXPECT_FALSE(style.border.left.has_value());
}

namespace {

TableStyle grid_table_style() {
  TableStyle result;
  result.border = DirectionalStyle<std::string>(std::string("frame"));
  result.border_inside_horizontal = "rule-h";
  result.border_inside_vertical = "rule-v";
  return result;
}

pugi::xml_node cell_at(const pugi::xml_node table, const std::size_t row,
                       const std::size_t column) {
  pugi::xml_node row_node = table.child("w:tr");
  for (std::size_t i = 0; i < row; ++i) {
    row_node = row_node.next_sibling("w:tr");
  }
  pugi::xml_node cell_node = row_node.child("w:tc");
  for (std::size_t i = 0; i < column; ++i) {
    cell_node = cell_node.next_sibling("w:tc");
  }
  return cell_node;
}

/// `table_cell_border` for a plain grid, where the cell above is one row up.
DirectionalStyle<std::string> border_at(const pugi::xml_node table,
                                        const std::size_t row,
                                        const std::size_t column,
                                        const TableStyle &table_style,
                                        const std::uint32_t rows = 1) {
  const pugi::xml_node above =
      row == 0 ? pugi::xml_node() : cell_at(table, row - 1, column);
  return table_cell_border(cell_at(table, row, column), above, table_style,
                           rows);
}

} // namespace

/// A grid line is drawn once, by the cell that leads it.
TEST(ooxml_text_style, a_cell_draws_only_the_table_borders_it_leads) {
  pugi::xml_document document;
  const pugi::xml_node table = node_of(R"(<w:tbl>)"
                                       R"(<w:tr><w:tc/><w:tc/></w:tr>)"
                                       R"(<w:tr><w:tc/><w:tc/></w:tr>)"
                                       R"(</w:tbl>)",
                                       document);
  const TableStyle table_style = grid_table_style();

  const DirectionalStyle<std::string> top_left =
      border_at(table, 0, 0, table_style);
  EXPECT_EQ("frame", top_left.top);
  EXPECT_EQ("frame", top_left.left);
  EXPECT_FALSE(top_left.bottom.has_value());
  EXPECT_FALSE(top_left.right.has_value());

  const DirectionalStyle<std::string> bottom_right =
      border_at(table, 1, 1, table_style);
  EXPECT_EQ("rule-h", bottom_right.top);
  EXPECT_EQ("rule-v", bottom_right.left);
  EXPECT_EQ("frame", bottom_right.bottom);
  EXPECT_EQ("frame", bottom_right.right);
}

/// A rule the trailing cell states is drawn by the leading one, once.
TEST(ooxml_text_style, a_rule_the_trailing_cell_states_is_drawn_once) {
  pugi::xml_document document;
  const pugi::xml_node table = node_of(
      R"(<w:tbl>)"
      R"(<w:tr>)"
      R"(<w:tc><w:tcPr><w:tcBorders><w:right w:val="single" w:sz="24" w:color="FF0000"/><w:bottom w:val="single" w:sz="24" w:color="00FF00"/></w:tcBorders></w:tcPr></w:tc>)"
      R"(<w:tc/>)"
      R"(</w:tr>)"
      R"(<w:tr><w:tc/><w:tc/></w:tr>)"
      R"(</w:tbl>)",
      document);
  const TableStyle table_style = grid_table_style();

  const DirectionalStyle<std::string> stating =
      border_at(table, 0, 0, table_style);
  EXPECT_FALSE(stating.right.has_value());
  EXPECT_FALSE(stating.bottom.has_value());
  EXPECT_EQ("3pt solid #ff0000", border_at(table, 0, 1, table_style).left);
  EXPECT_EQ("3pt solid #00ff00", border_at(table, 1, 0, table_style).top);
}

/// A cell's own border beats what the neighbour and the table say.
TEST(ooxml_text_style, a_cell_border_beats_the_neighbours_and_the_tables) {
  pugi::xml_document document;
  const pugi::xml_node table = node_of(
      R"(<w:tbl>)"
      R"(<w:tr><w:tc/><w:tc><w:tcPr><w:tcBorders><w:left w:val="single" w:sz="24" w:color="FF0000"/></w:tcBorders></w:tcPr></w:tc></w:tr>)"
      R"(<w:tr><w:tc><w:tcPr><w:tcBorders><w:top w:val="nil"/></w:tcBorders></w:tcPr></w:tc><w:tc/></w:tr>)"
      R"(</w:tbl>)",
      document);
  const TableStyle table_style = grid_table_style();

  EXPECT_EQ("3pt solid #ff0000", border_at(table, 0, 1, table_style).left);
  EXPECT_EQ("0 none", border_at(table, 1, 0, table_style).top);
}

/// A covered cell never renders, so the cell merged over it closes the frame.
TEST(ooxml_text_style, a_merged_cell_closes_the_frame_it_reaches) {
  pugi::xml_document document;
  const pugi::xml_node table = node_of(R"(<w:tbl>)"
                                       R"(<w:tr><w:tc/></w:tr>)"
                                       R"(<w:tr><w:tc/></w:tr>)"
                                       R"(<w:tr><w:tc/></w:tr>)"
                                       R"(</w:tbl>)",
                                       document);
  const TableStyle table_style = grid_table_style();

  EXPECT_EQ("frame", border_at(table, 1, 0, table_style, 2).bottom);
  EXPECT_FALSE(border_at(table, 1, 0, table_style, 1).bottom.has_value());
  // a merge running past the last row still closes it
  EXPECT_EQ("frame", border_at(table, 1, 0, table_style, 9).bottom);
}

/// The cell above sits at this one's grid column, which `w:gridSpan` moves.
TEST(ooxml_text_style, a_spanned_cell_is_led_by_the_column_it_starts_at) {
  pugi::xml_document document;
  const pugi::xml_node table = node_of(
      R"(<w:tbl>)"
      R"(<w:tr><w:tc><w:tcPr><w:gridSpan w:val="2"/><w:tcBorders><w:bottom w:val="single" w:sz="24" w:color="FF0000"/></w:tcBorders></w:tcPr></w:tc><w:tc/></w:tr>)"
      R"(<w:tr><w:tc/><w:tc/><w:tc/></w:tr>)"
      R"(</w:tbl>)",
      document);
  const TableStyle table_style = grid_table_style();

  // the spanning cell covers grid columns 0 and 1
  EXPECT_EQ("3pt solid #ff0000",
            table_cell_border(cell_at(table, 1, 0), cell_at(table, 0, 0),
                              table_style, 1)
                .top);
  EXPECT_EQ("rule-h", table_cell_border(cell_at(table, 1, 2),
                                        cell_at(table, 0, 1), table_style, 1)
                          .top);
  EXPECT_EQ("frame", border_at(table, 0, 1, table_style).right);
}

/// `TextWrap::before` leaves the text on the frame's left.
TEST(ooxml_text_style, frame_wrap_takes_the_side_from_wrap_text) {
  const auto wrap_of = [](const char *xml) {
    pugi::xml_document document;
    return read_frame_style(node_of(xml, document)).text_wrap;
  };

  EXPECT_EQ(
      TextWrap::before,
      wrap_of(R"(<wp:anchor><wp:wrapSquare wrapText="left"/></wp:anchor>)"));
  EXPECT_EQ(
      TextWrap::after,
      wrap_of(R"(<wp:anchor><wp:wrapTight wrapText="right"/></wp:anchor>)"));
  EXPECT_EQ(
      TextWrap::before,
      wrap_of(R"(<wp:anchor><wp:wrapThrough wrapText="left"/></wp:anchor>)"));
  EXPECT_EQ(TextWrap::none,
            wrap_of(R"(<wp:anchor><wp:wrapTopAndBottom/></wp:anchor>)"));
  EXPECT_EQ(TextWrap::run_through,
            wrap_of(R"(<wp:anchor><wp:wrapNone/></wp:anchor>)"));
  // a `wp:inline` states no wrap at all
  EXPECT_FALSE(wrap_of(R"(<wp:inline/>)").has_value());
}

/// Where word wraps both sides, the frame's own side picks the float's.
TEST(ooxml_text_style, frame_wrap_on_both_sides_follows_the_frame) {
  const auto style_of = [](const char *align, const char *wrap_text) {
    pugi::xml_document document;
    const std::string xml =
        R"(<wp:anchor><wp:positionH relativeFrom="margin"><wp:align>)" +
        std::string(align) + R"(</wp:align></wp:positionH>)" +
        R"(<wp:wrapSquare wrapText=")" + std::string(wrap_text) +
        R"("/></wp:anchor>)";
    return read_frame_style(node_of(xml.c_str(), document));
  };

  EXPECT_EQ(HorizontalAlign::left,
            style_of("left", "bothSides").horizontal_position);
  EXPECT_EQ(TextWrap::after, style_of("left", "bothSides").text_wrap);
  EXPECT_EQ(TextWrap::before, style_of("right", "bothSides").text_wrap);
  EXPECT_EQ(TextWrap::none, style_of("center", "largest").text_wrap);
  EXPECT_EQ(HorizontalAlign::center,
            style_of("center", "largest").horizontal_position);
}

/// [ECMA-376] 17.3.1.6. Off has to be told from unsaid.
TEST(ooxml_text_style, bidi_is_inherited_until_a_style_turns_it_off) {
  pugi::xml_document document;
  const StyleRegistry registry = registry_of(
      R"(<w:styles>)"
      R"(<w:style w:styleId="arabic"><w:pPr><w:bidi/></w:pPr></w:style>)"
      R"(<w:style w:styleId="derived"><w:basedOn w:val="arabic"/></w:style>)"
      R"(<w:style w:styleId="latin"><w:basedOn w:val="arabic"/>)"
      R"(<w:pPr><w:bidi w:val="0"/></w:pPr></w:style>)"
      R"(<w:style w:styleId="plain"/>)"
      R"(</w:styles>)",
      document);

  const auto direction = [&](const char *name) {
    const Style *style = registry.style(name);
    EXPECT_NE(nullptr, style);
    return style->resolved().paragraph_style.direction;
  };

  EXPECT_EQ(TextDirection::right_to_left, direction("arabic"));
  EXPECT_EQ(TextDirection::right_to_left, direction("derived"));
  EXPECT_EQ(TextDirection::left_to_right, direction("latin"));
  EXPECT_FALSE(direction("plain").has_value());
}

/// [ECMA-376] 17.18.44 ST_Jc.
TEST(ooxml_text_style, start_and_end_alignment_stay_relative_to_the_direction) {
  pugi::xml_document document;
  const StyleRegistry registry = registry_of(
      R"(<w:styles>)"
      R"(<w:style w:styleId="s"><w:pPr><w:jc w:val="start"/></w:pPr></w:style>)"
      R"(<w:style w:styleId="e"><w:pPr><w:jc w:val="end"/></w:pPr></w:style>)"
      R"(<w:style w:styleId="l"><w:pPr><w:jc w:val="left"/></w:pPr></w:style>)"
      R"(<w:style w:styleId="r"><w:pPr><w:jc w:val="right"/></w:pPr></w:style>)"
      R"(</w:styles>)",
      document);

  const auto align_of = [&](const char *name) {
    const Style *style = registry.style(name);
    EXPECT_NE(nullptr, style);
    return style->resolved().paragraph_style.text_align;
  };

  EXPECT_EQ(TextAlign::start, align_of("s"));
  EXPECT_EQ(TextAlign::end, align_of("e"));
  EXPECT_EQ(TextAlign::left, align_of("l"));
  EXPECT_EQ(TextAlign::right, align_of("r"));
}

/// A page-relative offset has no meaning for a frame that stays in the flow.
TEST(ooxml_text_style, frame_offset_is_read_where_it_flows_with_the_text) {
  pugi::xml_document document;
  const pugi::xml_node anchor = node_of(
      R"(<wp:anchor>)"
      R"(<wp:positionH relativeFrom="column"><wp:posOffset>2286000</wp:posOffset></wp:positionH>)"
      R"(<wp:positionV relativeFrom="page"><wp:posOffset>457200</wp:posOffset></wp:positionV>)"
      R"(<wp:simplePos><wp:posOffset>-457200</wp:posOffset></wp:simplePos>)"
      R"(</wp:anchor>)",
      document);

  EXPECT_EQ(Measure(2.5, DynamicUnit("in")),
            read_frame_offset(anchor.child("wp:positionH")));
  EXPECT_FALSE(read_frame_offset(anchor.child("wp:positionV")).has_value());
  // no `relativeFrom` is not the page
  EXPECT_EQ(Measure(-0.5, DynamicUnit("in")),
            read_frame_offset(anchor.child("wp:simplePos")));
  EXPECT_FALSE(read_frame_offset(anchor.child("wp:noSuchChild")).has_value());
}

/// [ECMA-376] 17.3.2.32: a run's shading is its background where no
/// highlight paints over it.
TEST(ooxml_text_style, a_shading_is_the_background_where_no_highlight_is) {
  pugi::xml_document styles;
  const StyleRegistry registry = registry_of("<w:styles/>", styles);
  pugi::xml_document document;

  const TextStyle shaded =
      registry
          .partial_text_style(node_of(
              R"(<w:r><w:rPr><w:shd w:val="clear" w:fill="123456"/></w:rPr></w:r>)",
              document))
          .text_style;
  ASSERT_TRUE(shaded.background_color.has_value());
  EXPECT_EQ(shaded.background_color->rgb(), 0x123456U);

  const TextStyle highlighted =
      registry
          .partial_text_style(
              node_of(R"(<w:r><w:rPr><w:highlight w:val="yellow"/>)"
                      R"(<w:shd w:val="clear" w:fill="123456"/></w:rPr></w:r>)",
                      document))
          .text_style;
  ASSERT_TRUE(highlighted.background_color.has_value());
  EXPECT_EQ(highlighted.background_color->rgb(), 0xffff00U);

  const TextStyle automatic =
      registry
          .partial_text_style(node_of(
              R"(<w:r><w:rPr><w:shd w:val="clear" w:fill="auto"/></w:rPr></w:r>)",
              document))
          .text_style;
  EXPECT_EQ(automatic.background_color, std::nullopt);
}

TEST(ooxml_text_style, direct_off_values_clear_inherited_formatting) {
  pugi::xml_document document;
  const StyleRegistry registry = registry_of(
      R"(<w:styles><w:style w:styleId="emphasis"><w:rPr><w:b/><w:i/>)"
      R"(<w:u w:val="single"/><w:strike/><w:shadow/></w:rPr></w:style></w:styles>)",
      document);
  pugi::xml_document run;
  for (const auto off : {"0", "false", "off"}) {
    SCOPED_TRACE(off);
    const std::string xml =
        std::string(R"(<w:r><w:rPr><w:rStyle w:val="emphasis"/><w:b w:val=")") +
        off + R"("/><w:i w:val=")" + off +
        R"("/><w:u w:val="none"/><w:strike w:val=")" + off +
        R"("/><w:shadow w:val=")" + off + R"("/></w:rPr></w:r>)";
    const TextStyle style =
        registry.partial_text_style(node_of(xml.c_str(), run)).text_style;
    EXPECT_EQ(FontWeight::normal, style.font_weight);
    EXPECT_EQ(FontStyle::normal, style.font_style);
    EXPECT_EQ(false, style.font_underline);
    EXPECT_EQ(false, style.font_line_through);
    EXPECT_EQ("none", style.font_shadow);
  }
  const TextStyle inherited =
      registry
          .partial_text_style(node_of(
              R"(<w:r><w:rPr><w:rStyle w:val="emphasis"/></w:rPr></w:r>)", run))
          .text_style;
  EXPECT_EQ(FontWeight::bold, inherited.font_weight);
  EXPECT_EQ(FontStyle::italic, inherited.font_style);
  EXPECT_EQ(true, inherited.font_underline);
  EXPECT_EQ(true, inherited.font_line_through);
  EXPECT_EQ("1pt 1pt", inherited.font_shadow);
}

TEST(ooxml_text_style, automatic_text_colour_overrides_a_coloured_style) {
  pugi::xml_document styles;
  const StyleRegistry registry = registry_of(
      R"(<w:styles><w:style w:styleId="red"><w:rPr><w:color w:val="FF0000"/></w:rPr></w:style></w:styles>)",
      styles);
  pugi::xml_document run;
  const TextStyle style =
      registry
          .partial_text_style(node_of(
              R"(<w:r><w:rPr><w:rStyle w:val="red"/><w:color w:val="auto"/></w:rPr></w:r>)",
              run))
          .text_style;
  ASSERT_TRUE(style.font_color.has_value());
  EXPECT_EQ(style.font_color->alpha, 0);
}

namespace {

constexpr const char *latin_theme =
    R"(<a:theme><a:themeElements><a:fontScheme>)"
    R"(<a:majorFont><a:latin typeface="Heading Face"/></a:majorFont>)"
    R"(<a:minorFont><a:latin typeface="Body Face"/></a:minorFont>)"
    R"(</a:fontScheme></a:themeElements></a:theme>)";

StyleRegistry themed_registry(const char *styles,
                              pugi::xml_document &document) {
  pugi::xml_document theme;
  EXPECT_TRUE(theme.load_string(latin_theme));
  // The registry owns the names, so the theme DOM can die here.
  return StyleRegistry(node_of(styles, document), theme.document_element());
}

odr::Document themed_document(const std::string &relationship,
                              const bool include_theme) {
  using namespace odr::internal;
  auto files = std::make_shared<VirtualFilesystem>();
  const auto put = [&](const char *path, const std::string &content) {
    files->copy(std::make_shared<MemoryFile>(content), AbsPath(path));
  };
  put("/word/document.xml",
      R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body><w:p><w:r><w:rPr><w:rFonts w:ascii="Fallback" w:asciiTheme="minorHAnsi"/></w:rPr><w:t>hello</w:t></w:r></w:p></w:body></w:document>)");
  put("/word/_rels/document.xml.rels",
      "<Relationships>" + relationship + "</Relationships>");
  if (include_theme) {
    put("/custom/font-theme.xml", latin_theme);
  }
  return odr::Document(std::make_shared<odr::internal::ooxml::text::Document>(
      files, EncryptionState::not_encrypted));
}

Text first_run(const odr::Document &document) {
  Element element = document.root_element();
  while (element && element.type() != ElementType::text) {
    element = element.first_child();
  }
  return element.as_text();
}

} // namespace

TEST(ooxml_text_style,
     theme_fonts_reach_defaults_styles_and_direct_formatting) {
  pugi::xml_document styles;
  const StyleRegistry registry = themed_registry(
      R"(<w:styles><w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:asciiTheme="minorHAnsi"/></w:rPr></w:rPrDefault></w:docDefaults>)"
      R"(<w:style w:styleId="heading"><w:rPr><w:rFonts w:ascii="Ignored" w:asciiTheme="majorHAnsi"/></w:rPr></w:style>)"
      R"(<w:style w:styleId="child"><w:basedOn w:val="heading"/></w:style>)"
      R"(<w:style w:styleId="literal"><w:basedOn w:val="heading"/><w:rPr><w:rFonts w:ascii="Courier New"/></w:rPr></w:style>)"
      R"(</w:styles>)",
      styles);
  EXPECT_EQ(registry.default_style()->resolved().text_style.font_name,
            "Body Face");
  EXPECT_EQ(registry.style("heading")->resolved().text_style.font_name,
            "Heading Face");
  EXPECT_EQ(registry.style("child")->resolved().text_style.font_name,
            "Heading Face");
  EXPECT_EQ(registry.style("literal")->resolved().text_style.font_name,
            "Courier New");
  pugi::xml_document run;
  EXPECT_EQ(
      registry
          .partial_text_style(node_of(
              R"(<w:r><w:rPr><w:rStyle w:val="literal"/><w:rFonts w:asciiTheme="minorAscii"/></w:rPr></w:r>)",
              run))
          .text_style.font_name,
      "Body Face");
  EXPECT_EQ(
      registry
          .partial_paragraph_style(node_of(
              R"(<w:p><w:pPr><w:pStyle w:val="heading"/><w:rPr><w:rFonts w:asciiTheme="minorHAnsi"/></w:rPr></w:pPr></w:p>)",
              run))
          .text_style.font_name,
      "Body Face");
}

TEST(ooxml_text_style, latin_theme_slots_and_missing_faces_have_fallbacks) {
  pugi::xml_document styles;
  const StyleRegistry registry = themed_registry("<w:styles/>", styles);
  pugi::xml_document run;
  const auto name = [&](const char *attributes, const StyleRegistry &source) {
    const std::string xml =
        std::string("<w:r><w:rPr><w:rFonts ") + attributes + "/></w:rPr></w:r>";
    return source.partial_text_style(node_of(xml.c_str(), run))
        .text_style.font_name;
  };
  EXPECT_EQ(name(R"(w:asciiTheme="majorAscii")", registry), "Heading Face");
  EXPECT_EQ(name(R"(w:hAnsiTheme="minorHAnsi" w:hAnsi="Ignored")", registry),
            "Body Face");
  EXPECT_EQ(name(R"(w:ascii="Literal" w:hAnsiTheme="minorHAnsi")", registry),
            "Literal");
  EXPECT_EQ(name(R"(w:hAnsi="HAnsi Face")", registry), "HAnsi Face");
  EXPECT_FALSE(name(R"(w:asciiTheme="majorEastAsia")", registry).has_value());
  const StyleRegistry no_theme(styles.document_element());
  EXPECT_EQ(name(R"(w:asciiTheme="majorHAnsi" w:ascii="Fallback")", no_theme),
            "Fallback");
  EXPECT_FALSE(name(R"(w:asciiTheme="minorHAnsi")", no_theme).has_value());
  pugi::xml_document empty_theme;
  ASSERT_TRUE(empty_theme.load_string(
      R"(<a:theme><a:themeElements><a:fontScheme><a:majorFont><a:latin typeface=""/></a:majorFont></a:fontScheme></a:themeElements></a:theme>)"));
  const StyleRegistry empty(styles.document_element(),
                            empty_theme.document_element());
  EXPECT_EQ(name(R"(w:asciiTheme="majorHAnsi" w:ascii="Fallback")", empty),
            "Fallback");
}

TEST(ooxml_text_style, theme_relationship_is_relative_and_survives_an_edit) {
  const odr::Document document = themed_document(
      R"(<Relationship Id="theme" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/theme" Target="../custom/font-theme.xml"/>)",
      true);
  const Text text = first_run(document);
  EXPECT_EQ(text.style().font_name, "Body Face");
  text.set_content("edited");
  const odr::Document saved =
      open(document.save_to_memory(),
           DecodeOptions::as(FileType::office_open_xml_document))
          .as_document_file()
          .document();
  EXPECT_EQ(first_run(saved).content(), "edited");
  EXPECT_EQ(first_run(saved).style().font_name, "Body Face");
  std::ostringstream html;
  html::translate(saved, {}).list_views().at(0).write_html(html);
  EXPECT_NE(html.str().find("Body Face"), std::string::npos);
}

TEST(ooxml_text_style, missing_or_external_theme_keeps_the_literal_font) {
  const std::string relation =
      R"(<Relationship Id="theme" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/theme" Target="../custom/font-theme.xml"/>)";
  EXPECT_EQ(first_run(themed_document(relation, false)).style().font_name,
            "Fallback");
  EXPECT_EQ(first_run(themed_document("", true)).style().font_name, "Fallback");
  EXPECT_EQ(
      first_run(
          themed_document(
              R"(<Relationship Id="theme" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/theme" Target="../custom/font-theme.xml" TargetMode="External"/>)",
              true))
          .style()
          .font_name,
      "Fallback");
}

/// [ECMA-376] 17.3.2.41
TEST(ooxml_text_style, vanish_hides_a_run_and_not_the_text_of_a_mark) {
  using namespace odr::internal;
  auto files = std::make_shared<VirtualFilesystem>();
  files->copy(
      std::make_shared<MemoryFile>(
          R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body>)"
          R"(<w:p><w:r><w:rPr><w:vanish/></w:rPr><w:t>a</w:t></w:r>)"
          R"(<w:r><w:rPr><w:vanish w:val="0"/></w:rPr><w:t>b</w:t></w:r></w:p>)"
          R"(<w:p><w:pPr><w:rPr><w:vanish/></w:rPr></w:pPr>)"
          R"(<w:r><w:t>c</w:t></w:r></w:p>)"
          R"(</w:body></w:document>)"),
      AbsPath("/word/document.xml"));
  const odr::Document document(
      std::make_shared<odr::internal::ooxml::text::Document>(
          files, EncryptionState::not_encrypted));

  const Element first = document.root_element().first_child();
  const auto hidden = [](const Element &run) {
    const Element text =
        run.type() == ElementType::text ? run : run.first_child();
    return text.as_text().style().hidden;
  };
  EXPECT_EQ(hidden(first.first_child()), true);
  EXPECT_EQ(hidden(first.first_child().next_sibling()), false);
  EXPECT_FALSE(hidden(first.next_sibling().first_child()).value_or(false));
}
