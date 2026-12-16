#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>
#include <odr/quantity.hpp>
#include <odr/style.hpp>

#include <test_util.hpp>

#include <gtest/gtest.h>

#include <iterator>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

using namespace odr;

namespace {

std::vector<std::string> sheet_names(const Document &document) {
  std::vector<std::string> result;
  for (const Element child : document.root_element().children()) {
    result.push_back(child.as_sheet().name());
  }
  return result;
}

std::vector<std::string> layout_names(const Document &document) {
  std::vector<std::string> result;
  for (const Slide &layout : document.as_presentation().slide_layouts()) {
    result.push_back(layout.name());
  }
  return result;
}

Document reopen(const Document &document) {
  return open(document.save_to_memory(),
              DecodeOptions::as(document.file_type()))
      .as_document_file()
      .document();
}

class DocumentInsertSheet : public testing::TestWithParam<FileType> {};

} // namespace

INSTANTIATE_TEST_SUITE_P(DocumentStructure, DocumentInsertSheet,
                         testing::Values(FileType::opendocument_spreadsheet,
                                         FileType::office_open_xml_workbook),
                         [](const testing::TestParamInfo<FileType> &info) {
                           return file_type_to_string(info.param);
                         });

TEST_P(DocumentInsertSheet, appends_and_prepends_in_order) {
  const Document document = create_document(GetParam());

  const Sheet last = document.as_spreadsheet().insert_sheet(1, "Last");
  const Sheet first = document.as_spreadsheet().insert_sheet(0, "First");

  EXPECT_EQ(last.name(), "Last");
  EXPECT_EQ(first.name(), "First");
  EXPECT_EQ(sheet_names(document),
            (std::vector<std::string>{"First", "Sheet1", "Last"}));
}

TEST_P(DocumentInsertSheet, an_empty_name_takes_the_first_free_one) {
  const Document document = create_document(GetParam());

  EXPECT_EQ(document.as_spreadsheet().insert_sheet(1, "").name(), "Sheet2");
  std::ignore = document.as_spreadsheet().insert_sheet(2, "Sheet4");
  EXPECT_EQ(document.as_spreadsheet().insert_sheet(3, "").name(), "Sheet5");
}

TEST_P(DocumentInsertSheet, refuses_a_taken_or_illegal_name) {
  const Document document = create_document(GetParam());

  EXPECT_THROW(std::ignore =
                   document.as_spreadsheet().insert_sheet(1, "sheet1"),
               std::invalid_argument);
  EXPECT_THROW(std::ignore = document.as_spreadsheet().insert_sheet(1, "a/b"),
               std::invalid_argument);
  EXPECT_THROW(std::ignore =
                   document.as_spreadsheet().insert_sheet(1, "'quoted'"),
               std::invalid_argument);
  EXPECT_THROW(std::ignore = document.as_spreadsheet().insert_sheet(
                   1, std::string(32, 'x')),
               std::invalid_argument);
  EXPECT_THROW(std::ignore = document.as_spreadsheet().insert_sheet(2, "Far"),
               std::out_of_range);
  EXPECT_EQ(sheet_names(document), std::vector<std::string>{"Sheet1"});
}

TEST_P(DocumentInsertSheet, a_new_sheet_takes_cells_and_survives_a_save) {
  const Document document = create_document(GetParam());

  const Sheet added = document.as_spreadsheet().insert_sheet(0, "Data");
  added.set_cell(1, 2, CellValue("hello"));
  added.set_cell(0, 0, CellValue(42.0));

  const Document saved = reopen(document);
  EXPECT_EQ(sheet_names(saved), (std::vector<std::string>{"Data", "Sheet1"}));
  const Sheet data = (*saved.root_element().children().begin()).as_sheet();
  EXPECT_EQ(data.cell(1, 2).value().text(), "hello");
  EXPECT_EQ(data.cell(0, 0).value().number(), 42.0);
}

TEST_P(DocumentInsertSheet, a_formula_reads_a_sheet_inserted_after_it) {
  const Document document = create_document(GetParam());
  const Sheet first = (*document.root_element().children().begin()).as_sheet();

  const Sheet data = document.as_spreadsheet().insert_sheet(1, "Data");
  data.set_cell(0, 0, CellValue(7.0));
  first.set_cell(
      0, 0,
      CellValue().with_formula(GetParam() == FileType::opendocument_spreadsheet
                                   ? "of:=[$Data.A1]*2"
                                   : "Data!A1*2"));
  std::ignore = document.as_spreadsheet().recalculate();

  EXPECT_EQ(first.cell(0, 0).value().number(), 14.0);
}

namespace {

Sheet sheet_at(const Document &document, const std::uint32_t index) {
  auto it = document.root_element().children().begin();
  std::advance(it, index);
  return (*it).as_sheet();
}

std::string formula_of(const Document &document, const std::string &ods_formula,
                       const std::string &xlsx_formula) {
  return document.file_type() == FileType::opendocument_spreadsheet
             ? ods_formula
             : xlsx_formula;
}

} // namespace

