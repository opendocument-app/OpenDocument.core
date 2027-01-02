#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/logger.hpp>
#include <odr/odr.hpp>
#include <odr/style.hpp>
#include <odr/text.hpp>

#include <odr/internal/abstract/file.hpp>
#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/edit_replay.hpp>
#include <odr/internal/common/file.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/open_strategy.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/util/string_util.hpp>
#include <odr/internal/zip/zip_archive.hpp>
#include <odr/internal/zip/zip_file.hpp>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <pugixml.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace odr;
using namespace odr::internal;

namespace {

/// One sheet whose single row holds three string cells.
Document three_cell_sheet() {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:body><office:spreadsheet><table:table table:name="s">)"
      R"(<table:table-row>)"
      R"(<table:table-cell office:value-type="string"><text:p>a</text:p></table:table-cell>)"
      R"(<table:table-cell office:value-type="string"><text:p>b</text:p></table:table-cell>)"
      R"(<table:table-cell office:value-type="string"><text:p>c</text:p></table:table-cell>)"
      R"(</table:table-row></table:table>)"
      R"(</office:spreadsheet></office:body></office:document>)";
  return DecodedFile(
             open_strategy::open_file(std::make_shared<MemoryFile>(source), {},
                                      Logger::null()))
      .as_document_file()
      .document();
}

Sheet first_sheet(const Document &document) {
  return (*document.root_element().children().begin()).as_sheet();
}

/// The one run the @p column -th cell of the first row holds.
Element run_of_cell(const Document &document, const std::uint32_t column) {
  return first_sheet(document).cell(column, 0).first_child().first_child();
}

} // namespace

TEST(DocumentEdit, the_ops_are_applied_in_order) {
  const Document document = three_cell_sheet();

  document.edit(
      R"({"version":3,"ops":[)"
      R"({"op":"setCell","sheet":0,"column":0,"row":0,)"
      R"("from":{"type":"string","text":"a"},"value":{"type":"string","text":"first"}},)"
      R"({"op":"setCell","sheet":0,"column":0,"row":0,)"
      R"("from":{"type":"string","text":"first"},)"
      R"("value":{"type":"string","text":"second"}}]})");

  EXPECT_EQ(first_sheet(document).cell(0, 0).value().text(), "second");
}

TEST(DocumentEdit, a_number_op_states_the_number_and_the_text) {
  const Document document = three_cell_sheet();

  document.edit(
      R"({"version":3,"ops":[)"
      R"({"op":"setCell","sheet":0,"column":1,"row":0,"from":{"type":"string","text":"b"},)"
      R"("value":{"type":"number","number":12.5,"text":"12,50"}}]})");

  const CellValue value = first_sheet(document).cell(1, 0).value();
  EXPECT_EQ(value.type(), ValueType::float_number);
  ASSERT_TRUE(value.has_number());
  EXPECT_DOUBLE_EQ(value.number(), 12.5);
  EXPECT_EQ(value.text(), "12,50");
}

/// The text is optional: the number spells itself.
TEST(DocumentEdit, a_number_op_without_text_spells_itself) {
  const Document document = three_cell_sheet();

  document.edit(
      R"({"version":3,"ops":[)"
      R"({"op":"setCell","sheet":0,"column":1,"row":0,"from":{"type":"string","text":"b"},)"
      R"("value":{"type":"number","number":12.5}}]})");

  EXPECT_EQ(first_sheet(document).cell(1, 0).value().text(), "12.5");
}

TEST(DocumentEdit, an_empty_op_clears_the_cell) {
  const Document document = three_cell_sheet();

  document.edit(
      R"({"version":3,"ops":[)"
      R"({"op":"setCell","sheet":0,"column":2,"row":0,"from":{"type":"string","text":"c"},)"
      R"("value":{"type":"empty"}}]})");

  EXPECT_EQ(first_sheet(document).cell(2, 0).value().text(), "");
}

/// The expression is in the syntax of the file, as `SheetCell::value` gives
/// it, and a save computes it.
TEST(DocumentEdit, a_formula_op_writes_the_formula) {
  const Document document = three_cell_sheet();

  document.edit(
      R"({"version":3,"ops":[)"
      R"({"op":"setCell","sheet":0,"column":2,"row":0,"from":{"type":"string","text":"c"},)"
      R"("value":{"type":"formula","formula":"of:=[.A1]&[.B1]"}}]})");

  EXPECT_EQ(first_sheet(document).cell(2, 0).value().formula(),
            "of:=[.A1]&[.B1]");
  std::ostringstream out;
  document.save(out);
  const Document saved =
      DecodedFile(
          open_strategy::open_file(std::make_shared<MemoryFile>(out.str()), {},
                                   Logger::null()))
          .as_document_file()
          .document();
  EXPECT_EQ(first_sheet(saved).cell(2, 0).value().text(), "ab");
}

TEST(DocumentEdit, a_formula_op_into_a_csv_refuses) {
  const Document document =
      open(File::from_memory("old,next\n1,2\n"),
           DecodeOptions::as(FileType::comma_separated_values))
          .as_csv_file()
          .document();

  EXPECT_THROW(
      document.edit(R"({"version":3,"ops":[)"
                    R"({"op":"setCell","sheet":0,"column":0,"row":0,)"
                    R"("from":{"type":"string","text":"old"},)"
                    R"("value":{"type":"formula","formula":"1+1"}}]})"),
      UnsupportedOperation);
}

TEST(DocumentEdit, a_text_op_names_its_element_by_id) {
  const Document document = three_cell_sheet();
  const Element run = run_of_cell(document, 0);

  document.edit(R"({"version":3,"ops":[{"op":"setText","id":)" +
                std::to_string(run.identifier()) +
                R"(,"from":"a","text":"typed"}]})");

  EXPECT_EQ(first_sheet(document).cell(0, 0).value().text(), "typed");
}

TEST(DocumentEdit, a_text_op_naming_an_element_that_is_not_there_refuses) {
  const Document document = three_cell_sheet();

  EXPECT_THROW(document.edit(R"({"version":3,"ops":[)"
                             R"({"op":"setText","id":9999,"from":"",)"
                             R"("text":"typed"}]})"),
               std::invalid_argument);
  EXPECT_THROW(document.edit(R"({"version":3,"ops":[)"
                             R"({"op":"setText","id":0,"from":"",)"
                             R"("text":"typed"}]})"),
               std::invalid_argument);
}

TEST(DocumentEdit, a_text_op_naming_something_that_is_not_a_run_refuses) {
  const Document document = three_cell_sheet();
  const ElementIdentifier cell = first_sheet(document).cell(0, 0).identifier();

  EXPECT_THROW(document.edit(R"({"version":3,"ops":[{"op":"setText","id":)" +
                             std::to_string(cell) +
                             R"(,"from":"","text":"typed"}]})"),
               std::invalid_argument);
}

TEST(DocumentEdit, an_unknown_version_refuses) {
  const Document document = three_cell_sheet();

  EXPECT_THROW(document.edit(R"({"version":1,"ops":[]})"),
               std::invalid_argument);
  EXPECT_THROW(document.edit(R"({"version":2,"ops":[]})"),
               std::invalid_argument);
  EXPECT_THROW(document.edit(R"({"version":4,"ops":[]})"),
               std::invalid_argument);
  EXPECT_THROW(document.edit(R"({"ops":[]})"), std::invalid_argument);
}

TEST(DocumentEdit, invalid_integer_arguments_do_not_target_another_cell) {
  const Document document = three_cell_sheet();
  nlohmann::json operation{{"op", "setCell"},
                           {"sheet", 0},
                           {"column", 0},
                           {"row", 0},
                           {"from", {{"type", "string"}, {"text", "a"}}},
                           {"value", {{"type", "string"}, {"text", "wrong"}}}};
  for (const char *field : {"sheet", "column", "row"}) {
    for (const auto &value :
         nlohmann::json::array({-4294967296LL, 4294967296ULL, 0.5, true})) {
      operation[field] = value;
      EXPECT_THROW(
          document.edit(
              nlohmann::json{{"version", 3}, {"ops", {operation}}}.dump()),
          std::invalid_argument);
      EXPECT_EQ(first_sheet(document).cell(0, 0).value().text(), "a");
    }
    operation[field] = 0;
  }
  EXPECT_THROW(document.edit(R"({"version":4294967298,"ops":[]})"),
               std::invalid_argument);
  EXPECT_THROW(document.edit(R"({"version":3.5,"ops":[]})"),
               std::invalid_argument);
  EXPECT_THROW(document.edit(R"({"version":3,"ops":null})"),
               std::invalid_argument);
}

TEST(DocumentEdit, an_unknown_op_refuses) {
  const Document document = three_cell_sheet();

  EXPECT_THROW(document.edit(R"({"version":3,"ops":[{"op":"setStyle"}]})"),
               std::invalid_argument);
}

TEST(DocumentEdit, an_op_naming_a_sheet_that_is_not_there_refuses) {
  const Document document = three_cell_sheet();

  EXPECT_THROW(
      document.edit(R"({"version":3,"ops":[)"
                    R"({"op":"setCell","sheet":3,"column":0,"row":0,)"
                    R"("from":{"type":"empty"},"value":{"type":"empty"}}]})"),
      std::invalid_argument);
}

/// An envelope is one transaction: a refusal takes back the ops before it.
TEST(DocumentEdit, a_refusal_takes_back_the_ops_before_it) {
  const Document document = three_cell_sheet();

  EXPECT_THROW(document.edit(R"({"version":3,"ops":[)"
                             R"({"op":"setCell","sheet":0,"column":0,"row":0,)"
                             R"("from":{"type":"string","text":"a"},)"
                             R"("value":{"type":"string","text":"written"}},)"
                             R"({"op":"setCell","sheet":9,"column":0,"row":0,)"
                             R"("from":{"type":"empty"},)"
                             R"("value":{"type":"string","text":"absent"}}]})"),
               std::invalid_argument);

  EXPECT_EQ(first_sheet(document).cell(0, 0).value().text(), "a");
}

namespace {

/// Two paragraphs, the first of three runs with the middle one under a span -
/// so a test can see which parent a new run lands in.
Document two_paragraph_text() {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text>)"
      R"(<text:p>one <text:span text:style-name="s">two</text:span> three</text:p>)"
      R"(<text:p>second</text:p>)"
      R"(</office:text></office:body></office:document>)";
  return DecodedFile(
             open_strategy::open_file(std::make_shared<MemoryFile>(source), {},
                                      Logger::null()))
      .as_document_file()
      .document();
}

/// Every run under @p element, in document order, joined.
std::string text_of(const Element element) {
  std::string result;
  if (element.type() == ElementType::text) {
    result += element.as_text().content();
  }
  for (const Element child : element.children()) {
    result += text_of(child);
  }
  return result;
}

Element paragraph_at(const Document &document, const std::uint32_t ordinal) {
  std::uint32_t seen = 0;
  for (const Element child : document.root_element().children()) {
    if (child.type() == ElementType::paragraph && seen++ == ordinal) {
      return child;
    }
  }
  return {};
}

/// The @p ordinal -th run of the @p paragraph -th paragraph, counting a run
/// under a span as the paragraph's own.
Element run_at(const Document &document, const std::uint32_t paragraph,
               const std::uint32_t ordinal) {
  std::uint32_t seen = 0;
  const auto walk = [&](this auto &&self, const Element element) -> Element {
    if (element.type() == ElementType::text && seen++ == ordinal) {
      return element;
    }
    for (const Element child : element.children()) {
      if (const Element found = self(child)) {
        return found;
      }
    }
    return {};
  };
  return walk(paragraph_at(document, paragraph));
}

std::string ops(const std::string &body) {
  return R"({"version":3,"ops":[)" + body + "]}";
}

std::string id_of(const Element element) {
  return std::to_string(element.identifier());
}

} // namespace

TEST(DocumentEdit, a_run_is_inserted_after_the_one_it_names) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"insertRun","after":)" +
                    id_of(run_at(document, 0, 0)) +
                    R"(,"text":"and ","id":"0:1"})"));

  EXPECT_EQ(text_of(paragraph_at(document, 0)), "one and two three");
}

TEST(DocumentEdit, a_run_is_inserted_before_the_one_it_names) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"insertRun","before":)" +
                    id_of(run_at(document, 0, 2)) +
                    R"(,"text":"!","id":"0:1"})"));

  EXPECT_EQ(text_of(paragraph_at(document, 0)), "one two! three");
}

TEST(DocumentEdit, a_run_inserted_beside_a_styled_one_shares_its_parent) {
  const Document document = two_paragraph_text();
  const Element styled = run_at(document, 0, 1);

  document.edit(ops(R"({"op":"insertRun","after":)" + id_of(styled) +
                    R"(,"text":"!","id":"0:1"})"));

  EXPECT_EQ(text_of(paragraph_at(document, 0)), "one two! three");
  EXPECT_EQ(run_at(document, 0, 2).parent(), styled.parent());
}

TEST(DocumentEdit, a_removed_run_takes_its_text_with_it) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"removeElement","id":)" +
                    id_of(run_at(document, 0, 1)) + "}"));

  EXPECT_EQ(text_of(paragraph_at(document, 0)), "one  three");
}

TEST(DocumentEdit, a_removed_span_takes_its_subtree_with_it) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"removeElement","id":)" +
                    id_of(run_at(document, 0, 1).parent()) + "}"));

  EXPECT_EQ(text_of(paragraph_at(document, 0)), "one  three");
}

/// What typing over a selection spanning three runs looks like on the wire.
TEST(DocumentEdit, an_edit_across_three_runs_is_three_ops) {
  const Document document = two_paragraph_text();

  document.edit(
      ops(R"({"op":"setText","id":)" + id_of(run_at(document, 0, 0)) +
          R"(,"from":"one ","text":"oX"},)" + R"({"op":"removeElement","id":)" +
          id_of(run_at(document, 0, 1)) + "}," + R"({"op":"setText","id":)" +
          id_of(run_at(document, 0, 2)) + R"(,"from":" three","text":"ree"})"));

  EXPECT_EQ(text_of(paragraph_at(document, 0)), "oXree");
}

TEST(DocumentEdit, a_later_op_names_a_run_an_earlier_one_created) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"insertRun","after":)" +
                    id_of(run_at(document, 0, 2)) +
                    R"(,"text":"four","id":"0:1"},)" +
                    R"({"op":"setText","id":"0:1","from":"four",)"
                    R"("text":"FOUR"})"));

  EXPECT_EQ(text_of(paragraph_at(document, 0)), "one two threeFOUR");
}

TEST(DocumentEdit, a_later_envelope_names_a_run_an_earlier_one_created) {
  const Document document = two_paragraph_text();
  document.edit(ops(R"({"op":"insertRun","after":)" +
                    id_of(run_at(document, 0, 2)) +
                    R"(,"text":"four","id":"0:1"})"));
  std::ignore = document.save_to_memory();

  document.edit(
      ops(R"({"op":"setText","id":"0:1","from":"four","text":"FOUR"})"));

  EXPECT_EQ(text_of(paragraph_at(document, 0)), "one two threeFOUR");
}

TEST(DocumentEdit, a_later_envelope_creating_under_a_taken_id_refuses) {
  const Document document = two_paragraph_text();
  const std::string insert =
      ops(R"({"op":"insertRun","after":)" + id_of(run_at(document, 0, 2)) +
          R"(,"text":"four","id":"0:1"})");
  document.edit(insert);

  EXPECT_THROW(document.edit(insert), std::invalid_argument);
  EXPECT_EQ(text_of(paragraph_at(document, 0)), "one two threefour");
}

TEST(DocumentEdit, an_id_a_refused_envelope_created_is_free_again) {
  const Document document = two_paragraph_text();
  const std::string insert = R"({"op":"insertRun","after":)" +
                             id_of(run_at(document, 0, 2)) +
                             R"(,"text":"four","id":"0:1"})";
  EXPECT_THROW(document.edit(ops(insert + R"(,{"op":"unknown"})")),
               std::invalid_argument);

  document.edit(ops(insert));

  EXPECT_EQ(text_of(paragraph_at(document, 0)), "one two threefour");
}

TEST(DocumentEdit, an_op_naming_a_created_element_that_is_not_there_refuses) {
  const Document document = two_paragraph_text();

  EXPECT_THROW(
      document.edit(ops(R"({"op":"setText","id":"0:1","from":"","text":"x"})")),
      std::invalid_argument);
}

TEST(DocumentEdit, an_unsigned_id_does_not_alias_a_created_element) {
  const Document document = two_paragraph_text();
  EXPECT_THROW(
      document.edit(
          ops(R"({"op":"insertRun","after":)" + id_of(run_at(document, 0, 2)) +
              R"(,"text":"four","id":"0:1"},)" +
              R"({"op":"setText","id":18446744073709551615,"from":"",)"
              R"("text":"wrong"})")),
      std::invalid_argument);
  EXPECT_EQ(text_of(paragraph_at(document, 0)), "one two three");
}

TEST(DocumentEdit, creating_two_elements_under_one_id_refuses) {
  const Document document = two_paragraph_text();
  const std::string anchor = id_of(run_at(document, 0, 0));

  EXPECT_THROW(document.edit(ops(R"({"op":"insertRun","after":)" + anchor +
                                 R"(,"text":"a","id":"0:1"},)" +
                                 R"({"op":"insertRun","after":)" + anchor +
                                 R"(,"text":"b","id":"0:1"})")),
               std::invalid_argument);
}

TEST(DocumentEdit, a_created_element_with_a_positive_id_refuses) {
  const Document document = two_paragraph_text();

  EXPECT_THROW(document.edit(ops(R"({"op":"insertRun","after":)" +
                                 id_of(run_at(document, 0, 0)) +
                                 R"(,"text":"a","id":7})")),
               std::invalid_argument);
}

TEST(DocumentEdit, an_insert_naming_neither_side_or_both_refuses) {
  const Document document = two_paragraph_text();
  const std::string anchor = id_of(run_at(document, 0, 0));

  EXPECT_THROW(
      document.edit(ops(R"({"op":"insertRun","text":"a","id":"0:1"})")),
      std::invalid_argument);
  EXPECT_THROW(document.edit(ops(R"({"op":"insertRun","after":)" + anchor +
                                 R"(,"before":)" + anchor +
                                 R"(,"text":"a","id":"0:1"})")),
               std::invalid_argument);
}

/// Rtf throws its source away as it parses, so its model is read-only.
TEST(DocumentEdit, a_read_only_engine_refuses_a_structural_op) {
  const Document document =
      DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(
                                               std::string(R"({\rtf1 hello})")),
                                           {}, Logger::null()))
          .as_document_file()
          .document();
  ASSERT_FALSE(document.is_editable());

  const Element run = run_at(document, 0, 0);
  ASSERT_TRUE(run);
  EXPECT_THROW(
      document.edit(ops(R"({"op":"removeElement","id":)" + id_of(run) + "}")),
      UnsupportedOperation);
  EXPECT_THROW(document.edit(ops(R"({"op":"insertRun","after":)" + id_of(run) +
                                 R"(,"text":"x","id":"0:1"})")),
               UnsupportedOperation);
}

TEST(DocumentEdit, a_structural_edit_refuses_another_documents_element) {
  const Document document = two_paragraph_text();
  const Document other = two_paragraph_text();
  const Element run = run_at(other, 0, 0);
  ASSERT_TRUE(run);

  EXPECT_THROW(document.remove(run), std::invalid_argument);
  EXPECT_THROW((void)document.insert_text_after(run.as_text(), "x"),
               std::invalid_argument);
}

TEST(DocumentEdit, inserting_a_run_beside_something_that_is_not_one_refuses) {
  const Document document = two_paragraph_text();
  const Element paragraph = paragraph_at(document, 0);

  EXPECT_THROW((void)document.insert_text_after(paragraph.as_text(), "x"),
               std::invalid_argument);
}
namespace {

/// Every paragraph of @p document, its runs joined.
std::vector<std::string> paragraph_texts(const Document &document) {
  std::vector<std::string> result;
  for (const Element child : document.root_element().children()) {
    if (child.type() == ElementType::paragraph) {
      result.push_back(text_of(child));
    }
  }
  return result;
}

} // namespace

TEST(DocumentEdit, a_paragraph_splits_after_the_run_it_names) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"splitParagraph","paragraph":)" +
                    id_of(paragraph_at(document, 0)) + R"(,"after":)" +
                    id_of(run_at(document, 0, 0)) + R"(,"id":"0:1"})"));

  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"one ", "two three", "second"}));
}

/// Enter at the very start of a paragraph.
TEST(DocumentEdit, a_paragraph_naming_nothing_to_split_after_moves_everything) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"splitParagraph","paragraph":)" +
                    id_of(paragraph_at(document, 0)) + R"(,"id":"0:1"})"));

  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"", "one two three", "second"}));
}

/// Enter at the very end of a paragraph.
TEST(DocumentEdit, a_split_after_the_last_run_leaves_an_empty_paragraph) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"splitParagraph","paragraph":)" +
                    id_of(paragraph_at(document, 0)) + R"(,"after":)" +
                    id_of(run_at(document, 0, 2)) + R"(,"id":"0:1"})"));

  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"one two three", "", "second"}));
}

TEST(DocumentEdit, a_split_inside_a_span_leaves_the_span_in_both_halves) {
  const Document document = two_paragraph_text();
  const Element styled = run_at(document, 0, 1);

  document.edit(ops(R"({"op":"insertRun","after":)" + id_of(styled) +
                    R"(,"text":"TWO","id":"0:1"},)" +
                    R"({"op":"splitParagraph","paragraph":)" +
                    id_of(paragraph_at(document, 0)) + R"(,"after":)" +
                    id_of(styled) + R"(,"id":"0:2"})"));

  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"one two", "TWO three", "second"}));
  // the tail's run still sits under a span of its own, not under the paragraph
  EXPECT_EQ(run_at(document, 1, 0).parent().type(), ElementType::span);
}

/// What Enter in the middle of a run looks like on the wire.
TEST(DocumentEdit, enter_in_the_middle_of_a_run_is_three_ops) {
  const Document document = two_paragraph_text();
  const Element run = run_at(document, 0, 0);

  document.edit(ops(R"({"op":"deleteText","id":)" + id_of(run) +
                    R"(,"offset":2,"text":"e "},)" +
                    R"({"op":"insertRun","after":)" + id_of(run) +
                    R"(,"text":"e ","id":"0:1"},)" +
                    R"({"op":"splitParagraph","paragraph":)" +
                    id_of(paragraph_at(document, 0)) + R"(,"after":)" +
                    id_of(run) + R"(,"id":"0:2"})"));

  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"on", "e two three", "second"}));
}

TEST(DocumentEdit, a_paragraph_takes_the_one_after_it) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"mergeParagraph","paragraph":)" +
                    id_of(paragraph_at(document, 0)) + R"(,"next":)" +
                    id_of(paragraph_at(document, 1)) + "}"));

  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"one two threesecond"}));
}

TEST(DocumentEdit, a_merge_refuses_a_next_that_does_not_follow) {
  const Document document = two_paragraph_text();

  EXPECT_THROW(
      document.edit(ops(R"({"op":"mergeParagraph","paragraph":)" +
                        id_of(paragraph_at(document, 0)) + R"(,"next":)" +
                        id_of(run_at(document, 1, 0)) + "}")),
      std::invalid_argument);
  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"one two three", "second"}));
}

/// Backspace at the start of a paragraph and then Enter again puts it back.
TEST(DocumentEdit, a_merge_and_a_split_undo_each_other) {
  const Document document = two_paragraph_text();
  const std::string first = id_of(paragraph_at(document, 0));

  document.edit(ops(R"({"op":"mergeParagraph","paragraph":)" + first +
                    R"(,"next":)" + id_of(paragraph_at(document, 1)) + "}," +
                    R"({"op":"splitParagraph","paragraph":)" + first +
                    R"(,"after":)" + id_of(run_at(document, 0, 2)) +
                    R"(,"id":"0:1"})"));

  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"one two three", "second"}));
}

TEST(DocumentEdit, a_merge_with_nothing_after_it_refuses) {
  const Document document = two_paragraph_text();

  EXPECT_THROW(
      document.edit(ops(R"({"op":"mergeParagraph","paragraph":)" +
                        id_of(paragraph_at(document, 1)) + R"(,"next":)" +
                        id_of(paragraph_at(document, 0)) + "}")),
      std::invalid_argument);
}

TEST(DocumentEdit, a_new_paragraph_is_inserted_after_the_one_it_names) {
  const Document document = two_paragraph_text();

  document.edit(ops(
      R"({"op":"insertParagraph","after":)" + id_of(paragraph_at(document, 0)) +
      R"(,"id":"0:1"},)" + R"({"op":"insertRun","before":)" +
      id_of(run_at(document, 0, 0)) + R"(,"text":"x","id":"0:2"})"));

  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"xone two three", "", "second"}));
}

TEST(DocumentEdit, a_later_op_names_a_paragraph_an_earlier_one_created) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"insertParagraph","after":)" +
                    id_of(paragraph_at(document, 0)) + R"(,"id":"0:1"},)" +
                    R"({"op":"insertParagraph","after":"0:1","id":"0:2"})"));

  EXPECT_EQ(paragraph_texts(document).size(), 4U);
}

TEST(DocumentEdit, an_op_naming_a_paragraph_that_is_not_one_refuses) {
  const Document document = two_paragraph_text();

  EXPECT_THROW(document.edit(ops(R"({"op":"mergeParagraph","paragraph":)" +
                                 id_of(run_at(document, 0, 0)) + R"(,"next":)" +
                                 id_of(paragraph_at(document, 1)) + "}")),
               std::invalid_argument);
}

TEST(DocumentEdit, a_split_after_something_outside_the_paragraph_refuses) {
  const Document document = two_paragraph_text();

  EXPECT_THROW(
      document.edit(ops(R"({"op":"splitParagraph","paragraph":)" +
                        id_of(paragraph_at(document, 0)) + R"(,"after":)" +
                        id_of(run_at(document, 1, 0)) + R"(,"id":"0:1"})")),
      std::invalid_argument);
}

namespace {

/// A paragraph whose middle run sits under a link, and one whose middle child
/// is a frame holding a paragraph of its own.
Document nested_text(const std::string &middle) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text><text:p>one )" +
      middle +
      R"( three</text:p></office:text></office:body></office:document>)";
  return DecodedFile(
             open_strategy::open_file(std::make_shared<MemoryFile>(source), {},
                                      Logger::null()))
      .as_document_file()
      .document();
}

} // namespace

TEST(DocumentEdit, a_split_inside_a_link_leaves_the_link_in_both_halves) {
  const Document document =
      nested_text(R"(<text:a xlink:href="https://x.example">two</text:a>)");
  const Element linked = run_at(document, 0, 1);

  document.edit(ops(R"({"op":"insertRun","after":)" + id_of(linked) +
                    R"(,"text":"TWO","id":"0:1"},)" +
                    R"({"op":"splitParagraph","paragraph":)" +
                    id_of(paragraph_at(document, 0)) + R"(,"after":)" +
                    id_of(linked) + R"(,"id":"0:2"})"));

  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"one two", "TWO three"}));
  const Element tail = run_at(document, 1, 0).parent();
  ASSERT_EQ(tail.type(), ElementType::link);
  EXPECT_EQ(tail.as_link().href(), "https://x.example");
}

/// A copy of a frame has no obvious meaning, so the split refuses.
TEST(DocumentEdit, a_split_through_something_that_is_not_a_span_refuses) {
  const Document document = nested_text(
      R"(<draw:frame><draw:text-box><text:p>two</text:p></draw:text-box>)"
      R"(</draw:frame>)");
  const Element inner = run_at(document, 0, 1);
  ASSERT_TRUE(inner);

  EXPECT_THROW(
      document.edit(ops(R"({"op":"splitParagraph","paragraph":)" +
                        id_of(paragraph_at(document, 0)) + R"(,"after":)" +
                        id_of(inner) + R"(,"id":"0:1"})")),
      UnsupportedOperation);
}

namespace {

/// A paragraph under a bold automatic style, two spans sharing an italic
/// automatic style, a span under a named style, and a bare run - the four
/// places a mark lands.
Document styled_text() {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:styles>)"
      R"(<style:style style:name="Emphasis" style:family="text">)"
      R"(<style:text-properties fo:font-style="italic"/></style:style>)"
      R"(</office:styles>)"
      R"(<office:automatic-styles>)"
      R"(<style:style style:name="P1" style:family="paragraph">)"
      R"(<style:text-properties fo:font-weight="bold"/></style:style>)"
      R"(<style:style style:name="T1" style:family="text">)"
      R"(<style:text-properties fo:font-style="italic"/></style:style>)"
      R"(</office:automatic-styles>)"
      R"(<office:body><office:text>)"
      R"(<text:p text:style-name="P1">bold </text:p>)"
      R"(<text:p><text:span text:style-name="T1">one</text:span>)"
      R"(<text:span text:style-name="T1">two</text:span>)"
      R"(<text:span text:style-name="Emphasis">three</text:span> four</text:p>)"
      R"(</office:text></office:body></office:document>)";
  return DecodedFile(
             open_strategy::open_file(std::make_shared<MemoryFile>(source), {},
                                      Logger::null()))
      .as_document_file()
      .document();
}

