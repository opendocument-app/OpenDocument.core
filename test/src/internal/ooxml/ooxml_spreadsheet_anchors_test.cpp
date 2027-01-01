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

/// A picture from B1 to D3, with @p transform in its properties.
std::string two_cells(const std::string &transform) {
  return R"(<xdr:twoCellAnchor><xdr:from><xdr:col>1</xdr:col><xdr:colOff>76200</xdr:colOff>)"
         R"(<xdr:row>0</xdr:row><xdr:rowOff>38100</xdr:rowOff></xdr:from>)"
         R"(<xdr:to><xdr:col>3</xdr:col><xdr:colOff>152400</xdr:colOff>)"
         R"(<xdr:row>2</xdr:row><xdr:rowOff>0</xdr:rowOff></xdr:to><xdr:pic><xdr:spPr>)" +
         transform +
         R"(</xdr:spPr></xdr:pic><xdr:clientData/></xdr:twoCellAnchor>)";
}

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

std::string page_of(const Document &document) {
  std::ostringstream page;
  html::translate(document, HtmlConfig(), Logger::null())
      .list_views()
      .front()
      .write_html(page);
  return page.str();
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

TEST(OoxmlSpreadsheetAnchors, a_two_cell_anchor_keeps_the_stated_size) {
  const Document document = with_drawing(two_cells(
      R"(<a:xfrm><a:off x="1" y="1"/><a:ext cx="1828800" cy="914400"/></a:xfrm>)"));
  const Frame frame = first_frame(document);
  EXPECT_EQ(frame.anchor_cell(), TablePosition(1, 0));
  EXPECT_DOUBLE_EQ(frame.x()->magnitude_in(KnownUnit::pixel), 8);
  EXPECT_DOUBLE_EQ(frame.y()->magnitude_in(KnownUnit::pixel), 4);
  EXPECT_DOUBLE_EQ(frame.width()->magnitude_in(KnownUnit::inch), 2);
  EXPECT_DOUBLE_EQ(frame.height()->magnitude_in(KnownUnit::inch), 1);
}

TEST(OoxmlSpreadsheetAnchors,
     a_two_cell_anchor_without_a_size_spans_its_cells) {
  for (const std::string transform :
       {"", R"(<a:xfrm><a:off x="0" y="0"/><a:ext cx="0" cy="0"/></a:xfrm>)"}) {
    const Document document = with_drawing(two_cells(transform));
    const Frame frame = first_frame(document);
    // from 8px into B to 16px into D, and from 4px into row 1 of 40px to the
    // top of row 3, past one of 20px
    EXPECT_NEAR(frame.width()->magnitude_in(KnownUnit::pixel), 136, 1e-6);
    EXPECT_NEAR(frame.height()->magnitude_in(KnownUnit::pixel), 56, 1e-6);
  }
}

TEST(OoxmlSpreadsheetAnchors, a_level_line_keeps_its_height_of_zero) {
  const Document document = with_drawing(two_cells(
      R"(<a:xfrm><a:off x="1" y="1"/><a:ext cx="1828800" cy="0"/></a:xfrm>)"));
  const Frame frame = first_frame(document);
  EXPECT_DOUBLE_EQ(frame.width()->magnitude_in(KnownUnit::inch), 2);
  EXPECT_DOUBLE_EQ(frame.height()->magnitude_in(KnownUnit::inch), 0);
}

TEST(OoxmlSpreadsheetAnchors, a_hidden_row_or_column_takes_no_room) {
  const Document document = decode(workbook_with_parts(
      R"(<row r="1" ht="30"/><row r="2" ht="15" hidden="1"/>)", two_cells(""),
      "", "", R"(<cols><col min="3" max="3" width="20" hidden="1"/></cols>)"));
  const Frame frame = first_frame(document);
  EXPECT_NEAR(frame.width()->magnitude_in(KnownUnit::pixel), 72, 1e-6);
  EXPECT_NEAR(frame.height()->magnitude_in(KnownUnit::pixel), 36, 1e-6);
}

TEST(OoxmlSpreadsheetAnchors, the_anchor_moves_with_its_cell) {
  const Document document = with_drawing(picture);
  first_sheet(document).insert_rows(1, 2);
  EXPECT_EQ(first_frame(document).anchor_cell(), TablePosition(2, 5));
  first_sheet(document).insert_columns(0, 1);
  EXPECT_EQ(first_frame(document).anchor_cell(), TablePosition(3, 5));
  EXPECT_EQ(first_frame(saved_document(document)).anchor_cell(),
            TablePosition(3, 5));
}

TEST(OoxmlSpreadsheetAnchors, the_page_places_the_picture_at_its_cell) {
  // two columns of 44px; rows of 40+3, 19.1875 and, past the content, 20px
  EXPECT_TRUE(page_of(with_drawing(picture))
                  .contains("position:absolute;left:88px;top:82.1875px;"));
}

TEST(OoxmlSpreadsheetAnchors, a_cell_past_the_grid_is_placed_at_its_end) {
  std::string far = picture;
  far.replace(far.find("<xdr:col>2<"), 11, "<xdr:col>4294967295<");
  // four columns of 44px and the rest of the 16384 at 64px
  EXPECT_TRUE(page_of(with_drawing(far)).contains("left:1048496px;"));
}