TEST_P(DocumentInsertSheet, removes_a_sheet_and_survives_a_save) {
  const Document document = create_document(GetParam());
  const Sheet data = document.as_spreadsheet().insert_sheet(0, "Data");
  std::ignore = document.as_spreadsheet().insert_sheet(2, "Last");
  sheet_at(document, 2).set_cell(0, 0, CellValue("kept"));

  document.remove(data);

  EXPECT_FALSE(document.element_by_id(data.identifier()));
  EXPECT_EQ(sheet_names(document),
            (std::vector<std::string>{"Sheet1", "Last"}));
  const Document saved = reopen(document);
  EXPECT_EQ(sheet_names(saved), (std::vector<std::string>{"Sheet1", "Last"}));
  EXPECT_EQ(sheet_at(saved, 1).cell(0, 0).value().text(), "kept");
}

TEST_P(DocumentInsertSheet, refuses_to_remove_the_last_sheet) {
  const Document document = create_document(GetParam());

  EXPECT_THROW(document.remove(sheet_at(document, 0)), std::invalid_argument);
  EXPECT_EQ(sheet_names(document), std::vector<std::string>{"Sheet1"});
}

TEST_P(DocumentInsertSheet, a_reference_to_a_removed_sheet_is_lost) {
  const Document document = create_document(GetParam());
  if (GetParam() == FileType::opendocument_spreadsheet) {
    GTEST_SKIP() << "ods keeps the reference for a restore";
  }
  const Sheet data = document.as_spreadsheet().insert_sheet(1, "Data");
  data.set_cell(0, 0, CellValue(7.0));
  sheet_at(document, 0)
      .set_cell(0, 0,
                CellValue().with_formula(
                    formula_of(document, "of:=[$Data.A1]*2+[$Data.B:.B]",
                               "Data!A1*2+Data!B:B")));

  document.remove(data);
  std::ignore = document.as_spreadsheet().recalculate();

  EXPECT_FALSE(sheet_at(document, 0).cell(0, 0).value().has_number());
  // the save writes what reads it as `#REF!`, and the document keeps it
  EXPECT_EQ(sheet_at(reopen(document), 0).cell(0, 0).value().formula(),
            formula_of(document, "of:=#REF!*2+#REF!", "#REF!*2+#REF!"));
  EXPECT_EQ(sheet_at(document, 0).cell(0, 0).value().formula(),
            formula_of(document, "of:=[$Data.A1]*2+[$Data.B:.B]",
                       "Data!A1*2+Data!B:B"));
}

TEST_P(DocumentInsertSheet, a_formula_reading_a_removed_sheet_shows_ref) {
  const Document document = create_document(GetParam());
  const Sheet data = document.as_spreadsheet().insert_sheet(1, "Data");
  data.set_cell(0, 0, CellValue(7.0));
  sheet_at(document, 0)
      .set_cell(0, 0,
                CellValue().with_formula(formula_of(
                    document, "of:=SUM([$Data.A1:.B2])", "SUM(Data!A1:B2)")));
  std::ignore = document.as_spreadsheet().recalculate();
  ASSERT_EQ(sheet_at(document, 0).cell(0, 0).value().number(), 7);

  document.remove(data);
  const Recalculation recalculation = document.as_spreadsheet().recalculate();

  EXPECT_TRUE(recalculation.unevaluated().empty());
  EXPECT_EQ(sheet_at(document, 0).cell(0, 0).value().text(), "#REF!");

  std::ignore = document.restore(data.identifier());
  std::ignore = document.as_spreadsheet().recalculate();
  EXPECT_EQ(sheet_at(document, 0).cell(0, 0).value().number(), 7);
}

TEST(DocumentStructure, xlsx_a_sheet_takes_the_name_of_a_removed_one) {
  const Document document = create_document(FileType::office_open_xml_workbook);
  const Sheet old = document.as_spreadsheet().insert_sheet(1, "Data");
  document.remove(old);
  const Sheet added = document.as_spreadsheet().insert_sheet(1, "Data");
  added.set_cell(0, 0, CellValue("new"));
  sheet_at(document, 0)
      .set_cell(1, 0, CellValue().with_formula("Data!A1&\"er\""));

  EXPECT_THROW(document.restore(old.identifier()), std::invalid_argument);

  const Document saved = reopen(document);
  EXPECT_EQ(sheet_names(saved), (std::vector<std::string>{"Sheet1", "Data"}));
  EXPECT_EQ(sheet_at(saved, 1).cell(0, 0).value().text(), "new");
  EXPECT_EQ(sheet_at(saved, 0).cell(1, 0).value().formula(), "Data!A1&\"er\"");
}

TEST(DocumentStructure, xlsx_a_restored_sheet_stands_beside_one_added_since) {
  const Document document = create_document(FileType::office_open_xml_workbook);
  const Sheet two = document.as_spreadsheet().insert_sheet(1, "Two");
  two.set_cell(0, 0, CellValue("two"));
  document.remove(two);
  const Sheet three = document.as_spreadsheet().insert_sheet(0, "Three");
  three.set_cell(0, 0, CellValue("three"));
  document.restore(two.identifier());

  const Document saved = reopen(document);
  EXPECT_EQ(sheet_names(saved),
            (std::vector<std::string>{"Three", "Sheet1", "Two"}));
  EXPECT_EQ(sheet_at(saved, 0).cell(0, 0).value().text(), "three");
  EXPECT_EQ(sheet_at(saved, 2).cell(0, 0).value().text(), "two");
}