/// The `from` of a style op over @p style's keys. Replay trusts it, so any
/// value it can parse serves a test that takes nothing back.
std::string from_of(const std::string &style) {
  nlohmann::json from = nlohmann::json::object();
  const nlohmann::json keys = nlohmann::json::parse(style);
  for (const auto &[key, value] : keys.items()) {
    if (key == "highlight" || key == "fill") {
      from[key] = nullptr;
    } else if (key == "color") {
      from[key] = "#000000";
    } else if (key == "size") {
      from[key] = "12pt";
    } else if (key == "align") {
      from[key] = "left";
    } else if (key == "font") {
      from[key] = "Serif";
    } else if (key == "position") {
      from[key] = "normal";
    } else {
      from[key] = false;
    }
  }
  return from.dump();
}

std::string style_op(const Element run, const std::string &style) {
  return R"({"op":"setTextStyle","id":)" + id_of(run) + R"(,"from":)" +
         from_of(style) + R"(,"style":)" + style + "}";
}

} // namespace

TEST(DocumentEdit, a_style_op_on_a_bare_run_gives_it_a_span_of_its_own) {
  const Document document = two_paragraph_text();
  const Element run = run_at(document, 0, 0);
  ASSERT_EQ(run.parent().type(), ElementType::paragraph);

  document.edit(ops(style_op(run, R"({"bold":true})")));

  EXPECT_EQ(run.parent().type(), ElementType::span);
  EXPECT_EQ(run.as_text().style().font_weight, FontWeight::bold);
  EXPECT_EQ(run_at(document, 0, 2).as_text().style().font_weight, std::nullopt);
  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"one two three", "second"}));
}

TEST(DocumentEdit, a_style_op_on_a_run_alone_in_its_span_keeps_the_span) {
  const Document document = styled_text();
  const Element run = run_at(document, 1, 0);
  const Element span = run.parent();
  ASSERT_EQ(span.type(), ElementType::span);

  document.edit(ops(style_op(run, R"({"bold":true})")));

  EXPECT_EQ(run.parent(), span);
  EXPECT_EQ(run.as_text().style().font_weight, FontWeight::bold);
}

TEST(DocumentEdit, a_style_op_copies_a_shared_automatic_style) {
  const Document document = styled_text();
  const Element one = run_at(document, 1, 0);
  const Element two = run_at(document, 1, 1);

  document.edit(ops(style_op(one, R"({"bold":true})")));

  // the copy keeps the italic and the sibling under the old style stays as it
  // was
  EXPECT_EQ(one.as_text().style().font_style, FontStyle::italic);
  EXPECT_EQ(one.as_text().style().font_weight, FontWeight::bold);
  EXPECT_EQ(two.as_text().style().font_style, FontStyle::italic);
  EXPECT_EQ(two.as_text().style().font_weight, std::nullopt);
}

TEST(DocumentEdit, a_style_op_under_a_named_style_inherits_from_it) {
  const Document document = styled_text();
  const Element three = run_at(document, 1, 2);

  document.edit(ops(style_op(three, R"({"bold":true})")));

  EXPECT_EQ(three.as_text().style().font_style, FontStyle::italic);
  EXPECT_EQ(three.as_text().style().font_weight, FontWeight::bold);
}

TEST(DocumentEdit, a_style_turned_off_is_written_over_the_paragraph) {
  const Document document = styled_text();
  const Element run = run_at(document, 0, 0);
  ASSERT_EQ(run.as_text().style().font_weight, FontWeight::bold);

  document.edit(ops(style_op(run, R"({"bold":false})")));

  EXPECT_EQ(run.as_text().style().font_weight, FontWeight::normal);
}

TEST(DocumentEdit, every_property_reaches_the_run) {
  const Document document = two_paragraph_text();
  const Element run = run_at(document, 0, 1);

  document.edit(ops(style_op(
      run,
      R"({"bold":true,"italic":true,"underline":true,"strikethrough":true,)"
      R"("highlight":"#ffff00","color":"#ff0000","size":"14pt"})")));

  const TextStyle style = run.as_text().style();
  EXPECT_EQ(style.font_weight, FontWeight::bold);
  EXPECT_EQ(style.font_style, FontStyle::italic);
  EXPECT_EQ(style.font_underline, true);
  EXPECT_EQ(style.font_line_through, true);
  ASSERT_TRUE(style.background_color.has_value());
  EXPECT_EQ(style.background_color->rgb(), 0xffff00U);
  ASSERT_TRUE(style.font_color.has_value());
  EXPECT_EQ(style.font_color->rgb(), 0xff0000U);
  ASSERT_TRUE(style.font_size.has_value());
  EXPECT_EQ(style.font_size->to_string(), "14pt");
}

TEST(DocumentEdit, a_highlight_of_null_takes_the_highlight_away) {
  const Document document = two_paragraph_text();
  const Element run = run_at(document, 0, 1);

  document.edit(ops(style_op(run, R"({"highlight":"#ffff00"})") + "," +
                    style_op(run, R"({"highlight":null})")));

  EXPECT_EQ(run.as_text().style().background_color, std::nullopt);
}

TEST(DocumentEdit, a_second_style_op_keeps_what_the_first_wrote) {
  const Document document = two_paragraph_text();
  const Element run = run_at(document, 0, 0);

  document.edit(ops(style_op(run, R"({"bold":true})") + "," +
                    style_op(run, R"({"italic":true})")));

  EXPECT_EQ(run.as_text().style().font_weight, FontWeight::bold);
  EXPECT_EQ(run.as_text().style().font_style, FontStyle::italic);
}

TEST(DocumentEdit, a_style_op_on_a_split_run_marks_the_middle_only) {
  const Document document = styled_text();
  const Element run = run_at(document, 1, 0);

  // the browser splits `one` into `o`, `n`, `e` and marks the `n`
  document.edit(
      ops(R"({"op":"deleteText","id":)" + id_of(run) +
          R"(,"offset":1,"text":"ne"},)" + R"({"op":"insertRun","after":)" +
          id_of(run) + R"(,"text":"n","id":"0:1"},)" +
          R"({"op":"insertRun","after":"0:1","text":"e","id":"0:2"},)" +
          R"({"op":"setTextStyle","id":"0:1",)"
          R"("from":{"bold":false},"style":{"bold":true}})"));

  EXPECT_EQ(text_of(paragraph_at(document, 1)), "onetwothree four");
  EXPECT_EQ(run_at(document, 1, 0).as_text().style().font_weight, std::nullopt);
  EXPECT_EQ(run_at(document, 1, 1).as_text().style().font_weight,
            FontWeight::bold);
  EXPECT_EQ(run_at(document, 1, 2).as_text().style().font_weight, std::nullopt);
  // each part sits in a span of its own, all italic from the copied style
  for (const std::uint32_t ordinal : {0U, 1U, 2U}) {
    const Element part = run_at(document, 1, ordinal);
    EXPECT_EQ(part.parent().type(), ElementType::span);
    EXPECT_EQ(part.as_text().style().font_style, FontStyle::italic);
  }
}

TEST(DocumentEdit, a_style_op_survives_a_save) {
  const Document document = styled_text();
  document.edit(ops(style_op(run_at(document, 1, 0), R"({"bold":true})") + "," +
                    style_op(run_at(document, 0, 0), R"({"bold":false})")));

  const Document reloaded =
      DecodedFile(open_strategy::open_file(
                      std::make_shared<MemoryFile>(std::string(
                          document.save_to_memory().memory_data().value())),
                      {}, Logger::null()))
          .as_document_file()
          .document();

  EXPECT_EQ(run_at(reloaded, 1, 0).as_text().style().font_weight,
            FontWeight::bold);
  EXPECT_EQ(run_at(reloaded, 1, 0).as_text().style().font_style,
            FontStyle::italic);
  EXPECT_EQ(run_at(reloaded, 1, 1).as_text().style().font_weight, std::nullopt);
  EXPECT_EQ(run_at(reloaded, 0, 0).as_text().style().font_weight,
            FontWeight::normal);
}

TEST(DocumentEdit, a_style_op_with_an_unknown_property_refuses) {
  const Document document = two_paragraph_text();
  const Element run = run_at(document, 0, 0);

  EXPECT_THROW(document.edit(ops(style_op(run, R"({"blink":true})"))),
               std::invalid_argument);
  EXPECT_THROW(document.edit(ops(style_op(run, R"({"color":"red"})"))),
               std::invalid_argument);
  EXPECT_THROW(document.edit(ops(style_op(run, R"({"size":"large"})"))),
               std::invalid_argument);
  // no fixed size, so no engine can write it
  EXPECT_THROW(document.edit(ops(style_op(run, R"({"size":"2em"})"))),
               std::invalid_argument);
  EXPECT_EQ(run.as_text().style().font_weight, std::nullopt);
}

TEST(DocumentEdit, a_read_only_engine_refuses_a_style_op) {
  const Document document =
      DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(
                                               std::string(R"({\rtf1 hello})")),
                                           {}, Logger::null()))
          .as_document_file()
          .document();
  const Element run = run_at(document, 0, 0);
  ASSERT_TRUE(run);

  EXPECT_THROW(document.edit(ops(style_op(run, R"({"bold":true})"))),
               UnsupportedOperation);
}

TEST(DocumentEdit, a_style_the_handle_does_not_write_refuses) {
  const Document document = two_paragraph_text();
  TextStyle style;
  style.font_shadow = "1pt 1pt";

  EXPECT_THROW(run_at(document, 0, 0).as_text().set_style(style),
               UnsupportedOperation);
}

TEST(DocumentEdit, a_font_and_a_position_reach_the_run) {
  const Document document = two_paragraph_text();
  const Element run = run_at(document, 0, 1);

  document.edit(ops(style_op(run, R"({"font":"Liberation Sans",)"
                                  R"("position":"super"})")));

  EXPECT_EQ(run.as_text().style().font_name, "'Liberation Sans'");
  EXPECT_EQ(run.as_text().style().font_position, FontPosition::super);

  document.edit(ops(style_op(run, R"({"font":"Arial","position":"normal"})")));
  EXPECT_EQ(run.as_text().style().font_name, "Arial");
  EXPECT_EQ(run.as_text().style().font_position, FontPosition::normal);
}

TEST(DocumentEdit, a_position_it_does_not_know_refuses) {
  const Document document = two_paragraph_text();

  EXPECT_THROW(document.edit(ops(style_op(run_at(document, 0, 0),
                                          R"({"position":"middle"})"))),
               std::invalid_argument);
  EXPECT_THROW(
      document.edit(ops(style_op(run_at(document, 0, 0), R"({"font":""})"))),
      std::invalid_argument);
}

namespace {

using Part = std::pair<std::string, std::string>;

Document package_of(const std::vector<Part> &parts) {
  zip::ZipArchive archive;
  for (const auto &[path, content] : parts) {
    archive.insert_file(std::end(archive), RelPath(path),
                        std::make_shared<MemoryFile>(content));
  }
  std::stringstream out;
  archive.save(out);
  return DecodedFile(
             open_strategy::open_file(std::make_shared<MemoryFile>(out.str()),
                                      {}, Logger::null()))
      .as_document_file()
      .document();
}

/// The smallest docx that opens, its body @p paragraphs and one paragraph
/// style `Bold`.
Document docx_of(const std::string &paragraphs) {
  return package_of(
      {{"_rels/.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>)"
        R"(</Relationships>)"},
       {"word/styles.xml",
        R"(<w:styles xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">)"
        R"(<w:style w:type="paragraph" w:styleId="Bold"><w:rPr><w:b/></w:rPr></w:style>)"
        R"(</w:styles>)"},
       {"word/document.xml",
        R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">)"
        R"(<w:body>)" +
            paragraphs + R"(</w:body></w:document>)"}});
}

/// The smallest pptx that opens: one slide, one shape, its text body holding
/// @p paragraphs.
Document pptx_of(const std::string &paragraphs,
                 const std::string &background = "",
                 const std::string &target = "slides/slide1.xml") {
  return package_of(
      {{"[Content_Types].xml",
        R"(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"/>)"},
       {"ppt/presentation.xml",
        R"(<p:presentation xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
        R"(xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">)"
        R"(<p:sldIdLst><p:sldId id="256" r:id="rId1"/></p:sldIdLst></p:presentation>)"},
       {"ppt/_rels/presentation.xml.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide" Target=")" +
            target +
            R"("/>)"
            R"(</Relationships>)"},
       {"ppt/slides/slide1.xml",
        R"(<p:sld xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
        R"(xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main">)"
        R"(<p:cSld>)" +
            background + R"(<p:spTree><p:sp><p:txBody>)" + paragraphs +
            R"(</p:txBody></p:sp></p:spTree></p:cSld></p:sld>)"}});
}

/// The @p ordinal -th element of @p type in @p root, @p root itself counted.
Element nth_of_type(const Element &root, const ElementType type,
                    const std::uint32_t ordinal) {
  std::uint32_t seen = 0;
  const auto walk = [&](this auto &&self, const Element element) -> Element {
    if (element.type() == type && seen++ == ordinal) {
      return element;
    }
    for (const Element child : element.children()) {
      if (const Element found = self(child)) {
        return found;
      }
    }
    return {};
  };
  return walk(root);
}

/// The @p ordinal -th element of @p type anywhere in @p document.
Element nth_of_type(const Document &document, const ElementType type,
                    const std::uint32_t ordinal) {
  return nth_of_type(document.root_element(), type, ordinal);
}

Element nth_run(const Document &document, const std::uint32_t ordinal) {
  return nth_of_type(document, ElementType::text, ordinal);
}

/// The part @p path of @p document saved, empty elements spelt `<x/>`
/// whichever way the writer spells them.
std::string part_of(const Document &document, const std::string &path) {
  const std::shared_ptr<abstract::File> saved = std::make_shared<MemoryFile>(
      std::string(document.save_to_memory().memory_data().value()));
  std::string xml = util::stream::read(*zip::ZipFile(saved)
                                            .archive()
                                            ->as_filesystem()
                                            ->open(AbsPath("/" + path))
                                            ->stream());
  util::string::replace_all(xml, " />", "/>");
  return xml;
}

Document reopened(const Document &document) {
  return DecodedFile(open_strategy::open_file(
                         std::make_shared<MemoryFile>(std::string(
                             document.save_to_memory().memory_data().value())),
                         {}, Logger::null()))
      .as_document_file()
      .document();
}

const std::string docx_paragraphs =
    R"(<w:p><w:r><w:rPr><w:i/></w:rPr><w:t>one</w:t></w:r></w:p>)"
    R"(<w:p><w:pPr><w:pStyle w:val="Bold"/></w:pPr><w:r><w:t>bold</w:t></w:r></w:p>)"
    R"(<w:p><w:r><w:rPr><w:rFonts w:ascii="Arial"/><w:lang w:val="en"/></w:rPr><w:t>ordered</w:t></w:r></w:p>)";

const std::string pptx_paragraphs =
    R"(<a:p><a:r><a:rPr lang="en" i="1"/><a:t>one</a:t></a:r></a:p>)"
    R"(<a:p><a:r><a:t>plain</a:t></a:r></a:p>)";

} // namespace

TEST(DocumentEdit, docx_a_mark_on_a_run_alone_in_its_w_r_writes_into_it) {
  const Document document = docx_of(docx_paragraphs);
  const Element run = nth_run(document, 0);
  const Element holder = run.parent();
  ASSERT_EQ(holder.type(), ElementType::span);

  document.edit(ops(style_op(run, R"({"bold":true})")));

  EXPECT_EQ(run.parent(), holder);
  EXPECT_EQ(run.as_text().style().font_weight, FontWeight::bold);
  EXPECT_EQ(run.as_text().style().font_style, FontStyle::italic);
}

TEST(DocumentEdit, docx_a_mark_on_part_of_a_w_r_cuts_it) {
  const Document document = docx_of(docx_paragraphs);
  const Element run = nth_run(document, 0);

  document.edit(
      ops(R"({"op":"deleteText","id":)" + id_of(run) +
          R"(,"offset":1,"text":"ne"},)" + R"({"op":"insertRun","after":)" +
          id_of(run) + R"(,"text":"n","id":"0:1"},)" +
          R"({"op":"insertRun","after":"0:1","text":"e","id":"0:2"},)" +
          R"({"op":"setTextStyle","id":"0:1",)"
          R"("from":{"bold":false},"style":{"bold":true}})"));

  EXPECT_EQ(text_of(document.root_element()), "oneboldordered");
  EXPECT_EQ(nth_run(document, 0).as_text().style().font_weight, std::nullopt);
  EXPECT_EQ(nth_run(document, 1).as_text().style().font_weight,
            FontWeight::bold);
  EXPECT_EQ(nth_run(document, 2).as_text().style().font_weight, std::nullopt);
  // three `w:r`, each with the italic the one carried
  for (const std::uint32_t ordinal : {0U, 1U, 2U}) {
    const Element part = nth_run(document, ordinal);
    EXPECT_EQ(part.as_text().style().font_style, FontStyle::italic);
    EXPECT_NE(part.parent(), nth_run(document, (ordinal + 1) % 3).parent());
  }
}

TEST(DocumentEdit, docx_off_is_written_over_the_paragraph_style) {
  const Document document = docx_of(docx_paragraphs);
  const Element run = nth_run(document, 1);
  ASSERT_EQ(run.as_text().style().font_weight, FontWeight::bold);

  document.edit(ops(style_op(run, R"({"bold":false})")));

  EXPECT_EQ(run.as_text().style().font_weight, FontWeight::normal);
  EXPECT_NE(part_of(document, "word/document.xml")
                .find(R"(<w:rPr><w:b w:val="0"/><w:bCs w:val="0"/></w:rPr>)"),
            std::string::npos);
}

