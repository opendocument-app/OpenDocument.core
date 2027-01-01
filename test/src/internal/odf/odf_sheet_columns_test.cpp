#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/table_dimension.hpp>

#include <internal/odf/odf_sheet_test_util.hpp>

#include <gtest/gtest.h>

#include <cstdint>
#include <string>

using namespace odr;
using namespace odr::test::odf;

namespace {

/// A sheet `s` whose first row reads `a`, `b`, `c`.
std::string abc() {
  return table("s",
               row(string_cell("a") + string_cell("b") + string_cell("c")));
}

std::string empty_cells(const std::uint32_t repeated) {
  return R"(<table:table-cell table:number-columns-repeated=")" +
         std::to_string(repeated) + R"("/>)";
}

/// The rows and columns @p cell spans, as `2x1`.
std::string spanned(const SheetCell &cell) {
  const TableDimensions span = cell.span();
  return std::to_string(span.rows) + "x" + std::to_string(span.columns);
}

} // namespace

TEST(OdfSheetColumns, an_insert_moves_the_cells_right) {
  const Document document = document_of(flat_spreadsheet(abc()));
  const Sheet sheet = sheet_at(document, 0);

  sheet.insert_columns(1, 2);

  EXPECT_EQ(text_at(sheet, 0, 0), "a");
  EXPECT_EQ(sheet.cell(1, 0).value().type(), ValueType::unknown);
  EXPECT_EQ(sheet.cell(2, 0).value().type(), ValueType::unknown);
  EXPECT_EQ(text_at(sheet, 3, 0), "b");
  EXPECT_EQ(text_at(sheet, 4, 0), "c");
}

TEST(OdfSheetColumns, an_insert_cuts_a_repeated_cell_and_a_repeated_row) {
  const Document document = document_of(flat_spreadsheet(table(
      "s",
      row(R"(<table:table-cell table:number-columns-repeated="3")"
          R"( office:value-type="string"><text:p>x</text:p></table:table-cell>)",
          2))));
  const Sheet sheet = sheet_at(document, 0);

  sheet.insert_columns(1, 1);

  for (const std::uint32_t r : {0, 1}) {
    EXPECT_EQ(text_at(sheet, 0, r), "x");
    EXPECT_EQ(sheet.cell(1, r).value().type(), ValueType::unknown);
    EXPECT_EQ(text_at(sheet, 2, r), "x");
    EXPECT_EQ(text_at(sheet, 3, r), "x");
  }
}

TEST(OdfSheetColumns, a_delete_moves_the_cells_left) {
  const Document document = document_of(flat_spreadsheet(abc()));
  const Sheet sheet = sheet_at(document, 0);

  const SheetCell removed = sheet.cell(0, 0);
  const SheetCell kept = sheet.cell(2, 0);
  sheet.delete_columns(0, 2);
  EXPECT_THROW((void)removed.value(), std::out_of_range);
  EXPECT_EQ(kept.value().text(), "c");

  EXPECT_EQ(text_at(sheet, 0, 0), "c");
  EXPECT_EQ(sheet.cell(1, 0).value().type(), ValueType::unknown);
}

TEST(OdfSheetColumns, a_trailing_empty_run_gives_up_what_an_insert_adds) {
  const Document document = document_of(flat_spreadsheet(table(
      "s", R"(<table:table-column table:number-columns-repeated="1001"/>)" +
               row(string_cell("a") + empty_cells(1000)))));
  const Sheet sheet = sheet_at(document, 0);

  sheet.insert_columns(0, 2);

  EXPECT_EQ(text_at(sheet, 2, 0), "a");
  EXPECT_EQ(sheet.dimensions().columns, 1001);
  EXPECT_EQ(saved(document).find(R"(table:number-columns-repeated="1000")"),
            std::string::npos);
}

TEST(OdfSheetColumns, a_formula_moves_with_the_cells_it_reads) {
  const Document document = document_of(flat_spreadsheet(
      table("s", row(string_cell("a") + formula_cell("of:=[.C1]+[.$A$1]") +
                     string_cell("c")))));

  const Sheet sheet = sheet_at(document, 0);
  sheet.insert_columns(1, 1);

  // a reference that only moved still reads the same value
  EXPECT_EQ(sheet.cell(2, 0).value().number(), 1);
  // the save computes the result again: `c` and `a` add up to an error
  const std::string xml = saved(document);
  EXPECT_NE(xml.find(R"(table:formula="of:=[.D1]+[.$A$1]")"),
            std::string::npos);
  EXPECT_NE(xml.find(R"(calcext:value-type="error")"), std::string::npos);
}