TEST_P(DocumentInsertSheet, a_restore_refuses_a_name_taken_since) {
  const Document document = create_document(GetParam());
  const Sheet data = document.as_spreadsheet().insert_sheet(1, "Data");
  data.set_cell(0, 0, CellValue("old"));
  document.remove(data);
  const Sheet taker = document.as_spreadsheet().insert_sheet(0, "data");

  EXPECT_THROW(document.restore(data.identifier()), std::invalid_argument);
  EXPECT_EQ(sheet_names(document),
            (std::vector<std::string>{"data", "Sheet1"}));

  document.remove(taker);
  document.restore(data.identifier());
  const Document saved = reopen(document);
  EXPECT_EQ(sheet_names(saved), (std::vector<std::string>{"Sheet1", "Data"}));
  EXPECT_EQ(sheet_at(saved, 1).cell(0, 0).value().text(), "old");
}

TEST_P(DocumentInsertSheet, a_restored_sheet_is_read_again) {
  const Document document = create_document(GetParam());
  const Sheet data = document.as_spreadsheet().insert_sheet(1, "Data");
  data.set_cell(0, 0, CellValue(7.0));
  sheet_at(document, 0)
      .set_cell(0, 0,
                CellValue().with_formula(
                    formula_of(document, "of:=[$Data.A1]*2", "Data!A1*2")));
  const std::string before = sheet_at(document, 0).cell(0, 0).value().formula();

  document.remove(data);
  std::ignore = reopen(document);
  EXPECT_EQ(document.restore(data.identifier()).identifier(),
            data.identifier());
  std::ignore = document.as_spreadsheet().recalculate();

  const Document saved = reopen(document);
  EXPECT_EQ(sheet_at(saved, 1).name(), "Data");
  EXPECT_EQ(sheet_at(saved, 0).cell(0, 0).value().formula(), before);
  EXPECT_EQ(sheet_at(document, 0).cell(0, 0).value().number(), 14.0);
}

TEST(DocumentStructure, an_ods_keeps_a_reference_to_a_removed_sheet) {
  const Document document = create_document(FileType::opendocument_spreadsheet);
  const Sheet data = document.as_spreadsheet().insert_sheet(1, "Data");
  data.set_cell(0, 0, CellValue(7.0));
  sheet_at(document, 0)
      .set_cell(0, 0, CellValue().with_formula("of:=[$Data.A1]*2"));

  document.remove(data);
  std::ignore = document.as_spreadsheet().recalculate();
  const CellValue gone = sheet_at(reopen(document), 0).cell(0, 0).value();
  EXPECT_FALSE(gone.has_number());
  EXPECT_EQ(gone.formula(), "of:=[$Data.A1]*2");

  std::ignore = document.restore(data.identifier());
  std::ignore = document.as_spreadsheet().recalculate();
  const CellValue back = sheet_at(reopen(document), 0).cell(0, 0).value();
  EXPECT_EQ(back.formula(), "of:=[$Data.A1]*2");
  ASSERT_TRUE(back.has_number());
  EXPECT_DOUBLE_EQ(back.number(), 14);
}

TEST_P(DocumentInsertSheet, moves_a_sheet_both_ways_and_survives_a_save) {
  const Document document = create_document(GetParam());
  std::ignore = document.as_spreadsheet().insert_sheet(1, "B");
  std::ignore = document.as_spreadsheet().insert_sheet(2, "C");

  document.as_spreadsheet().move_sheet(sheet_at(document, 0), 2);
  EXPECT_EQ(sheet_names(document),
            (std::vector<std::string>{"B", "C", "Sheet1"}));
  document.as_spreadsheet().move_sheet(sheet_at(document, 1), 0);
  EXPECT_EQ(sheet_names(document),
            (std::vector<std::string>{"C", "B", "Sheet1"}));
  document.as_spreadsheet().move_sheet(sheet_at(document, 1), 1);

  EXPECT_EQ(sheet_names(reopen(document)),
            (std::vector<std::string>{"C", "B", "Sheet1"}));
}

TEST_P(DocumentInsertSheet, deleting_endpoints_contracts_a_3d_range) {
  const Document document = create_document(GetParam());
  if (GetParam() == FileType::opendocument_spreadsheet) {
    GTEST_SKIP() << "ods keeps the reference for a restore";
  }
  const Sheet first = document.as_spreadsheet().insert_sheet(1, "First");
  const Sheet middle = document.as_spreadsheet().insert_sheet(2, "Middle");
  const Sheet last = document.as_spreadsheet().insert_sheet(3, "Last");
  first.set_cell(0, 0, CellValue(1.0));
  middle.set_cell(0, 0, CellValue(2.0));
  last.set_cell(0, 0, CellValue(4.0));
  sheet_at(document, 0)
      .set_cell(0, 0,
                CellValue().with_formula(
                    formula_of(document, "of:=SUM([$First.A1:$Last.A1])",
                               "SUM(First:Last!A1)")));

  document.remove(first);
  const Document saved = reopen(document);
  EXPECT_EQ(sheet_at(saved, 0).cell(0, 0).value().formula(),
            formula_of(document, "of:=SUM([$Middle.A1:$Last.A1])",
                       "SUM('Middle:Last'!A1)"));

  document.remove(last);
  EXPECT_EQ(sheet_at(reopen(document), 0).cell(0, 0).value().formula(),
            formula_of(document, "of:=SUM([$Middle.A1:$Middle.A1])",
                       "SUM(Middle!A1)"));
  document.remove(middle);
  EXPECT_EQ(sheet_at(reopen(document), 0).cell(0, 0).value().formula(),
            "SUM(#REF!)");
}