TEST(DocumentEdit, docx_every_property_reaches_the_run_in_schema_order) {
  const Document document = docx_of(docx_paragraphs);
  const Element run = nth_run(document, 2);

  document.edit(ops(style_op(
      run,
      R"({"bold":true,"italic":true,"underline":true,"strikethrough":true,)"
      R"("highlight":"#ffff00","color":"#ff0000","size":"14pt"})")));

  const TextStyle style = run.as_text().style();
  EXPECT_EQ(style.font_weight, FontWeight::bold);
  EXPECT_EQ(style.font_style, FontStyle::italic);
  EXPECT_EQ(style.font_underline, true);
  EXPECT_EQ(style.font_line_through, true);
  ASSERT_TRUE(style.background_color.has_value());
  EXPECT_EQ(style.background_color->rgb(), 0xffff00U);
  ASSERT_TRUE(style.font_color.has_value());
  EXPECT_EQ(style.font_color->rgb(), 0xff0000U);
  ASSERT_TRUE(style.font_size.has_value());
  EXPECT_EQ(style.font_size->to_string(), "14pt");

  // between the font and the language the file already had, in the order
  // [ECMA-376] 17.3.2.28 gives
  EXPECT_NE(part_of(document, "word/document.xml")
                .find(R"(<w:rPr><w:rFonts w:ascii="Arial"/><w:b/><w:bCs/>)"
                      R"(<w:i/><w:iCs/><w:strike/><w:color w:val="FF0000"/>)"
                      R"(<w:sz w:val="28"/><w:szCs w:val="28"/>)"
                      R"(<w:highlight w:val="yellow"/><w:u w:val="single"/>)"
                      R"(<w:lang w:val="en"/></w:rPr><w:t>ordered</w:t>)"),
            std::string::npos);
}

TEST(DocumentEdit, docx_a_highlight_outside_words_palette_is_a_shading) {
  const Document document = docx_of(docx_paragraphs);
  const Element run = nth_run(document, 1);

  document.edit(ops(style_op(run, R"({"highlight":"#123456"})")));

  ASSERT_TRUE(run.as_text().style().background_color.has_value());
  EXPECT_EQ(run.as_text().style().background_color->rgb(), 0x123456U);
  const std::string shaded = part_of(document, "word/document.xml");
  EXPECT_NE(
      shaded.find(R"(<w:shd w:val="clear" w:color="auto" w:fill="123456"/>)"),
      std::string::npos);
  EXPECT_EQ(shaded.find("w:highlight"), std::string::npos);

  document.edit(ops(style_op(run, R"({"highlight":null})")));

  EXPECT_EQ(run.as_text().style().background_color, std::nullopt);
  const std::string cleared = part_of(document, "word/document.xml");
  EXPECT_NE(cleared.find(R"(<w:highlight w:val="none"/>)"), std::string::npos);
  EXPECT_EQ(cleared.find("w:shd"), std::string::npos);
}

TEST(DocumentEdit, docx_a_mark_survives_a_save) {
  const Document document = docx_of(docx_paragraphs);
  document.edit(ops(style_op(nth_run(document, 0), R"({"bold":true})") + "," +
                    style_op(nth_run(document, 1), R"({"bold":false})")));

  const Document saved = reopened(document);

  EXPECT_EQ(nth_run(saved, 0).as_text().style().font_weight, FontWeight::bold);
  EXPECT_EQ(nth_run(saved, 0).as_text().style().font_style, FontStyle::italic);
  EXPECT_EQ(nth_run(saved, 1).as_text().style().font_weight,
            FontWeight::normal);
}

TEST(DocumentEdit, docx_text_typed_into_an_empty_paragraph_gets_a_w_r) {
  const Document document = docx_of(R"(<w:p/>)");
  const Element paragraph = nth_of_type(document, ElementType::paragraph, 0);

  document.edit(ops(R"({"op":"insertRun","parent":)" + id_of(paragraph) +
                    R"(,"text":"typed","id":"0:1"},)" +
                    R"({"op":"setTextStyle","id":"0:1",)"
                    R"("from":{"bold":false},"style":{"bold":true}})"));

  EXPECT_NE(part_of(document, "word/document.xml")
                .find(R"(<w:p><w:r><w:rPr><w:b/><w:bCs/></w:rPr>)"
                      R"(<w:t>typed</w:t></w:r></w:p>)"),
            std::string::npos);
  const Document saved = reopened(document);
  EXPECT_EQ(nth_run(saved, 0).as_text().content(), "typed");
}

TEST(DocumentEdit, pptx_text_typed_into_an_empty_paragraph_gets_an_a_r) {
  const Document document = pptx_of(R"(<a:p><a:endParaRPr lang="en"/></a:p>)");
  const Element paragraph = nth_of_type(document, ElementType::paragraph, 0);

  document.edit(ops(R"({"op":"insertRun","parent":)" + id_of(paragraph) +
                    R"(,"text":"typed","id":"0:1"},)" +
                    R"({"op":"setTextStyle","id":"0:1",)"
                    R"("from":{"bold":false},"style":{"bold":true}})"));

  EXPECT_NE(
      part_of(document, "ppt/slides/slide1.xml")
          .find(R"(<a:p><a:r><a:rPr lang="en" b="1"/><a:t>typed</a:t></a:r>)"
                R"(<a:endParaRPr lang="en"/></a:p>)"),
      std::string::npos);
}

TEST(DocumentEdit, docx_text_typed_into_a_paragraph_takes_the_marks_style) {
  const Document document = docx_of(
      R"(<w:p><w:pPr><w:rPr><w:ins w:id="1" w:author="a"/><w:b/></w:rPr></w:pPr></w:p>)");
  const Element paragraph = nth_of_type(document, ElementType::paragraph, 0);

  document.edit(ops(R"({"op":"insertRun","parent":)" + id_of(paragraph) +
                    R"(,"text":"typed","id":"0:1"})"));

  EXPECT_EQ(nth_run(document, 0).as_text().style().font_weight,
            FontWeight::bold);
  EXPECT_NE(part_of(document, "word/document.xml")
                .find(R"(<w:r><w:rPr><w:b/></w:rPr><w:t>typed</w:t></w:r>)"),
            std::string::npos);
}

TEST(DocumentEdit, pptx_text_typed_into_a_paragraph_takes_the_marks_style) {
  const Document document =
      pptx_of(R"(<a:p><a:endParaRPr lang="en" sz="4000"/></a:p>)");
  const Element paragraph = nth_of_type(document, ElementType::paragraph, 0);

  document.edit(ops(R"({"op":"insertRun","parent":)" + id_of(paragraph) +
                    R"(,"text":"typed","id":"0:1"})"));

  const TextStyle style = nth_run(document, 0).as_text().style();
  ASSERT_TRUE(style.font_size.has_value());
  EXPECT_EQ(style.font_size->to_string(), "40pt");
}

TEST(DocumentEdit, pptx_a_mark_writes_the_attributes_of_a_rPr) {
  const Document document = pptx_of(pptx_paragraphs);
  const Element run = nth_run(document, 0);

  document.edit(ops(style_op(
      run,
      R"({"bold":true,"underline":true,"strikethrough":true,"size":"20pt"})")));

  const TextStyle style = run.as_text().style();
  EXPECT_EQ(style.font_weight, FontWeight::bold);
  EXPECT_EQ(style.font_style, FontStyle::italic);
  EXPECT_EQ(style.font_underline, true);
  EXPECT_EQ(style.font_line_through, true);
  ASSERT_TRUE(style.font_size.has_value());
  EXPECT_EQ(style.font_size->to_string(), "20pt");
  EXPECT_NE(part_of(document, "ppt/slides/slide1.xml")
                .find(R"(<a:rPr lang="en" i="1" b="1" u="sng" )"
                      R"(strike="sngStrike" sz="2000"/><a:t>one</a:t>)"),
            std::string::npos);
}

TEST(DocumentEdit, pptx_a_run_without_rPr_gets_one_ahead_of_its_text) {
  const Document document = pptx_of(pptx_paragraphs);
  const Element run = nth_run(document, 1);

  document.edit(
      ops(style_op(run, R"({"color":"#ff0000","highlight":"#00ff00"})")));

  ASSERT_TRUE(run.as_text().style().font_color.has_value());
  EXPECT_EQ(run.as_text().style().font_color->rgb(), 0xff0000U);
  ASSERT_TRUE(run.as_text().style().background_color.has_value());
  EXPECT_EQ(run.as_text().style().background_color->rgb(), 0x00ff00U);
  EXPECT_NE(part_of(document, "ppt/slides/slide1.xml")
                .find(R"(<a:r><a:rPr><a:solidFill><a:srgbClr val="FF0000"/>)"
                      R"(</a:solidFill><a:highlight><a:srgbClr val="00FF00"/>)"
                      R"(</a:highlight></a:rPr><a:t>plain</a:t></a:r>)"),
            std::string::npos);
}

TEST(DocumentEdit, pptx_a_highlight_taken_away_leaves_no_element) {
  const Document document = pptx_of(pptx_paragraphs);
  const Element run = nth_run(document, 0);

  document.edit(ops(style_op(run, R"({"highlight":"#00ff00"})") + "," +
                    style_op(run, R"({"highlight":null})")));

  EXPECT_EQ(run.as_text().style().background_color, std::nullopt);
  EXPECT_EQ(part_of(document, "ppt/slides/slide1.xml").find("a:highlight"),
            std::string::npos);
}

TEST(DocumentEdit, pptx_a_mark_on_part_of_an_a_r_cuts_it) {
  const Document document = pptx_of(pptx_paragraphs);
  const Element run = nth_run(document, 0);

  document.edit(
      ops(R"({"op":"deleteText","id":)" + id_of(run) +
          R"(,"offset":1,"text":"ne"},)" + R"({"op":"insertRun","after":)" +
          id_of(run) + R"(,"text":"n","id":"0:1"},)" +
          R"({"op":"insertRun","after":"0:1","text":"e","id":"0:2"},)" +
          R"({"op":"setTextStyle","id":"0:1",)"
          R"("from":{"bold":false},"style":{"bold":true}})"));

  EXPECT_EQ(text_of(document.root_element()), "oneplain");
  EXPECT_EQ(nth_run(document, 0).as_text().style().font_weight, std::nullopt);
  EXPECT_EQ(nth_run(document, 1).as_text().style().font_weight,
            FontWeight::bold);
  EXPECT_EQ(nth_run(document, 2).as_text().style().font_weight, std::nullopt);
  for (const std::uint32_t ordinal : {0U, 1U, 2U}) {
    EXPECT_EQ(nth_run(document, ordinal).as_text().style().font_style,
              FontStyle::italic);
  }
}

TEST(DocumentEdit, pptx_a_mark_survives_a_save) {
  const Document document = pptx_of(pptx_paragraphs);
  document.edit(ops(style_op(nth_run(document, 0), R"({"bold":true})") + "," +
                    style_op(nth_run(document, 1), R"({"italic":true})")));

  const Document saved = reopened(document);

  EXPECT_EQ(nth_run(saved, 0).as_text().style().font_weight, FontWeight::bold);
  EXPECT_EQ(nth_run(saved, 1).as_text().style().font_style, FontStyle::italic);
}

TEST(DocumentEdit, a_paragraph_edit_refuses_another_documents_element) {
  const Document document = two_paragraph_text();
  const Document other = two_paragraph_text();
  const Paragraph paragraph = paragraph_at(other, 0).as_paragraph();
  ASSERT_TRUE(paragraph);

  EXPECT_THROW(document.merge_paragraph_with_next(paragraph),
               std::invalid_argument);
  EXPECT_THROW((void)document.insert_paragraph_after(paragraph),
               std::invalid_argument);
  EXPECT_THROW((void)document.split_paragraph(paragraph, Element()),
               std::invalid_argument);
}

/// The paragraph Enter just made holds no run to sit beside, so the operation
/// names the paragraph itself.
TEST(DocumentEdit, a_run_is_appended_into_a_paragraph_that_holds_none) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"insertParagraph","after":)" +
                    id_of(paragraph_at(document, 0)) + R"(,"id":"0:1"},)" +
                    R"({"op":"insertRun","parent":"0:1","text":"typed",)"
                    R"("id":"0:2"})"));

  EXPECT_EQ(paragraph_texts(document),
            (std::vector<std::string>{"one two three", "typed", "second"}));
}

TEST(DocumentEdit, an_insert_naming_a_parent_and_a_run_to_sit_beside_refuses) {
  const Document document = two_paragraph_text();

  EXPECT_THROW(
      document.edit(ops(R"({"op":"insertRun","parent":)" +
                        id_of(paragraph_at(document, 0)) + R"(,"after":)" +
                        id_of(run_at(document, 0, 0)) +
                        R"(,"text":"x","id":"0:1"})")),
      std::invalid_argument);
}

namespace {

Document flat_text(const std::string &automatic_styles,
                   const std::string &body) {
  return DecodedFile(
             open_strategy::open_file(
                 std::make_shared<MemoryFile>(
                     R"(<?xml version="1.0" encoding="UTF-8"?>)"
                     R"(<office:document office:mimetype=")"
                     R"(application/vnd.oasis.opendocument.text">)"
                     "<office:automatic-styles>" +
                     automatic_styles +
                     "</office:automatic-styles><office:body><office:text>" +
                     body + "</office:text></office:body></office:document>"),
                 {}, Logger::null()))
      .as_document_file()
      .document();
}

/// Two paragraphs sharing an automatic style with a margin, one under a named
/// centered style, and a bare one.
Document aligned_text() {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:styles>)"
      R"(<style:style style:name="Centered" style:family="paragraph">)"
      R"(<style:paragraph-properties fo:text-align="center"/></style:style>)"
      R"(</office:styles>)"
      R"(<office:automatic-styles>)"
      R"(<style:style style:name="P1" style:family="paragraph">)"
      R"(<style:paragraph-properties fo:margin-left="1in"/></style:style>)"
      R"(</office:automatic-styles>)"
      R"(<office:body><office:text>)"
      R"(<text:p text:style-name="P1">one</text:p>)"
      R"(<text:p text:style-name="P1">two</text:p>)"
      R"(<text:p text:style-name="Centered">three</text:p>)"
      R"(<text:p>four</text:p>)"
      R"(</office:text></office:body></office:document>)";
  return DecodedFile(
             open_strategy::open_file(std::make_shared<MemoryFile>(source), {},
                                      Logger::null()))
      .as_document_file()
      .document();
}

std::string align_op(const Element paragraph, const std::string &align) {
  return R"({"op":"setParagraphStyle","id":)" + id_of(paragraph) +
         R"(,"from":{"align":"left"},"style":{"align":")" + align + R"("}})";
}

std::string indent_op(const Element paragraph, const std::string &indent) {
  return R"({"op":"setParagraphStyle","id":)" + id_of(paragraph) +
         R"(,"from":{"indent":"0cm"},"style":{"indent":")" + indent + R"("}})";
}

/// The left margin in inches.
std::optional<double> indent_of(const Element paragraph) {
  const std::optional<Measure> left =
      paragraph.as_paragraph().style().margin.left;
  return left.has_value() ? std::optional(left->magnitude_in(KnownUnit::inch))
                          : std::nullopt;
}

std::optional<TextAlign> align_of(const Element paragraph) {
  return paragraph.as_paragraph().style().text_align;
}

Element nth_paragraph(const Document &document, const std::uint32_t ordinal) {
  return nth_of_type(document, ElementType::paragraph, ordinal);
}

} // namespace

TEST(DocumentEdit, an_align_op_on_a_bare_paragraph_gives_it_a_style) {
  const Document document = aligned_text();
  const Element paragraph = paragraph_at(document, 3);
  ASSERT_EQ(align_of(paragraph), std::nullopt);

  document.edit(ops(align_op(paragraph, "right")));

  EXPECT_EQ(align_of(paragraph), TextAlign::right);
}

TEST(DocumentEdit, an_align_op_copies_a_shared_automatic_style) {
  const Document document = aligned_text();
  const Element one = paragraph_at(document, 0);
  const Element two = paragraph_at(document, 1);

  document.edit(ops(align_op(one, "justify")));

  EXPECT_EQ(align_of(one), TextAlign::justify);
  ASSERT_TRUE(one.as_paragraph().style().margin.left.has_value());
  EXPECT_EQ(one.as_paragraph().style().margin.left->to_string(), "1in");
  EXPECT_EQ(align_of(two), std::nullopt);
}

TEST(DocumentEdit, an_align_op_under_a_named_style_overrides_it) {
  const Document document = aligned_text();
  const Element three = paragraph_at(document, 2);
  ASSERT_EQ(align_of(three), TextAlign::center);

  document.edit(ops(align_op(three, "left")));

  EXPECT_EQ(align_of(three), TextAlign::left);
}

TEST(DocumentEdit, two_paragraphs_aligned_alike_share_one_style) {
  const Document document = aligned_text();

  document.edit(ops(align_op(paragraph_at(document, 0), "center") + "," +
                    align_op(paragraph_at(document, 1), "center")));

  // one for the named style, one for the two paragraphs
  const std::string content(document.save_to_memory().memory_data().value());
  const std::string center = R"(fo:text-align="center")";
  std::size_t count = 0;
  for (std::size_t at = content.find(center); at != std::string::npos;
       at = content.find(center, at + 1)) {
    ++count;
  }
  EXPECT_EQ(count, 2U);
}

TEST(DocumentEdit, an_align_op_survives_a_save) {
  const Document document = aligned_text();
  document.edit(ops(align_op(paragraph_at(document, 0), "center") + "," +
                    align_op(paragraph_at(document, 3), "right")));

  const Document saved = reopened(document);

  EXPECT_EQ(align_of(paragraph_at(saved, 0)), TextAlign::center);
  EXPECT_EQ(align_of(paragraph_at(saved, 1)), std::nullopt);
  EXPECT_EQ(align_of(paragraph_at(saved, 3)), TextAlign::right);
}

TEST(DocumentEdit, an_align_op_with_an_unknown_value_refuses) {
  const Document document = aligned_text();
  const Element paragraph = paragraph_at(document, 3);

  EXPECT_THROW(document.edit(ops(align_op(paragraph, "middle"))),
               std::invalid_argument);
  EXPECT_THROW(document.edit(ops(
                   R"({"op":"setParagraphStyle","id":)" + id_of(paragraph) +
                   R"(,"from":{"spacing":"0in"},"style":{"spacing":"1in"}})")),
               std::invalid_argument);
  EXPECT_THROW(document.edit(ops(align_op(run_at(document, 3, 0), "left"))),
               std::invalid_argument);
  EXPECT_EQ(align_of(paragraph), std::nullopt);
}

TEST(DocumentEdit, an_indent_op_survives_a_save) {
  for (const Document &document :
       {aligned_text(), docx_of(docx_paragraphs), pptx_of(pptx_paragraphs)}) {
    const Element one = nth_paragraph(document, 0);
    const std::optional<TextAlign> align = align_of(one);
    const std::optional<double> other = indent_of(nth_paragraph(document, 1));

    document.edit(ops(indent_op(one, "1.27cm")));

    const Document saved = reopened(document);
    EXPECT_NEAR(indent_of(nth_paragraph(saved, 0)).value(), 0.5, 1e-3);
    EXPECT_EQ(align_of(nth_paragraph(saved, 0)), align);
    EXPECT_EQ(indent_of(nth_paragraph(saved, 1)), other);
  }
}

TEST(DocumentEdit, a_first_line_indent_survives_a_save) {
  for (const Document &document : {aligned_text(), docx_of(docx_paragraphs)}) {
    ParagraphStyle style;
    style.margin.left = Measure("3cm");
    style.text_indent = Measure("-1cm");
    nth_paragraph(document, 0).as_paragraph().set_style(style);
    const Document saved = reopened(document);
    EXPECT_NEAR(indent_of(nth_paragraph(saved, 0)).value(), 3 / 2.54, 1e-3);
    if (document.file_type() == FileType::office_open_xml_document) {
      // the reader does not know it
      EXPECT_NE(part_of(document, "word/document.xml")
                    .find(R"(<w:ind w:left="1701" w:hanging="567")"),
                std::string::npos);
      continue;
    }
    EXPECT_NEAR(nth_paragraph(saved, 0)
                    .as_paragraph()
                    .style()
                    .text_indent->magnitude_in(KnownUnit::centimetre),
                -1, 1e-3);
  }
}

TEST(DocumentEdit, an_own_indent_goes_away) {
  for (const Document &document : {aligned_text(), docx_of(docx_paragraphs)}) {
    const Paragraph one = nth_paragraph(document, 0).as_paragraph();
    ParagraphStyle style;
    style.margin.left = Measure("3cm");
    style.text_indent = Measure("1cm");
    one.set_style(style);

    // a list leaves it as it is
    one.set_list(ParagraphList(ListType::ordered, 0));
    EXPECT_NEAR(indent_of(one).value(), 3 / 2.54, 1e-3);

    one.remove_text_indent();
    EXPECT_FALSE(one.style().text_indent.has_value());
    EXPECT_NEAR(indent_of(one).value(), 3 / 2.54, 1e-3);
    one.remove_indent();
    EXPECT_FALSE(one.style().margin.left.has_value());
    if (document.file_type() == FileType::office_open_xml_document) {
      EXPECT_EQ(part_of(document, "word/document.xml").find("<w:ind"),
                std::string::npos);
    }
    EXPECT_NO_THROW(one.remove_indent());
  }
}

TEST(DocumentEdit, a_new_list_is_moved_in_by_the_indent_stated) {
  for (const Document &document : {aligned_text(), docx_of(docx_paragraphs)}) {
    const Paragraph one = nth_paragraph(document, 0).as_paragraph();
    const Paragraph two = nth_paragraph(document, 1).as_paragraph();
    const auto shift = [](const Element &item) {
      const ListDefinition definition =
          item.parent().parent().as_list().definition().value();
      return definition.has_indent()
                 ? definition.indent().magnitude_in(KnownUnit::centimetre)
                 : 0;
    };
    const ParagraphList ordered(ListType::ordered, 0);

    one.set_list(ordered.with_indent(Measure("3cm")));
    // one that joins leaves the list where it is
    two.set_list(ordered.with_indent(Measure("5cm")));
    EXPECT_NEAR(shift(one), 3, 2e-3);
    EXPECT_EQ(one.parent().parent(), two.parent().parent());
    EXPECT_NEAR(shift(nth_paragraph(reopened(document), 0)), 3, 2e-3);

    one.remove_list();
    two.remove_list();
    one.set_list(ordered);
    EXPECT_EQ(shift(one), 0);
    EXPECT_THROW(two.set_list(ordered.with_indent(Measure("10%"))),
                 std::invalid_argument);
  }
}

TEST(DocumentEdit, a_line_moves_with_the_indent_of_its_paragraph) {
  for (const Document &document : {aligned_text(), docx_of(docx_paragraphs)}) {
    const Paragraph one = nth_paragraph(document, 0).as_paragraph();
    const Frame line =
        document.insert_stroke(one, std::vector<double>{72, 0, 144, 9},
                               Color(255, 0, 0), Measure("2pt"));
    const auto x = [&line] { return line.x()->magnitude_in(KnownUnit::inch); };
    ParagraphStyle style;
    style.margin.left = Measure("3cm");
    one.set_style(style);
    EXPECT_NEAR(x(), 1, 2e-3);
    ParagraphStyle hanging;
    hanging.text_indent = Measure("-1cm");
    one.set_style(hanging);
    EXPECT_NEAR(x(), 1, 2e-3);
    one.remove_text_indent();
    EXPECT_NEAR(x(), 1, 2e-3);
    one.remove_indent();
    EXPECT_NEAR(x(), 1, 2e-3);
    one.set_list(
        ParagraphList(ListType::ordered, 0).with_indent(Measure("3cm")));
    EXPECT_NEAR(x(), 1, 2e-3);
    one.remove_list();
    EXPECT_NEAR(x(), 1, 2e-3);
  }
}

TEST(DocumentEdit, docx_a_first_line_indent_comes_back_from_a_list) {
  for (const std::string indent :
       {R"(<w:ind w:left="720" w:firstLine="567"/>)",
        R"(<w:ind w:left="720" w:hanging="360"/>)",
        R"(<w:ind w:left="720" w:firstLine="0"/>)"}) {
    const Document document = docx_of(
        "<w:p><w:pPr>" + indent + "</w:pPr><w:r><w:t>one</w:t></w:r></w:p>");
    const ElementIdentifier id = nth_paragraph(document, 0).identifier();
    const nlohmann::json style = {
        {"op", "setParagraphStyle"},
        {"id", id},
        {"from", {{"indent", "1.27cm"}, {"firstLine", nullptr}}},
        {"style", {{"indent", nullptr}, {"firstLine", nullptr}}}};
    const nlohmann::json list = {
        {"op", "setParagraphList"},
        {"id", id},
        {"from", nullptr},
        {"list", {{"type", "unordered"}, {"level", 0}, {"indent", "1.27cm"}}}};
    EditReplay replay(document);

    const nlohmann::json result =
        replay.apply({{"version", 3}, {"ops", {style, list}}});
    EXPECT_EQ(part_of(document, "word/document.xml").find("<w:ind"),
              std::string::npos);
    std::ignore = replay.apply({{"version", 3}, {"ops", result.at("inverse")}});
    EXPECT_NE(part_of(document, "word/document.xml").find(indent),
              std::string::npos);

    EXPECT_THROW(
        std::ignore = replay.apply(
            {{"version", 3}, {"ops", {style, list, {{"op", "unknown"}}}}}),
        std::invalid_argument);
    EXPECT_NE(part_of(document, "word/document.xml").find(indent),
              std::string::npos);
  }
}

TEST(DocumentEdit, docx_a_page_is_told_the_first_line_it_does_not_show) {
  const Document document =
      docx_of(R"(<w:p><w:pPr><w:ind w:firstLine="720"/></w:pPr></w:p><w:p/>)");
  const auto page = [&document](const bool editable) {
    HtmlConfig config;
    config.editable = editable;
    std::ostringstream out;
    html::translate(document, config, Logger::null())
        .list_views()
        .back()
        .write_html(out);
    return out.str();
  };
  const std::string stated = R"(data-odr-first-line="0.5in")";
  const std::string edited = page(true);
  EXPECT_NE(edited.find(stated), std::string::npos);
  EXPECT_EQ(edited.find(stated), edited.rfind(R"(data-odr-first-line=")"));
  EXPECT_EQ(page(false).find(stated), std::string::npos);
}

TEST(DocumentEdit, pptx_an_item_taken_out_goes_back) {
  const Document document = pptx_of(pptx_paragraphs);
  const Paragraph one = nth_paragraph(document, 0).as_paragraph();
  one.set_list(ParagraphList(ListType::unordered, 0));
  const std::optional<Measure> hang = one.style().text_indent;
  ASSERT_LT(hang->magnitude(), 0);
  EditReplay replay(document);

  const nlohmann::json result = replay.apply(
      {{"version", 3},
       {"ops",
        nlohmann::json::array({{{"op", "setParagraphList"},
                                {"id", one.identifier()},
                                {"from", {{"type", "unordered"}, {"level", 0}}},
                                {"list", nullptr}}})}});
  std::ignore = replay.apply({{"version", 3}, {"ops", result.at("inverse")}});

  EXPECT_TRUE(one.list().has_value());
  EXPECT_EQ(one.style().text_indent, hang);
}

TEST(DocumentEdit, pptx_an_own_indent_goes_away) {
  const Document document = pptx_of(pptx_paragraphs);
  const Paragraph one = nth_paragraph(document, 0).as_paragraph();
  const std::optional<double> before = indent_of(one);
  ParagraphStyle style;
  style.margin.left = Measure("3cm");
  style.text_indent = Measure("1cm");
  one.set_style(style);
  one.remove_indent();
  EXPECT_EQ(indent_of(one), before);
  EXPECT_TRUE(one.style().text_indent.has_value());
  one.remove_text_indent();
  EXPECT_EQ(part_of(document, "ppt/slides/slide1.xml").find("indent="),
            std::string::npos);
  EXPECT_THROW(
      one.set_list(
          ParagraphList(ListType::ordered, 0).with_indent(Measure("3cm"))),
      UnsupportedOperation);
}

TEST(DocumentEdit, odt_an_indent_goes_from_the_margin_of_every_side) {
  const Document document = flat_text(
      R"(<style:style style:name="P1" style:family="paragraph">)"
      R"(<style:paragraph-properties fo:margin="1in" fo:margin-top="2in"/>)"
      R"(</style:style>)",
      R"(<text:p text:style-name="P1">one</text:p>)"
      R"(<text:p text:style-name="P1">two</text:p>)");
  const Paragraph one = nth_paragraph(document, 0).as_paragraph();
  one.remove_indent();

  const DirectionalStyle<Measure> margin = one.style().margin;
  EXPECT_FALSE(margin.left.has_value());
  EXPECT_EQ(margin.right->to_string(), "1in");
  EXPECT_EQ(margin.top->to_string(), "2in");
  EXPECT_EQ(margin.bottom->to_string(), "1in");
  EXPECT_NEAR(indent_of(nth_paragraph(document, 1)).value(), 1, 1e-3);
}

TEST(DocumentEdit, an_indent_op_without_a_fixed_length_refuses) {
  const Document document = aligned_text();
  const Element paragraph = paragraph_at(document, 3);

  EXPECT_THROW(document.edit(ops(indent_op(paragraph, "10%"))),
               std::invalid_argument);
  EXPECT_EQ(indent_of(paragraph), std::nullopt);
}

TEST(DocumentEdit, docx_an_indent_op_replaces_what_would_win_over_it) {
  const Document document = docx_of(
      R"(<w:p><w:pPr><w:ind w:start="720" w:leftChars="100" w:hanging="360"/>)"
      R"(<w:jc w:val="right"/></w:pPr><w:r><w:t>one</w:t></w:r></w:p>)");

  document.edit(ops(indent_op(nth_paragraph(document, 0), "1in")));

  EXPECT_NE(part_of(document, "word/document.xml")
                .find(R"(<w:ind w:hanging="360" w:left="1440"/><w:jc)"),
            std::string::npos);
}

TEST(DocumentEdit, pptx_an_indent_out_of_range_refuses) {
  const Document document = pptx_of(pptx_paragraphs);

  EXPECT_THROW(
      document.edit(ops(indent_op(nth_paragraph(document, 0), "-1in"))),
      std::invalid_argument);
}

TEST(DocumentEdit, a_read_only_engine_refuses_an_align_op) {
  const Document document =
      DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(
                                               std::string(R"({\rtf1 hello})")),
                                           {}, Logger::null()))
          .as_document_file()
          .document();
  const Element paragraph = nth_paragraph(document, 0);
  ASSERT_TRUE(paragraph);

  EXPECT_THROW(document.edit(ops(align_op(paragraph, "center"))),
               UnsupportedOperation);
}

TEST(DocumentEdit, a_paragraph_style_the_handle_does_not_write_refuses) {
  const Document document = aligned_text();
  ParagraphStyle style;
  style.text_align = TextAlign::center;
  style.line_height = Measure("12pt");

  EXPECT_THROW(paragraph_at(document, 3).as_paragraph().set_style(style),
               UnsupportedOperation);
  EXPECT_EQ(align_of(paragraph_at(document, 3)), std::nullopt);
}

TEST(DocumentEdit, a_stroke_on_a_page_survives_a_save) {
  const std::vector<double> points{72, 72, 144, 108, 100, 90};
  for (const Document &document :
       {create_document(FileType::office_open_xml_presentation),
        create_document(FileType::opendocument_presentation),
        create_document(FileType::opendocument_graphics)}) {
    const bool slides = document.document_type() == DocumentType::presentation;
    const Element page = document.root_element().first_child();
    const auto insert = [&](const std::span<const double> stroke) {
      return slides
                 ? document.as_presentation().insert_stroke(
                       page, stroke, Color(0x12, 0x34, 0x56), Measure("2pt"))
                 : document.as_drawing().insert_stroke(
                       page, stroke, Color(0x12, 0x34, 0x56), Measure("2pt"));
    };
    std::ignore = insert(points);
    std::ignore = insert(std::span(points).first(2));

    const Document saved = reopened(document);
    std::vector<Frame> strokes;
    for (const Element child : saved.root_element().first_child().children()) {
      if (child.as_frame().shape_type() == ShapeType::custom) {
        strokes.push_back(child.as_frame());
      }
    }
    ASSERT_EQ(strokes.size(), 2U);
    const Frame &line = strokes[0];
    EXPECT_NEAR(line.x()->magnitude_in(KnownUnit::inch), 1, 1e-3);
    EXPECT_NEAR(line.y()->magnitude_in(KnownUnit::inch), 1, 1e-3);
    EXPECT_NEAR(line.width()->magnitude_in(KnownUnit::inch), 1, 1e-3);
    EXPECT_NEAR(line.height()->magnitude_in(KnownUnit::inch), 0.5, 1e-3);
    EXPECT_EQ(line.style().stroke_color->rgb(), 0x123456U);
    EXPECT_NEAR(line.style().stroke_width->magnitude_in(KnownUnit::point), 2,
                1e-3);
    EXPECT_EQ(line.style().stroke_cap, LineCap::round);
    EXPECT_EQ(line.style().fill_color.value_or(Color(0, 0, 0, 0)).alpha, 0);
    ASSERT_TRUE(line.path().has_value());
    EXPECT_EQ(std::ranges::count(line.path()->data, 'L'), 2);
    ASSERT_TRUE(strokes[1].path().has_value());
    EXPECT_GT(strokes[1].path()->width, 0);
  }
}

TEST(DocumentEdit, a_stroke_on_a_sheet_survives_a_save) {
  const std::string stroke =
      R"("points":[72,72,144,108],"color":"#123456","width":"2pt"})";
  for (const FileType type : {FileType::opendocument_spreadsheet,
                              FileType::office_open_xml_workbook}) {
    const Document document = create_document(type);
    // a sheet of the file, and one that has no part in it yet
    document.edit(
        ops(R"({"op":"insertSheet","index":1,"name":"New"},)"
            R"({"op":"insertStroke","sheet":0,"id":"0:1",)" +
            stroke + R"(,{"op":"insertStroke","sheet":1,"id":"0:2",)" + stroke +
            R"(,{"op":"insertStroke","sheet":1,"id":"0:3",)" + stroke +
            R"(,{"op":"removeElement","id":"0:2"})"));

    const Document saved = reopened(document);
    for (const Element sheet : saved.root_element().children()) {
      const ElementRange shapes = sheet.as_sheet().shapes();
      ASSERT_EQ(std::distance(shapes.begin(), shapes.end()), 1);
      const Frame line = (*shapes.begin()).as_frame();
      EXPECT_EQ(line.shape_type(), ShapeType::custom);
      EXPECT_NEAR(line.x()->magnitude_in(KnownUnit::inch), 1, 1e-3);
      EXPECT_NEAR(line.height()->magnitude_in(KnownUnit::inch), 0.5, 1e-3);
      EXPECT_EQ(line.style().stroke_color->rgb(), 0x123456U);
      EXPECT_EQ(line.style().stroke_cap, LineCap::round);
    }

    // one the file holds goes and comes back between its neighbours
    const Sheet sheet = saved.root_element().first_child().as_sheet();
    const Element held = *sheet.shapes().begin();
    saved.edit(ops(R"({"op":"insertStroke","sheet":0,"id":"0:1",)" + stroke +
                   R"(,{"op":"removeElement","id":)" + id_of(held) + "}"));
    EXPECT_NE(*sheet.shapes().begin(), held);
    const Document without = reopened(saved);
    const ElementRange left =
        without.root_element().first_child().as_sheet().shapes();
    EXPECT_EQ(std::distance(left.begin(), left.end()), 1);
    saved.edit(ops(R"({"op":"restoreElement","id":)" + id_of(held) + "}"));
    EXPECT_EQ(*sheet.shapes().begin(), held);
  }
}

TEST(DocumentEdit, a_stroke_in_a_text_survives_a_save) {
  for (const FileType type :
       {FileType::opendocument_text, FileType::office_open_xml_document}) {
    const Document document = create_document(type);
    const Paragraph paragraph =
        nth_of_type(document, ElementType::paragraph, 0).as_paragraph();
    ParagraphStyle style;
    style.margin.left = Measure("2cm");
    paragraph.set_style(style);
    std::ignore = document.append_text(paragraph, "text");
    document.edit(ops(R"({"op":"insertStroke","id":"0:1","paragraph":)" +
                      id_of(paragraph) +
                      R"(,"points":[72,-36,144,0],"color":"#123456",)"
                      R"("width":"2pt"},{"op":"insertStroke","id":"0:2",)"
                      R"("paragraph":)" +
                      id_of(paragraph) +
                      R"(,"points":[1,1],"color":"#123456","width":"2pt"},)"
                      R"({"op":"removeElement","id":"0:2"})"));

    const Document saved = reopened(document);
    EXPECT_EQ(text_of(saved.root_element()), "text");
    const Frame line = nth_of_type(saved, ElementType::frame, 0).as_frame();
    ASSERT_TRUE(line);
    EXPECT_EQ(line.anchor_type(), AnchorType::at_paragraph);
    EXPECT_EQ(line.shape_type(), ShapeType::custom);
    // from the text, not from the column it is indented in
    EXPECT_NEAR(line.x()->magnitude_in(KnownUnit::inch), 1, 1e-3);
    EXPECT_NEAR(line.y()->magnitude_in(KnownUnit::inch), -0.5, 1e-3);
    EXPECT_NEAR(line.width()->magnitude_in(KnownUnit::inch), 1, 1e-3);
    EXPECT_EQ(line.style().stroke_color->rgb(), 0x123456U);
    EXPECT_EQ(line.style().stroke_cap, LineCap::round);

    saved.remove(line);
    EXPECT_FALSE(nth_of_type(reopened(saved), ElementType::frame, 0));
  }
}

TEST(DocumentEdit, a_later_stroke_of_a_paragraph_lies_over_the_earlier) {
  for (const FileType type :
       {FileType::opendocument_text, FileType::office_open_xml_document}) {
    const Document document = create_document(type);
    const Paragraph paragraph =
        nth_of_type(document, ElementType::paragraph, 0).as_paragraph();
    std::ignore = document.append_text(paragraph, "text");
    for (const Color &color :
         {Color(255, 0, 0), Color(0, 255, 0), Color(0, 0, 255)}) {
      std::ignore = document.insert_stroke(
          paragraph, std::vector<double>{1, 1, 9, 9}, color, Measure("2pt"));
    }

    const Document saved = reopened(document);
    EXPECT_EQ(text_of(saved.root_element()), "text");
    for (const auto &[nth, color] :
         {std::pair{0, 0xff0000U}, {1, 0x00ff00U}, {2, 0x0000ffU}}) {
      EXPECT_EQ(nth_of_type(saved, ElementType::frame, nth)
                    .as_frame()
                    .style()
                    .stroke_color->rgb(),
                color);
    }
  }
}

TEST(DocumentEdit, docx_a_stroke_lies_above_every_drawing) {
  const auto anchor = [](const std::string &height) {
    return R"(<w:p><w:r><w:drawing><wp:anchor relativeHeight=")" + height +
           R"("><wp:docPr id="1"/></wp:anchor></w:drawing></w:r></w:p>)";
  };
  const std::string legacy =
      R"(<w:p><w:r><w:pict><v:shape style="position:absolute;z-index:251670528"/></w:pict></w:r></w:p>)";
  const auto heights_after_strokes = [](const std::string &paragraphs) {
    const Document document = docx_of(paragraphs);
    for (int i = 0; i < 2; ++i) {
      std::ignore = document.insert_stroke(
          nth_paragraph(document, 0).as_paragraph(),
          std::vector<double>{1, 1, 9, 9}, Color(255, 0, 0), Measure("2pt"));
    }
    const std::string xml = part_of(document, "word/document.xml");
    const std::string name = "relativeHeight=\"";
    std::vector<std::uint64_t> result;
    for (std::size_t at = xml.find(name); at != std::string::npos;
         at = xml.find(name, at + 1)) {
      result.push_back(std::stoull(xml.substr(at + name.size())));
    }
    return result;
  };
  const std::string first = "<w:p/>";
  using Heights = std::vector<std::uint64_t>;

  EXPECT_EQ(heights_after_strokes(first), (Heights{251658240, 251658241}));
  EXPECT_EQ(heights_after_strokes(first + anchor("251660288") + anchor("7")),
            (Heights{251660289, 251660290, 251660288, 7}));
  EXPECT_EQ(heights_after_strokes(first + legacy),
            (Heights{251670529, 251670530}));

  // at the end of the range the others move down in their order
  const Heights crowded = heights_after_strokes(
      first + anchor("4294967295") + anchor("7") + anchor("4294967294"));
  ASSERT_EQ(crowded.size(), 5U);
  EXPECT_LT(crowded[3], crowded[4]);
  EXPECT_LT(crowded[4], crowded[2]);
  EXPECT_LT(crowded[2], crowded[0]);
  EXPECT_LT(crowded[0], crowded[1]);
  EXPECT_LE(crowded[1], 4294967295U);
}

