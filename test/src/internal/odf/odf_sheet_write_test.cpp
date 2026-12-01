#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>
#include <odr/table_dimension.hpp>
#include <odr/table_position.hpp>

#include <internal/odf/odf_sheet_test_util.hpp>

#include <gtest/gtest.h>

#include <limits>
#include <sstream>
#include <string>

using namespace odr;
using odr::test::odf::document_of;
using odr::test::odf::string_cell;

namespace {

/// A flat sheet whose single row holds @p cells.
std::string flat_sheet(const std::string &cells) {
  return R"(<?xml version="1.0" encoding="UTF-8"?>)"
         R"(<office:document office:mimetype=")"
         R"(application/vnd.oasis.opendocument.spreadsheet">)"
         R"(<office:body><office:spreadsheet>)"
         R"(<table:table table:name="s"><table:table-row>)" +
         cells +
         R"(</table:table-row></table:table>)"
         R"(</office:spreadsheet></office:body></office:document>)";
}

Sheet first_sheet(const Document &document) {
  return (*document.root_element().children().begin()).as_sheet();
}

} // namespace

/// [ODF 1.2] 19.385: the cell states the value and the `text:p` shows it.
TEST(OdfSheetWrite, a_number_is_written_as_both_value_and_text) {
  const Document document = document_of(flat_sheet(string_cell("old")));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue(1234.5, "1 234,50"));

  const CellValue value = sheet.cell(0, 0).value();
  EXPECT_EQ(value.type(), ValueType::float_number);
  ASSERT_TRUE(value.has_number());
  EXPECT_DOUBLE_EQ(value.number(), 1234.5);
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "1 234,50");
}