TEST_P(DocumentInsertSheet, a_formula_reads_a_moved_sheet) {
  const Document document = create_document(GetParam());
  const Sheet data = document.as_spreadsheet().insert_sheet(1, "Data");
  data.set_cell(0, 0, CellValue(7.0));
  sheet_at(document, 0)
      .set_cell(0, 0,
                CellValue().with_formula(
                    formula_of(document, "of:=[$Data.A1]*2", "Data!A1*2")));

  document.as_spreadsheet().move_sheet(data, 0);
  std::ignore = document.as_spreadsheet().recalculate();

  EXPECT_EQ(sheet_at(document, 1).cell(0, 0).value().number(), 14.0);
}

TEST_P(DocumentInsertSheet, refuses_a_move_past_the_last_sheet) {
  const Document document = create_document(GetParam());
  std::ignore = document.as_spreadsheet().insert_sheet(1, "B");

  EXPECT_THROW(document.as_spreadsheet().move_sheet(sheet_at(document, 0), 2),
               std::out_of_range);
}

namespace {

class DocumentInsertSlide : public testing::TestWithParam<FileType> {};

std::vector<Element> children_of(const Element &element) {
  std::vector<Element> result;
  for (const Element child : element.children()) {
    result.push_back(child);
  }
  return result;
}

Element first_paragraph(const Element &element) {
  Element result = element.first_child();
  while (result && result.type() != ElementType::paragraph) {
    result = result.first_child();
  }
  return result;
}

std::string text_of(const Element &element) {
  if (element.type() == ElementType::text) {
    return element.as_text().content();
  }
  std::string result;
  for (const Element child : element.children()) {
    result += text_of(child);
  }
  return result;
}

double centimetres(const Measure &measure) {
  return measure.magnitude_in(KnownUnit::centimetre);
}

} // namespace

INSTANTIATE_TEST_SUITE_P(
    DocumentStructure, DocumentInsertSlide,
    testing::Values(FileType::opendocument_presentation,
                    FileType::office_open_xml_presentation),
    [](const testing::TestParamInfo<FileType> &info) {
      return file_type_to_string(info.param);
    });

TEST_P(DocumentInsertSlide, a_new_presentation_offers_the_six_layouts) {
  const Document document = create_document(GetParam());
  EXPECT_EQ(layout_names(document),
            (std::vector<std::string>{"Title Slide", "Title and Content",
                                      "Section Header", "Two Content",
                                      "Title Only", "Blank"}));
}

TEST_P(DocumentInsertSlide, a_slide_holds_its_layouts_placeholders) {
  const Document document = create_document(GetParam());

  const Slide added = document.as_presentation().insert_slide(1, 3);

  const std::vector<Element> slides = children_of(document.root_element());
  ASSERT_EQ(slides.size(), 2);
  EXPECT_EQ(slides[1], Element(added));
  const std::vector<Element> frames = children_of(added);
  ASSERT_EQ(frames.size(), 3);
  for (const Element &frame : frames) {
    EXPECT_TRUE(first_paragraph(frame));
  }
  EXPECT_NEAR(centimetres(*frames[2].as_frame().x()), 14.3, 1e-3);
  EXPECT_NEAR(centimetres(*frames[2].as_frame().width()), 12.3, 1e-3);
}

TEST_P(DocumentInsertSlide, a_layout_is_the_slide_it_inserts) {
  const Document document = create_document(GetParam());
  const std::vector<Slide> layouts = document.as_presentation().slide_layouts();
  EXPECT_TRUE(children_of(layouts[5]).empty());

  for (std::uint32_t i = 0; i < layouts.size(); ++i) {
    const std::vector<Element> frames =
        children_of(document.as_presentation().insert_slide(1, i));
    const std::vector<Element> placeholders = children_of(layouts[i]);
    ASSERT_EQ(frames.size(), placeholders.size()) << layouts[i].name();
    for (std::size_t j = 0; j < frames.size(); ++j) {
      EXPECT_NEAR(centimetres(*frames[j].as_frame().x()),
                  centimetres(*placeholders[j].as_frame().x()), 1e-3);
      EXPECT_NEAR(centimetres(*frames[j].as_frame().height()),
                  centimetres(*placeholders[j].as_frame().height()), 1e-3);
      EXPECT_EQ(
          first_paragraph(frames[j]).as_paragraph().text_style().font_size,
          first_paragraph(placeholders[j])
              .as_paragraph()
              .text_style()
              .font_size);
    }
  }
}

TEST_P(DocumentInsertSlide,
       a_layout_is_outside_the_document_and_refuses_edits) {
  const Document document = create_document(GetParam());
  const Slide layout = document.as_presentation().slide_layouts()[0];

  EXPECT_FALSE(layout.parent());
  EXPECT_EQ(children_of(document.root_element()).size(), 1);
  EXPECT_THROW(std::ignore = document.append_text(
                   first_paragraph(*layout.children().begin()), "x"),
               std::invalid_argument);
  EXPECT_THROW(std::ignore = document.as_presentation().insert_text_box(
                   layout, Measure("1cm"), Measure("1cm"), Measure("2cm"),
                   Measure("1cm")),
               std::invalid_argument);
}

TEST_P(DocumentInsertSlide, a_blank_slide_goes_first) {
  const Document document = create_document(GetParam());

  std::ignore = document.as_presentation().insert_slide(0, 5);

  const std::vector<Element> slides = children_of(document.root_element());
  ASSERT_EQ(slides.size(), 2);
  EXPECT_TRUE(children_of(slides[0]).empty());
  EXPECT_EQ(children_of(slides[1]).size(), 2);
}