TEST(DocumentEdit, odt_a_line_at_a_relative_place_keeps_it) {
  for (const std::string x : {"5%", "2em"}) {
    const Document document =
        odr::open(
            File::from_memory(
                R"(<?xml version="1.0"?><office:document )"
                R"(office:mimetype="application/vnd.oasis.opendocument.text">)"
                R"(<office:automatic-styles>)"
                R"(<style:style style:name="P" style:family="paragraph">)"
                R"(<style:paragraph-properties fo:text-indent="-1cm"/></style:style>)"
                R"(<style:style style:name="G" style:family="graphic">)"
                R"(<style:graphic-properties style:horizontal-rel="paragraph-content"/>)"
                R"(</style:style></office:automatic-styles>)"
                R"(<office:body><office:text><text:p text:style-name="P">)"
                R"(<draw:rect draw:style-name="G" text:anchor-type="paragraph" svg:x=")" +
                x +
                R"(" svg:y="0cm" svg:width="1cm" svg:height="1cm"/></text:p>)"
                R"(</office:text></office:body></office:document>)"))
            .as_document_file()
            .document();
    const Frame frame = nth_of_type(document, ElementType::frame, 0).as_frame();
    ASSERT_TRUE(frame.x().has_value());
    EXPECT_EQ(frame.x()->to_string(), x);
  }
}

TEST(DocumentEdit, xlsx_a_removed_sheet_takes_its_drawing_along_and_back) {
  const Document document = create_document(FileType::office_open_xml_workbook);
  document.edit(
      ops(R"({"op":"insertSheet","index":1,"name":"New"},)"
          R"({"op":"insertStroke","sheet":1,"id":"0:1","points":[1,2],)"
          R"("color":"#123456","width":"2pt"})"));
  const std::string relationships = "xl/worksheets/_rels/sheet2.xml.rels";
  EXPECT_NE(part_of(document, relationships).find("drawing1.xml"),
            std::string::npos);

  EXPECT_NE(part_of(document, "xl/drawings/drawing1.xml")
                .find("<xdr:wsDr xmlns:xdr="),
            std::string::npos);

  const Element sheet = nth_of_type(document, ElementType::sheet, 1);
  document.remove(sheet);
  const std::shared_ptr<abstract::File> saved = std::make_shared<MemoryFile>(
      std::string(document.save_to_memory().memory_data().value()));
  EXPECT_FALSE(zip::ZipFile(saved).archive()->as_filesystem()->is_file(
      AbsPath("/" + relationships)));
  document.restore(sheet.identifier());
  EXPECT_NE(part_of(document, relationships).find("drawing1.xml"),
            std::string::npos);
}

TEST(DocumentEdit, a_stroke_that_cannot_be_drawn_refuses) {
  const Document document =
      create_document(FileType::office_open_xml_presentation);
  const Element page = document.root_element().first_child();
  const auto insert = [&](const std::vector<double> &points, const Color &color,
                          const char *width) {
    std::ignore = document.as_presentation().insert_stroke(page, points, color,
                                                           Measure(width));
  };

  EXPECT_THROW(insert({}, Color(), "2pt"), std::invalid_argument);
  EXPECT_THROW(insert({1, 2, 3}, Color(), "2pt"), std::invalid_argument);
  EXPECT_THROW(insert({1, std::nan("")}, Color(), "2pt"),
               std::invalid_argument);
  EXPECT_THROW(insert({1, 1e9}, Color(), "2pt"), std::invalid_argument);
  EXPECT_THROW(insert({1, 2}, Color(0, 0, 0, 9), "2pt"), std::invalid_argument);
  EXPECT_THROW(insert({1, 2}, Color(), "0pt"), std::invalid_argument);
  EXPECT_THROW(insert({1, 2}, Color(), "2%"), std::invalid_argument);
  EXPECT_THROW(insert({1, 2}, Color(), "1e30pt"), std::invalid_argument);
  EXPECT_THROW(insert({1, 2}, Color(), "1584.1pt"), std::invalid_argument);
  EXPECT_THROW(insert({1, 2}, Color(), "0.00001pt"), std::invalid_argument);
  EXPECT_NO_THROW(insert({1, 2}, Color(), "22in"));
  EXPECT_NO_THROW(insert({1, 2}, Color(), "0.0001pt"));
}

TEST(DocumentEdit, pptx_a_freeform_reads_its_own_scale_and_theme_colours) {
  const auto shape = [](const std::string &path, const std::string &flip = "") {
    return R"(<p:sp><p:nvSpPr><p:cNvPr id="9" name="f"/><p:cNvSpPr/><p:nvPr/></p:nvSpPr>)"
           "<p:spPr><a:xfrm" +
           flip +
           R"(><a:off x="0" y="0"/><a:ext cx="200" cy="100"/></a:xfrm>)"
           R"(<a:custGeom><a:pathLst><a:path w="20" h="20">)" +
           path +
           R"(</a:path></a:pathLst></a:custGeom><a:ln><a:noFill/></a:ln></p:spPr></p:sp>)";
  };
  const std::string start = R"(<a:moveTo><a:pt x="0" y="0"/></a:moveTo>)";
  const Document document = pptx_of(
      std::string(pptx_paragraphs) + "</p:txBody></p:sp>" +
      shape(start + R"(<a:lnTo><a:pt x="20" y="10"/></a:lnTo><a:close/>)") +
      shape(start + R"(<a:lnTo><a:pt x="hc" y="10"/></a:lnTo>)") +
      shape(start + R"(<a:lnTo><a:pt x="20" y="10"/></a:lnTo>)",
            R"( flipH="1" flipV="1")") +
      "<p:sp><p:txBody>");

  const Frame drawn = nth_of_type(document, ElementType::frame, 1).as_frame();
  EXPECT_EQ(drawn.shape_type(), ShapeType::custom);
  EXPECT_EQ(drawn.path()->data, "M0 0 L200 50 Z");
  EXPECT_EQ(drawn.style().stroke_color->alpha, 0);
  EXPECT_EQ(drawn.style().fill_color->alpha, 0);
  // a guide is not evaluated, which leaves the shape its box
  const Frame guided = nth_of_type(document, ElementType::frame, 2).as_frame();
  EXPECT_EQ(guided.shape_type(), ShapeType::none);
  const Frame flipped = nth_of_type(document, ElementType::frame, 3).as_frame();
  EXPECT_EQ(flipped.path()->data, "M200 100 L0 50 ");
}

TEST(DocumentEdit, the_eraser_is_offered_the_lines_a_file_brings) {
  const auto count = [](const Document &document) {
    HtmlConfig config;
    config.editable = true;
    std::ostringstream out;
    html::translate(document, config, Logger::null())
        .list_views()
        .back()
        .write_html(out);
    const std::string page = out.str();
    std::size_t result = 0;
    for (std::size_t at = page.find(R"(class="odr-stroke")");
         at != std::string::npos;
         at = page.find(R"(class="odr-stroke")", at + 1)) {
      ++result;
    }
    return result;
  };

  // PowerPoint gives every shape a text body
  const auto freeform = [](const std::string &text) {
    return R"(<p:sp><p:nvSpPr><p:cNvPr id="9" name="f"/><p:cNvSpPr/><p:nvPr/></p:nvSpPr>)"
           R"(<p:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="200" cy="100"/></a:xfrm>)"
           R"(<a:custGeom><a:pathLst><a:path w="20" h="20">)"
           R"(<a:moveTo><a:pt x="0" y="0"/></a:moveTo><a:lnTo><a:pt x="20" y="10"/></a:lnTo>)"
           R"(</a:path></a:pathLst></a:custGeom></p:spPr><p:txBody><a:bodyPr/><a:p>)" +
           text + "</a:p></p:txBody></p:sp>";
  };
  EXPECT_EQ(count(pptx_of(std::string(pptx_paragraphs) + "</p:txBody></p:sp>" +
                          freeform(R"(<a:endParaRPr lang="en"/>)") +
                          freeform("<a:r><a:t>text</a:t></a:r>") +
                          "<p:sp><p:txBody>")),
            1U);

  // LibreOffice writes a stroke of two points as a `draw:line`
  const auto line = [](const std::string &text) {
    return R"(<draw:line svg:x1="1cm" svg:y1="1cm" svg:x2="3cm" svg:y2="1cm"><text:p>)" +
           text + "</text:p></draw:line>";
  };
  EXPECT_EQ(
      count(
          odr::open(
              File::from_memory(
                  R"(<?xml version="1.0"?><office:document )"
                  R"(xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" )"
                  R"(xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" )"
                  R"(xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0" )"
                  R"(xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" )"
                  R"(office:mimetype="application/vnd.oasis.opendocument.graphics">)"
                  R"(<office:body><office:drawing><draw:page>)" +
                  line("") + line("text") +
                  "</draw:page></office:drawing></office:body>"
                  "</office:document>"))
              .as_document_file()
              .document()),
      1U);
}

TEST(DocumentEdit, docx_an_align_op_writes_jc_in_schema_order) {
  const Document document =
      docx_of(R"(<w:p><w:pPr><w:pStyle w:val="Bold"/><w:ind w:left="720"/>)"
              R"(<w:rPr><w:b/></w:rPr></w:pPr><w:r><w:t>one</w:t></w:r></w:p>)"
              R"(<w:p><w:r><w:t>two</w:t></w:r></w:p>)");
  const Element one = nth_paragraph(document, 0);
  const Element two = nth_paragraph(document, 1);

  document.edit(ops(align_op(one, "justify") + "," + align_op(two, "center")));

  EXPECT_EQ(align_of(one), TextAlign::justify);
  EXPECT_EQ(align_of(two), TextAlign::center);
  const std::string xml = part_of(document, "word/document.xml");
  EXPECT_NE(xml.find(R"(<w:pPr><w:pStyle w:val="Bold"/><w:ind w:left="720"/>)"
                     R"(<w:jc w:val="both"/><w:rPr><w:b/></w:rPr></w:pPr>)"),
            std::string::npos);
  EXPECT_NE(xml.find(R"(<w:p><w:pPr><w:jc w:val="center"/></w:pPr><w:r>)"),
            std::string::npos);
}

TEST(DocumentEdit, docx_an_align_op_replaces_the_jc_there_is) {
  const Document document = docx_of(
      R"(<w:p><w:pPr><w:jc w:val="right"/></w:pPr><w:r><w:t>one</w:t></w:r></w:p>)");
  const Element paragraph = nth_paragraph(document, 0);
  ASSERT_EQ(align_of(paragraph), TextAlign::right);

  document.edit(ops(align_op(paragraph, "left")));

  EXPECT_EQ(align_of(paragraph), TextAlign::left);
  const std::string xml = part_of(document, "word/document.xml");
  EXPECT_EQ(xml.find("w:jc"), xml.rfind("w:jc"));
}

TEST(DocumentEdit, docx_an_align_op_survives_a_save) {
  const Document document = docx_of(docx_paragraphs);
  document.edit(ops(align_op(nth_paragraph(document, 1), "justify")));

  const Document saved = reopened(document);

  EXPECT_EQ(align_of(nth_paragraph(saved, 0)), std::nullopt);
  EXPECT_EQ(align_of(nth_paragraph(saved, 1)), TextAlign::justify);
  EXPECT_EQ(nth_run(saved, 1).as_text().style().font_weight, FontWeight::bold);
}

TEST(DocumentEdit, pptx_an_align_op_writes_algn) {
  const Document document =
      pptx_of(R"(<a:p><a:pPr marL="0"/><a:r><a:t>one</a:t></a:r></a:p>)"
              R"(<a:p><a:r><a:t>two</a:t></a:r></a:p>)");
  const Element one = nth_paragraph(document, 0);
  const Element two = nth_paragraph(document, 1);

  document.edit(ops(align_op(one, "center") + "," + align_op(two, "justify")));

  EXPECT_EQ(align_of(one), TextAlign::center);
  EXPECT_EQ(align_of(two), TextAlign::justify);
  const std::string xml = part_of(document, "ppt/slides/slide1.xml");
  EXPECT_NE(xml.find(R"(<a:p><a:pPr marL="0" algn="ctr"/><a:r>)"),
            std::string::npos);
  EXPECT_NE(xml.find(R"(<a:p><a:pPr algn="just"/><a:r>)"), std::string::npos);
}

TEST(DocumentEdit, pptx_an_align_op_survives_a_save) {
  const Document document = pptx_of(pptx_paragraphs);
  document.edit(ops(align_op(nth_paragraph(document, 0), "right")));

  const Document saved = reopened(document);

  EXPECT_EQ(align_of(nth_paragraph(saved, 0)), TextAlign::right);
  EXPECT_EQ(align_of(nth_paragraph(saved, 1)), std::nullopt);
}

TEST(DocumentEdit, pptx_an_align_relative_to_the_direction_refuses) {
  const Document document = pptx_of(pptx_paragraphs);
  ParagraphStyle style;
  style.text_align = TextAlign::start;

  EXPECT_THROW(nth_paragraph(document, 0).as_paragraph().set_style(style),
               UnsupportedOperation);
  EXPECT_EQ(part_of(document, "ppt/slides/slide1.xml").find("a:pPr"),
            std::string::npos);
}

TEST(DocumentEdit, removed_subtrees_reject_retained_handles) {
  for (const Document &document :
       {two_paragraph_text(), docx_of(docx_paragraphs),
        pptx_of(pptx_paragraphs)}) {
    const std::string before = text_of(document.root_element());
    EXPECT_THROW(document.remove(document.root_element()),
                 std::invalid_argument);
    EXPECT_EQ(text_of(document.root_element()), before);
    const Text text = nth_run(document, 0).as_text();
    const Element parent = text.parent();
    document.remove(parent);
    EXPECT_THROW((void)text.content(), std::out_of_range);
    EXPECT_THROW((void)text.style(), std::out_of_range);
    EXPECT_THROW((void)parent.first_child(), std::out_of_range);
    EXPECT_NO_THROW((void)text_of(document.root_element()));
  }
}

TEST(DocumentEdit, off_tree_elements_refuse_generic_removal) {
  const Document sheet_document = three_cell_sheet();
  EXPECT_THROW(sheet_document.remove(first_sheet(sheet_document).cell(0, 0)),
               UnsupportedOperation);
  EXPECT_EQ(first_sheet(sheet_document).cell(0, 0).value().text(), "a");

  const Document table_document = docx_of(
      R"(<w:tbl><w:tblGrid><w:gridCol w:w="100"/></w:tblGrid>)"
      R"(<w:tr><w:tc><w:p><w:r><w:t>cell</w:t></w:r></w:p></w:tc></w:tr></w:tbl>)");
  const Table table =
      nth_of_type(table_document, ElementType::table, 0).as_table();
  ASSERT_TRUE(table.first_column());
  EXPECT_THROW(table_document.remove(table.first_column()),
               UnsupportedOperation);
  EXPECT_EQ(text_of(table), "cell");
}

/// How many elements of @p type @p document holds.
std::uint32_t count_of(const Document &document, const ElementType type) {
  std::uint32_t result = 0;
  while (nth_of_type(document, type, result)) {
    ++result;
  }
  return result;
}

TEST(DocumentEdit, a_picture_or_a_table_goes_with_its_frame) {
  const Document odt =
      DecodedFile(open_strategy::open_file(
                      std::make_shared<MemoryFile>(
                          R"(<?xml version="1.0" encoding="UTF-8"?>)"
                          R"(<office:document office:mimetype=")"
                          R"(application/vnd.oasis.opendocument.text">)"
                          R"(<office:body><office:text><text:p>a<draw:frame )"
                          R"(svg:width="1cm" svg:height="1cm"><draw:image )"
                          R"(xlink:href="x.png"/></draw:frame>b</text:p>)"
                          R"(</office:text></office:body></office:document>)"),
                      {}, Logger::null()))
          .as_document_file()
          .document();
  const Document docx = docx_of(
      R"(<w:p><w:r><w:t>a</w:t></w:r><w:r><w:drawing><wp:inline )"
      R"(xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing">)"
      R"(<wp:extent cx="360000" cy="360000"/><a:graphic )"
      R"(xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main">)"
      R"(<a:graphicData uri="x"/></a:graphic></wp:inline></w:drawing></w:r>)"
      R"(<w:r><w:t>b</w:t></w:r></w:p>)");
  const Document pptx = pptx_of(
      R"(<a:p><a:r><a:t>a</a:t></a:r></a:p></p:txBody></p:sp>)"
      R"(<p:graphicFrame><p:xfrm><a:off x="0" y="0"/>)"
      R"(<a:ext cx="360000" cy="360000"/></p:xfrm><a:graphic><a:graphicData>)"
      R"(<a:tbl><a:tblGrid><a:gridCol w="360000"/></a:tblGrid>)"
      R"(<a:tr h="360000"><a:tc><a:txBody><a:p><a:r><a:t>cell</a:t></a:r>)"
      R"(</a:p></a:txBody></a:tc></a:tr></a:tbl></a:graphicData></a:graphic>)"
      R"(</p:graphicFrame><p:sp><p:txBody><a:p><a:r><a:t>b</a:t></a:r></a:p>)");
  for (const auto &[document, type] :
       {std::pair{odt, ElementType::image}, std::pair{docx, ElementType::image},
        std::pair{pptx, ElementType::table}}) {
    const std::uint32_t frames = count_of(document, ElementType::frame);
    const Element inner = nth_of_type(document, type, 0);
    document.remove(inner);
    EXPECT_EQ(count_of(document, ElementType::frame), frames - 1);
    EXPECT_EQ(count_of(reopened(document), ElementType::frame), frames - 1);
    EXPECT_EQ(text_of(document.root_element()), "ab");
    // the picture's or the table's id brings the frame back
    document.restore(inner.identifier());
    EXPECT_EQ(count_of(document, ElementType::frame), frames);
    EXPECT_EQ(count_of(reopened(document), type), 1);
  }

  const Table table = nth_of_type(pptx, ElementType::table, 0).as_table();
  EXPECT_THROW(pptx.remove(table.first_row()), UnsupportedOperation);
  EXPECT_THROW(pptx.remove(table.first_row().first_child()),
               UnsupportedOperation);
  EXPECT_EQ(text_of(table), "cell");
}

/// @p frame's box in cm, rounded to a tenth, as "x y width height".
std::string box_of(const Frame &frame) {
  std::ostringstream result;
  result << std::fixed << std::setprecision(1);
  for (const std::optional<Measure> &length :
       {frame.x(), frame.y(), frame.width(), frame.height()}) {
    if (result.tellp() > 0) {
      result << ' ';
    }
    if (length.has_value()) {
      result << length->magnitude_in(KnownUnit::centimetre);
    } else {
      result << '-';
    }
  }
  return result.str();
}

TEST(DocumentEdit, a_frame_moves_and_takes_another_size) {
  const Document odt =
      DecodedFile(
          open_strategy::open_file(
              std::make_shared<MemoryFile>(
                  R"(<?xml version="1.0" encoding="UTF-8"?>)"
                  R"(<office:document office:mimetype=")"
                  R"(application/vnd.oasis.opendocument.text">)"
                  R"(<office:body><office:text><text:p>a<draw:frame )"
                  R"(text:anchor-type="paragraph" svg:x="1cm" svg:y="1cm" )"
                  R"(svg:width="2cm" svg:height="2cm"><draw:image )"
                  R"(xlink:href="x.png"/></draw:frame><draw:frame )"
                  R"(text:anchor-type="as-char" svg:width="2cm" )"
                  R"(svg:height="2cm"><draw:image xlink:href="x.png"/>)"
                  R"(</draw:frame></text:p></office:text></office:body>)"
                  R"(</office:document>)"),
              {}, Logger::null()))
          .as_document_file()
          .document();
  const auto drawing = [](const std::string &kind,
                          const std::string &position) {
    return R"(<w:drawing><wp:)" + kind + " " +
           R"(xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing">)" +
           position +
           R"(<wp:extent cx="720000" cy="720000"/><a:graphic )"
           R"(xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main">)"
           R"(<a:graphicData uri="x"><pic:pic )"
           R"(xmlns:pic="http://schemas.openxmlformats.org/drawingml/2006/picture">)"
           R"(<pic:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="720000" )"
           R"(cy="720000"/></a:xfrm></pic:spPr></pic:pic></a:graphicData>)"
           R"(</a:graphic></wp:)" +
           kind + "></w:drawing>";
  };
  const Document docx = docx_of(
      "<w:p><w:r>" +
      drawing("anchor",
              R"(<wp:positionH relativeFrom="page"><wp:align>center)"
              R"(</wp:align></wp:positionH><wp:positionV )"
              R"(relativeFrom="paragraph"><wp:posOffset>0</wp:posOffset>)"
              R"(</wp:positionV>)") +
      "</w:r><w:r>" + drawing("inline", "") + "</w:r></w:p>");
  const Document pptx =
      pptx_of(R"(<a:p><a:r><a:t>a</a:t></a:r></a:p></p:txBody></p:sp>)"
              R"(<p:sp><p:spPr><a:xfrm><a:off x="360000" y="360000"/>)"
              R"(<a:ext cx="720000" cy="720000"/></a:xfrm></p:spPr><p:txBody>)"
              R"(<a:p><a:r><a:t>b</a:t></a:r></a:p></p:txBody></p:sp>)"
              R"(<p:sp><p:txBody><a:p><a:r><a:t>c</a:t></a:r></a:p>)");

  for (const auto &[document, at] :
       {std::pair{odt, 0}, std::pair{docx, 0}, std::pair{pptx, 1}}) {
    const Frame frame =
        nth_of_type(document, ElementType::frame, at).as_frame();
    frame.move_to(Measure("3cm"), Measure("4cm"));
    frame.resize(Measure("5cm"), Measure("6cm"));
    EXPECT_EQ(box_of(frame), "3.0 4.0 5.0 6.0");
    EXPECT_EQ(
        box_of(
            nth_of_type(reopened(document), ElementType::frame, at).as_frame()),
        "3.0 4.0 5.0 6.0");
  }
  EXPECT_NE(part_of(docx, "word/document.xml")
                .find(R"(<a:ext cx="1800000" cy="2160000"/>)"),
            std::string::npos);

  // a frame in the text as a character takes a size, not a place
  for (const Document &document : {odt, docx}) {
    const Frame inline_frame =
        nth_of_type(document, ElementType::frame, 1).as_frame();
    EXPECT_THROW(inline_frame.move_to(Measure("1cm"), Measure("1cm")),
                 UnsupportedOperation);
    inline_frame.resize(Measure("1cm"), Measure("1cm"));
    EXPECT_EQ(inline_frame.width()->magnitude_in(KnownUnit::centimetre), 1);
  }
  // a shape without `p:spPr` states no box to change
  for (const std::uint32_t at : {0, 2}) {
    const Frame frame = nth_of_type(pptx, ElementType::frame, at).as_frame();
    EXPECT_THROW(frame.move_to(Measure("1cm"), Measure("1cm")),
                 UnsupportedOperation);
  }
  const Frame frame = nth_of_type(odt, ElementType::frame, 0).as_frame();
  EXPECT_THROW(frame.move_to(Measure("1em"), Measure("1cm")),
               std::invalid_argument);
  EXPECT_THROW(frame.resize(Measure("0cm"), Measure("1cm")),
               std::invalid_argument);
  for (const double value : {std::numeric_limits<double>::quiet_NaN(),
                             std::numeric_limits<double>::infinity()}) {
    EXPECT_THROW(
        frame.move_to(Measure(value, DynamicUnit(KnownUnit::centimetre)),
                      Measure("1cm")),
        std::invalid_argument);
    EXPECT_THROW(
        frame.resize(Measure(value, DynamicUnit(KnownUnit::centimetre)),
                     Measure("1cm")),
        std::invalid_argument);
  }
}

TEST(DocumentEdit, a_picture_goes_into_the_text_or_onto_a_slide) {
  const Document odt = package_of(
      {{"mimetype", "application/vnd.oasis.opendocument.text"},
       {"META-INF/manifest.xml",
        R"(<manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0">)"
        R"(<manifest:file-entry manifest:full-path="/" )"
        R"(manifest:media-type="application/vnd.oasis.opendocument.text"/>)"
        R"(</manifest:manifest>)"},
       {"content.xml",
        R"(<office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" )"
        R"(xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0">)"
        R"(<office:body><office:text><text:p>ab</text:p></office:text>)"
        R"(</office:body></office:document-content>)"}});
  const Document fodt =
      DecodedFile(open_strategy::open_file(
                      std::make_shared<MemoryFile>(
                          R"(<?xml version="1.0" encoding="UTF-8"?>)"
                          R"(<office:document office:mimetype=")"
                          R"(application/vnd.oasis.opendocument.text">)"
                          R"(<office:body><office:text><text:p>ab</text:p>)"
                          R"(</office:text></office:body></office:document>)"),
                      {}, Logger::null()))
          .as_document_file()
          .document();
  const Document docx = docx_of(R"(<w:p><w:r><w:t>ab</w:t></w:r></w:p>)");
  const Measure cm2("2cm");
  const Measure cm1("1cm");

  for (const Document &document : {odt, fodt, docx}) {
    const Frame frame = document.insert_image_after(
        nth_run(document, 0).as_text(), "png bytes", "image/png", cm2, cm1);
    EXPECT_EQ(box_of(frame), "- - 2.0 1.0");
    std::ignore = document.append_image(
        nth_of_type(document, ElementType::paragraph, 0).as_paragraph(),
        "gif bytes", "image/gif", cm1, cm1);
    for (const Document &read : {document, reopened(document)}) {
      EXPECT_EQ(count_of(read, ElementType::image), 2);
      EXPECT_EQ(text_of(read.root_element()), "ab");
      const Image image = nth_of_type(read, ElementType::image, 0).as_image();
      EXPECT_TRUE(image.is_internal());
      EXPECT_EQ(util::stream::read(*image.file()->stream()), "png bytes");
      EXPECT_EQ(util::stream::read(*nth_of_type(read, ElementType::image, 1)
                                        .as_image()
                                        .file()
                                        ->stream()),
                "gif bytes");
    }
  }
  EXPECT_NE(part_of(odt, "META-INF/manifest.xml")
                .find(R"(manifest:full-path="Pictures/odrImage1.png" )"
                      R"(manifest:media-type="image/png")"),
            std::string::npos);
  EXPECT_NE(part_of(docx, "[Content_Types].xml")
                .find(R"(<Default Extension="gif" ContentType="image/gif"/>)"),
            std::string::npos);

  const Document pptx = pptx_of(pptx_paragraphs);
  const Presentation slides = pptx.as_presentation();
  const Frame frame =
      slides.insert_image(nth_of_type(pptx, ElementType::slide, 0), cm1, cm1,
                          cm2, cm1, "jpeg bytes", "image/jpeg");
  EXPECT_EQ(box_of(frame), "1.0 1.0 2.0 1.0");
  const Document saved = reopened(pptx);
  EXPECT_EQ(box_of(nth_of_type(saved, ElementType::frame, 1).as_frame()),
            "1.0 1.0 2.0 1.0");
  EXPECT_EQ(util::stream::read(*nth_of_type(saved, ElementType::image, 0)
                                    .as_image()
                                    .file()
                                    ->stream()),
            "jpeg bytes");

  const Text anchor = nth_run(docx, 0).as_text();
  EXPECT_THROW(std::ignore =
                   docx.insert_image_after(anchor, "x", "image/svg", cm1, cm1),
               std::invalid_argument);
  EXPECT_THROW(std::ignore =
                   docx.insert_image_after(anchor, "", "image/png", cm1, cm1),
               std::invalid_argument);
  EXPECT_THROW(std::ignore = docx.insert_image_after(anchor, "x", "image/png",
                                                     Measure("10%"), cm1),
               std::invalid_argument);
  EXPECT_THROW(std::ignore = docx.insert_image_after(anchor, "x", "image/png",
                                                     Measure("0cm"), cm1),
               std::invalid_argument);
}