TEST(OdfSheetColumns, a_deleted_reference_becomes_an_error) {
  const Document document = document_of(
      flat_spreadsheet(table("s", row(string_cell("a") + string_cell("b") +
                                      formula_cell("of:=[.B1]")))));

  sheet_at(document, 0).delete_columns(1, 1);

  const std::string xml = saved(document);
  EXPECT_NE(xml.find(R"(table:formula="of:=#REF!")"), std::string::npos);
  EXPECT_EQ(xml.find(R"(office:value="1")"), std::string::npos);
}

TEST(OdfSheetColumns, a_formula_on_another_sheet_moves_where_it_names_it) {
  const Document document = document_of(flat_spreadsheet(
      abc() + table("t", row(formula_cell("of:=[$s.B1]+[.B1]")))));

  sheet_at(document, 0).insert_columns(0, 1);

  EXPECT_NE(saved(document).find(R"(table:formula="of:=[$s.C1]+[.B1]")"),
            std::string::npos);
}

TEST(OdfSheetColumns, a_named_range_moves) {
  const Document document = document_of(flat_spreadsheet(
      abc(), R"(<table:named-expressions><table:named-range table:name="r")"
             R"( table:base-cell-address="$s.$A$1")"
             R"( table:cell-range-address="$s.$B$1:.$C$1"/>)"
             R"(</table:named-expressions>)"));

  sheet_at(document, 0).insert_columns(0, 1);

  EXPECT_NE(saved(document).find(R"(table:cell-range-address="$s.$C$1:.$D$1")"),
            std::string::npos);
}

TEST(OdfSheetColumns, a_merge_grows_and_shrinks_with_its_columns) {
  const std::string merged =
      R"(<table:table-cell table:number-columns-spanned="2")"
      R"( table:number-rows-spanned="2"><text:p>m</text:p></table:table-cell>)"
      R"(<table:covered-table-cell/>)";
  const Document document = document_of(flat_spreadsheet(table(
      "s",
      row(merged + string_cell("x")) +
          row(R"(<table:covered-table-cell table:number-columns-repeated="2"/>)" +
              string_cell("y")) +
          row(string_cell("a") + string_cell("b") + string_cell("z")))));
  const Sheet sheet = sheet_at(document, 0);

  sheet.insert_columns(1, 2);
  const Document grown = document_of(saved(document));
  const Sheet again = sheet_at(grown, 0);
  EXPECT_EQ(spanned(again.cell(0, 0)), "2x4");
  const std::string xml = saved(document);
  const std::string inserted =
      R"(<table:covered-table-cell table:number-columns-repeated="2"/>)";
  const std::size_t first = xml.find(inserted);
  ASSERT_NE(first, std::string::npos) << xml;
  EXPECT_NE(xml.find(inserted, first + 1), std::string::npos) << xml;
  EXPECT_EQ(text_at(again, 4, 0), "x");
  EXPECT_EQ(text_at(again, 4, 1), "y");
  EXPECT_EQ(text_at(again, 3, 2), "b");

  sheet.delete_columns(2, 3);
  EXPECT_EQ(spanned(sheet.cell(0, 0)), "2x2");
  EXPECT_EQ(sheet.dimensions().columns, 2);
  sheet.delete_columns(1, 1);
  EXPECT_EQ(spanned(sheet.cell(0, 0)), "2x1");
  EXPECT_EQ(text_at(sheet, 0, 0), "m");
}

TEST(OdfSheetColumns, a_delete_taking_the_start_of_a_merge_refuses) {
  const Document document = document_of(flat_spreadsheet(
      table("s", row(R"(<table:table-cell table:number-columns-spanned="2"/>)"
                     "<table:covered-table-cell/>" +
                     string_cell("c")))));
  const Sheet sheet = sheet_at(document, 0);

  EXPECT_THROW(sheet.delete_columns(0, 1), UnsupportedOperation);
  EXPECT_EQ(text_at(sheet, 2, 0), "c");

  sheet.insert_columns(2, 1);
  EXPECT_EQ(text_at(sheet, 3, 0), "c");
  sheet.delete_columns(0, 2);
  EXPECT_EQ(text_at(sheet, 1, 0), "c");
}

TEST(OdfSheetColumns, an_insert_pushing_a_cell_off_the_grid_refuses) {
  const Document document = document_of(
      flat_spreadsheet(table("s", row(empty_cells(16383) + string_cell("x")))));

  EXPECT_THROW(sheet_at(document, 0).insert_columns(0, 1),
               UnsupportedOperation);
}

TEST(OdfSheetColumns, the_ops_name_a_column_and_a_count) {
  const Document document = document_of(flat_spreadsheet(abc()));

  document.edit(
      R"({"version": 3, "ops": [)"
      R"({"op": "insertColumns", "sheet": 0, "column": 0, "count": 2},)"
      R"({"op": "deleteColumns", "sheet": 0, "column": 3, "count": 1}]})");

  const Sheet sheet = sheet_at(document, 0);
  EXPECT_EQ(text_at(sheet, 2, 0), "a");
  EXPECT_EQ(text_at(sheet, 3, 0), "c");
}

TEST(OdfSheetColumns, an_edited_sheet_saves_and_reopens) {
  const Document document = document_of(flat_spreadsheet(abc()));
  sheet_at(document, 0).insert_columns(1, 1);
  sheet_at(document, 0).delete_columns(0, 1);

  const Document reopened = document_of(saved(document));
  const Sheet sheet = sheet_at(reopened, 0);
  EXPECT_EQ(sheet.cell(0, 0).value().type(), ValueType::unknown);
  EXPECT_EQ(text_at(sheet, 1, 0), "b");
  EXPECT_EQ(text_at(sheet, 2, 0), "c");
}