TEST_P(DocumentInsertSlide, a_new_slide_takes_text_and_survives_a_save) {
  const Document document = create_document(GetParam());

  const Slide added = document.as_presentation().insert_slide(1, 1);
  std::ignore = document.append_text(first_paragraph(*added.children().begin()),
                                     "agenda");
  std::ignore = document.as_presentation().insert_slide(2, 4);

  const Document saved = reopen(document);
  const std::vector<Element> slides = children_of(saved.root_element());
  ASSERT_EQ(slides.size(), 3);
  EXPECT_EQ(text_of(slides[1]), "agenda");
  EXPECT_EQ(children_of(slides[2]).size(), 1);
  EXPECT_EQ(saved.as_presentation().slide_layouts().size(), 6);
}

TEST_P(DocumentInsertSlide, refuses_an_index_or_layout_past_the_end) {
  const Document document = create_document(GetParam());

  EXPECT_THROW(std::ignore = document.as_presentation().insert_slide(2, 0),
               std::out_of_range);
  EXPECT_THROW(std::ignore = document.as_presentation().insert_slide(1, 6),
               std::out_of_range);
  EXPECT_EQ(children_of(document.root_element()).size(), 1);
}

namespace {

/// The text of each slide of @p document, in order.
std::vector<std::string> slide_texts(const Document &document) {
  std::vector<std::string> result;
  for (const Element slide : document.root_element().children()) {
    result.push_back(text_of(slide));
  }
  return result;
}

/// A presentation of four slides reading `0` to `3`.
Document numbered_slides(const FileType type) {
  const Document document = create_document(type);
  for (std::uint32_t i = 1; i < 4; ++i) {
    std::ignore = document.as_presentation().insert_slide(i, 1);
  }
  std::uint32_t number = 0;
  for (const Element slide : document.root_element().children()) {
    std::ignore = document.append_text(
        first_paragraph(*slide.children().begin()), std::to_string(number++));
  }
  return document;
}

Slide slide_at(const Document &document, const std::uint32_t index) {
  return children_of(document.root_element()).at(index).as_slide();
}

} // namespace

TEST_P(DocumentInsertSlide, removes_a_slide_and_survives_a_save) {
  const Document document = numbered_slides(GetParam());
  const Slide removed = slide_at(document, 1);

  document.remove(removed);

  EXPECT_FALSE(document.element_by_id(removed.identifier()));
  EXPECT_EQ(slide_texts(document), (std::vector<std::string>{"0", "2", "3"}));
  EXPECT_EQ(slide_texts(reopen(document)),
            (std::vector<std::string>{"0", "2", "3"}));
}

TEST_P(DocumentInsertSlide, a_restored_slide_comes_back_in_its_place) {
  const Document document = numbered_slides(GetParam());
  const Slide removed = slide_at(document, 1);

  document.remove(removed);
  std::ignore = reopen(document);
  EXPECT_EQ(document.restore(removed.identifier()).identifier(),
            removed.identifier());

  EXPECT_EQ(slide_texts(document),
            (std::vector<std::string>{"0", "1", "2", "3"}));
  EXPECT_EQ(slide_texts(reopen(document)),
            (std::vector<std::string>{"0", "1", "2", "3"}));
}

TEST_P(DocumentInsertSlide, removes_every_slide) {
  const Document document = create_document(GetParam());

  document.remove(slide_at(document, 0));

  EXPECT_TRUE(children_of(document.root_element()).empty());
  EXPECT_TRUE(children_of(reopen(document).root_element()).empty());
}

TEST_P(DocumentInsertSlide, moves_a_slide_both_ways_and_survives_a_save) {
  const Document document = numbered_slides(GetParam());

  document.as_presentation().move_slide(slide_at(document, 0), 3);
  EXPECT_EQ(slide_texts(document),
            (std::vector<std::string>{"1", "2", "3", "0"}));
  document.as_presentation().move_slide(slide_at(document, 2), 0);
  EXPECT_EQ(slide_texts(document),
            (std::vector<std::string>{"3", "1", "2", "0"}));
  document.as_presentation().move_slide(slide_at(document, 1), 1);

  EXPECT_EQ(slide_texts(reopen(document)),
            (std::vector<std::string>{"3", "1", "2", "0"}));
}

TEST_P(DocumentInsertSlide, a_slide_inserted_after_a_move_lands_in_place) {
  const Document document = numbered_slides(GetParam());

  document.as_presentation().move_slide(slide_at(document, 3), 0);
  std::ignore = document.as_presentation().insert_slide(1, 5);

  const Document saved = reopen(document);
  EXPECT_EQ(slide_texts(saved),
            (std::vector<std::string>{"3", "", "0", "1", "2"}));
}

TEST_P(DocumentInsertSlide, refuses_a_move_past_the_last_slide) {
  const Document document = numbered_slides(GetParam());

  EXPECT_THROW(document.as_presentation().move_slide(slide_at(document, 0), 4),
               std::out_of_range);
  EXPECT_THROW(document.as_presentation().move_slide(
                   *document.as_presentation().slide_layouts().begin(), 0),
               std::invalid_argument);
}