TEST(DocumentEdit, a_table_goes_before_a_paragraph_of_the_body) {
  const Document fodt =
      DecodedFile(open_strategy::open_file(
                      std::make_shared<MemoryFile>(
                          R"(<?xml version="1.0" encoding="UTF-8"?>)"
                          R"(<office:document office:mimetype=")"
                          R"(application/vnd.oasis.opendocument.text">)"
                          R"(<office:body><office:text><text:p>ab</text:p>)"
                          R"(<text:list><text:list-item><text:p>item</text:p>)"
                          R"(</text:list-item></text:list></office:text>)"
                          R"(</office:body></office:document>)"),
                      {}, Logger::null()))
          .as_document_file()
          .document();
  const Document docx = docx_of(R"(<w:p><w:r><w:t>ab</w:t></w:r></w:p>)");

  for (const Document &document : {fodt, docx}) {
    const Paragraph paragraph =
        nth_of_type(document, ElementType::paragraph, 0).as_paragraph();
    const std::uint32_t paragraphs = count_of(document, ElementType::paragraph);
    const Table table = document.insert_table_before(paragraph, 2, 3);
    EXPECT_EQ(table.next_sibling(), paragraph);
    std::ignore = document.append_text(
        nth_of_type(document, ElementType::paragraph, 5).as_paragraph(),
        "last");
    for (const Document &read : {document, reopened(document)}) {
      const Table saved = nth_of_type(read, ElementType::table, 0).as_table();
      EXPECT_EQ(saved.dimensions().rows, 2);
      EXPECT_EQ(saved.dimensions().columns, 3);
      EXPECT_EQ(count_of(read, ElementType::paragraph), paragraphs + 6);
      EXPECT_EQ(text_of(read.root_element()).substr(0, 6), "lastab");
      // a document that states no page takes Word's default text width
      ASSERT_TRUE(saved.style().width.has_value());
      EXPECT_NEAR(saved.style().width->magnitude_in(KnownUnit::centimetre),
                  16.51, 0.01);
    }

    const Paragraph in_cell =
        nth_of_type(document, ElementType::paragraph, 0).as_paragraph();
    EXPECT_THROW(std::ignore = document.insert_table_before(in_cell, 1, 1),
                 UnsupportedOperation);
    EXPECT_THROW(std::ignore = document.insert_table_before(paragraph, 0, 1),
                 std::invalid_argument);
    EXPECT_THROW(std::ignore = document.insert_table_before(paragraph, 1, 64),
                 std::invalid_argument);
  }
  EXPECT_THROW(std::ignore = fodt.insert_table_before(
                   nth_of_type(fodt, ElementType::list_item, 0)
                       .first_child()
                       .as_paragraph(),
                   1, 1),
               UnsupportedOperation);
}

TEST(DocumentEdit, a_table_goes_into_an_index_a_section_and_a_control) {
  const auto fodt_of = [](const std::string &body) {
    return DecodedFile(
               open_strategy::open_file(
                   std::make_shared<MemoryFile>(
                       R"(<?xml version="1.0" encoding="UTF-8"?>)"
                       R"(<office:document office:mimetype=")"
                       R"(application/vnd.oasis.opendocument.text">)"
                       R"(<office:body><office:text>)" +
                       body +
                       R"(</office:text></office:body></office:document>)"),
                   {}, Logger::null()))
        .as_document_file()
        .document();
  };
  for (const Document &document :
       {fodt_of("<text:table-of-content><text:index-body><text:index-title>"
                "<text:p>ab</text:p></text:index-title></text:index-body>"
                "</text:table-of-content>"),
        fodt_of("<text:section><text:p>ab</text:p></text:section>"),
        docx_of("<w:sdt><w:sdtContent><w:p><w:r><w:t>ab</w:t></w:r></w:p>"
                "</w:sdtContent></w:sdt>")}) {
    const Paragraph paragraph = nth_paragraph(document, 0).as_paragraph();
    const Table table = document.insert_table_before(paragraph, 1, 2);
    EXPECT_EQ(table.next_sibling(), paragraph);
    const Document read = reopened(document);
    EXPECT_EQ(count_of(read, ElementType::table), 1);
    EXPECT_EQ(nth_of_type(read, ElementType::table, 0).parent().type(),
              ElementType::group);
  }

  const Document frame = fodt_of(
      "<text:p><draw:frame><draw:text-box><text:p>ab</text:p></draw:text-box>"
      "</draw:frame></text:p>");
  EXPECT_THROW(std::ignore = frame.insert_table_before(
                   nth_paragraph(frame, 1).as_paragraph(), 1, 1),
               UnsupportedOperation);
}

TEST(DocumentEdit, unmerge_refuses_a_removed_table_without_restoring_it) {
  for (const Document &document :
       {two_paragraph_text(),
        docx_of(R"(<w:p><w:r><w:t>first</w:t></w:r></w:p><w:p/>)")}) {
    const Paragraph first = paragraph_at(document, 0).as_paragraph();
    const Table table = document.insert_table_before(
        paragraph_at(document, 1).as_paragraph(), 1, 1);
    const ElementIdentifier id = table.identifier();
    document.remove(table);
    const std::string before = text_of(document.root_element());

    EXPECT_THROW(std::ignore = document.unmerge_paragraph(first, {}, id),
                 std::invalid_argument);
    EXPECT_EQ(text_of(document.root_element()), before);
    EXPECT_EQ(count_of(document, ElementType::table), 0);
    EXPECT_EQ(document.restore(id).type(), ElementType::table);
  }
}

/// The span of the first cell of row @p row.
TableDimensions first_span_in_row(const Table &table, const std::uint32_t row) {
  Element element = table.first_row();
  for (std::uint32_t r = 0; r < row; ++r) {
    element = element.next_sibling();
  }
  return element.first_child().as_table_cell().span();
}

TEST(DocumentEdit, rows_and_columns_come_and_go_and_merges_follow) {
  // A B B / C D E / C F G: A spans two columns, C two rows.
  const Document fodt =
      DecodedFile(
          open_strategy::open_file(
              std::make_shared<MemoryFile>(
                  R"(<?xml version="1.0" encoding="UTF-8"?>)"
                  R"(<office:document office:mimetype=")"
                  R"(application/vnd.oasis.opendocument.text">)"
                  R"(<office:body><office:text><table:table>)"
                  R"(<table:table-column table:number-columns-repeated="3"/>)"
                  R"(<table:table-row><table:table-cell )"
                  R"(table:number-columns-spanned="2"><text:p>A</text:p>)"
                  R"(</table:table-cell><table:covered-table-cell/>)"
                  R"(<table:table-cell><text:p>B</text:p></table:table-cell>)"
                  R"(</table:table-row><table:table-row><table:table-cell )"
                  R"(table:number-rows-spanned="2"><text:p>C</text:p>)"
                  R"(</table:table-cell>)"
                  R"(<table:table-cell><text:p>D</text:p></table:table-cell>)"
                  R"(<table:table-cell><text:p>E</text:p></table:table-cell>)"
                  R"(</table:table-row><table:table-row>)"
                  R"(<table:covered-table-cell/>)"
                  R"(<table:table-cell><text:p>F</text:p></table:table-cell>)"
                  R"(<table:table-cell><text:p>G</text:p></table:table-cell>)"
                  R"(</table:table-row></table:table></office:text>)"
                  R"(</office:body></office:document>)"),
              {}, Logger::null()))
          .as_document_file()
          .document();
  const auto cell = [](const std::string &properties, const std::string &text) {
    return "<w:tc><w:tcPr>" + properties + "</w:tcPr><w:p><w:r><w:t>" + text +
           "</w:t></w:r></w:p></w:tc>";
  };
  const Document docx = docx_of(
      R"(<w:tbl><w:tblGrid><w:gridCol w:w="1000"/><w:gridCol w:w="1000"/>)"
      R"(<w:gridCol w:w="1000"/></w:tblGrid><w:tr>)" +
      cell(R"(<w:gridSpan w:val="2"/>)", "A") + cell("", "B") +
      "</w:tr><w:tr>" + cell(R"(<w:vMerge w:val="restart"/>)", "C") +
      cell("", "D") + cell("", "E") + "</w:tr><w:tr>" +
      cell("<w:vMerge/>", "") + cell("", "F") + cell("", "G") +
      "</w:tr></w:tbl><w:p/>");

  for (const Document &document : {fodt, docx}) {
    const Table table = nth_of_type(document, ElementType::table, 0).as_table();

    table.insert_rows(2, 1);
    table.insert_columns(1, 2);
    table.insert_rows(4, 1);
    for (const Document &read : {document, reopened(document)}) {
      const Table saved = nth_of_type(read, ElementType::table, 0).as_table();
      EXPECT_EQ(saved.dimensions().rows, 5);
      EXPECT_EQ(saved.dimensions().columns, 5);
      EXPECT_EQ(first_span_in_row(saved, 0).columns, 4);
      EXPECT_EQ(first_span_in_row(saved, 1).rows, 3);
      EXPECT_EQ(first_span_in_row(saved, 4).rows, 1);
      EXPECT_EQ(text_of(read.root_element()), "ABCDEFG");
    }

    EXPECT_THROW(table.delete_rows(1, 1), UnsupportedOperation);
    EXPECT_THROW(table.delete_columns(0, 1), UnsupportedOperation);
    EXPECT_THROW(table.insert_rows(6, 1), std::out_of_range);
    EXPECT_THROW(table.delete_columns(4, 2), std::out_of_range);
    EXPECT_THROW(table.delete_rows(0, 5), std::invalid_argument);
    EXPECT_THROW(table.insert_columns(0, 59), std::invalid_argument);

    table.delete_rows(2, 1);
    table.delete_rows(3, 1);
    table.delete_columns(1, 2);
    for (const Document &read : {document, reopened(document)}) {
      const Table saved = nth_of_type(read, ElementType::table, 0).as_table();
      EXPECT_EQ(saved.dimensions().rows, 3);
      EXPECT_EQ(saved.dimensions().columns, 3);
      EXPECT_EQ(first_span_in_row(saved, 0).columns, 2);
      EXPECT_EQ(first_span_in_row(saved, 1).rows, 2);
      EXPECT_EQ(text_of(read.root_element()), "ABCDEFG");
    }
  }
}

TEST(DocumentEdit,
     table_edits_retire_removed_handles_and_keep_surviving_columns) {
  for (const Document &document :
       {two_paragraph_text(), docx_of(docx_paragraphs)}) {
    const Table table = document.insert_table_before(
        nth_paragraph(document, 0).as_paragraph(), 3, 3);
    const Element first_column = table.first_column();
    const Element last_column = first_column.next_sibling().next_sibling();
    table.insert_columns(1, 1);
    EXPECT_EQ(table.first_column(), first_column);
    EXPECT_EQ(table.first_column().next_sibling().next_sibling().next_sibling(),
              last_column);
    table.delete_columns(1, 1);
    EXPECT_EQ(table.first_column().next_sibling().next_sibling(), last_column);
    const Element row = table.first_row().next_sibling();
    const Paragraph paragraph =
        nth_of_type(row, ElementType::paragraph, 0).as_paragraph();
    const Text text = document.append_text(paragraph, "removed row");
    table.delete_rows(1, 1);
    EXPECT_THROW((void)row.first_child(), std::out_of_range);
    EXPECT_THROW((void)text.content(), std::out_of_range);
    const Element cell =
        table.first_row().first_child().next_sibling().next_sibling();
    const Text in_cell = document.append_text(
        nth_of_type(cell, ElementType::paragraph, 0).as_paragraph(),
        "removed column");
    table.delete_columns(2, 1);
    EXPECT_THROW((void)last_column.as_table_column().style(),
                 std::out_of_range);
    EXPECT_THROW((void)cell.as_table_cell().span(), std::out_of_range);
    EXPECT_THROW((void)in_cell.content(), std::out_of_range);
    EXPECT_EQ(table.first_column(), first_column);
    EXPECT_EQ(text_of(reopened(document).root_element()),
              text_of(document.root_element()));
  }
}

TEST(DocumentEdit, a_paragraph_splits_and_merges_within_its_cell) {
  const Document fodt =
      DecodedFile(
          open_strategy::open_file(
              std::make_shared<MemoryFile>(
                  R"(<?xml version="1.0" encoding="UTF-8"?>)"
                  R"(<office:document office:mimetype=")"
                  R"(application/vnd.oasis.opendocument.text">)"
                  R"(<office:body><office:text><table:table>)"
                  R"(<table:table-column table:number-columns-repeated="2"/>)"
                  R"(<table:table-row><table:table-cell><text:p>ab</text:p>)"
                  R"(</table:table-cell><table:table-cell><text:p>c</text:p>)"
                  R"(</table:table-cell></table:table-row></table:table>)"
                  R"(</office:text></office:body></office:document>)"),
              {}, Logger::null()))
          .as_document_file()
          .document();
  const Document docx = docx_of(
      R"(<w:tbl><w:tblGrid><w:gridCol w:w="1000"/><w:gridCol w:w="1000"/>)"
      R"(</w:tblGrid><w:tr><w:tc><w:p><w:r><w:t>ab</w:t></w:r></w:p></w:tc>)"
      R"(<w:tc><w:p><w:r><w:t>c</w:t></w:r></w:p></w:tc></w:tr></w:tbl><w:p/>)");

  for (const Document &document : {fodt, docx}) {
    const Paragraph first =
        nth_of_type(document, ElementType::paragraph, 0).as_paragraph();
    const Element cell = first.parent();
    const std::uint32_t paragraphs = count_of(document, ElementType::paragraph);
    const Paragraph second = document.split_paragraph(first, Element());
    EXPECT_EQ(second.parent(), cell);
    for (const Document &read : {document, reopened(document)}) {
      const Element saved =
          nth_of_type(read, ElementType::table_cell, 0).first_child();
      EXPECT_EQ(text_of(saved), "");
      EXPECT_EQ(text_of(saved.next_sibling()), "ab");
      EXPECT_EQ(count_of(read, ElementType::paragraph), paragraphs + 1);
    }
    document.merge_paragraph_with_next(first);
    EXPECT_EQ(count_of(document, ElementType::paragraph), paragraphs);
    EXPECT_EQ(text_of(cell), "ab");
    EXPECT_ANY_THROW(document.merge_paragraph_with_next(first));
  }
}

TEST(DocumentEdit, a_comment_reads_as_an_annotation_in_its_paragraph) {
  const Document fodt =
      DecodedFile(
          open_strategy::open_file(
              std::make_shared<MemoryFile>(
                  R"(<?xml version="1.0" encoding="UTF-8"?>)"
                  R"(<office:document office:mimetype=")"
                  R"(application/vnd.oasis.opendocument.text">)"
                  R"(<office:body><office:text><text:p>a<office:annotation>)"
                  R"(<dc:creator>Ann</dc:creator>)"
                  R"(<dc:date>2024-05-01T09:30:00</dc:date>)"
                  R"(<text:p>note</text:p></office:annotation>b</text:p>)"
                  R"(</office:text></office:body></office:document>)"),
              {}, Logger::null()))
          .as_document_file()
          .document();
  const Document docx = package_of(
      {{"_rels/.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>)"
        R"(</Relationships>)"},
       {"word/_rels/document.xml.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/comments" Target="comments.xml"/>)"
        R"(</Relationships>)"},
       {"word/comments.xml",
        R"(<w:comments xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">)"
        R"(<w:comment w:id="0" w:author="Ann" w:date="2024-05-01T09:30:00Z">)"
        R"(<w:p><w:r><w:t>note</w:t></w:r></w:p></w:comment></w:comments>)"},
       {"word/document.xml",
        R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">)"
        R"(<w:body><w:p><w:commentRangeStart w:id="0"/><w:r><w:t>a</w:t></w:r>)"
        R"(<w:commentRangeEnd w:id="0"/><w:r><w:commentReference w:id="0"/>)"
        R"(</w:r><w:r><w:t>b</w:t></w:r></w:p></w:body></w:document>)"}});

  for (const Document &document : {fodt, docx}) {
    const Annotation annotation =
        nth_of_type(document, ElementType::annotation, 0).as_annotation();
    ASSERT_TRUE(annotation);
    EXPECT_EQ(annotation.author(), "Ann");
    EXPECT_TRUE(annotation.date().value_or("").starts_with("2024-05-01T09:30"));
    EXPECT_EQ(text_of(annotation.first_child()), "note");
    EXPECT_EQ(odr::text::translate(document), "ab\n");
    EXPECT_EQ(count_of(document, ElementType::paragraph), 2);
  }
}

TEST(DocumentEdit, a_comment_goes_in_edits_and_goes) {
  const Document odt =
      DecodedFile(open_strategy::open_file(
                      std::make_shared<MemoryFile>(
                          R"(<?xml version="1.0" encoding="UTF-8"?>)"
                          R"(<office:document office:mimetype=")"
                          R"(application/vnd.oasis.opendocument.text">)"
                          R"(<office:body><office:text><text:p>ab</text:p>)"
                          R"(</office:text></office:body></office:document>)"),
                      {}, Logger::null()))
          .as_document_file()
          .document();
  const Document docx = docx_of(R"(<w:p><w:r><w:t>ab</w:t></w:r></w:p>)");

  for (const Document &document : {odt, docx}) {
    const Text run = nth_of_type(document, ElementType::text, 0).as_text();
    const Annotation annotation = document.insert_annotation_after(
        run, "Ann", "2024-05-01T09:30:00Z", "a  note");
    EXPECT_EQ(annotation.previous_sibling(), run);
    const Annotation last = document.append_annotation(
        nth_of_type(document, ElementType::paragraph, 0).as_paragraph(), "", "",
        "");
    EXPECT_TRUE(last);
    EXPECT_THROW(std::ignore = document.insert_annotation_before(run, "", "",
                                                                 "two\nlines"),
                 std::invalid_argument);
    EXPECT_THROW(std::ignore = document.insert_annotation_before(
                     run, "", "1 May 2024", "text"),
                 std::invalid_argument);
    for (const char *date : {"2023-02-29T09:30:00Z", "2024-13-01T09:30:00Z",
                             "2024-05-00T09:30:00Z", "2024-05-01T24:01:00Z",
                             "2024-05-01T09:60:00Z", "2024-05-01T09:30:60Z",
                             "2024-05-01T09:30:00+14:01"}) {
      EXPECT_THROW(std::ignore =
                       document.insert_annotation_before(run, "", date, "text"),
                   std::invalid_argument)
          << date;
    }
    document.remove(document.insert_annotation_before(
        run, "", "2024-02-29T24:00:00.0-14:00", "midnight"));
    document.remove(document.insert_annotation_before(
        run, "", "2024-05-01T09:30:00.5+02:00", "zoned"));

    nth_of_type(annotation, ElementType::text, 0)
        .as_text()
        .set_content("a  changed note");
    for (const Document &read : {document, reopened(document)}) {
      const Annotation saved =
          nth_of_type(read, ElementType::annotation, 0).as_annotation();
      EXPECT_EQ(saved.author(), "Ann");
      EXPECT_EQ(saved.date(), "2024-05-01T09:30:00Z");
      EXPECT_EQ(text_of(saved), "a  changed note");
      EXPECT_EQ(count_of(read, ElementType::annotation), 2);
      EXPECT_EQ(odr::text::translate(read), "ab\n");
    }

    const Paragraph note =
        nth_of_type(annotation, ElementType::paragraph, 0).as_paragraph();
    std::ignore = document.split_paragraph(
        note, nth_of_type(annotation, ElementType::text, 0));
    EXPECT_EQ(count_of(reopened(document), ElementType::paragraph), 4);

    document.remove(annotation);
    EXPECT_EQ(count_of(reopened(document), ElementType::annotation), 1);
  }
  EXPECT_EQ(part_of(docx, "word/comments.xml").find("changed note"),
            std::string::npos);
}

TEST(DocumentEdit, a_pptx_picture_reads_as_a_frame_with_its_image) {
  const Document document = package_of(
      {{"ppt/presentation.xml",
        R"(<p:presentation xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
        R"(xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">)"
        R"(<p:sldIdLst><p:sldId id="256" r:id="rId1"/></p:sldIdLst></p:presentation>)"},
       {"ppt/_rels/presentation.xml.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide" Target="slides/slide1.xml"/>)"
        R"(</Relationships>)"},
       {"ppt/slides/_rels/slide1.xml.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/image" Target="../media/image1.png"/>)"
        R"(</Relationships>)"},
       {"ppt/media/image1.png", "not a png"},
       {"ppt/slides/slide1.xml",
        R"(<p:sld xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
        R"(xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" )"
        R"(xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">)"
        R"(<p:cSld><p:spTree><p:pic><p:nvPicPr><p:cNvPr id="2" name="Picture" )"
        R"(descr="a cover"/><p:cNvPicPr/><p:nvPr/></p:nvPicPr><p:blipFill>)"
        R"(<a:blip r:embed="rId2"/><a:stretch><a:fillRect/></a:stretch>)"
        R"(</p:blipFill><p:spPr><a:xfrm><a:off x="360000" y="0"/>)"
        R"(<a:ext cx="720000" cy="360000"/></a:xfrm></p:spPr></p:pic>)"
        R"(</p:spTree></p:cSld></p:sld>)"}});

  const Frame frame = nth_of_type(document, ElementType::frame, 0).as_frame();
  EXPECT_EQ(box_of(frame), "1.0 0.0 2.0 1.0");
  const Image image = nth_of_type(document, ElementType::image, 0).as_image();
  EXPECT_EQ(image.href(), "/ppt/media/image1.png");
  EXPECT_TRUE(image.is_internal());
  EXPECT_EQ(image.description(), "a cover");
  EXPECT_EQ(util::stream::read(*image.file()->stream()), "not a png");
}

TEST(DocumentEdit, docx_list_structure_refuses_edits_without_mutation) {
  const Document document =
      docx_of(R"(<w:p><w:pPr><w:numPr><w:numId w:val="1"/></w:numPr></w:pPr>)"
              R"(<w:r><w:t>one</w:t></w:r></w:p>)"
              R"(<w:p><w:pPr><w:numPr><w:numId w:val="1"/></w:numPr></w:pPr>)"
              R"(<w:r><w:t>two</w:t></w:r></w:p>)");
  const std::string before = part_of(document, "word/document.xml");
  const Element paragraph = nth_paragraph(document, 0);
  for (const Element element :
       {paragraph, paragraph.parent(), paragraph.parent().parent()}) {
    EXPECT_THROW(document.remove(element), UnsupportedOperation);
  }
  EXPECT_THROW((void)document.insert_paragraph_after(paragraph.as_paragraph()),
               UnsupportedOperation);
  EXPECT_EQ(part_of(document, "word/document.xml"), before);
  EXPECT_EQ(text_of(document.root_element()), "onetwo");
  nth_run(document, 0).as_text().set_content("edited");
  EXPECT_EQ(text_of(reopened(document).root_element()), "editedtwo");
}

TEST(DocumentEdit, every_way_to_an_element_keeps_it_editable) {
  const Document document = docx_of(R"(<w:p><w:r><w:t>one</w:t></w:r></w:p>)"
                                    R"(<w:p><w:r><w:t>two</w:t></w:r></w:p>)");
  const auto first_text = [](Element element) {
    while (element && element.type() != ElementType::text) {
      element = element.first_child();
    }
    return element;
  };
  const Element second = nth_paragraph(document, 1);
  first_text(second.previous_sibling()).as_text().set_content("a");
  for (const Element child : second.children()) {
    first_text(child).as_text().set_content("b");
  }
  first_text(second.parent().first_child().next_sibling())
      .as_text()
      .set_content("c");
  EXPECT_EQ(text_of(reopened(document).root_element()), "ac");
}

TEST(DocumentEdit, docx_appends_only_to_inline_containers) {
  const Document document = docx_of(
      R"(<w:tbl><w:tr><w:tc><w:p><w:r><w:t>one</w:t></w:r></w:p></w:tc></w:tr></w:tbl>)");
  const std::string before = part_of(document, "word/document.xml");
  EXPECT_THROW((void)document.append_text(document.root_element(), "bad"),
               UnsupportedOperation);
  EXPECT_THROW((void)document.append_text(
                   nth_of_type(document, ElementType::table_cell, 0), "bad"),
               UnsupportedOperation);
  EXPECT_EQ(part_of(document, "word/document.xml"), before);
  (void)document.append_text(nth_paragraph(document, 0), "two");
  EXPECT_EQ(text_of(reopened(document).root_element()), "onetwo");
}

TEST(DocumentEdit, pptx_text_edits_keep_one_text_node_per_run) {
  const Document document = pptx_of(pptx_paragraphs);
  const Text anchor = nth_run(document, 0).as_text();
  anchor.set_content("one  two\tthree");
  const Text before = document.insert_text_before(anchor, "before");
  const Text after = document.insert_text_after(anchor, "after");
  (void)document.append_text(after.parent(), "appended");
  EXPECT_EQ(before.style().font_style, FontStyle::italic);
  EXPECT_EQ(after.style().font_style, FontStyle::italic);
  EXPECT_EQ(text_of(document.root_element()),
            "beforeone  two\tthreeafterappendedplain");
  (void)document.split_paragraph(nth_paragraph(document, 0).as_paragraph(),
                                 anchor);
  document.remove(after);
  EXPECT_THROW((void)after.content(), std::out_of_range);
  pugi::xml_document xml;
  ASSERT_TRUE(
      xml.load_string(part_of(document, "ppt/slides/slide1.xml").c_str()));
  EXPECT_EQ(xml.select_nodes("//a:tab").size(), 0);
  for (const auto run : xml.select_nodes("//a:r")) {
    EXPECT_EQ(run.node().select_nodes("a:t").size(), 1);
  }
  EXPECT_EQ(text_of(reopened(document).root_element()),
            "beforeone  two\tthreeappendedplain");
}

TEST(DocumentEdit, pptx_rejects_unsupported_containers) {
  const Document document = pptx_of(pptx_paragraphs);
  const std::string before = part_of(document, "ppt/slides/slide1.xml");
  EXPECT_THROW((void)document.append_text(document.root_element(), "bad"),
               UnsupportedOperation);
  EXPECT_THROW((void)document.append_text(
                   nth_of_type(document, ElementType::frame, 0), "bad"),
               UnsupportedOperation);
  EXPECT_EQ(part_of(document, "ppt/slides/slide1.xml"), before);
}

TEST(DocumentEdit,
     ooxml_package_parts_allow_absolute_targets_and_missing_styles) {
  const Document presentation = pptx_of(
      pptx_paragraphs,
      R"(<p:bg><p:bgPr><a:solidFill><a:srgbClr val="123456"/></a:solidFill></p:bgPr></p:bg>)",
      "/ppt/slides/slide1.xml");
  const auto background = nth_of_type(presentation, ElementType::slide, 0)
                              .as_slide()
                              .page_layout()
                              .background_color;
  ASSERT_TRUE(background);
  EXPECT_EQ(background->rgb(), 0x123456U);
  EXPECT_EQ(text_of(reopened(presentation).root_element()), "oneplain");

  const Document document = package_of(
      {{"word/document.xml",
        R"(<w:document><w:body><w:p><w:r><w:t>unstyled</w:t></w:r></w:p></w:body></w:document>)"}});
  EXPECT_EQ(nth_run(document, 0).as_text().style().font_size, Measure("12pt"));
  EXPECT_EQ(text_of(reopened(document).root_element()), "unstyled");

  const Document workbook = package_of(
      {{"xl/workbook.xml",
        R"(<workbook><sheets><sheet name="s" sheetId="1" r:id="rId1"/></sheets></workbook>)"},
       {"xl/_rels/workbook.xml.rels",
        R"(<Relationships><Relationship Id="rId1" Target="/xl/worksheets/sheet1.xml"/></Relationships>)"},
       {"xl/styles.xml", "<styleSheet/>"},
       {"xl/worksheets/sheet1.xml",
        R"(<worksheet><sheetData><row r="1"><c r="A1" t="inlineStr"><is><t>cell</t></is></c></row></sheetData></worksheet>)"}});
  EXPECT_EQ(first_sheet(reopened(workbook)).cell(0, 0).value().text(), "cell");
}

