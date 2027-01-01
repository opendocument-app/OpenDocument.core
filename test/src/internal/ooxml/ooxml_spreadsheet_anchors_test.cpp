#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/html.hpp>
#include <odr/table_position.hpp>

#include <internal/ooxml/ooxml_spreadsheet_test_util.hpp>

#include <gtest/gtest.h>

#include <sstream>
#include <string>

using namespace odr;
using namespace odr::test::ooxml;

namespace {

/// A picture without an `a:xfrm`, as openpyxl writes it, from the corner of C4.
const std::string picture =
    R"(<xdr:oneCellAnchor><xdr:from><xdr:col>2</xdr:col><xdr:colOff>914400</xdr:colOff>)"
    R"(<xdr:row>3</xdr:row><xdr:rowOff>457200</xdr:rowOff></xdr:from>)"
    R"(<xdr:ext cx="1828800" cy="914400"/><xdr:pic><xdr:blipFill>)"
    R"(<a:blip r:embed="rId9"/></xdr:blipFill><xdr:spPr/></xdr:pic>)"
    R"(<xdr:clientData/></xdr:oneCellAnchor>)";

Document with_drawing(const std::string &drawing) {
  return decode(workbook_with_parts(
      R"(<row r="1" ht="30"><c r="A1"><v>1</v></c></row>)"
      R"(<row r="2"><c r="A2"><v>2</v></c><c r="D2"><v>3</v></c></row>)",
      drawing, "", ""));
}

Frame first_frame(const Document &document) {
  for (const Element shape : first_sheet(document).shapes()) {
    return shape.as_frame();
  }
  return {};
}

} // namespace

TEST(OoxmlSpreadsheetAnchors, a_one_cell_anchor_places_and_sizes_a_picture) {
  const Document document = with_drawing(picture);
  const Frame frame = first_frame(document);
  ASSERT_TRUE(frame);
  EXPECT_EQ(frame.anchor_cell(), TablePosition(2, 3));
  EXPECT_DOUBLE_EQ(frame.x()->magnitude_in(KnownUnit::inch), 1);
  EXPECT_DOUBLE_EQ(frame.y()->magnitude_in(KnownUnit::inch), 0.5);
  EXPECT_DOUBLE_EQ(frame.width()->magnitude_in(KnownUnit::inch), 2);
  EXPECT_DOUBLE_EQ(frame.height()->magnitude_in(KnownUnit::inch), 1);
  EXPECT_EQ(frame.first_child().type(), ElementType::image);
}

TEST(OoxmlSpreadsheetAnchors, a_chart_takes_no_room) {
  const Document document = with_drawing(
      R"(<xdr:oneCellAnchor><xdr:from><xdr:col>2</xdr:col><xdr:row>3</xdr:row></xdr:from>)"
      R"(<xdr:ext cx="1828800" cy="914400"/><xdr:graphicFrame/></xdr:oneCellAnchor>)");
  const Frame frame = first_frame(document);
  ASSERT_TRUE(frame);
  EXPECT_FALSE(frame.anchor_cell().has_value());
  EXPECT_FALSE(frame.width().has_value());
}

TEST(OoxmlSpreadsheetAnchors, a_two_cell_anchor_names_no_cell) {
  const Document document = with_drawing(
      R"(<xdr:twoCellAnchor><xdr:from><xdr:col>2</xdr:col><xdr:row>3</xdr:row></xdr:from>)"
      R"(<xdr:to><xdr:col>4</xdr:col><xdr:row>5</xdr:row></xdr:to><xdr:pic/></xdr:twoCellAnchor>)");
  EXPECT_FALSE(first_frame(document).anchor_cell().has_value());
}

TEST(OoxmlSpreadsheetAnchors, the_anchor_moves_with_its_cell) {
  const Document document = with_drawing(picture);
  first_sheet(document).insert_rows(1, 2);
  EXPECT_EQ(first_frame(document).anchor_cell(), TablePosition(2, 5));
  EXPECT_EQ(first_frame(saved_document(document)).anchor_cell(),
            TablePosition(2, 5));
}

TEST(OoxmlSpreadsheetAnchors, the_page_places_the_picture_at_its_cell) {
  const Document document = with_drawing(picture);
  std::ostringstream page;
  html::translate(document, HtmlConfig(), Logger::null())
      .list_views()
      .front()
      .write_html(page);
  // two columns of 44px; rows of 40+3, 19 and, past the content, 20px
  EXPECT_NE(page.str().find("position:absolute;left:88px;top:82px;"),
            std::string::npos);
}