TEST(DocumentStructure, an_odp_offers_its_own_layouts_then_the_built_ins) {
  const Document document =
      open(test::TestData::test_file_path("odr-public/odp/empty.odp"))
          .as_document_file()
          .document();
  // `AL1T0` holds a title and a subtitle; the handout layout is left out
  EXPECT_EQ(layout_names(document),
            (std::vector<std::string>{"Title Slide", "Title and Content",
                                      "Section Header", "Two Content",
                                      "Title Only", "Blank"}));

  EXPECT_EQ(children_of(document.as_presentation().slide_layouts()[0]).size(),
            2);

  const Slide added = document.as_presentation().insert_slide(1, 3);
  EXPECT_EQ(children_of(added).size(), 3);
  // writing the built-in into the file moves no layout
  EXPECT_EQ(layout_names(document)[3], "Two Content");
  EXPECT_EQ(children_of(document.as_presentation().insert_slide(2, 3)).size(),
            3);
  EXPECT_EQ(children_of(document.as_presentation().insert_slide(3, 1)).size(),
            2);

  const Document saved = reopen(document);
  EXPECT_EQ(saved.as_presentation().slide_layouts().size(), 6);
  EXPECT_EQ(children_of(saved.root_element()).size(), 4);
}

TEST(DocumentStructure, a_pptx_with_two_masters_numbers_a_repeated_layout) {
  const Document document = open(test::TestData::test_file_path(
                                     "odr-public/pptx/style-various-1.pptx"))
                                .as_document_file()
                                .document();
  const std::vector<std::string> layouts = layout_names(document);
  ASSERT_EQ(layouts.size(), 24);
  EXPECT_EQ(layouts[1], "Title Slide");
  EXPECT_EQ(layouts[13], "Title Slide (2)");

  const Slide added = document.as_presentation().insert_slide(1, 2);
  const Document saved = reopen(document);
  EXPECT_EQ(children_of(saved.root_element()).size(),
            children_of(document.root_element()).size());
  EXPECT_EQ(children_of(added).size(), 2);
}

namespace {

class DocumentInsertTextBox : public testing::TestWithParam<FileType> {};

} // namespace

INSTANTIATE_TEST_SUITE_P(
    DocumentStructure, DocumentInsertTextBox,
    testing::Values(FileType::opendocument_presentation,
                    FileType::office_open_xml_presentation),
    [](const testing::TestParamInfo<FileType> &info) {
      return file_type_to_string(info.param);
    });

TEST_P(DocumentInsertTextBox, sits_where_it_was_put_and_draws_nothing) {
  const Document document = create_document(GetParam());
  const Element slide = *document.root_element().children().begin();

  const Frame box = document.as_presentation().insert_text_box(
      slide, Measure("2cm"), Measure("3cm"), Measure("10cm"), Measure("1.5cm"));

  const std::vector<Element> frames = children_of(slide);
  ASSERT_EQ(frames.size(), 3);
  EXPECT_EQ(frames[2], Element(box));
  EXPECT_NEAR(centimetres(*box.x()), 2, 1e-3);
  EXPECT_NEAR(centimetres(*box.y()), 3, 1e-3);
  EXPECT_NEAR(centimetres(*box.width()), 10, 1e-3);
  EXPECT_NEAR(centimetres(*box.height()), 1.5, 1e-3);
  EXPECT_TRUE(first_paragraph(box));
  const GraphicStyle style = box.style();
  EXPECT_TRUE(!style.fill_color.has_value() || style.fill_color->alpha == 0);
}

TEST_P(DocumentInsertTextBox, takes_text_and_survives_a_save) {
  const Document document = create_document(GetParam());
  const Slide added = document.as_presentation().insert_slide(1, 5);

  const Frame box = document.as_presentation().insert_text_box(
      added, Measure("1in"), Measure("1in"), Measure("4in"), Measure("1in"));
  std::ignore = document.append_text(first_paragraph(box), "note");
  std::ignore = document.as_presentation().insert_text_box(
      added, Measure("1in"), Measure("3in"), Measure("4in"), Measure("1in"));

  const Document saved = reopen(document);
  const std::vector<Element> slides = children_of(saved.root_element());
  ASSERT_EQ(slides.size(), 2);
  const std::vector<Element> frames = children_of(slides[1]);
  ASSERT_EQ(frames.size(), 2);
  EXPECT_EQ(text_of(frames[0]), "note");
  EXPECT_NEAR(centimetres(*frames[1].as_frame().y()), 3 * 2.54, 1e-3);
}

TEST_P(DocumentInsertTextBox, refuses_a_relative_length_or_an_empty_size) {
  const Document document = create_document(GetParam());
  const Element slide = *document.root_element().children().begin();

  EXPECT_THROW(std::ignore = document.as_presentation().insert_text_box(
                   slide, Measure("1em"), Measure("0cm"), Measure("1cm"),
                   Measure("1cm")),
               std::invalid_argument);
  EXPECT_THROW(std::ignore = document.as_presentation().insert_text_box(
                   slide, Measure("0cm"), Measure("0cm"), Measure("0cm"),
                   Measure("1cm")),
               std::invalid_argument);
  EXPECT_THROW(std::ignore = document.as_presentation().insert_text_box(
                   first_paragraph(*slide.children().begin()), Measure("0cm"),
                   Measure("0cm"), Measure("1cm"), Measure("1cm")),
               UnsupportedOperation);
  EXPECT_EQ(children_of(slide).size(), 2);
}