// The code a page formats a computed result with.
TEST(DocumentEdit, a_sheet_cell_states_its_number_format) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:automatic-styles>)"
      R"(<number:percentage-style style:name="N1">)"
      R"(<number:number number:decimal-places="1")"
      R"( number:min-integer-digits="1"/><number:text>%</number:text>)"
      R"(</number:percentage-style>)"
      R"(<style:style style:name="ce1" style:family="table-cell")"
      R"( style:data-style-name="N1"/>)"
      R"(</office:automatic-styles>)"
      R"(<office:body><office:spreadsheet><table:table table:name="s">)"
      R"(<table:table-row>)"
      R"(<table:table-cell table:style-name="ce1" office:value-type="percentage")"
      R"( office:value="0.25"><text:p>25.0%</text:p></table:table-cell>)"
      R"(<table:table-cell office:value-type="float" office:value="1">)"
      R"(<text:p>1</text:p></table:table-cell>)"
      R"(</table:table-row></table:table>)"
      R"(</office:spreadsheet></office:body></office:document>)";
  const Document sheet =
      DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(source),
                                           {}, Logger::null()))
          .as_document_file()
          .document();
  EXPECT_EQ(first_sheet(sheet).cell(0, 0).number_format(), "0.0%");
  EXPECT_EQ(first_sheet(sheet).cell(1, 0).number_format(), std::nullopt);

  const Document workbook = package_of(
      {{"xl/workbook.xml",
        R"(<workbook><sheets><sheet name="s" sheetId="1" r:id="rId1"/></sheets></workbook>)"},
       {"xl/_rels/workbook.xml.rels",
        R"(<Relationships><Relationship Id="rId1" Target="/xl/worksheets/sheet1.xml"/></Relationships>)"},
       {"xl/styles.xml",
        R"(<styleSheet><numFmts><numFmt numFmtId="164" formatCode="0.0%"/></numFmts>)"
        R"(<cellXfs><xf numFmtId="0"/><xf numFmtId="164"/><xf numFmtId="10"/></cellXfs>)"
        R"(</styleSheet>)"},
       {"xl/worksheets/sheet1.xml",
        R"(<worksheet><sheetData><row r="1">)"
        R"(<c r="A1" s="1"><v>0.25</v></c><c r="B1" s="2"><v>0.25</v></c>)"
        R"(<c r="C1" s="0"><v>1</v></c></row></sheetData></worksheet>)"}});
  EXPECT_EQ(first_sheet(workbook).cell(0, 0).number_format(), "0.0%");
  EXPECT_EQ(first_sheet(workbook).cell(1, 0).number_format(), "0.00%");
  EXPECT_EQ(first_sheet(workbook).cell(2, 0).number_format(), std::nullopt);
}

TEST(DocumentEdit,
     an_empty_cell_states_the_number_format_of_its_row_or_column) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:automatic-styles>)"
      R"(<number:percentage-style style:name="N1">)"
      R"(<number:number number:decimal-places="1")"
      R"( number:min-integer-digits="1"/><number:text>%</number:text>)"
      R"(</number:percentage-style>)"
      R"(<style:style style:name="ce1" style:family="table-cell")"
      R"( style:data-style-name="N1"/>)"
      R"(</office:automatic-styles>)"
      R"(<office:body><office:spreadsheet><table:table table:name="s">)"
      R"(<table:table-column table:default-cell-style-name="ce1"/>)"
      R"(<table:table-column/>)"
      R"(<table:table-row><table:table-cell/><table:table-cell/>)"
      R"(</table:table-row></table:table>)"
      R"(</office:spreadsheet></office:body></office:document>)";
  const Document sheet =
      DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(source),
                                           {}, Logger::null()))
          .as_document_file()
          .document();
  EXPECT_EQ(first_sheet(sheet).cell_number_format(0, 0), "0.0%");
  EXPECT_EQ(first_sheet(sheet).cell_number_format(1, 0), std::nullopt);

  const Document workbook = package_of(
      {{"xl/workbook.xml",
        R"(<workbook><sheets><sheet name="s" sheetId="1" r:id="rId1"/></sheets></workbook>)"},
       {"xl/_rels/workbook.xml.rels",
        R"(<Relationships><Relationship Id="rId1" Target="/xl/worksheets/sheet1.xml"/></Relationships>)"},
       {"xl/styles.xml",
        R"(<styleSheet><numFmts><numFmt numFmtId="164" formatCode="0.0%"/></numFmts>)"
        R"(<cellXfs><xf numFmtId="0"/><xf numFmtId="164"/><xf numFmtId="10"/></cellXfs>)"
        R"(</styleSheet>)"},
       {"xl/worksheets/sheet1.xml",
        R"(<worksheet><cols><col min="1" max="1" style="1"/></cols>)"
        R"(<sheetData><row r="2" s="2" customFormat="1"/></sheetData>)"
        R"(</worksheet>)"}});
  EXPECT_EQ(first_sheet(workbook).cell_number_format(0, 0), "0.0%");
  EXPECT_EQ(first_sheet(workbook).cell_number_format(1, 1), "0.00%");
  EXPECT_EQ(first_sheet(workbook).cell_number_format(1, 0), std::nullopt);
}

namespace {

/// The types of @p paragraph 's children, a span or a `w:r` seen through.
std::string shape_of(const Element paragraph) {
  std::string result;
  for (const Element child : paragraph.children()) {
    if (child.type() == ElementType::span) {
      result += shape_of(child);
    } else if (child.type() == ElementType::text) {
      result += child.as_text().content();
    } else if (child.type() == ElementType::line_break) {
      result += "|";
    }
  }
  return result;
}

} // namespace

TEST(DocumentEdit, a_soft_line_break_in_a_run_is_three_ops) {
  const Document document = two_paragraph_text();
  const Element run = run_at(document, 0, 2);

  document.edit(ops(R"({"op":"deleteText","id":)" + id_of(run) +
                    R"(,"offset":4,"text":"ee"},)"
                    R"({"op":"insertRun","after":)" +
                    id_of(run) + R"(,"text":"ee","id":"0:1"},)" +
                    R"({"op":"insertLineBreak","after":)" + id_of(run) +
                    R"(,"id":"0:2"})"));

  EXPECT_EQ(shape_of(paragraph_at(document, 0)), "one two thr|ee");
  EXPECT_EQ(shape_of(paragraph_at(reopened(document), 0)), "one two thr|ee");
  document.edit(ops(R"({"op":"removeElement","id":"0:2"})"));
  EXPECT_EQ(shape_of(paragraph_at(document, 0)), "one two three");
}

TEST(DocumentEdit, a_line_break_goes_before_a_run_or_last_in_a_paragraph) {
  const Document document = two_paragraph_text();

  document.edit(ops(R"({"op":"insertLineBreak","before":)" +
                    id_of(run_at(document, 0, 0)) +
                    R"(,"id":"0:1"},)"
                    R"({"op":"insertLineBreak","parent":)" +
                    id_of(paragraph_at(document, 1)) + R"(,"id":"0:2"})"));

  EXPECT_EQ(shape_of(paragraph_at(document, 0)), "|one two three");
  EXPECT_EQ(shape_of(paragraph_at(document, 1)), "second|");
}

TEST(DocumentEdit, a_line_break_into_something_not_a_paragraph_refuses) {
  const Document document = two_paragraph_text();
  const Element span = run_at(document, 0, 1).parent();

  EXPECT_THROW(document.edit(ops(R"({"op":"insertLineBreak","parent":)" +
                                 id_of(span) + R"(,"id":"0:1"})")),
               std::invalid_argument);
}

TEST(DocumentEdit, docx_a_line_break_goes_into_the_runs_w_r) {
  const Document document = docx_of(docx_paragraphs + R"(<w:p/>)");

  document.edit(ops(R"({"op":"insertLineBreak","after":)" +
                    id_of(nth_run(document, 0)) +
                    R"(,"id":"0:1"},)"
                    R"({"op":"insertLineBreak","parent":)" +
                    id_of(nth_of_type(document, ElementType::paragraph, 3)) +
                    R"(,"id":"0:2"})"));

  const std::string xml = part_of(document, "word/document.xml");
  EXPECT_NE(
      xml.find(R"(<w:r><w:rPr><w:i/></w:rPr><w:t>one</w:t><w:br/></w:r>)"),
      std::string::npos);
  EXPECT_NE(xml.find(R"(<w:p><w:r><w:br/></w:r></w:p>)"), std::string::npos);
  const Document saved = reopened(document);
  EXPECT_EQ(shape_of(nth_of_type(saved, ElementType::paragraph, 0)), "one|");
  EXPECT_EQ(shape_of(nth_of_type(saved, ElementType::paragraph, 3)), "|");
}

TEST(DocumentEdit, pptx_a_line_break_sits_beside_the_runs_a_r) {
  const Document document =
      pptx_of(pptx_paragraphs + R"(<a:p><a:endParaRPr lang="en"/></a:p>)");

  document.edit(ops(R"({"op":"insertLineBreak","after":)" +
                    id_of(nth_run(document, 0)) +
                    R"(,"id":"0:1"},)"
                    R"({"op":"insertLineBreak","before":)" +
                    id_of(nth_run(document, 1)) +
                    R"(,"id":"0:2"},)"
                    R"({"op":"insertLineBreak","parent":)" +
                    id_of(nth_of_type(document, ElementType::paragraph, 2)) +
                    R"(,"id":"0:3"})"));

  const std::string xml = part_of(document, "ppt/slides/slide1.xml");
  EXPECT_NE(
      xml.find(
          R"(<a:t>one</a:t></a:r><a:br><a:rPr lang="en" i="1"/></a:br></a:p>)"),
      std::string::npos);
  EXPECT_NE(xml.find(R"(<a:p><a:br/><a:r><a:t>plain</a:t></a:r></a:p>)"),
            std::string::npos);
  EXPECT_NE(
      xml.find(
          R"(<a:p><a:br><a:rPr lang="en"/></a:br><a:endParaRPr lang="en"/></a:p>)"),
      std::string::npos);
  const Document saved = reopened(document);
  EXPECT_EQ(shape_of(nth_of_type(saved, ElementType::paragraph, 0)), "one|");
  EXPECT_EQ(shape_of(nth_of_type(saved, ElementType::paragraph, 1)), "|plain");
}

TEST(DocumentEdit, docx_a_font_and_a_position_are_written_in_schema_order) {
  const Document document = docx_of(
      R"(<w:p><w:r><w:rPr><w:rFonts w:asciiTheme="minorHAnsi" w:eastAsia="SimSun"/>)"
      R"(<w:shd w:val="clear" w:fill="FF0000"/><w:lang w:val="en"/></w:rPr>)"
      R"(<w:t>one</w:t></w:r></w:p>)");
  const Element run = nth_run(document, 0);

  document.edit(ops(style_op(run, R"({"font":"Arial","position":"sub"})")));

  EXPECT_EQ(run.as_text().style().font_name, "Arial");
  EXPECT_EQ(run.as_text().style().font_position, FontPosition::sub);
  EXPECT_NE(
      part_of(document, "word/document.xml")
          .find(R"(<w:rPr><w:rFonts w:eastAsia="SimSun" w:ascii="Arial" )"
                R"(w:hAnsi="Arial"/><w:shd w:val="clear" w:fill="FF0000"/>)"
                R"(<w:vertAlign w:val="subscript"/><w:lang w:val="en"/>)"),
      std::string::npos);
  EXPECT_EQ(nth_run(reopened(document), 0).as_text().style().font_position,
            FontPosition::sub);
}

TEST(DocumentEdit, pptx_a_font_and_a_position_are_written_into_a_rPr) {
  const Document document = pptx_of(pptx_paragraphs);
  const Element run = nth_run(document, 0);

  document.edit(ops(style_op(run, R"({"font":"Arial","position":"super",)"
                                  R"("color":"#ff0000"})")));

  EXPECT_EQ(run.as_text().style().font_name, "Arial");
  EXPECT_EQ(run.as_text().style().font_position, FontPosition::super);
  EXPECT_NE(part_of(document, "ppt/slides/slide1.xml")
                .find(R"(<a:rPr lang="en" i="1" baseline="30000">)"
                      R"(<a:solidFill><a:srgbClr val="FF0000"/></a:solidFill>)"
                      R"(<a:latin typeface="Arial"/></a:rPr>)"),
            std::string::npos);
}

TEST(DocumentEdit, a_colour_of_null_is_automatic_in_every_format) {
  const Document odt = two_paragraph_text();
  const Element odt_run = run_at(odt, 0, 1);
  odt.edit(ops(style_op(odt_run, R"({"color":"#ff0000","bold":true})") + "," +
               style_op(odt_run, R"({"color":null})")));
  ASSERT_TRUE(odt_run.as_text().style().font_color.has_value());
  EXPECT_EQ(odt_run.as_text().style().font_color->alpha, 0);
  EXPECT_EQ(odt_run.as_text().style().font_weight, FontWeight::bold);

  const Document docx = docx_of(docx_paragraphs);
  const Element docx_run = nth_run(docx, 2);
  docx.edit(ops(style_op(docx_run, R"({"color":"#ff0000"})") + "," +
                style_op(docx_run, R"({"color":null})")));
  ASSERT_TRUE(docx_run.as_text().style().font_color.has_value());
  EXPECT_EQ(docx_run.as_text().style().font_color->alpha, 0);
  EXPECT_NE(
      part_of(docx, "word/document.xml").find(R"(<w:color w:val="auto"/>)"),
      std::string::npos);

  const Document pptx = pptx_of(pptx_paragraphs);
  const Element pptx_run = nth_run(pptx, 1);
  pptx.edit(ops(style_op(pptx_run, R"({"color":"#ff0000"})") + "," +
                style_op(pptx_run, R"({"color":null})")));
  EXPECT_EQ(pptx_run.as_text().style().font_color, std::nullopt);
  EXPECT_EQ(part_of(pptx, "ppt/slides/slide1.xml").find("a:solidFill"),
            std::string::npos);
}

TEST(DocumentEdit, odt_automatic_is_the_window_font_colour) {
  const Document document = two_paragraph_text();
  const Element run = run_at(document, 0, 1);
  const auto saved = [&] {
    return std::string(document.save_to_memory().memory_data().value());
  };

  document.edit(ops(style_op(run, R"({"color":"#ff0000"})") + "," +
                    style_op(run, R"({"color":null})")));
  EXPECT_NE(saved().find(R"(<style:text-properties )"
                         R"(style:use-window-font-color="true"/>)"),
            std::string::npos);

  document.edit(ops(style_op(run, R"({"color":"#00ff00"})")));
  EXPECT_NE(saved().find(R"(<style:text-properties fo:color="#00ff00"/>)"),
            std::string::npos);
}

TEST(DocumentEdit, docx_automatic_in_a_link_is_the_colour_of_the_link) {
  const Document document =
      docx_of("<w:p><w:hyperlink w:anchor=\"x\"><w:r><w:t>link</w:t></w:r>"
              "</w:hyperlink></w:p>");
  const Element run = run_at(document, 0, 0);

  document.edit(ops(style_op(run, R"({"color":"#ff0000"})") + "," +
                    style_op(run, R"({"color":null})")));

  EXPECT_FALSE(run.as_text().style().font_color.has_value());
  EXPECT_EQ(part_of(document, "word/document.xml").find("w:color"),
            std::string::npos);
}

TEST(DocumentEdit, odt_automatic_in_a_link_is_the_colour_of_the_link) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text><text:p>)"
      R"(<text:a xlink:href="http://example.org">link</text:a>)"
      R"(</text:p></office:text></office:body></office:document>)";
  const Document document =
      DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(source),
                                           {}, Logger::null()))
          .as_document_file()
          .document();
  const Element run = run_at(document, 0, 0);

  document.edit(ops(style_op(run, R"({"color":"#ff0000"})") + "," +
                    style_op(run, R"({"color":null})")));

  EXPECT_FALSE(run.as_text().style().font_color.has_value());
  const std::string saved(document.save_to_memory().memory_data().value());
  EXPECT_EQ(saved.find("use-window-font-color"), std::string::npos);
}

namespace {

/// An odt whose list numbers its first level `1.` and its second `a)`:
/// before, 1. a, a) x, 2. b, 3. c, after.
Document listed_text(const std::string &first_item = "<text:list-item>") {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text"><office:automatic-styles>)"
      R"(<text:list-style style:name="L1">)"
      R"(<text:list-level-style-number text:level="1" style:num-format="1" )"
      R"(style:num-suffix="."/>)"
      R"(<text:list-level-style-number text:level="2" style:num-format="a" )"
      R"x(style:num-suffix=")"/>)x"
      R"(</text:list-style></office:automatic-styles>)"
      R"(<office:body><office:text><text:p>before</text:p>)"
      R"(<text:list text:style-name="L1">)" +
      first_item +
      R"(<text:p>a</text:p><text:list><text:list-item><text:p>x</text:p>)"
      R"(</text:list-item></text:list></text:list-item>)"
      R"(<text:list-item><text:p>b</text:p></text:list-item>)"
      R"(<text:list-item><text:p>c</text:p></text:list-item></text:list>)"
      R"(<text:p>after</text:p></office:text></office:body></office:document>)";
  return DecodedFile(
             open_strategy::open_file(std::make_shared<MemoryFile>(source), {},
                                      Logger::null()))
      .as_document_file()
      .document();
}

/// A docx of the same shape, its numbering `%1.` and `%1.%2.`.
Document listed_docx() {
  const auto item = [](const char *level, const char *text) {
    return std::string(R"(<w:p><w:pPr><w:numPr><w:ilvl w:val=")") + level +
           R"("/><w:numId w:val="1"/></w:numPr></w:pPr><w:r><w:t>)" + text +
           "</w:t></w:r></w:p>";
  };
  return package_of(
      {{"_rels/.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>)"
        R"(</Relationships>)"},
       {"word/_rels/document.xml.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/numbering" Target="numbering.xml"/>)"
        R"(</Relationships>)"},
       {"word/numbering.xml",
        R"(<w:numbering xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">)"
        R"(<w:abstractNum w:abstractNumId="0">)"
        R"(<w:lvl w:ilvl="0"><w:start w:val="1"/><w:numFmt w:val="decimal"/><w:lvlText w:val="%1."/></w:lvl>)"
        R"(<w:lvl w:ilvl="1"><w:start w:val="1"/><w:numFmt w:val="decimal"/><w:lvlText w:val="%1.%2."/></w:lvl>)"
        R"(</w:abstractNum><w:num w:numId="1"><w:abstractNumId w:val="0"/></w:num>)"
        R"(</w:numbering>)"},
       {"word/document.xml",
        R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">)"
        R"(<w:body><w:p><w:r><w:t>before</w:t></w:r></w:p>)" +
            item("0", "a") + item("1", "x") + item("0", "b") + item("0", "c") +
            R"(<w:p><w:r><w:t>after</w:t></w:r></w:p></w:body></w:document>)"}});
}

/// The text of @p element, a list as `( … )` and an item as its marker and
/// `{ … }`.
std::string outline(const Element element) {
  std::string result;
  const auto children = [&](const char *separator) {
    std::string joined;
    bool first = true;
    for (const Element child : element.children()) {
      joined += (first ? "" : separator) + outline(child);
      first = false;
    }
    return joined;
  };
  switch (element.type()) {
  case ElementType::paragraph:
    return text_of(element);
  case ElementType::list:
    return "(" + children(" ") + ")";
  case ElementType::list_item:
    return element.as_list_item().marker() + "{" + children(" ") + "}";
  default:
    return children(" | ");
  }
}

/// The first paragraph under @p element whose text is @p text.
Element paragraph_with(const Element element, const std::string &text) {
  if (element.type() == ElementType::paragraph && text_of(element) == text) {
    return element;
  }
  for (const Element child : element.children()) {
    if (const Element found = paragraph_with(child, text)) {
      return found;
    }
  }
  return {};
}

Element paragraph_with(const Document &document, const std::string &text) {
  return paragraph_with(document.root_element(), text);
}

Element last_child(const Element element) {
  Element last;
  for (const Element child : element.children()) {
    last = child;
  }
  return last;
}

} // namespace

/// `listed_text`'s list as drawingml numbers it.
Document listed_pptx() {
  const auto p = [](const std::string &properties, const std::string &text) {
    return "<a:p>" + properties + "<a:r><a:t>" + text + "</a:t></a:r></a:p>";
  };
  const std::string number =
      R"(<a:pPr><a:buAutoNum type="arabicPeriod"/></a:pPr>)";
  return pptx_of(p("", "before") + p(number, "a") +
                 p(R"(<a:pPr lvl="1"><a:buAutoNum type="alphaLcParenR"/>)"
                   R"(</a:pPr>)",
                   "x") +
                 p(number, "b") + p(number, "c") + p("", "after"));
}

TEST(DocumentEdit, pptx_items_split_and_merge) {
  const Document document = listed_pptx();
  const std::string start = "before | (1.{a (a){x})} 2.{b} 3.{c}) | after";
  ASSERT_EQ(outline(document.root_element()), start);
  const Element c = paragraph_with(document, "c");

  const Paragraph tail =
      document.split_paragraph(c.as_paragraph(), last_child(c));
  EXPECT_EQ(tail.parent().type(), ElementType::list_item);
  // an item that holds no text shows no marker and counts nothing
  const std::string split = "before | (1.{a (a){x})} 2.{b} 3.{c} {}) | after";
  EXPECT_EQ(outline(document.root_element()), split);
  EXPECT_EQ(outline(reopened(document).root_element()), split);
  document.merge_paragraph_with_next(c.as_paragraph());
  EXPECT_EQ(outline(document.root_element()), start);

  const Element x = paragraph_with(document, "x");
  const Element b = paragraph_with(document, "b");
  const Element last = last_child(x);
  document.merge_paragraph_with_next(x.as_paragraph());
  EXPECT_EQ(outline(document.root_element()),
            "before | (1.{a (a){xb})} 2.{c}) | after");
  EXPECT_EQ(outline(reopened(document).root_element()),
            "before | (1.{a (a){xb})} 2.{c}) | after");
  std::ignore =
      document.unmerge_paragraph(x.as_paragraph(), last, b.identifier());
  EXPECT_EQ(outline(document.root_element()), start);
}

TEST(DocumentEdit, a_pptx_list_tells_the_page_how_it_counts) {
  HtmlConfig config;
  config.editable = true;
  std::ostringstream out;
  html::translate(listed_pptx(), config, Logger::null())
      .write_html("slide0.html", out);
  const std::string page = out.str();
  // the first item, and a nested one, start their counter
  EXPECT_NE(page.find(R"(data-odr-count="{&quot;counter&quot;:)"
                      R"(&quot;txBody:)"),
            std::string::npos);
  EXPECT_NE(page.find(R"(&quot;restart&quot;:true)"), std::string::npos);
  // drawingml cannot start a numbering again where it would go on
  EXPECT_NE(page.find(R"(&quot;restarts&quot;:false)"), std::string::npos);
}

TEST(DocumentEdit, pptx_paragraphs_go_into_lists_and_out) {
  const Document document = listed_pptx();
  const auto set = [&](const char *text, const ListType type,
                       const std::uint32_t level) {
    paragraph_with(document, text)
        .as_paragraph()
        .set_list(ParagraphList(type, level));
  };
  set("after", ListType::ordered, 0);
  set("before", ListType::unordered, 0);
  EXPECT_EQ(outline(document.root_element()),
            "(•{before}) | (1.{a (a){x})} 2.{b} 3.{c} 4.{after})");
  EXPECT_EQ(paragraph_with(document, "after").as_paragraph().list(),
            ParagraphList(ListType::ordered, 0));

  // a bullet starts the numbering after it again
  set("b", ListType::unordered, 0);
  EXPECT_EQ(outline(document.root_element()),
            "(•{before}) | (1.{a (a){x})}) | (•{b}) | (1.{c} 2.{after})");
  // a paragraph out of its list counts nothing and starts nothing
  paragraph_with(document, "b").as_paragraph().remove_list();
  const std::string removed =
      "(•{before}) | (1.{a (a){x})}) | b | (2.{c} 3.{after})";
  EXPECT_EQ(outline(document.root_element()), removed);
  EXPECT_EQ(outline(reopened(document).root_element()), removed);

  EXPECT_THROW(set("x", ListType::ordered, 2), UnsupportedOperation);
  EXPECT_THROW(paragraph_with(document, "c").as_paragraph().set_list_start(5),
               UnsupportedOperation);

  paragraph_with(document, "c")
      .as_paragraph()
      .set_list_label(ListLabel::numbered(ListNumberFormat::roman_upper));
  paragraph_with(document, "before")
      .as_paragraph()
      .set_list_label(ListLabel::bulleted("–"));
  const std::string labelled =
      "(–{before}) | (I.{a (a){x})}) | b | (II.{c} III.{after})";
  EXPECT_EQ(outline(document.root_element()), labelled);
  EXPECT_EQ(outline(reopened(document).root_element()), labelled);
  EXPECT_THROW(
      paragraph_with(document, "c")
          .as_paragraph()
          .set_list_label(ListLabel::numbered(ListNumberFormat::decimal_zero)),
      UnsupportedOperation);
}

TEST(DocumentEdit, a_split_in_a_list_item_opens_the_next_item) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const bool docx =
        document.file_type() == FileType::office_open_xml_document;
    const Element a = paragraph_with(document, "a");

    const Paragraph tail =
        document.split_paragraph(a.as_paragraph(), last_child(a));

    EXPECT_EQ(tail.parent().type(), ElementType::list_item);
    EXPECT_EQ(outline(document.root_element()),
              docx ? "before | (1.{a} 2.{ (2.1.{x})} 3.{b} 4.{c}) | after"
                   : "before | (1.{a} 2.{ (a){x})} 3.{b} 4.{c}) | after");
  }
}

TEST(DocumentEdit, a_list_item_tells_how_it_was_counted) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const ListCount b =
        paragraph_with(document, "b").parent().as_list_item().count().value();
    EXPECT_FALSE(b.counter().empty());
    EXPECT_EQ(b.level(), 0U);
    EXPECT_EQ(b.definition().format(), ListNumberFormat::decimal);
    EXPECT_EQ(b.definition().start(), 1U);
    EXPECT_FALSE(b.restarts());
    EXPECT_TRUE(b.above().empty());

    const ListCount x =
        paragraph_with(document, "x").parent().as_list_item().count().value();
    EXPECT_EQ(x.counter(), b.counter());
    EXPECT_EQ(x.level(), 1U);
    ASSERT_EQ(x.above().size(), 1U);
    EXPECT_EQ(x.above()[0].format(), ListNumberFormat::decimal);
  }
  EXPECT_FALSE(ListItem().count().has_value());
}

TEST(DocumentEdit, the_item_enter_opened_at_an_end_merges_back) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const std::string before = outline(document.root_element());
    const Element c = paragraph_with(document, "c");

    std::ignore = document.split_paragraph(c.as_paragraph(), last_child(c));
    document.merge_paragraph_with_next(c.as_paragraph());

    EXPECT_EQ(outline(document.root_element()), before);
  }
}

TEST(DocumentEdit, a_merge_takes_the_next_item_and_leaves_its_list) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const bool docx =
        document.file_type() == FileType::office_open_xml_document;
    const Element x = paragraph_with(document, "x");
    const Element b = paragraph_with(document, "b");
    const Element last = last_child(x);

    document.merge_paragraph_with_next(x.as_paragraph());
    EXPECT_EQ(outline(document.root_element()),
              docx ? "before | (1.{a (1.1.{xb})} 2.{c}) | after"
                   : "before | (1.{a (a){xb})} 2.{c}) | after");

    const Paragraph back =
        document.unmerge_paragraph(x.as_paragraph(), last, b.identifier());
    EXPECT_EQ(back, b);
    EXPECT_EQ(outline(document.root_element()),
              docx ? "before | (1.{a (1.1.{x})} 2.{b} 3.{c}) | after"
                   : "before | (1.{a (a){x})} 2.{b} 3.{c}) | after");
  }
}