TEST(OdfSheetWrite, a_string_written_over_a_number_takes_the_number_away) {
  const Document document = document_of(flat_sheet(
      R"(<table:table-cell office:value-type="float" office:value="7">)"
      R"(<text:p>7</text:p></table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue("seven"));

  const CellValue value = sheet.cell(0, 0).value();
  EXPECT_EQ(value.type(), ValueType::string);
  EXPECT_FALSE(value.has_number());
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "seven");
}

TEST(OdfSheetWrite, a_cleared_cell_states_nothing) {
  const Document document = document_of(flat_sheet(
      R"(<table:table-cell office:value-type="float" office:value="7">)"
      R"(<text:p>7</text:p></table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  sheet.clear_cell(0, 0);

  const CellValue value = sheet.cell(0, 0).value();
  EXPECT_EQ(value.type(), ValueType::string); // no `office:value-type` left
  EXPECT_FALSE(value.has_number());
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "");
}

/// One element stands for every cell of the run, so a write cuts it in three.
TEST(OdfSheetWrite, a_repeated_cell_is_split_by_a_write) {
  const Document document = document_of(flat_sheet(
      R"(<table:table-cell table:number-columns-repeated="4")"
      R"( office:value-type="string"><text:p>x</text:p></table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(2, 0, CellValue("y"));

  EXPECT_EQ(sheet.cell(0, 0).value().text(), "x");
  EXPECT_EQ(sheet.cell(1, 0).value().text(), "x");
  EXPECT_EQ(sheet.cell(2, 0).value().text(), "y");
  EXPECT_EQ(sheet.cell(3, 0).value().text(), "x");
}

TEST(OdfSheetWrite, a_repeat_is_split_at_either_end_too) {
  const Document document = document_of(flat_sheet(
      R"(<table:table-cell table:number-columns-repeated="3")"
      R"( office:value-type="string"><text:p>x</text:p></table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue("a"));
  sheet.set_cell(2, 0, CellValue("c"));

  EXPECT_EQ(sheet.cell(0, 0).value().text(), "a");
  EXPECT_EQ(sheet.cell(1, 0).value().text(), "x");
  EXPECT_EQ(sheet.cell(2, 0).value().text(), "c");
}

/// The refusals are decided on the run, so one leaves it uncut.
TEST(OdfSheetWrite, a_refused_write_leaves_a_repeat_uncut) {
  const Document document = document_of(flat_sheet(
      R"(<table:table-cell table:number-columns-repeated="4")"
      R"( office:value-type="string"><text:p><text:a xlink:href="https://x.example">)"
      R"(x</text:a></text:p></table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  EXPECT_THROW(sheet.set_cell(2, 0, CellValue("y")), UnsupportedOperation);

  std::ostringstream saved;
  document.save(saved);
  EXPECT_NE(saved.str().find(R"(table:number-columns-repeated="4")"),
            std::string::npos);
}

/// A repeated row is cut the same way, so only the row written changes.
TEST(OdfSheetWrite, a_repeated_row_is_split_by_a_write) {
  const Document document = document_of(
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:body><office:spreadsheet>)"
      R"(<table:table table:name="s">)"
      R"(<table:table-row table:number-rows-repeated="3">)"
      R"(<table:table-cell table:number-columns-repeated="2")"
      R"( office:value-type="string"><text:p>x</text:p></table:table-cell>)"
      R"(</table:table-row></table:table>)"
      R"(</office:spreadsheet></office:body></office:document>)");
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(1, 1, CellValue("y"));

  EXPECT_EQ(sheet.cell(1, 1).value().text(), "y");
  EXPECT_EQ(sheet.cell(0, 1).value().text(), "x");
  for (const std::uint32_t row : {0u, 2u}) {
    EXPECT_EQ(sheet.cell(0, row).value().text(), "x") << row;
    EXPECT_EQ(sheet.cell(1, row).value().text(), "x") << row;
  }
  EXPECT_EQ(sheet.dimensions().rows, 3);
}

/// The id names a position, so the handle still means its cell once the run
/// is cut under it.
TEST(OdfSheetWrite, a_handle_taken_before_a_split_shows_the_write) {
  const Document document = document_of(flat_sheet(
      R"(<table:table-cell table:number-columns-repeated="4")"
      R"( office:value-type="string"><text:p>x</text:p></table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  const SheetCell held = sheet.cell(2, 0);
  sheet.set_cell(2, 0, CellValue("y"));

  EXPECT_EQ(held.value().text(), "y");
  EXPECT_EQ(held.position().column, 2);
}

TEST(OdfSheetWrite, a_split_sheet_saves_and_reopens) {
  const Document document = document_of(flat_sheet(
      R"(<table:table-cell table:number-columns-repeated="4")"
      R"( office:value-type="string"><text:p>x</text:p></table:table-cell>)"));
  first_sheet(document).set_cell(2, 0, CellValue(41.5, "41.5"));

  std::ostringstream saved;
  document.save(saved);
  const Document reopened = document_of(saved.str());
  const Sheet sheet = first_sheet(reopened);

  EXPECT_EQ(sheet.cell(1, 0).value().text(), "x");
  ASSERT_TRUE(sheet.cell(2, 0).value().has_number());
  EXPECT_DOUBLE_EQ(sheet.cell(2, 0).value().number(), 41.5);
  EXPECT_EQ(sheet.cell(3, 0).value().text(), "x");
}

/// A value written over a formula takes the formula away, and what read the
/// formula's result computes from the value.
TEST(OdfSheetWrite, a_value_written_over_a_formula_takes_the_formula_away) {
  const Document document = document_of(
      flat_sheet(R"xml(<table:table-cell table:formula="of:=SUM([.C1:.D1])")xml"
                 R"( office:value-type="float" office:value="7">)"
                 R"(<text:p>7</text:p></table:table-cell>)"
                 R"xml(<table:table-cell table:formula="of:=[.A1]*2")xml"
                 R"( office:value-type="float" office:value="14">)"
                 R"(<text:p>14</text:p></table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue(5, "5"));

  EXPECT_FALSE(sheet.cell(0, 0).value().has_formula());
  EXPECT_DOUBLE_EQ(sheet.cell(0, 0).value().number(), 5);
  (void)document.as_spreadsheet().recalculate();
  EXPECT_DOUBLE_EQ(sheet.cell(1, 0).value().number(), 10);
}

/// The formula goes in as the file spells one, without a result until a
/// recalculation computes it, and a save writes both.
TEST(OdfSheetWrite, a_formula_is_written_and_computed) {
  const Document document = document_of(flat_sheet(
      R"(<table:table-cell office:value-type="float" office:value="3">)"
      R"(<text:p>3</text:p></table:table-cell>)"
      R"xml(<table:table-cell table:formula="of:=[.C1]+1"/>)xml"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(2, 0, CellValue().with_formula("of:=[.A1]*2"));

  EXPECT_EQ(sheet.cell(2, 0).value().formula(), "of:=[.A1]*2");
  EXPECT_FALSE(sheet.cell(2, 0).value().has_number());
  (void)document.as_spreadsheet().recalculate();
  ASSERT_TRUE(sheet.cell(2, 0).value().has_number());
  EXPECT_DOUBLE_EQ(sheet.cell(2, 0).value().number(), 6);
  // the graph knows the new formula, so what reads it computes too
  ASSERT_TRUE(sheet.cell(1, 0).value().has_number());
  EXPECT_DOUBLE_EQ(sheet.cell(1, 0).value().number(), 7);

  std::ostringstream saved;
  document.save(saved);
  const Document reopened = document_of(saved.str());
  EXPECT_EQ(first_sheet(reopened).cell(2, 0).value().formula(), "of:=[.A1]*2");
  EXPECT_DOUBLE_EQ(first_sheet(reopened).cell(2, 0).value().number(), 6);
}

TEST(OdfSheetWrite, a_formula_is_written_with_the_prefix_of_opendocument) {
  const Document document = document_of(flat_sheet(
      R"(<table:table-cell office:value-type="float" office:value="3">)"
      R"(<text:p>3</text:p></table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(1, 0, CellValue().with_formula("=[.A1]*2"));
  sheet.set_cell(2, 0, CellValue().with_formula("[.A1]*3"));

  EXPECT_EQ(sheet.cell(1, 0).value().formula(), "of:=[.A1]*2");
  EXPECT_EQ(sheet.cell(2, 0).value().formula(), "of:=[.A1]*3");
}

TEST(OdfSheetWrite, a_formula_that_does_not_parse_is_refused) {
  const Document document = document_of(flat_sheet(string_cell("a")));
  const Sheet sheet = first_sheet(document);

  EXPECT_THROW(sheet.set_cell(0, 0, CellValue().with_formula("of:=SUM(")),
               UnsupportedOperation);
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "a");
}

/// [ODF 1.2] 19.684: the cells of an array read their result from the anchor.
TEST(OdfSheetWrite, the_anchor_of_an_array_formula_is_refused) {
  const Document document = document_of(flat_sheet(
      R"xml(<table:table-cell table:formula="of:={1;2}")xml"
      R"( table:number-matrix-columns-spanned="2")"
      R"( table:number-matrix-rows-spanned="1" office:value-type="float")"
      R"( office:value="1"><text:p>1</text:p></table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  EXPECT_THROW(sheet.set_cell(0, 0, CellValue("y")), UnsupportedOperation);
}

/// Past the last cell the file states, the write states the cells it takes to
/// reach the position.
TEST(OdfSheetWrite, a_cell_past_the_row_grows_the_row) {
  const Document document = document_of(flat_sheet(string_cell("a")));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(3, 0, CellValue("y"));

  EXPECT_EQ(sheet.cell(3, 0).value().text(), "y");
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "a");
  EXPECT_FALSE(sheet.cell(1, 0).value().has_text());
  EXPECT_EQ(sheet.dimensions().columns, 4);
  EXPECT_EQ(sheet.dimensions().rows, 1);
}

/// [ODF 1.2] 9.1.5: a covered cell holds a position, so a row that ends in a
/// merge is one cell longer than the cells it states.
TEST(OdfSheetWrite, a_cell_past_a_merge_at_the_end_of_the_row_grows_the_row) {
  const Document document = document_of(flat_sheet(
      R"(<table:table-cell table:number-columns-spanned="2" )"
      R"(office:value-type="string"><text:p>a</text:p></table:table-cell>)"
      R"(<table:covered-table-cell/>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(2, 0, CellValue("y"));

  EXPECT_EQ(sheet.cell(2, 0).value().text(), "y");
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "a");
  EXPECT_EQ(sheet.dimensions().columns, 3);
}

/// The row is cut before its end is read, so the other repeats stay short.
TEST(OdfSheetWrite, a_cell_past_a_merge_in_a_repeated_row_grows_one_row) {
  const Document document = document_of(
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:body><office:spreadsheet>)"
      R"(<table:table table:name="s">)"
      R"(<table:table-row table:number-rows-repeated="3">)"
      R"(<table:table-cell table:number-columns-spanned="2" )"
      R"(office:value-type="string"><text:p>a</text:p></table:table-cell>)"
      R"(<table:covered-table-cell/>)"
      R"(</table:table-row></table:table>)"
      R"(</office:spreadsheet></office:body></office:document>)");
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(2, 1, CellValue("y"));

  EXPECT_EQ(sheet.cell(2, 1).value().text(), "y");
  for (const std::uint32_t row : {0u, 1u, 2u}) {
    EXPECT_EQ(sheet.cell(0, row).value().text(), "a") << row;
  }
  for (const std::uint32_t row : {0u, 2u}) {
    EXPECT_FALSE(sheet.cell(2, row).value().has_text()) << row;
  }
  EXPECT_EQ(sheet.dimensions().rows, 3);
}

TEST(OdfSheetWrite, a_cell_past_the_last_row_grows_the_sheet) {
  const Document document = document_of(flat_sheet(string_cell("a")));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 2, CellValue("y"));

  EXPECT_EQ(sheet.cell(0, 2).value().text(), "y");
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "a");
  EXPECT_FALSE(sheet.cell(0, 1).value().has_text());
  EXPECT_EQ(sheet.dimensions().rows, 3);
}

TEST(OdfSheetWrite, a_cell_past_both_grows_both) {
  const Document document = document_of(flat_sheet(string_cell("a")));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(4, 4, CellValue(7, "7"));

  const CellValue value = sheet.cell(4, 4).value();
  ASSERT_TRUE(value.has_number());
  EXPECT_DOUBLE_EQ(value.number(), 7);
  EXPECT_EQ(sheet.dimensions().columns, 5);
  EXPECT_EQ(sheet.dimensions().rows, 5);
}

/// A row's cells stand for every position it repeats over, so growing it cuts
/// the run first.
TEST(OdfSheetWrite, growing_a_repeated_row_leaves_the_others_short) {
  const Document document =
      document_of(R"(<?xml version="1.0" encoding="UTF-8"?>)"
                  R"(<office:document office:mimetype=")"
                  R"(application/vnd.oasis.opendocument.spreadsheet">)"
                  R"(<office:body><office:spreadsheet>)"
                  R"(<table:table table:name="s">)"
                  R"(<table:table-row table:number-rows-repeated="3">)"
                  R"(<table:table-cell office:value-type="string">)"
                  R"(<text:p>x</text:p></table:table-cell>)"
                  R"(</table:table-row></table:table>)"
                  R"(</office:spreadsheet></office:body></office:document>)");
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(2, 1, CellValue("y"));

  EXPECT_EQ(sheet.cell(2, 1).value().text(), "y");
  EXPECT_EQ(sheet.cell(0, 1).value().text(), "x");
  for (const std::uint32_t row : {0u, 2u}) {
    EXPECT_EQ(sheet.cell(0, row).value().text(), "x") << row;
    EXPECT_FALSE(sheet.cell(2, row).value().has_text()) << row;
  }
  EXPECT_EQ(sheet.dimensions().rows, 3);
}

/// A sheet the producer wrote no row for is grown from nothing.
TEST(OdfSheetWrite, an_empty_sheet_grows_a_row) {
  const Document document =
      document_of(R"(<?xml version="1.0" encoding="UTF-8"?>)"
                  R"(<office:document office:mimetype=")"
                  R"(application/vnd.oasis.opendocument.spreadsheet">)"
                  R"(<office:body><office:spreadsheet>)"
                  R"(<table:table table:name="s"/>)"
                  R"(</office:spreadsheet></office:body></office:document>)");
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(1, 1, CellValue("y"));

  EXPECT_EQ(sheet.cell(1, 1).value().text(), "y");
  EXPECT_EQ(sheet.dimensions().rows, 2);
  EXPECT_EQ(sheet.dimensions().columns, 2);
}

/// The columns are declared as well, so the extent survives a reopen.
TEST(OdfSheetWrite, a_grown_sheet_saves_and_reopens) {
  const Document document = document_of(flat_sheet(string_cell("a")));
  first_sheet(document).set_cell(3, 2, CellValue("y"));

  std::ostringstream saved;
  document.save(saved);
  const Document reopened = document_of(saved.str());
  const Sheet sheet = first_sheet(reopened);

  EXPECT_EQ(sheet.cell(3, 2).value().text(), "y");
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "a");
  EXPECT_EQ(sheet.dimensions().columns, 4);
  EXPECT_EQ(sheet.dimensions().rows, 3);
}

/// A new declaration goes after the ones the file states, so the columns before
/// it keep their width.
TEST(OdfSheetWrite, a_grown_column_follows_the_declared_ones) {
  const Document document =
      document_of(R"(<?xml version="1.0" encoding="UTF-8"?>)"
                  R"(<office:document office:mimetype=")"
                  R"(application/vnd.oasis.opendocument.spreadsheet">)"
                  R"(<office:body><office:spreadsheet>)"
                  R"(<table:table table:name="s">)"
                  R"(<table:table-column table:style-name="co1"/>)"
                  R"(<table:table-row>)" +
                  string_cell("a") +
                  R"(</table:table-row></table:table>)"
                  R"(</office:spreadsheet></office:body></office:document>)");
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(2, 0, CellValue("y"));

  EXPECT_EQ(sheet.dimensions().columns, 3);

  std::ostringstream saved;
  document.save(saved);
  const std::string xml = saved.str();
  EXPECT_LT(
      xml.find(R"(table:style-name="co1")"),
      xml.find(R"(<table:table-column table:number-columns-repeated="2")"));
  EXPECT_EQ(first_sheet(document_of(xml)).dimensions().columns, 3);
}

/// The named expressions follow the rows ([ODF 1.2] 9.1.2), so an appended
/// row goes before them.
TEST(OdfSheetWrite, a_grown_row_goes_before_the_named_expressions) {
  const Document document = document_of(
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:body><office:spreadsheet>)"
      R"(<table:table table:name="s"><table:table-row>)" +
      string_cell("a") +
      R"(</table:table-row><table:named-expressions/></table:table>)"
      R"(</office:spreadsheet></office:body></office:document>)");
  first_sheet(document).set_cell(0, 1, CellValue("y"));

  std::ostringstream saved;
  document.save(saved);
  const std::string xml = saved.str();
  EXPECT_LT(xml.rfind("<table:table-row"),
            xml.find("<table:named-expressions"));
  EXPECT_EQ(first_sheet(document_of(xml)).cell(0, 1).value().text(), "y");
}

/// An empty cell is parsed as no element, so a write has to make one.
TEST(OdfSheetWrite, an_empty_cell_is_written) {
  const Document document =
      document_of(flat_sheet(string_cell("a") + R"(<table:table-cell/>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(1, 0, CellValue("y"));

  EXPECT_EQ(sheet.cell(1, 0).value().text(), "y");
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "a");
}

TEST(OdfSheetWrite, an_empty_cell_takes_a_number) {
  const Document document = document_of(flat_sheet(R"(<table:table-cell/>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue(12.5, "12.5"));

  const CellValue value = sheet.cell(0, 0).value();
  EXPECT_EQ(value.type(), ValueType::float_number);
  ASSERT_TRUE(value.has_number());
  EXPECT_DOUBLE_EQ(value.number(), 12.5);
  EXPECT_EQ(value.text(), "12.5");
}

/// The style is the cell's, not the paragraph's, so writing keeps it.
TEST(OdfSheetWrite, an_empty_cell_keeps_its_style) {
  const Document document =
      document_of(flat_sheet(R"(<table:table-cell table:style-name="ce1"/>)"));
  first_sheet(document).set_cell(0, 0, CellValue("y"));

  std::ostringstream saved;
  document.save(saved);
  EXPECT_NE(saved.str().find(R"(table:style-name="ce1")"), std::string::npos);
}

TEST(OdfSheetWrite, an_empty_repeated_cell_is_split_by_a_write) {
  const Document document = document_of(
      flat_sheet(R"(<table:table-cell table:number-columns-repeated="4"/>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(2, 0, CellValue("y"));

  EXPECT_EQ(sheet.cell(2, 0).value().text(), "y");
  // the cells around it are still no element, so they state nothing at all
  for (const std::uint32_t column : {0u, 1u, 3u}) {
    EXPECT_FALSE(sheet.cell(column, 0).value().has_text()) << column;
  }
  EXPECT_EQ(sheet.dimensions().rows, 1);
}

TEST(OdfSheetWrite, an_empty_cell_of_a_repeated_row_is_written) {
  const Document document =
      document_of(R"(<?xml version="1.0" encoding="UTF-8"?>)"
                  R"(<office:document office:mimetype=")"
                  R"(application/vnd.oasis.opendocument.spreadsheet">)"
                  R"(<office:body><office:spreadsheet>)"
                  R"(<table:table table:name="s">)"
                  R"(<table:table-row table:number-rows-repeated="3">)"
                  R"(<table:table-cell table:number-columns-repeated="2"/>)"
                  R"(</table:table-row></table:table>)"
                  R"(</office:spreadsheet></office:body></office:document>)");
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(1, 1, CellValue("y"));

  EXPECT_EQ(sheet.cell(1, 1).value().text(), "y");
  EXPECT_FALSE(sheet.cell(0, 1).value().has_text());
  EXPECT_FALSE(sheet.cell(1, 0).value().has_text());
  EXPECT_FALSE(sheet.cell(1, 2).value().has_text());
  EXPECT_EQ(sheet.dimensions().rows, 3);
}

/// A formula cell can hold no cached value, which a write replaces as well.
TEST(OdfSheetWrite, an_empty_formula_cell_is_written) {
  const Document document = document_of(flat_sheet(
      R"xml(<table:table-cell table:formula="of:=SUM([.B1:.C1])"/>)xml"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue("y"));

  EXPECT_EQ(sheet.cell(0, 0).value().text(), "y");
  EXPECT_FALSE(sheet.cell(0, 0).value().has_formula());
}

/// A merged cell holds no paragraph until something is written into it.
TEST(OdfSheetWrite, an_empty_spanned_cell_is_written) {
  const Document document = document_of(
      flat_sheet(R"(<table:table-cell table:number-columns-spanned="2"/>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue("y"));

  EXPECT_EQ(sheet.cell(0, 0).value().text(), "y");
  EXPECT_EQ(sheet.cell(0, 0).span().columns, 2);
}

TEST(OdfSheetWrite, an_empty_cell_written_into_saves_and_reopens) {
  const Document document = document_of(
      flat_sheet(R"(<table:table-cell table:number-columns-repeated="4"/>)"));
  first_sheet(document).set_cell(2, 0, CellValue(41.5, "41.5"));

  std::ostringstream saved;
  document.save(saved);
  const Document reopened = document_of(saved.str());
  const Sheet sheet = first_sheet(reopened);

  ASSERT_TRUE(sheet.cell(2, 0).value().has_number());
  EXPECT_DOUBLE_EQ(sheet.cell(2, 0).value().number(), 41.5);
  EXPECT_FALSE(sheet.cell(1, 0).value().has_text());
  EXPECT_FALSE(sheet.cell(3, 0).value().has_text());
}

/// The write replaces what the cell shows, and several runs of one paragraph
/// are one line of it.
TEST(OdfSheetWrite, a_cell_of_several_runs_is_written) {
  const Document document = document_of(
      flat_sheet(R"(<table:table-cell office:value-type="string">)"
                 R"(<text:p>two <text:span>runs</text:span></text:p>)"
                 R"(</table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  const Text old = sheet.cell(0, 0).first_child().first_child().as_text();
  ASSERT_TRUE(old);
  sheet.set_cell(0, 0, CellValue("one"));
  EXPECT_THROW((void)old.content(), std::out_of_range);

  EXPECT_EQ(sheet.cell(0, 0).value().text(), "one");

  std::ostringstream saved;
  document.save(saved);
  EXPECT_EQ(saved.str().find("<text:span"), std::string::npos);
}

/// One run is written through rather than replaced, so what carries its style
/// stays.
TEST(OdfSheetWrite, a_cell_of_one_span_keeps_it) {
  const Document document = document_of(
      flat_sheet(R"(<table:table-cell office:value-type="string"><text:p>)"
                 R"(<text:span text:style-name="bold">b</text:span></text:p>)"
                 R"(</table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue("y"));

  EXPECT_EQ(sheet.cell(0, 0).value().text(), "y");

  std::ostringstream saved;
  document.save(saved);
  EXPECT_NE(saved.str().find(R"(<text:span text:style-name="bold">y)"),
            std::string::npos);
}

/// The target of a link is not what the cell shows, so the write would take it
/// away without the user seeing it go.
TEST(OdfSheetWrite, a_cell_holding_a_link_refuses_to_be_written) {
  const Document document = document_of(
      flat_sheet(R"(<table:table-cell office:value-type="string"><text:p>)"
                 R"(<text:a xlink:href="https://x.example">x</text:a></text:p>)"
                 R"(</table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  EXPECT_THROW(sheet.set_cell(0, 0, CellValue("y")), UnsupportedOperation);
}

/// As LibreOffice writes a cell of several lines: a `text:p` per line.
TEST(OdfSheetWrite, a_line_break_writes_a_paragraph) {
  const Document document = document_of(flat_sheet(
      R"(<table:table-cell office:value-type="string">)"
      R"(<text:p text:style-name="P1"><text:span text:style-name="T1">a)"
      R"(</text:span></text:p></table:table-cell>)"));

  first_sheet(document).set_cell(0, 0, CellValue("x\n\nz"));

  std::ostringstream saved;
  document.save(saved);
  EXPECT_NE(saved.str().find(R"(<text:p text:style-name="P1">)"
                             R"(<text:span text:style-name="T1">x</text:span>)"
                             R"(</text:p><text:p text:style-name="P1"/>)"
                             R"(<text:p text:style-name="P1">z</text:p>)"),
            std::string::npos)
      << saved.str();
}

TEST(OdfSheetWrite, a_cell_of_several_lines_is_written) {
  const Document document = document_of(
      flat_sheet(R"(<table:table-cell office:value-type="string">)"
                 R"(<text:p>a</text:p><text:p>b<text:line-break/>c</text:p>)"
                 R"(</table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue("y"));

  std::ostringstream saved;
  document.save(saved);
  EXPECT_NE(saved.str().find(R"(<text:p>y</text:p></table:table-cell>)"),
            std::string::npos)
      << saved.str();
}

/// A blank cell that carries a style is written as an empty `text:p`, which is
/// also what clearing one leaves behind, so it has to stay writable.
TEST(OdfSheetWrite, a_cell_of_an_empty_paragraph_is_written_through) {
  const Document document =
      document_of(flat_sheet(R"(<table:table-cell office:value-type="string">)"
                             R"(<text:p/></table:table-cell>)"));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue("y"));

  EXPECT_EQ(sheet.cell(0, 0).value().text(), "y");
}

TEST(OdfSheetWrite, a_cleared_cell_is_written_again_after_a_reopen) {
  const Document document = document_of(flat_sheet(string_cell("old")));
  first_sheet(document).clear_cell(0, 0);

  std::ostringstream saved;
  document.save(saved);
  const Document reopened = document_of(saved.str());
  first_sheet(reopened).set_cell(0, 0, CellValue("new"));

  EXPECT_EQ(first_sheet(reopened).cell(0, 0).value().text(), "new");
}

/// What a cell reads as is what writing it back takes, which is the point of
/// the one type.
TEST(OdfSheetWrite, a_value_read_out_of_a_cell_writes_into_another) {
  const Document document = document_of(
      flat_sheet(R"(<table:table-cell office:value-type="float")"
                 R"( office:value="1234.5"><text:p>1 234,50</text:p>)"
                 R"(</table:table-cell>)" +
                 string_cell("other")));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(1, 0, sheet.cell(0, 0).value());

  const CellValue value = sheet.cell(1, 0).value();
  EXPECT_EQ(value.type(), ValueType::float_number);
  EXPECT_DOUBLE_EQ(value.number(), 1234.5);
  EXPECT_EQ(value.text(), "1 234,50");
}

/// A formula cell's value goes back in with its result.
TEST(OdfSheetWrite, a_value_holding_a_formula_is_written_with_its_result) {
  const Document document = document_of(flat_sheet(string_cell("a")));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue(7, "7").with_formula("of:=SUM([.B1:.C1])"));

  const CellValue value = sheet.cell(0, 0).value();
  EXPECT_EQ(value.formula(), "of:=SUM([.B1:.C1])");
  EXPECT_DOUBLE_EQ(value.number(), 7);
  EXPECT_EQ(value.text(), "7");
}

TEST(OdfSheetWrite, a_written_sheet_saves_and_reopens) {
  const Document document = document_of(flat_sheet(string_cell("old")));
  ASSERT_TRUE(document.is_editable());
  ASSERT_TRUE(document.is_savable());

  first_sheet(document).set_cell(0, 0, CellValue(41.5, "41.5"));

  std::ostringstream saved;
  document.save(saved);

  const Document reopened = document_of(saved.str());
  const CellValue value = first_sheet(reopened).cell(0, 0).value();

  ASSERT_TRUE(value.has_number());
  EXPECT_DOUBLE_EQ(value.number(), 41.5);
  EXPECT_EQ(first_sheet(reopened).cell(0, 0).value().text(), "41.5");
}

/// Every refusal is decided before anything is written.
TEST(OdfSheetWrite, a_number_stating_none_leaves_the_cell_alone) {
  const Document document = document_of(flat_sheet(string_cell("old")));
  const Sheet sheet = first_sheet(document);

  EXPECT_THROW(sheet.set_cell(0, 0, CellValue(ValueType::float_number)),
               ValueNotStated);
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "old");
}

TEST(OdfSheetWrite, a_boolean_is_written_as_its_value_and_text) {
  const Document document = document_of(flat_sheet(string_cell("old")));
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(
      0, 0, CellValue(ValueType::boolean).with_number(1).with_text("TRUE"));

  const CellValue value = sheet.cell(0, 0).value();
  EXPECT_EQ(value.type(), ValueType::boolean);
  ASSERT_TRUE(value.has_number());
  EXPECT_DOUBLE_EQ(value.number(), 1);
  EXPECT_EQ(value.text(), "TRUE");
}

TEST(OdfSheetWrite,
     missing_date_or_time_values_and_errors_leave_the_cell_alone) {
  const Document document = document_of(flat_sheet(string_cell("old")));
  const Sheet sheet = first_sheet(document);

  for (const ValueType type :
       {ValueType::date, ValueType::time, ValueType::error}) {
    EXPECT_THROW(sheet.set_cell(0, 0, CellValue(type).with_text("x")),
                 UnsupportedOperation);
  }
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "old");
}

/// A number written into a cell with a data style shows as the style says,
/// in the style's language.
TEST(OdfSheetWrite, a_number_takes_the_data_style_of_its_cell) {
  const Document document = document_of(
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:styles><number:currency-style style:name="N1")"
      R"( number:language="de" number:country="DE">)"
      R"(<number:number number:decimal-places="2" number:min-integer-digits="1")"
      R"( number:grouping="true"/><number:text> </number:text>)"
      R"(<number:currency-symbol>€</number:currency-symbol>)"
      R"(</number:currency-style></office:styles>)"
      R"(<office:automatic-styles><style:style style:name="ce1")"
      R"( style:family="table-cell" style:data-style-name="N1"/>)"
      R"(<style:style style:name="ce2" style:family="table-cell" style:parent-style-name="ce2"/>)"
      R"(</office:automatic-styles><office:body><office:spreadsheet>)"
      R"(<table:table table:name="s"><table:table-row>)"
      R"(<table:table-cell table:style-name="ce1"/><table:table-cell table:style-name="ce2"/>)"
      R"(</table:table-row></table:table></office:spreadsheet></office:body>)"
      R"(</office:document>)");
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(0, 0, CellValue(1234.5, "1234,5"));
  sheet.set_cell(1, 0, CellValue(1234.5, "1234,5"));

  std::ostringstream saved;
  document.save(saved);
  EXPECT_NE(saved.str().find("<text:p>1.234,50 €</text:p>"), std::string::npos)
      << saved.str();
  EXPECT_NE(saved.str().find("<text:p>1234,5</text:p>"), std::string::npos);
  EXPECT_NE(saved.str().find(R"(office:value="1234.5")"), std::string::npos);
}

namespace {

/// A sheet of four cells: a `dd.mm.yyyy` date style, two without a data style,
/// and an `hh:mm` time style.
Document dated_sheet() {
  return document_of(
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:styles><number:date-style style:name="D1">)"
      R"(<number:day number:style="long"/><number:text>.</number:text>)"
      R"(<number:month number:style="long"/><number:text>.</number:text>)"
      R"(<number:year number:style="long"/></number:date-style>)"
      R"(<number:time-style style:name="T1"><number:hours number:style="long"/>)"
      R"(<number:text>:</number:text><number:minutes number:style="long"/>)"
      R"(</number:time-style>)"
      R"(</office:styles><office:automatic-styles><style:style)"
      R"( style:name="ce1" style:family="table-cell" style:data-style-name="D1"/>)"
      R"(<style:style style:name="ce2" style:family="table-cell")"
      R"( style:data-style-name="T1"/>)"
      R"(</office:automatic-styles><office:body><office:spreadsheet>)"
      R"(<table:table table:name="s"><table:table-row>)"
      R"(<table:table-cell table:style-name="ce1"/><table:table-cell/>)"
      R"(<table:table-cell/><table:table-cell table:style-name="ce2"/>)"
      R"(</table:table-row></table:table>)"
      R"(</office:spreadsheet></office:body></office:document>)");
}

std::string saved_of(const Document &document) {
  std::ostringstream saved;
  document.save(saved);
  return saved.str();
}

} // namespace

TEST(OdfSheetWrite, a_date_and_a_time_are_written) {
  const Document document = dated_sheet();
  const Sheet sheet = first_sheet(document);

  sheet.set_cell(1, 0,
                 CellValue(ValueType::date)
                     .with_number(45659.75)
                     .with_text("1/2/2025 18:00"));
  sheet.set_cell(
      2, 0,
      CellValue(ValueType::time).with_number(18.5 / 24).with_text("18:30"));

  const std::string xml = saved_of(document);
  EXPECT_NE(xml.find(R"(office:value-type="date")"
                     R"( office:date-value="2025-01-02T18:00:00"><text:p>)"
                     R"(1/2/2025 18:00</text:p>)"),
            std::string::npos)
      << xml;
  EXPECT_NE(xml.find(R"(office:value-type="time")"
                     R"( office:time-value="PT18H30M00S"><text:p>18:30)"),
            std::string::npos);
  EXPECT_DOUBLE_EQ(sheet.cell(1, 0).value().number(), 45659.75);
  EXPECT_DOUBLE_EQ(sheet.cell(2, 0).value().number(), 18.5 / 24);
  const double fraction = 0.125 / 86400;
  sheet.set_cell(1, 0,
                 CellValue(ValueType::date).with_number(45659 + fraction));
  sheet.set_cell(2, 0, CellValue(ValueType::time).with_number(-fraction));
  EXPECT_DOUBLE_EQ(sheet.cell(1, 0).value().number(), 45659 + fraction);
  EXPECT_NEAR(sheet.cell(2, 0).value().number(), -fraction, 1e-14);
  EXPECT_NE(saved_of(document).find("-PT00H00M00.125S"), std::string::npos);
}

TEST(OdfSheetWrite, a_date_takes_the_date_style_of_its_cell) {
  const Document document = dated_sheet();

  document.edit(R"({"version": 3, "ops": [{"op": "setCell", "sheet": 0,)"
                R"( "column": 0, "row": 0, "from": {"type": "empty"},)"
                R"( "value": {"type": "date",)"
                R"( "number": 45659, "text": "1/2/2025"}}]})");

  EXPECT_NE(saved_of(document).find(R"(office:date-value="2025-01-02")"
                                    R"(><text:p>02.01.2025</text:p>)"),
            std::string::npos);
}

TEST(OdfSheetWrite, a_time_takes_the_time_style_of_its_cell) {
  const Document document = dated_sheet();

  first_sheet(document).set_cell(
      3, 0,
      CellValue(ValueType::time).with_number(18.5 / 24).with_text("6:30 PM"));

  EXPECT_NE(saved_of(document).find("<text:p>18:30</text:p>"),
            std::string::npos);
}

TEST(OdfSheetWrite, a_date_takes_the_names_of_its_style_language) {
  const Document document = document_of(
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:styles><number:date-style style:name="D1")"
      R"( number:language="ru" number:country="RU"><number:day/>)"
      R"(<number:text> </number:text>)"
      R"(<number:month number:textual="true" number:style="long"/>)"
      R"(</number:date-style></office:styles>)"
      R"(<office:automatic-styles><style:style style:name="ce1")"
      R"( style:family="table-cell" style:data-style-name="D1"/>)"
      R"(</office:automatic-styles><office:body><office:spreadsheet>)"
      R"(<table:table table:name="s"><table:table-row>)"
      R"(<table:table-cell table:style-name="ce1"/>)"
      R"(</table:table-row></table:table></office:spreadsheet></office:body>)"
      R"(</office:document>)");

  first_sheet(document).set_cell(
      0, 0, CellValue(ValueType::date).with_number(45731).with_text("15.3."));

  EXPECT_NE(saved_of(document).find("<text:p>15 марта</text:p>"),
            std::string::npos);
}

TEST(OdfSheetWrite, a_date_or_a_time_out_of_range_refuses) {
  const Document document = dated_sheet();

  EXPECT_THROW(first_sheet(document).set_cell(
                   2, 0, CellValue(ValueType::time).with_number(1e300)),
               UnsupportedOperation);
  EXPECT_THROW(first_sheet(document).set_cell(
                   1, 0, CellValue(ValueType::date).with_number(3e6)),
               UnsupportedOperation);
  EXPECT_THROW(first_sheet(document).set_cell(
                   2, 0,
                   CellValue(ValueType::time)
                       .with_number(std::numeric_limits<double>::infinity())),
               UnsupportedOperation);
}