TEST(DocumentStructure, a_handle_needs_its_document_type) {
  const Document text = create_document(FileType::opendocument_text);
  EXPECT_NO_THROW(std::ignore = text.as_text_document());
  EXPECT_THROW(std::ignore = text.as_spreadsheet(), WrongDocumentType);
  EXPECT_THROW(std::ignore = text.as_presentation(), WrongDocumentType);
  EXPECT_THROW(std::ignore = text.as_drawing(), WrongDocumentType);

  const Document sheets = create_document(FileType::office_open_xml_workbook);
  EXPECT_NO_THROW(std::ignore = sheets.as_spreadsheet());
  EXPECT_THROW(std::ignore = sheets.as_presentation(), WrongDocumentType);
}

TEST(DocumentStructure, an_odg_page_takes_a_text_box) {
  const Document document =
      open(test::TestData::test_file_path("odr-public/odg/empty.odg"))
          .as_document_file()
          .document();
  const Element page = *document.root_element().children().begin();
  ASSERT_EQ(page.type(), ElementType::page);

  const Frame box = document.as_drawing().insert_text_box(
      page, Measure("2cm"), Measure("2cm"), Measure("8cm"), Measure("2cm"));
  std::ignore = document.append_text(first_paragraph(box), "drawn");

  const Document saved = reopen(document);
  EXPECT_EQ(text_of(*saved.root_element().children().begin()), "drawn");
}

TEST(DocumentStructure, a_pptx_text_box_takes_the_theme_body_font) {
  const Document document =
      create_document(FileType::office_open_xml_presentation);
  const Frame box = document.as_presentation().insert_text_box(
      *document.root_element().children().begin(), Measure("1cm"),
      Measure("1cm"), Measure("5cm"), Measure("1cm"));

  const TextStyle style = first_paragraph(box).as_paragraph().text_style();
  EXPECT_EQ(style.font_name, "Calibri");
  EXPECT_EQ(style.font_size->to_string(), "18pt");
}

namespace {

class DocumentStructureEnvelope : public testing::TestWithParam<FileType> {};

} // namespace

INSTANTIATE_TEST_SUITE_P(
    DocumentStructure, DocumentStructureEnvelope,
    testing::Values(FileType::opendocument_presentation,
                    FileType::office_open_xml_presentation),
    [](const testing::TestParamInfo<FileType> &info) {
      return file_type_to_string(info.param);
    });

TEST_P(DocumentStructureEnvelope, types_into_a_slide_it_inserted) {
  const Document document = create_document(GetParam());

  document.edit(R"({"version": 3, "ops": [
    {"op": "insertSlide", "index": 1, "layout": 1, "id":"0:1",
     "frames": ["0:2", "0:3"], "paragraphs": ["0:4", "0:5"]},
    {"op": "insertRun", "parent":"0:4", "text": "Agenda", "id":"0:6"},
    {"op": "insertRun", "parent":"0:5", "text": "First point", "id":"0:7"}
  ]})");

  const Document saved = reopen(document);
  const std::vector<Element> slides = children_of(saved.root_element());
  ASSERT_EQ(slides.size(), 2);
  const std::vector<Element> frames = children_of(slides[1]);
  ASSERT_EQ(frames.size(), 2);
  EXPECT_EQ(text_of(frames[0]), "Agenda");
  EXPECT_EQ(text_of(frames[1]), "First point");
}

TEST_P(DocumentStructureEnvelope, a_slide_without_ids_for_its_placeholders) {
  const Document document = create_document(GetParam());

  document.edit(R"({"version": 3, "ops": [
    {"op": "insertSlide", "index": 0, "layout": 5, "id":"0:1"}
  ]})");

  EXPECT_EQ(children_of(document.root_element()).size(), 2);
}

TEST_P(DocumentStructureEnvelope, refuses_ids_for_other_placeholders) {
  const Document document = create_document(GetParam());

  // Title Only holds one placeholder
  EXPECT_THROW(document.edit(R"({"version": 3, "ops": [
    {"op": "insertSlide", "index": 1, "layout": 4, "id":"0:1",
     "frames": ["0:2", "0:3"]}
  ]})"),
               std::invalid_argument);
  EXPECT_THROW(document.edit(R"({"version": 3, "ops": [
    {"op": "insertSlide", "index": 1, "layout": 1, "id":"0:1",
     "frames": ["0:2", "0:1"]}
  ]})"),
               std::invalid_argument);
  EXPECT_THROW(document.edit(R"({"version": 3, "ops": [
    {"op": "insertSlide", "index": 1, "layout": 1, "id":"0:1",
     "frames": ["0:2", 3]}
  ]})"),
               std::invalid_argument);
  EXPECT_EQ(children_of(document.root_element()).size(), 1);
}

TEST_P(DocumentStructureEnvelope, types_into_a_text_box_it_inserted) {
  const Document document = create_document(GetParam());
  const Element slide = *document.root_element().children().begin();

  document.edit(R"({"version": 3, "ops": [
    {"op": "insertTextBox", "page": )" +
                std::to_string(slide.identifier()) +
                R"(, "x": "2cm", "y": "3cm", "width": "10cm",
     "height": "1.5cm", "id":"0:1", "paragraph":"0:2"},
    {"op": "insertRun", "parent":"0:2", "text": "note", "id":"0:3"}
  ]})");

  const Document saved = reopen(document);
  const std::vector<Element> frames =
      children_of(*saved.root_element().children().begin());
  ASSERT_EQ(frames.size(), 3);
  EXPECT_EQ(text_of(frames[2]), "note");
  EXPECT_NEAR(centimetres(*frames[2].as_frame().x()), 2, 1e-3);
  EXPECT_NEAR(centimetres(*frames[2].as_frame().height()), 1.5, 1e-3);
}