TEST(DocumentEdit, a_merge_across_the_ends_of_a_list) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const bool docx =
        document.file_type() == FileType::office_open_xml_document;
    const Element before = paragraph_with(document, "before");
    const Element a = paragraph_with(document, "a");

    document.merge_paragraph_with_next(
        paragraph_with(document, "c").as_paragraph());
    // the first item keeps its nested list, and with no paragraph, no
    // number; LibreOffice opens the level the nested list skips, so b is 2
    document.merge_paragraph_with_next(before.as_paragraph());
    EXPECT_EQ(outline(document.root_element()),
              docx ? "beforea | ({(1.1.{x})} 2.{b} 3.{cafter})"
                   : "beforea | ({(a){x})} 2.{b} 3.{cafter})");

    static_cast<void>(document.unmerge_paragraph(
        before.as_paragraph(), nth_run(document, 0), a.identifier()));
    EXPECT_EQ(outline(document.root_element()),
              docx ? "before | (1.{a (1.1.{x})} 2.{b} 3.{cafter})"
                   : "before | (1.{a (a){x})} 2.{b} 3.{cafter})");
  }
}

TEST(DocumentEdit, a_merge_passes_an_item_a_removal_left_empty) {
  const Document document = listed_text();
  const std::string start = outline(document.root_element());
  const Element x = paragraph_with(document, "x");
  const Element b = paragraph_with(document, "b");
  const Element c = paragraph_with(document, "c");
  const Element after = paragraph_with(document, "after");
  const Element x_end = last_child(x);
  const Element c_end = last_child(c);

  document.remove(b);
  document.merge_paragraph_with_next(x.as_paragraph());
  EXPECT_TRUE(paragraph_with(document, "xc"));
  document.merge_paragraph_with_next(x.as_paragraph());
  EXPECT_TRUE(paragraph_with(document, "xcafter"));

  std::ignore =
      document.unmerge_paragraph(x.as_paragraph(), c_end, after.identifier());
  std::ignore =
      document.unmerge_paragraph(x.as_paragraph(), x_end, c.identifier());
  std::ignore = document.restore(b.identifier());
  EXPECT_EQ(outline(reopened(document).root_element()), start);
}

TEST(DocumentEdit, a_merge_is_taken_back_behind_an_item_left_empty) {
  const Document document = listed_text();
  const Element c = paragraph_with(document, "c");
  const Element after = paragraph_with(document, "after");
  const nlohmann::json list = {{"type", "ordered"}, {"level", 0}};
  EditReplay replay(document);
  const auto apply = [&](const nlohmann::json &ops) {
    std::ignore = replay.apply({{"version", 3}, {"ops", ops}});
  };

  apply({{{"op", "mergeParagraph"},
          {"paragraph", c.identifier()},
          {"next", after.identifier()}},
         {{"op", "insertParagraph"}, {"after", c.identifier()}, {"id", "1:1"}},
         {{"op", "setParagraphList"},
          {"id", "1:1"},
          {"from", list},
          {"list", nullptr}}});
  apply({{{"op", "setParagraphList"},
          {"id", "1:1"},
          {"from", nullptr},
          {"list", list}},
         {{"op", "removeElement"}, {"id", "1:1"}},
         {{"op", "splitParagraph"},
          {"paragraph", c.identifier()},
          {"after", c.first_child().identifier()},
          {"id", after.identifier()}}});

  EXPECT_TRUE(paragraph_with(document, "c"));
  EXPECT_TRUE(paragraph_with(document, "after"));
}

TEST(DocumentEdit, a_list_change_behind_an_item_left_empty_is_refused_whole) {
  const Document document = listed_text();
  document.remove(paragraph_with(document, "c"));
  const std::string before = outline(document.root_element());

  EXPECT_THROW(paragraph_with(document, "after")
                   .as_paragraph()
                   .set_list(ParagraphList(ListType::ordered, 1)),
               UnsupportedOperation);

  EXPECT_EQ(outline(document.root_element()), before);
}

TEST(DocumentEdit, a_merge_that_empties_a_list_takes_it_away) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const Element a = paragraph_with(document, "a");
    const Element x = paragraph_with(document, "x");
    const Element last = last_child(a);

    document.merge_paragraph_with_next(a.as_paragraph());
    EXPECT_EQ(outline(document.root_element()),
              "before | (1.{ax} 2.{b} 3.{c}) | after");

    static_cast<void>(
        document.unmerge_paragraph(a.as_paragraph(), last, x.identifier()));
    EXPECT_EQ(outline(a.parent().parent()).substr(0, 7), "(1.{a (");
  }
}

TEST(DocumentEdit, odt_a_split_item_leaves_its_start_value_behind) {
  const Document document =
      listed_text(R"(<text:list-item text:start-value="5" xml:id="i1">)");
  const Element a = paragraph_with(document, "a");

  static_cast<void>(document.split_paragraph(a.as_paragraph(), last_child(a)));

  EXPECT_EQ(outline(document.root_element()),
            "before | (5.{a} 6.{ (a){x})} 7.{b} 8.{c}) | after");
  const std::string saved(document.save_to_memory().memory_data().value());
  EXPECT_EQ(saved.find("xml:id"), saved.rfind("xml:id"));
  EXPECT_EQ(saved.find("start-value"), saved.rfind("start-value"));
}

TEST(DocumentEdit, docx_a_split_item_is_a_w_p_with_the_w_numPr) {
  const Document document = listed_docx();
  const Element b = paragraph_with(document, "b");

  static_cast<void>(document.split_paragraph(b.as_paragraph(), {}));

  EXPECT_NE(part_of(document, "word/document.xml")
                .find(R"(<w:p><w:pPr><w:numPr><w:ilvl w:val="0"/>)"
                      R"(<w:numId w:val="1"/></w:numPr></w:pPr></w:p>)"
                      R"(<w:p><w:pPr><w:numPr><w:ilvl w:val="0"/>)"
                      R"(<w:numId w:val="1"/></w:numPr></w:pPr><w:r><w:t>b)"),
            std::string::npos);
  EXPECT_EQ(outline(reopened(document).root_element()),
            "before | (1.{a (1.1.{x})} 2.{} 3.{b} 4.{c}) | after");
}

TEST(DocumentEdit, a_delete_across_items_replays_as_the_page_sends_it) {
  // `test/browser/text/lists.html`, a selection from after `a` to before `c`
  const Document document = listed_text();
  ASSERT_EQ(text_of(paragraph_with(document, "x")), "x");

  document.edit(ops(R"({"op":"removeElement","id":11},)"
                    R"({"op":"mergeParagraph","paragraph":6,"next":10},)"
                    R"({"op":"removeElement","id":14},)"
                    R"({"op":"mergeParagraph","paragraph":6,"next":13},)"
                    R"({"op":"mergeParagraph","paragraph":6,"next":16})"));

  EXPECT_EQ(outline(document.root_element()), "before | (1.{ac}) | after");
}

TEST(DocumentEdit, docx_a_list_emptied_item_by_item_comes_back) {
  const Document document =
      docx_of(R"(<w:p><w:r><w:t>before</w:t></w:r></w:p>)"
              R"(<w:p><w:pPr><w:numPr><w:numId w:val="1"/></w:numPr></w:pPr>)"
              R"(<w:r><w:t>one</w:t></w:r></w:p>)"
              R"(<w:p><w:pPr><w:numPr><w:numId w:val="1"/></w:numPr></w:pPr>)"
              R"(<w:r><w:t>two</w:t></w:r></w:p>)");
  const std::string saved = part_of(document, "word/document.xml");
  const Paragraph before = paragraph_with(document, "before").as_paragraph();
  const Element one = paragraph_with(document, "one");
  const Element two = paragraph_with(document, "two");
  const Element before_run = nth_run(document, 0);
  const Element one_run = nth_run(document, 1);

  document.merge_paragraph_with_next(before);
  document.merge_paragraph_with_next(before);
  EXPECT_EQ(outline(document.root_element()), "beforeonetwo");

  static_cast<void>(
      document.unmerge_paragraph(before, one_run, two.identifier()));
  static_cast<void>(
      document.unmerge_paragraph(before, before_run, one.identifier()));
  EXPECT_EQ(part_of(document, "word/document.xml"), saved);
  EXPECT_EQ(outline(document.root_element()), "before | (•{one} •{two})");
}

TEST(DocumentEdit, a_paragraph_out_of_its_list_leaves_the_count_going) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const bool docx =
        document.file_type() == FileType::office_open_xml_document;
    const Paragraph b = paragraph_with(document, "b").as_paragraph();
    const ParagraphList list = b.list().value();
    EXPECT_EQ(
        list,
        ParagraphList(ListType::ordered, 0).with_style(docx ? "1" : "L1"));

    b.remove_list();
    EXPECT_FALSE(b.list().has_value());
    EXPECT_EQ(outline(document.root_element()),
              docx ? "before | (1.{a (1.1.{x})}) | b | (2.{c}) | after"
                   : "before | (1.{a (a){x})}) | b | (2.{c}) | after");

    b.set_list(list);
    EXPECT_EQ(outline(document.root_element()),
              docx ? "before | (1.{a (1.1.{x})} 2.{b} 3.{c}) | after"
                   : "before | (1.{a (a){x})} 2.{b} 3.{c}) | after");
  }
}

TEST(DocumentEdit, a_paragraph_joins_the_list_next_to_it) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const bool docx =
        document.file_type() == FileType::office_open_xml_document;
    paragraph_with(document, "before")
        .as_paragraph()
        .set_list(ParagraphList(ListType::ordered, 0));
    paragraph_with(document, "after")
        .as_paragraph()
        .set_list(ParagraphList(ListType::ordered, 0));
    EXPECT_EQ(outline(document.root_element()),
              docx ? "(1.{before} 2.{a (2.1.{x})} 3.{b} 4.{c} 5.{after})"
                   : "(1.{before} 2.{a (a){x})} 3.{b} 4.{c} 5.{after})");
  }
}

TEST(DocumentEdit, a_paragraph_of_another_kind_opens_a_list) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const bool docx =
        document.file_type() == FileType::office_open_xml_document;
    const Paragraph after = paragraph_with(document, "after").as_paragraph();
    after.set_list(ParagraphList(ListType::unordered, 0));
    EXPECT_EQ(outline(document.root_element()),
              docx ? "before | (1.{a (1.1.{x})} 2.{b} 3.{c}) | (•{after})"
                   : "before | (1.{a (a){x})} 2.{b} 3.{c}) | (•{after})");
    EXPECT_EQ(after.list()->type(), ListType::unordered);
  }
}

/// A docx of "heading", "text", "heading too" and "plain"; the headings are
/// items of `w:num` 1, which counts as @p format and @p label.
Document docx_with_headings(const std::string &format, const std::string &label,
                            const std::string &heading_style) {
  const auto heading = [&](const char *text) {
    return R"(<w:p><w:pPr><w:pStyle w:val=")" + heading_style +
           R"("/><w:numPr><w:ilvl w:val="0"/><w:numId w:val="1"/></w:numPr>)"
           R"(</w:pPr><w:r><w:t>)" +
           text + "</w:t></w:r></w:p>";
  };
  return package_of(
      {{"_rels/.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>)"
        R"(</Relationships>)"},
       {"word/_rels/document.xml.rels",
        R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
        R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/numbering" Target="numbering.xml"/>)"
        R"(</Relationships>)"},
       {"word/styles.xml",
        R"(<w:styles xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">)"
        R"(<w:style w:type="paragraph" w:styleId="Heading1"><w:pPr><w:outlineLvl w:val="0"/></w:pPr></w:style>)"
        R"(<w:style w:type="paragraph" w:styleId="Mine"><w:basedOn w:val="Heading1"/></w:style>)"
        R"(<w:style w:type="paragraph" w:styleId="Body"><w:basedOn w:val="Heading1"/><w:pPr><w:outlineLvl w:val="9"/></w:pPr></w:style>)"
        R"(</w:styles>)"},
       {"word/numbering.xml",
        R"(<w:numbering xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">)"
        R"(<w:abstractNum w:abstractNumId="0"><w:lvl w:ilvl="0"><w:start w:val="1"/><w:numFmt w:val=")" +
            format + R"("/><w:lvlText w:val=")" + label +
            R"("/></w:lvl></w:abstractNum>)"
            R"(<w:num w:numId="1"><w:abstractNumId w:val="0"/></w:num></w:numbering>)"},
       {"word/document.xml",
        R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body>)" +
            heading("heading") + "<w:p><w:r><w:t>text</w:t></w:r></w:p>" +
            heading("heading too") +
            "<w:p><w:r><w:t>plain</w:t></w:r></w:p></w:body></w:document>"}});
}

TEST(DocumentEdit, docx_a_list_leaves_the_numbering_of_a_heading_alone) {
  for (const char *text : {"text", "plain"}) {
    {
      const Document document = docx_with_headings("none", "", "Heading1");
      paragraph_with(document, text)
          .as_paragraph()
          .set_list(ParagraphList(ListType::unordered, 0));
      EXPECT_EQ(outline(reopened(document).root_element()),
                std::string(text) == "text"
                    ? "({heading}) | (•{text}) | ({heading too}) | plain"
                    : "({heading}) | text | ({heading too}) | (•{plain})");
    }
    for (const char *style : {"Heading1", "Mine"}) {
      const Document document = docx_with_headings("decimal", "%1.", style);
      paragraph_with(document, text)
          .as_paragraph()
          .set_list(ParagraphList(ListType::ordered, 0));
      EXPECT_EQ(outline(reopened(document).root_element()),
                std::string(text) == "text"
                    ? "(1.{heading}) | (1.{text}) | (2.{heading too}) | plain"
                    : "(1.{heading}) | text | (2.{heading too}) | (1.{plain})");
    }
  }
}

TEST(DocumentEdit, odt_a_list_without_markers_is_not_joined) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text"><office:automatic-styles>)"
      R"(<text:list-style style:name="L1">)"
      R"(<text:list-level-style-number text:level="1" style:num-format=""/>)"
      R"(</text:list-style></office:automatic-styles>)"
      R"(<office:body><office:text><text:list text:style-name="L1">)"
      R"(<text:list-item><text:p>a</text:p></text:list-item></text:list>)"
      R"(<text:p>after</text:p></office:text></office:body></office:document>)";
  const Document document =
      DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(source),
                                           {}, Logger::null()))
          .as_document_file()
          .document();
  paragraph_with(document, "after")
      .as_paragraph()
      .set_list(ParagraphList(ListType::unordered, 0));
  EXPECT_EQ(outline(document.root_element()), "({a}) | (•{after})");
}

TEST(DocumentEdit, an_item_without_a_marker_keeps_its_list_on_another_level) {
  const Document docx = docx_with_headings("none", "", "Heading1");
  for (const char *text : {"text", "heading too"}) {
    paragraph_with(docx, text)
        .as_paragraph()
        .set_list(ParagraphList(ListType::unordered, 0).with_style("1"));
  }
  paragraph_with(docx, "text")
      .as_paragraph()
      .set_list(ParagraphList(ListType::unordered, 1));
  EXPECT_EQ(paragraph_with(docx, "text").as_paragraph().list()->style(), "1");

  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text"><office:automatic-styles>)"
      R"(<text:list-style style:name="L1">)"
      R"(<text:list-level-style-number text:level="1" style:num-format=""/>)"
      R"(<text:list-level-style-number text:level="2" style:num-format=""/>)"
      R"(</text:list-style></office:automatic-styles>)"
      R"(<office:body><office:text><text:list text:style-name="L1">)"
      R"(<text:list-item><text:p>a</text:p></text:list-item>)"
      R"(<text:list-item><text:p>b</text:p></text:list-item></text:list>)"
      R"(</office:text></office:body></office:document>)";
  const Document odt =
      DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(source),
                                           {}, Logger::null()))
          .as_document_file()
          .document();
  paragraph_with(odt, "b").as_paragraph().set_list(
      ParagraphList(ListType::unordered, 1));
  EXPECT_EQ(outline(odt.root_element()), "({a ({b})})");
}

TEST(DocumentEdit, docx_a_list_joins_items_that_are_no_headings) {
  const Document document = docx_with_headings("decimal", "%1.", "Body");
  paragraph_with(document, "text")
      .as_paragraph()
      .set_list(ParagraphList(ListType::ordered, 0));
  EXPECT_EQ(outline(document.root_element()),
            "(1.{heading} 2.{text} 3.{heading too}) | plain");
}

TEST(DocumentEdit, a_list_tells_the_page_that_it_numbers_headings) {
  const auto first_list = [](const Document &document) {
    return document.root_element().first_child().as_list().definition();
  };
  EXPECT_TRUE(first_list(docx_with_headings("decimal", "%1.", "Mine"))
                  ->numbers_headings());
  EXPECT_FALSE(first_list(docx_with_headings("decimal", "%1.", "Body"))
                   ->numbers_headings());
}

TEST(DocumentEdit, a_level_deeper_goes_under_the_item_before) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const bool docx =
        document.file_type() == FileType::office_open_xml_document;
    const Paragraph b = paragraph_with(document, "b").as_paragraph();
    b.set_list(ParagraphList(ListType::ordered, 1));
    EXPECT_EQ(outline(document.root_element()),
              docx ? "before | (1.{a (1.1.{x} 1.2.{b})} 2.{c}) | after"
                   : "before | (1.{a (a){x} b){b})} 2.{c}) | after");
    EXPECT_EQ(b.list()->level(), 1);

    const std::string saved = outline(document.root_element());
    EXPECT_THROW(paragraph_with(document, "c")
                     .as_paragraph()
                     .set_list(ParagraphList(ListType::ordered, 3)),
                 UnsupportedOperation);
    EXPECT_EQ(outline(document.root_element()), saved);

    b.set_list(ParagraphList(ListType::ordered, 0));
    EXPECT_EQ(outline(document.root_element()),
              docx ? "before | (1.{a (1.1.{x})} 2.{b} 3.{c}) | after"
                   : "before | (1.{a (a){x})} 2.{b} 3.{c}) | after");
  }
}

TEST(DocumentEdit, a_level_higher_takes_the_items_under_it_along) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const Paragraph a = paragraph_with(document, "a").as_paragraph();
    paragraph_with(document, "x")
        .as_paragraph()
        .set_list(ParagraphList(ListType::ordered, 0));
    EXPECT_EQ(outline(document.root_element()),
              "before | (1.{a} 2.{x} 3.{b} 4.{c}) | after");

    a.remove_list();
    EXPECT_EQ(outline(document.root_element()),
              "before | a | (1.{x} 2.{b} 3.{c}) | after");
  }
}

TEST(DocumentEdit, odt_each_new_list_writes_a_style_of_its_own) {
  const Document document = listed_text();
  paragraph_with(document, "before")
      .as_paragraph()
      .set_list(ParagraphList(ListType::unordered, 0));
  paragraph_with(document, "after")
      .as_paragraph()
      .set_list(ParagraphList(ListType::unordered, 0));
  const std::string saved =
      std::string(document.save_to_memory().memory_data().value());
  EXPECT_NE(saved.find(R"(<text:list-style style:name="odrBullets1">)"
                       R"(<text:list-level-style-bullet text:level="1" )"
                       R"(text:bullet-char="•">)"),
            std::string::npos);
  EXPECT_NE(saved.find(R"(<text:list text:style-name="odrBullets2">)"),
            std::string::npos);
  EXPECT_EQ(saved.find("odrBullets3"), std::string::npos);
}

TEST(DocumentEdit, docx_a_list_without_a_numbering_part_writes_one) {
  const Document document = docx_of(R"(<w:p><w:r><w:t>one</w:t></w:r></w:p>)"
                                    R"(<w:p><w:r><w:t>two</w:t></w:r></w:p>)");
  for (const char *text : {"one", "two"}) {
    paragraph_with(document, text)
        .as_paragraph()
        .set_list(ParagraphList(ListType::ordered, 0));
  }
  EXPECT_EQ(outline(document.root_element()), "(1.{one} 2.{two})");

  const Document saved = reopened(document);
  EXPECT_EQ(outline(saved.root_element()), "(1.{one} 2.{two})");
  EXPECT_NE(part_of(saved, "[Content_Types].xml")
                .find(R"(PartName="/word/numbering.xml")"),
            std::string::npos);
  EXPECT_NE(part_of(saved, "word/_rels/document.xml.rels")
                .find(R"(Target="numbering.xml")"),
            std::string::npos);
  EXPECT_NE(part_of(saved, "word/document.xml")
                .find(R"(<w:pPr><w:numPr><w:ilvl w:val="0"/>)"
                      R"(<w:numId w:val="1"/></w:numPr></w:pPr>)"),
            std::string::npos);
}

TEST(DocumentEdit, odt_a_list_of_no_style_takes_a_level_and_leaves) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text><text:list>)"
      R"(<text:list-item><text:p>a</text:p></text:list-item>)"
      R"(<text:list-item><text:p>b</text:p></text:list-item>)"
      R"(</text:list></office:text></office:body></office:document>)";
  const Document document =
      DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(source),
                                           {}, Logger::null()))
          .as_document_file()
          .document();
  const Paragraph b = paragraph_with(document, "b").as_paragraph();
  EXPECT_FALSE(b.list()->has_style());

  b.set_list(ParagraphList(ListType::unordered, 0));
  EXPECT_TRUE(b.list()->has_style());
  b.remove_list();
  EXPECT_EQ(outline(document.root_element()), "(•{a}) | b");
}

TEST(DocumentEdit, an_item_restarts_the_numbering_and_counts_on_again) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const bool docx =
        document.file_type() == FileType::office_open_xml_document;
    const std::string x = docx ? "1.1.{x}" : "a){x}";
    const Paragraph a = paragraph_with(document, "a").as_paragraph();
    const Paragraph b = paragraph_with(document, "b").as_paragraph();
    EXPECT_EQ(a.list_start(), 1);
    EXPECT_EQ(b.list_start(), std::nullopt);

    b.set_list_start(5);
    const std::string restarted =
        "before | (1.{a (" + x + ")} 5.{b} 6.{c}) | after";
    EXPECT_EQ(outline(document.root_element()), restarted);
    EXPECT_EQ(b.list_start(), 5);
    EXPECT_EQ(outline(reopened(document).root_element()), restarted);

    b.set_list_start(std::nullopt);
    const std::string counted =
        "before | (1.{a (" + x + ")} 2.{b} 3.{c}) | after";
    EXPECT_EQ(outline(document.root_element()), counted);
    EXPECT_EQ(b.list_start(), std::nullopt);
    EXPECT_EQ(outline(reopened(document).root_element()), counted);
  }
}

TEST(DocumentEdit, a_restart_stays_with_the_numbering_its_item_leaves) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const bool docx =
        document.file_type() == FileType::office_open_xml_document;
    const Paragraph b = paragraph_with(document, "b").as_paragraph();
    b.set_list_start(5);
    b.remove_list();
    EXPECT_EQ(outline(document.root_element()),
              docx ? "before | (1.{a (1.1.{x})}) | b | (5.{c}) | after"
                   : "before | (1.{a (a){x})}) | b | (5.{c}) | after");
  }
}

TEST(DocumentEdit, a_list_after_another_continues_or_restarts_it) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const bool docx =
        document.file_type() == FileType::office_open_xml_document;
    const std::string first = docx ? "(1.{a (1.1.{x})})" : "(1.{a (a){x})})";
    paragraph_with(document, "b").as_paragraph().remove_list();
    const Paragraph c = paragraph_with(document, "c").as_paragraph();
    EXPECT_EQ(c.list_start(), std::nullopt);

    c.set_list_start(1);
    EXPECT_EQ(outline(document.root_element()),
              "before | " + first + " | b | (1.{c}) | after");
    EXPECT_EQ(c.list_start(), 1);

    c.set_list_start(std::nullopt);
    EXPECT_EQ(outline(document.root_element()),
              "before | " + first + " | b | (2.{c}) | after");
    EXPECT_EQ(outline(reopened(document).root_element()),
              "before | " + first + " | b | (2.{c}) | after");
  }
}

TEST(DocumentEdit, a_continued_list_joins_the_one_right_before_it) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text"><office:automatic-styles>)"
      R"(<text:list-style style:name="L1">)"
      R"(<text:list-level-style-number text:level="1" style:num-format="1" )"
      R"(style:num-suffix="."/></text:list-style>)"
      R"(<text:list-style style:name="L2">)"
      R"(<text:list-level-style-number text:level="1" style:num-format="i" )"
      R"(style:num-suffix="."/></text:list-style>)"
      R"(</office:automatic-styles><office:body><office:text>)"
      R"(<text:list text:style-name="L1"><text:list-item><text:p>a</text:p>)"
      R"(</text:list-item></text:list>)"
      R"(<text:list text:style-name="L2"><text:list-item><text:p>b</text:p>)"
      R"(</text:list-item></text:list><text:p>p</text:p>)"
      R"(<text:list text:style-name="L2" text:continue-numbering="true">)"
      R"(<text:list-item><text:p>c</text:p></text:list-item></text:list>)"
      R"(</office:text></office:body></office:document>)";
  const Document document =
      DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(source),
                                           {}, Logger::null()))
          .as_document_file()
          .document();
  EXPECT_EQ(outline(document.root_element()),
            "(1.{a}) | (i.{b}) | p | (ii.{c})");

  // the lists after it that counted on its old style come along
  paragraph_with(document, "b").as_paragraph().set_list_start(std::nullopt);
  EXPECT_EQ(outline(document.root_element()), "(1.{a} 2.{b}) | p | (3.{c})");
  EXPECT_EQ(outline(reopened(document).root_element()),
            "(1.{a} 2.{b}) | p | (3.{c})");
}

TEST(DocumentEdit, only_a_first_level_numbered_item_restarts) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    EXPECT_THROW(paragraph_with(document, "x").as_paragraph().set_list_start(2),
                 UnsupportedOperation);
    const Paragraph after = paragraph_with(document, "after").as_paragraph();
    EXPECT_THROW(after.set_list_start(2), UnsupportedOperation);
    EXPECT_THROW(std::ignore = after.list_start(), ValueNotStated);
    EXPECT_THROW(paragraph_with(document, "b").as_paragraph().set_list_start(0),
                 std::invalid_argument);
    after.set_list(ParagraphList(ListType::unordered, 0));
    EXPECT_EQ(after.list_start(), std::nullopt);
    EXPECT_THROW(after.set_list_start(1), UnsupportedOperation);
  }
}

TEST(DocumentEdit, restarts_replay_as_the_page_sends_them) {
  // `test/browser/text/lists.html`, a restart at `b`, then `b` out of its
  // list and `c` restarted and counted on again
  const Document restarted = listed_text();
  restarted.edit(ops(R"({"op":"setListStart","id":13,"from":null,"start":5})"));
  EXPECT_EQ(outline(restarted.root_element()),
            "before | (1.{a (a){x})} 5.{b} 6.{c}) | after");

  const Document continued = listed_text();
  continued.edit(
      ops(R"({"op":"setParagraphList","id":13,"from":{"type":"ordered",)"
          R"("level":0,"style":"L1"},"list":null},)"
          R"({"op":"setListStart","id":16,"from":null,"start":1},)"
          R"({"op":"setListStart","id":16,"from":1,"start":null})"));
  EXPECT_EQ(outline(continued.root_element()),
            "before | (1.{a (a){x})}) | b | (2.{c}) | after");
}

TEST(DocumentEdit, a_pptx_paragraph_keeps_its_own_numbering_in_its_list) {
  const Document document =
      pptx_of(R"(<a:p><a:pPr><a:buAutoNum type="romanUcPeriod"/></a:pPr>)"
              R"(<a:r><a:t>a</a:t></a:r></a:p>)");
  paragraph_with(document, "a")
      .as_paragraph()
      .set_list(ParagraphList(ListType::ordered, 0));
  EXPECT_EQ(outline(document.root_element()), "(I.{a})");
}

TEST(DocumentEdit, a_pptx_list_goes_nine_levels_deep) {
  std::string paragraphs;
  for (int level = 0; level < 9; ++level) {
    paragraphs += R"(<a:p><a:pPr lvl=")" + std::to_string(level) +
                  R"("><a:buChar char="•"/></a:pPr><a:r><a:t>)" +
                  std::to_string(level) + "</a:t></a:r></a:p>";
  }
  const Document document =
      pptx_of(paragraphs + "<a:p><a:r><a:t>deeper</a:t></a:r></a:p>");
  EXPECT_THROW(paragraph_with(document, "deeper")
                   .as_paragraph()
                   .set_list(ParagraphList(ListType::unordered, 9)),
               UnsupportedOperation);
}