TEST_P(DocumentStructureEnvelope, a_text_box_on_a_slide_it_inserted) {
  const Document document = create_document(GetParam());

  document.edit(R"({"version": 3, "ops": [
    {"op": "insertSlide", "index": 1, "layout": 5, "id":"0:1"},
    {"op": "insertTextBox", "page":"0:1", "x": "1in", "y": "1in",
     "width": "3in", "height": "1in", "id":"0:2", "paragraph":"0:3"},
    {"op": "insertRun", "parent":"0:3", "text": "free", "id":"0:4"}
  ]})");

  const Document saved = reopen(document);
  const std::vector<Element> slides = children_of(saved.root_element());
  ASSERT_EQ(slides.size(), 2);
  const std::vector<Element> frames = children_of(slides[1]);
  ASSERT_EQ(frames.size(), 1);
  EXPECT_EQ(text_of(frames[0]), "free");
}

TEST_P(DocumentStructureEnvelope, refuses_a_text_box_of_no_size) {
  const Document document = create_document(GetParam());
  const Element slide = *document.root_element().children().begin();

  EXPECT_THROW(document.edit(R"({"version": 3, "ops": [
    {"op": "insertTextBox", "page": )" +
                             std::to_string(slide.identifier()) +
                             R"(, "x": "2cm", "y": "3cm", "width": "0cm",
     "height": "1cm", "id":"0:1"}
  ]})"),
               std::invalid_argument);
  EXPECT_THROW(document.edit(R"({"version": 3, "ops": [
    {"op": "insertTextBox", "page": )" +
                             std::to_string(slide.identifier()) +
                             R"(, "x": "2cm", "y": "3cm", "width": "1cm",
     "height": "1cm", "id":"0:1", "paragraph":"0:1"}
  ]})"),
               std::invalid_argument);
}

TEST_P(DocumentInsertSheet, an_envelope_inserts_and_fills_a_sheet) {
  const Document document = create_document(GetParam());

  document.edit(R"({"version": 3, "ops": [
    {"op": "insertSheet", "index": 0, "name": "Front"},
    {"op": "insertSheet", "index": 2},
    {"op": "setCell", "sheet": 0, "column": 0, "row": 0,
     "from": {"type": "empty"}, "value": {"type": "string", "text": "cover"}}
  ]})");

  const Document saved = reopen(document);
  EXPECT_EQ(sheet_names(saved),
            (std::vector<std::string>{"Front", "Sheet1", "Sheet3"}));
  const Sheet front = (*saved.root_element().children().begin()).as_sheet();
  EXPECT_EQ(front.cell(0, 0).value().text(), "cover");
}

TEST_P(DocumentInsertSheet, an_envelope_moves_and_removes_sheets) {
  const Document document = create_document(GetParam());

  document.edit(R"({"version": 3, "ops": [
    {"op": "insertSheet", "index": 1, "name": "B"},
    {"op": "insertSheet", "index": 2, "name": "C"},
    {"op": "moveSheet", "sheet": 2, "index": 0},
    {"op": "removeSheet", "sheet": 1}
  ]})");

  EXPECT_EQ(sheet_names(reopen(document)),
            (std::vector<std::string>{"C", "B"}));
}

TEST_P(DocumentInsertSheet, an_envelope_refuses_to_remove_the_last_sheet) {
  const Document document = create_document(GetParam());

  EXPECT_THROW(document.edit(R"({"version": 3, "ops": [
    {"op": "removeSheet", "sheet": 0}
  ]})"),
               std::invalid_argument);
}

TEST_P(DocumentStructureEnvelope, moves_and_removes_slides_by_page) {
  const Document document = create_document(GetParam());
  const std::string first =
      std::to_string(children_of(document.root_element())[0].identifier());

  document.edit(R"({"version": 3, "ops": [
    {"op": "insertSlide", "index": 1, "layout": 1, "id":"0:1",
     "frames": ["0:2", "0:3"], "paragraphs": ["0:4", "0:5"]},
    {"op": "insertRun", "parent":"0:4", "text": "moved", "id":"0:6"},
    {"op": "insertSlide", "index": 2, "layout": 5, "id":"0:7"},
    {"op": "moveSlide", "page":"0:1", "from": 1, "index": 0},
    {"op": "removeSlide", "page": )" +
                first + R"(}
  ]})");

  const Document saved = reopen(document);
  const std::vector<Element> slides = children_of(saved.root_element());
  ASSERT_EQ(slides.size(), 2);
  EXPECT_EQ(text_of(slides[0]), "moved");
  EXPECT_TRUE(children_of(slides[1]).empty());
}

TEST_P(DocumentStructureEnvelope, refuses_to_move_what_is_no_slide) {
  const Document document = create_document(GetParam());
  const Element frame = children_of(children_of(document.root_element())[0])[0];

  EXPECT_THROW(document.edit(R"({"version": 3, "ops": [
    {"op": "moveSlide", "page": )" +
                             std::to_string(frame.identifier()) +
                             R"(, "from": 0, "index": 0}
  ]})"),
               std::invalid_argument);
}