TEST(DocumentEdit, pptx_bullets_read_as_lists) {
  const auto p = [](const std::string &properties, const std::string &text) {
    return "<a:p>" + properties + "<a:r><a:t>" + text + "</a:t></a:r></a:p>";
  };
  const std::string number = R"(<a:buAutoNum type="arabicPeriod"/>)";
  const Document document = pptx_of(
      p("", "title") + p(R"(<a:pPr><a:buChar char="•"/></a:pPr>)", "a") +
      p(R"(<a:pPr lvl="1"><a:buFont typeface="Wingdings"/>)"
        R"(<a:buChar char="§"/></a:pPr>)",
        "x") +
      p(R"(<a:pPr><a:buAutoNum type="romanUcParenR" startAt="3"/></a:pPr>)",
        "b") +
      p("<a:pPr>" + number + "</a:pPr>", "c") +
      p(R"(<a:pPr lvl="1">)" + number + "</a:pPr>", "y") + R"(<a:p><a:pPr>)" +
      number + R"(</a:pPr></a:p>)" +
      p(R"(<a:pPr lvl="1">)" + number + "</a:pPr>", "z") +
      p("<a:pPr>" + number + "</a:pPr>", "d") +
      p(R"(<a:pPr><a:buNone/></a:pPr>)", "e") +
      p("<a:pPr>" + number + "</a:pPr>", "f"));
  EXPECT_EQ(outline(document.root_element()),
            "title | (•{a (▪{x})}) | (III){b} 1.{c (1.{y})} { (2.{z})} "
            "2.{d}) | e | (3.{f})");
  EXPECT_EQ(outline(reopened(document).root_element()),
            outline(document.root_element()));
}

TEST(DocumentEdit, labels_replay_as_the_page_sends_them) {
  // `test/browser/text/lists.html`: a format for the first level, then two
  // lists made afresh and a glyph for the second of them
  const Document relabelled = listed_text();
  relabelled.edit(ops(R"({"op":"setListLabel","id":13,)"
                      R"("from":{"format":"decimal"},)"
                      R"("label":{"format":"roman_upper"}})"));
  EXPECT_EQ(outline(relabelled.root_element()),
            "before | (I.{a (a){x})} II.{b} III.{c}) | after");

  const Document made = listed_text();
  made.edit(ops(R"({"op":"setParagraphList","id":2,"from":null,)"
                R"("list":{"type":"unordered","level":0}},)"
                R"({"op":"setParagraphList","id":18,"from":null,)"
                R"("list":{"type":"unordered","level":0}},)"
                R"({"op":"setListLabel","id":18,"from":{"bullet":"•"},)"
                R"("label":{"bullet":"–"}})"));
  EXPECT_EQ(outline(made.root_element()),
            "(•{before}) | (1.{a (a){x})} 2.{b} 3.{c}) | (–{after})");

  // a label along with the list change that makes it apply
  const Document joined = listed_text();
  joined.edit(ops(R"({"op":"setParagraphList","id":18,"from":null,)"
                  R"("list":{"type":"ordered","level":0}},)"
                  R"({"op":"setListLabel","id":18,"from":{"format":"decimal"},)"
                  R"("label":{"format":"roman_upper"}})"));
  EXPECT_EQ(outline(joined.root_element()),
            "before | (I.{a (a){x})} II.{b} III.{c} IV.{after})");
}

TEST(DocumentEdit, a_label_changes_the_level_in_its_list) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const bool docx =
        document.file_type() == FileType::office_open_xml_document;
    const Paragraph a = paragraph_with(document, "a").as_paragraph();
    EXPECT_EQ(a.list_label(), ListLabel::numbered(ListNumberFormat::decimal));
    // docx changes the abstract numbering, which other `w:numId`s may share
    EXPECT_EQ(a.parent().parent().as_list().definition()->has_family(), docx);

    a.set_list_label(ListLabel::numbered(ListNumberFormat::roman_upper));
    const std::string upper =
        docx ? "before | (I.{a (I.1.{x})} II.{b} III.{c}) | after"
             : "before | (I.{a (a){x})} II.{b} III.{c}) | after";
    EXPECT_EQ(outline(document.root_element()), upper);
    EXPECT_EQ(a.list_label(),
              ListLabel::numbered(ListNumberFormat::roman_upper));
    EXPECT_EQ(outline(reopened(document).root_element()), upper);

    paragraph_with(document, "x")
        .as_paragraph()
        .set_list_label(ListLabel::numbered(ListNumberFormat::letter_upper));
    EXPECT_EQ(outline(document.root_element()),
              docx ? "before | (I.{a (I.A.{x})} II.{b} III.{c}) | after"
                   : "before | (I.{a (A){x})} II.{b} III.{c}) | after");

    EXPECT_THROW(a.set_list_label(ListLabel::bulleted("-")),
                 UnsupportedOperation);
    const Paragraph after = paragraph_with(document, "after").as_paragraph();
    EXPECT_THROW(after.set_list_label(ListLabel::bulleted("-")),
                 UnsupportedOperation);
    EXPECT_THROW(std::ignore = after.list_label(), ValueNotStated);
  }
}

TEST(DocumentEdit, a_level_that_shows_no_number_takes_no_label) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text"><office:automatic-styles>)"
      R"(<text:list-style style:name="L1">)"
      R"(<text:list-level-style-number text:level="1" style:num-format=""/>)"
      R"(</text:list-style></office:automatic-styles>)"
      R"(<office:body><office:text>)"
      R"(<text:list text:style-name="L1"><text:list-item><text:p>a</text:p>)"
      R"(</text:list-item></text:list></office:text></office:body>)"
      R"(</office:document>)";
  const Document document =
      DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(source),
                                           {}, Logger::null()))
          .as_document_file()
          .document();
  const Paragraph a = paragraph_with(document, "a").as_paragraph();
  EXPECT_FALSE(a.list_label().is_bulleted());
  EXPECT_EQ(a.list_label().number_format(), ListNumberFormat::none);
  EXPECT_THROW(a.set_list_label(ListLabel::numbered(ListNumberFormat::decimal)),
               UnsupportedOperation);
}

TEST(DocumentEdit, a_bullet_takes_another_glyph) {
  for (const Document &document : {listed_text(), listed_docx()}) {
    const Paragraph after = paragraph_with(document, "after").as_paragraph();
    after.set_list(ParagraphList(ListType::unordered, 0));
    after.set_list_label(ListLabel::bulleted("–"));
    EXPECT_EQ(after.list_label(), ListLabel::bulleted("–"));
    EXPECT_EQ(outline(document.root_element())
                  .substr(outline(document.root_element()).rfind(" | ")),
              " | (–{after})");
    EXPECT_THROW(
        after.set_list_label(ListLabel::numbered(ListNumberFormat::decimal)),
        UnsupportedOperation);
    EXPECT_EQ(outline(reopened(document).root_element()),
              outline(document.root_element()));
  }
}

TEST(DocumentEdit, every_list_made_afresh_has_labels_of_its_own) {
  const std::string odt =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text"><office:body><office:text>)"
      R"(<text:p>one</text:p><text:p>two</text:p><text:p>three</text:p>)"
      R"(<text:p>four</text:p></office:text></office:body></office:document>)";
  const auto run = [](const char *text) {
    return std::string("<w:p><w:r><w:t>") + text + "</w:t></w:r></w:p>";
  };
  for (const Document &document :
       {DecodedFile(open_strategy::open_file(std::make_shared<MemoryFile>(odt),
                                             {}, Logger::null()))
            .as_document_file()
            .document(),
        docx_of(run("one") + run("two") + run("three") + run("four"))}) {
    for (const char *text : {"one", "two", "four"}) {
      paragraph_with(document, text)
          .as_paragraph()
          .set_list(ParagraphList(ListType::ordered, 0));
    }
    paragraph_with(document, "one")
        .as_paragraph()
        .set_list_label(ListLabel::numbered(ListNumberFormat::roman_lower));
    EXPECT_EQ(outline(document.root_element()),
              "(i.{one} ii.{two}) | three | (1.{four})");
    EXPECT_EQ(outline(reopened(document).root_element()),
              "(i.{one} ii.{two}) | three | (1.{four})");
  }
}

TEST(DocumentEdit, a_list_switched_whole_replays_as_the_page_sends_it) {
  // `test/browser/text/lists.html`, a bullet toggle on a caret in `b`
  const Document document = listed_text();
  const auto change = [](const int id, const char *from, const int level) {
    return std::string(R"({"op":"setParagraphList","id":)") +
           std::to_string(id) + R"(,"from":{"type":"ordered","level":)" + from +
           R"(,"style":"L1"},"list":{"type":"unordered","level":)" +
           std::to_string(level) + "}}";
  };
  document.edit(ops(change(6, "0", 0) + "," + change(10, "1", 1) + "," +
                    change(13, "0", 0) + "," + change(16, "0", 0)));
  EXPECT_EQ(outline(document.root_element()),
            "before | (•{a (◦{x})} •{b} •{c}) | after");
}

TEST(DocumentEdit, docx_a_section_stays_with_its_last_paragraph) {
  const Document document = docx_of(
      R"(<w:p><w:r><w:t>a</w:t></w:r></w:p>)"
      R"(<w:p><w:pPr><w:sectPr><w:type w:val="one"/></w:sectPr></w:pPr>)"
      R"(<w:r><w:t>b</w:t></w:r></w:p><w:p><w:r><w:t>c</w:t></w:r></w:p>)");
  const auto sections = [&] {
    const std::string xml = part_of(document, "word/document.xml");
    std::string result;
    for (std::size_t at = 0; at < xml.size(); ++at) {
      const std::string_view rest = std::string_view(xml).substr(at);
      if (rest.starts_with("<w:p>")) {
        result += '|';
      } else if (rest.starts_with("<w:sectPr>")) {
        result += 'S';
      } else if (rest.starts_with("<w:t>")) {
        result += rest[5];
      }
    }
    return result;
  };
  ASSERT_EQ(sections(), "|a|Sb|c");

  const Paragraph b = nth_paragraph(document, 1).as_paragraph();
  const Paragraph next = document.split_paragraph(b, {});
  EXPECT_EQ(sections(), "|a||Sb|c");
  document.merge_paragraph_with_next(b);
  EXPECT_EQ(sections(), "|a|Sb|c");
  static_cast<void>(document.unmerge_paragraph(b, {}, next.identifier()));
  EXPECT_EQ(sections(), "|a||Sb|c");
}

// What LibreOffice keeps of each part, by its `.uno:Delete`.
TEST(DocumentEdit, odt_joined_text_keeps_what_its_paragraph_states_itself) {
  const std::string styles =
      R"(<style:style style:name="D" style:family="paragraph">)"
      R"(<style:text-properties fo:font-weight="bold")"
      R"( style:text-underline-style="solid"/></style:style>)"
      R"(<style:style style:name="N" style:family="text">)"
      R"(<style:text-properties style:text-underline-style="none"/>)"
      R"(</style:style>)";
  const auto looks = [](const Document &document) {
    std::string result;
    for (std::uint32_t i = 0; i < 3; ++i) {
      const TextStyle style = nth_run(document, i).as_text().style();
      result += style.font_weight == FontWeight::bold ? 'b' : '-';
      result += style.font_underline.value_or(false) ? 'u' : '-';
    }
    return result;
  };
  for (const auto &[body, expected] :
       std::vector<std::pair<std::string, std::string>>{
           {R"(<text:p>a</text:p><text:p text:style-name="D">b)"
            R"(<text:span text:style-name="N">c</text:span></text:p>)",
            "--bub-"},
           {R"(<text:p text:style-name="D">a<text:span text:style-name="N">b)"
            R"(</text:span></text:p><text:p>c</text:p>)",
            "bub---"},
           {R"(<text:p text:style-name="D">a</text:p>)"
            R"(<text:p text:style-name="D"><text:span text:style-name="N">b)"
            R"(</text:span>c</text:p>)",
            "bub-bu"}}) {
    SCOPED_TRACE(body);
    const Document document = flat_text(styles, body);
    ASSERT_EQ(looks(document), expected);
    const Paragraph first = nth_paragraph(document, 0).as_paragraph();
    const ElementIdentifier next = nth_paragraph(document, 1).identifier();
    Element last;
    for (const Element child : first.children()) {
      last = child;
    }
    document.merge_paragraph_with_next(first);
    EXPECT_EQ(looks(document), expected);
    EXPECT_EQ(looks(reopened(document)), expected);

    static_cast<void>(document.unmerge_paragraph(first, last, next));
    EXPECT_EQ(outline(document.root_element()).find(" | "),
              outline(flat_text(styles, body).root_element()).find(" | "));
    EXPECT_EQ(looks(document), expected);
    document.merge_paragraph_with_next(first);
    EXPECT_EQ(looks(document), expected);
  }
}

TEST(DocumentEdit, odt_text_removed_before_a_merge_comes_back_with_its_look) {
  const std::string styles =
      R"(<style:style style:name="D" style:family="paragraph">)"
      R"(<style:text-properties fo:font-weight="bold"/></style:style>)"
      R"(<style:style style:name="I" style:family="text">)"
      R"(<style:text-properties fo:font-style="italic"/></style:style>)";
  const std::string plain = "<text:p>x</text:p>";
  const std::string bold =
      R"(<text:p text:style-name="D">a<text:span text:style-name="I">b)"
      R"(</text:span>c<text:span text:style-name="I">d</text:span></text:p>)";
  for (const auto &[body, runs] :
       std::vector<std::pair<std::string, std::vector<std::uint32_t>>>{
           {plain + bold, {1}},
           {plain + bold, {2}},
           {plain + bold, {3}},
           {plain + bold, {4}},
           {plain + bold, {1, 2, 3, 4}},
           {bold + plain, {0}},
           {bold + plain, {1}},
           {bold + plain, {2}},
           {bold + plain, {0, 1, 2, 3}}}) {
    SCOPED_TRACE(body + " without " + std::to_string(runs.front()) + " of " +
                 std::to_string(runs.size()));
    const Document document = flat_text(styles, body);
    const Paragraph first = nth_paragraph(document, 0).as_paragraph();
    const ElementIdentifier next = nth_paragraph(document, 1).identifier();
    std::vector<Element> removed;
    for (const std::uint32_t run : runs) {
      removed.push_back(nth_run(document, run));
    }
    for (const Element &run : removed) {
      document.edit(ops(R"({"op":"removeElement","id":)" + id_of(run) + "}"));
    }
    Element last;
    for (const Element child : first.children()) {
      last = child;
    }
    document.merge_paragraph_with_next(first);
    static_cast<void>(document.unmerge_paragraph(first, last, next));
    for (const Element &run : removed | std::views::reverse) {
      document.edit(ops(R"({"op":"restoreElement","id":)" + id_of(run) + "}"));
    }

    for (const Document &shown : {document, reopened(document)}) {
      std::string looks;
      for (std::uint32_t i = 0; i < 5; ++i) {
        const Text run = nth_run(shown, i).as_text();
        looks += run.content();
        looks += run.style().font_weight == FontWeight::bold ? "*" : "";
      }
      EXPECT_EQ(looks, body.starts_with(plain) ? "xa*b*c*d*" : "a*b*c*d*x");
    }
  }
}

TEST(DocumentEdit, odt_joined_text_of_one_look_needs_no_span) {
  const std::string bold = R"( style:family="paragraph"><style:text-properties)"
                           R"( fo:font-weight="bold"/></style:style>)";
  const Document document =
      flat_text(R"(<style:style style:name="D")" + bold +
                    R"(<style:style style:name="E")" + bold,
                R"(<text:p text:style-name="D">a</text:p>)"
                R"(<text:p text:style-name="E">b</text:p>)");
  const Paragraph first = nth_paragraph(document, 0).as_paragraph();
  document.merge_paragraph_with_next(first);
  for (const Element child : first.children()) {
    EXPECT_EQ(child.type(), ElementType::text);
  }
}

TEST(DocumentEdit, docx_text_in_an_inline_wrapper_shows_and_edits) {
  const auto run = [](const std::string &of) {
    return "<w:r><w:t>" + of + "</w:t></w:r>";
  };
  for (const std::string name :
       {"w:ins", "w:moveTo", "w:smartTag", "w:customXml", "w:bdo", "w:dir"}) {
    SCOPED_TRACE(name);
    const Document document =
        docx_of("<w:p>" + run("a") + "<" + name + ">" + run("b") + run("c") +
                "</" + name + ">" + run("d") + "</w:p>");
    const auto paragraphs = [&] {
      return outline(reopened(document).root_element());
    };
    EXPECT_EQ(paragraphs(), "abcd");

    const Paragraph paragraph = nth_paragraph(document, 0).as_paragraph();
    const Element b = nth_run(document, 1);
    EXPECT_TRUE(b.is_editable());
    b.as_text().set_content("B");
    static_cast<void>(document.split_paragraph(paragraph, b.parent()));
    EXPECT_EQ(paragraphs(), "aB | cd");
    document.merge_paragraph_with_next(paragraph);
    EXPECT_EQ(paragraphs(), "aBcd");
  }
}

TEST(DocumentEdit, docx_deleted_and_moved_away_text_stays_hidden) {
  const Document document =
      docx_of(R"(<w:p><w:del><w:r><w:delText>x</w:delText></w:r></w:del>)"
              R"(<w:moveFrom><w:r><w:t>y</w:t></w:r></w:moveFrom>)"
              R"(<w:r><w:t>a</w:t></w:r></w:p>)");
  EXPECT_EQ(outline(document.root_element()), "a");
}

TEST(DocumentEdit, ooxml_a_field_shows_its_saved_text_and_is_read_only) {
  const Document docx = docx_of(
      R"(<w:p><w:r><w:t>a</w:t></w:r><w:fldSimple w:instr=" DATE ">)"
      R"(<w:r><w:t>1</w:t></w:r><w:r><w:t>2</w:t></w:r></w:fldSimple></w:p>)");
  const Document pptx =
      pptx_of(R"(<a:p><a:r><a:t>a</a:t></a:r><a:fld id="{0}" type="datetime1">)"
              R"(<a:rPr b="1"/><a:t>12</a:t></a:fld></a:p>)");
  for (const Document &document : {docx, pptx}) {
    const Paragraph paragraph =
        nth_of_type(document, ElementType::paragraph, 0).as_paragraph();
    const Element field = last_child(paragraph);
    EXPECT_TRUE(paragraph.first_child().is_editable());
    EXPECT_FALSE(field.is_editable());
    EXPECT_FALSE(field.first_child().is_editable());
    EXPECT_EQ(outline(document.root_element()).substr(0, 1), "a");
    EXPECT_THROW(static_cast<void>(
                     document.split_paragraph(paragraph, field.first_child())),
                 UnsupportedOperation);
  }
  EXPECT_EQ(outline(docx.root_element()), "a12");
  const Text text = nth_run(pptx, 1).as_text();
  EXPECT_EQ(text.content(), "12");
  EXPECT_EQ(text.style().font_weight, FontWeight::bold);
}

TEST(DocumentEdit, an_unmerge_leaves_a_field_where_it_was) {
  const std::string docx_run = "<w:r><w:t>a</w:t></w:r>";
  const std::string docx_field = R"(<w:fldSimple w:instr=" DATE ">)"
                                 R"(<w:r><w:t>1</w:t></w:r><w:r><w:t>2</w:t>)"
                                 R"(</w:r></w:fldSimple>)";
  const std::string pptx_run = "<a:r><a:t>a</a:t></a:r>";
  const std::string pptx_field =
      R"(<a:fld id="{0}" type="datetime1"><a:t>12</a:t></a:fld>)";
  for (const Document &document :
       {docx_of("<w:p>" + docx_run + docx_field + "</w:p><w:p>" + docx_field +
                docx_run + "</w:p>"),
        pptx_of("<a:p>" + pptx_run + pptx_field + "</a:p><a:p>" + pptx_field +
                pptx_run + "</a:p>")}) {
    const Paragraph first =
        nth_of_type(document, ElementType::paragraph, 0).as_paragraph();
    const Element second = nth_of_type(document, ElementType::paragraph, 1);
    const Element a = nth_run(document, 0);
    const Element in_field = nth_run(document, 1);

    document.merge_paragraph_with_next(first);
    EXPECT_EQ(text_of(first), "a1212a");
    EXPECT_THROW(std::ignore = document.unmerge_paragraph(first, in_field,
                                                          second.identifier()),
                 UnsupportedOperation);

    // the page names no field, so it names the run before one
    std::ignore = document.unmerge_paragraph(first, a, second.identifier());
    EXPECT_EQ(text_of(first), "a12");
    EXPECT_EQ(text_of(second), "12a");
  }
}

TEST(DocumentEdit, docx_an_unmerge_leaves_an_emptied_wrapper_where_it_was) {
  const Document document =
      docx_of(R"(<w:p><w:r><w:t>a</w:t></w:r>)"
              R"(<w:ins><w:r><w:t>b</w:t></w:r></w:ins></w:p>)"
              R"(<w:p><w:r><w:t>c</w:t></w:r></w:p>)");
  const Paragraph first = nth_paragraph(document, 0).as_paragraph();
  const Element second = nth_paragraph(document, 1);
  const Element a = nth_run(document, 0);
  const Element b = nth_run(document, 1);

  document.remove(b);
  document.merge_paragraph_with_next(first);
  std::ignore = document.unmerge_paragraph(first, a, second.identifier());
  std::ignore = document.restore(b.identifier());

  EXPECT_EQ(text_of(first), "ab");
  EXPECT_EQ(text_of(second), "c");
}

TEST(DocumentEdit, docx_a_merge_and_its_undo_keep_what_is_not_modelled) {
  const auto text = [](const std::string &of) {
    return "<w:r><w:t>" + of + "</w:t></w:r>";
  };
  const std::string start = R"(<w:commentRangeStart w:id="0"/>)";
  const std::string end = R"(<w:commentRangeEnd w:id="0"/>)";
  const std::string error = R"(<w:proofErr w:type="spellStart"/>)";
  const auto tag = [&](const std::string &of) {
    return "<w:del>" + text(of) + "</w:del>";
  };
  const std::vector<std::pair<std::string, std::string>> cases{
      {text("a"), start + text("b") + end},
      {start + text("a") + end, text("b")},
      {start + text("a"), text("b") + end},
      {text("a"), tag("1") + text("b") + tag("2") + text("c")},
      {tag("1") + text("a") + tag("1"), tag("1") + text("b") + tag("1")},
      {text("a") + error, error + text("b") + error + text("c") + error},
      {text("a"), start + end},
      {start + end, text("b")},
      {start, end},
  };
  for (const auto &[left, right] : cases) {
    const Document document =
        docx_of("<w:p>" + left + "</w:p><w:p>" + right + "</w:p>");
    const auto body = [&] {
      const std::string xml = part_of(document, "word/document.xml");
      const std::size_t begin = xml.find("<w:body>") + 8;
      return xml.substr(begin, xml.find("</w:body>") - begin);
    };
    const Paragraph a = nth_paragraph(document, 0).as_paragraph();
    const Element last = last_child(a);
    const ElementIdentifier b = nth_paragraph(document, 1).identifier();
    const std::string before = body();

    for (int round = 0; round < 2; ++round) {
      document.merge_paragraph_with_next(a);
      EXPECT_TRUE(body().starts_with("<w:p>" + left + right + "</w:p>"))
          << body();
      static_cast<void>(document.unmerge_paragraph(a, last, b));
      EXPECT_EQ(body(), before);
    }
  }
}

TEST(DocumentEdit,
     pptx_a_run_removed_before_a_split_comes_back_after_its_undo) {
  const std::string field =
      R"(<a:fld id="{0}" type="slidenum"><a:t>1</a:t></a:fld>)";
  for (const bool at_start : {true, false}) {
    const Document document =
        pptx_of("<a:p><a:r><a:t>a</a:t></a:r><a:r><a:t>b</a:t></a:r>" + field +
                "<a:r><a:t>c</a:t></a:r></a:p>");
    const std::string before = part_of(document, "ppt/slides/slide1.xml");
    const Paragraph paragraph =
        nth_of_type(document, ElementType::paragraph, 0).as_paragraph();
    const Element a = paragraph.first_child();
    const Element c = last_child(paragraph);

    document.remove(c);
    static_cast<void>(
        document.split_paragraph(paragraph, at_start ? Element() : a));
    document.merge_paragraph_with_next(paragraph);
    document.restore(c.identifier());
    EXPECT_EQ(part_of(document, "ppt/slides/slide1.xml"), before);
  }
}

TEST(DocumentEdit, docx_a_split_at_the_start_takes_the_end_of_a_range_along) {
  const Document document =
      docx_of(R"(<w:p><w:commentRangeStart w:id="0"/><w:r><w:t>b</w:t></w:r>)"
              R"(<w:commentRangeEnd w:id="0"/></w:p>)");
  static_cast<void>(
      document.split_paragraph(nth_paragraph(document, 0).as_paragraph(), {}));
  const std::string xml = part_of(document, "word/document.xml");
  EXPECT_LT(xml.find("<w:commentRangeStart"), xml.find("<w:t>b"));
  EXPECT_LT(xml.find("<w:t>b"), xml.find("<w:commentRangeEnd"));
}

TEST(DocumentEdit, removed_leading_runs_return_to_their_unmerged_paragraph) {
  const Document odt =
      DecodedFile(
          open_strategy::open_file(
              std::make_shared<MemoryFile>(std::string(
                  R"(<office:document office:mimetype="application/vnd.oasis.opendocument.text"><office:body><office:text>)"
                  R"(<text:p><text:span>left</text:span><text:span>stay</text:span></text:p><text:p><text:span>a</text:span><text:span>b</text:span><text:span>c</text:span></text:p>)"
                  R"(</office:text></office:body></office:document>)")),
              {}, Logger::null()))
          .as_document_file()
          .document();
  for (
      const Document &document :
      {odt,
       docx_of(
           R"(<w:p><w:r><w:t>left</w:t></w:r><w:r><w:t>stay</w:t></w:r></w:p><w:p><w:r><w:t>a</w:t></w:r><w:r><w:t>b</w:t></w:r><w:r><w:t>c</w:t></w:r></w:p>)"),
       pptx_of(
           R"(<a:p><a:r><a:t>left</a:t></a:r><a:r><a:t>stay</a:t></a:r></a:p><a:p><a:r><a:t>a</a:t></a:r><a:r><a:t>b</a:t></a:r><a:r><a:t>c</a:t></a:r></a:p>)")}) {
    SCOPED_TRACE(static_cast<int>(document.file_type()));
    const Paragraph left =
        nth_of_type(document, ElementType::paragraph, 0).as_paragraph();
    const Paragraph right =
        nth_of_type(document, ElementType::paragraph, 1).as_paragraph();
    const Element cut = left.first_child();
    const Element stay = last_child(left);
    const Element a = right.first_child();
    const Element b = a.next_sibling();
    for (int round = 0; round < 2; ++round) {
      document.remove(stay);
      document.remove(a);
      document.remove(b);
      document.merge_paragraph_with_next(left);
      static_cast<void>(
          document.unmerge_paragraph(left, cut, right.identifier()));
      document.restore(b.identifier());
      document.restore(a.identifier());
      document.restore(stay.identifier());
      EXPECT_EQ(text_of(left), "leftstay");
      EXPECT_EQ(text_of(right), "abc");
      const Document saved = reopened(document);
      EXPECT_EQ(text_of(nth_of_type(saved, ElementType::paragraph, 0)),
                "leftstay");
      EXPECT_EQ(text_of(nth_of_type(saved, ElementType::paragraph, 1)), "abc");
    }
  }
}

TEST(DocumentEdit,
     unmerging_into_an_empty_paragraph_keeps_each_removal_marker) {
  const Document document = docx_of(
      R"(<w:p><w:r><w:t>a</w:t></w:r></w:p><w:p><w:r><w:t>b</w:t></w:r><w:r><w:t>c</w:t></w:r></w:p>)");
  const Paragraph left = nth_paragraph(document, 0).as_paragraph();
  const Paragraph right = nth_paragraph(document, 1).as_paragraph();
  const Element a = left.first_child();
  const Element b = right.first_child();
  document.remove(a);
  document.remove(b);
  document.merge_paragraph_with_next(left);
  static_cast<void>(document.unmerge_paragraph(left, {}, right.identifier()));
  document.restore(b.identifier());
  document.restore(a.identifier());
  const Document saved = reopened(document);
  EXPECT_EQ(text_of(nth_paragraph(saved, 0)), "a");
  EXPECT_EQ(text_of(nth_paragraph(saved, 1)), "bc");
}
