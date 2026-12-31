#include <odr/internal/common/edit_replay.hpp>

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

using namespace odr;
using namespace odr::internal;
namespace {

/// Two paragraphs, `one two` as two runs and `three`.
Document text_document() {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text>)"
      R"(<text:p>one <text:span text:style-name="s">two</text:span></text:p>)"
      R"(<text:p>three</text:p>)"
      R"(</office:text></office:body></office:document>)";
  return open(File::from_memory(source)).as_document_file().document();
}

std::vector<Element> paragraphs(const Document &document) {
  std::vector<Element> result;
  for (const Element child : document.root_element().children()) {
    if (child.type() == ElementType::paragraph) {
      result.push_back(child);
    }
  }
  return result;
}

std::vector<Element> runs(const Element &element) {
  std::vector<Element> result;
  for (const Element child : element.children()) {
    if (child.type() == ElementType::text) {
      result.push_back(child);
    }
    for (const Element &run : runs(child)) {
      result.push_back(run);
    }
  }
  return result;
}

std::string text_of(const Element &element) {
  std::string result;
  for (const Element &run : runs(element)) {
    result += run.as_text().content();
  }
  return result;
}

std::vector<std::string> texts(const Document &document) {
  std::vector<std::string> result;
  for (const Element &paragraph : paragraphs(document)) {
    result.push_back(text_of(paragraph));
  }
  return result;
}

nlohmann::json envelope(nlohmann::json ops) {
  return {{"version", 3}, {"ops", std::move(ops)}};
}

ElementIdentifier run_id(const Document &document, const std::size_t paragraph,
                         const std::size_t run) {
  return runs(paragraphs(document)[paragraph])[run].identifier();
}

ElementIdentifier paragraph_id(const Document &document,
                               const std::size_t paragraph) {
  return paragraphs(document)[paragraph].identifier();
}

/// `a` and `d` numbered, with `b` and `c` as bullets below `a`.
Document nested_list_document() {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:automatic-styles><text:list-style style:name="L">)"
      R"(<text:list-level-style-number text:level="1" style:num-format="1"/>)"
      R"(<text:list-level-style-bullet text:level="2" text:bullet-char="-"/>)"
      R"(</text:list-style></office:automatic-styles>)"
      R"(<office:body><office:text><text:list text:style-name="L">)"
      R"(<text:list-item><text:p>a</text:p><text:list>)"
      R"(<text:list-item><text:p>b</text:p></text:list-item>)"
      R"(<text:list-item><text:p>c</text:p></text:list-item>)"
      R"(</text:list></text:list-item>)"
      R"(<text:list-item><text:p>d</text:p></text:list-item>)"
      R"(</text:list></office:text></office:body></office:document>)";
  return open(File::from_memory(source)).as_document_file().document();
}

/// @ref nested_list_document in Markdown.
Document nested_markdown_list_document() {
  DecodeOptions options;
  options.as_file_type = FileType::markdown;
  return open(File::from_memory("1. a\n   - b\n   - c\n2. d\n"), options)
      .as_markdown_file()
      .document();
}

std::vector<Paragraph> all_paragraphs(const Element &element) {
  std::vector<Paragraph> result;
  for (const Element child : element.children()) {
    if (child.type() == ElementType::paragraph) {
      result.push_back(child.as_paragraph());
    }
    for (const Paragraph &paragraph : all_paragraphs(child)) {
      result.push_back(paragraph);
    }
  }
  return result;
}

/// The text of each paragraph with the kind and the level of its list.
std::vector<std::string> listed(const Document &document) {
  std::vector<std::string> result;
  for (const Paragraph &paragraph : all_paragraphs(document.root_element())) {
    std::string line = text_of(paragraph);
    if (const std::optional<ParagraphList> list = paragraph.list();
        list.has_value()) {
      line += list->type() == ListType::ordered ? ": ordered " : ": unordered ";
      line += std::to_string(list->level());
    }
    result.push_back(std::move(line));
  }
  return result;
}

} // namespace

TEST(EditReplay, text_is_inserted_and_deleted_at_utf16_offsets) {
  const Document document = text_document();
  const ElementIdentifier id = run_id(document, 1, 0);
  EditReplay replay(document);

  // `é` is one code unit in two bytes, `😀` two code units in four bytes
  replay.apply(envelope(
      {{{"op", "insertText"}, {"id", id}, {"offset", 2}, {"text", "é😀"}},
       {{"op", "insertText"}, {"id", id}, {"offset", 5}, {"text", "|"}},
       {{"op", "deleteText"}, {"id", id}, {"offset", 0}, {"text", "th"}}}));

  EXPECT_EQ(texts(document)[1], "é😀|ree");
}

TEST(EditReplay, refuses_an_offset_inside_a_surrogate_pair_or_past_the_end) {
  const Document document = text_document();
  const ElementIdentifier id = run_id(document, 1, 0);
  EditReplay replay(document);
  replay.apply(envelope(
      {{{"op", "insertText"}, {"id", id}, {"offset", 0}, {"text", "😀"}}}));

  EXPECT_THROW(
      replay.apply(envelope(
          {{{"op", "insertText"}, {"id", id}, {"offset", 1}, {"text", "x"}}})),
      std::invalid_argument);
  EXPECT_THROW(
      replay.apply(envelope(
          {{{"op", "insertText"}, {"id", id}, {"offset", 8}, {"text", "x"}}})),
      std::invalid_argument);
  EXPECT_EQ(texts(document)[1], "😀three");
}

TEST(EditReplay, refuses_text_that_is_not_where_the_op_says) {
  const Document document = text_document();
  const ElementIdentifier id = run_id(document, 1, 0);
  EditReplay replay(document);

  EXPECT_THROW(
      replay.apply(envelope(
          {{{"op", "deleteText"}, {"id", id}, {"offset", 1}, {"text", "x"}}})),
      std::invalid_argument);
  EXPECT_THROW(replay.apply(envelope({{{"op", "setText"},
                                       {"id", id},
                                       {"from", "four"},
                                       {"text", "five"}}})),
               std::invalid_argument);
  EXPECT_EQ(texts(document)[1], "three");
}

TEST(EditReplay, answers_the_ids_it_created) {
  const Document document = text_document();
  EditReplay replay(document);

  const nlohmann::json result =
      replay.apply(envelope({{{"op", "insertParagraph"},
                              {"after", paragraph_id(document, 1)},
                              {"id", "0:1"}},
                             {{"op", "insertRun"},
                              {"parent", "0:1"},
                              {"text", "four"},
                              {"id", "0:2"}}}));

  ASSERT_TRUE(result.at("ids").contains("0:1"));
  EXPECT_EQ(result.at("ids").at("0:1").get<ElementIdentifier>(),
            paragraph_id(document, 2));
  EXPECT_EQ(result.at("ids").at("0:2").get<ElementIdentifier>(),
            run_id(document, 2, 0));
}

TEST(EditReplay, a_later_envelope_names_what_an_earlier_one_created) {
  const Document document = text_document();
  EditReplay replay(document);
  replay.apply(envelope({{{"op", "insertRun"},
                          {"after", run_id(document, 1, 0)},
                          {"text", "!"},
                          {"id", "1:7"}}}));

  replay.apply(envelope(
      {{{"op", "insertText"}, {"id", "1:7"}, {"offset", 1}, {"text", "?"}}}));

  EXPECT_EQ(texts(document)[1], "three!?");
  EXPECT_THROW(replay.apply(envelope({{{"op", "insertRun"},
                                       {"after", run_id(document, 1, 0)},
                                       {"text", "x"},
                                       {"id", "1:7"}}})),
               std::invalid_argument);
}

TEST(EditReplay, refuses_a_created_id_that_is_not_client_and_number) {
  const Document document = text_document();
  EditReplay replay(document);

  for (const nlohmann::json &id :
       {nlohmann::json(-1), nlohmann::json("x"), nlohmann::json("1:"),
        nlohmann::json(":2"), nlohmann::json("1:2:3"),
        nlohmann::json("-1:2")}) {
    EXPECT_THROW(replay.apply(envelope({{{"op", "insertParagraph"},
                                         {"after", paragraph_id(document, 0)},
                                         {"id", id}}})),
                 std::invalid_argument)
        << id.dump();
  }
  EXPECT_EQ(paragraphs(document).size(), 2U);
}

TEST(EditReplay, the_inverse_takes_an_envelope_back) {
  const Document document = text_document();
  const ElementIdentifier first = paragraph_id(document, 0);
  const ElementIdentifier one = run_id(document, 0, 0);
  const ElementIdentifier two = run_id(document, 0, 1);
  EditReplay replay(document);

  const nlohmann::json result = replay.apply(envelope(
      {{{"op", "deleteText"}, {"id", one}, {"offset", 2}, {"text", "e "}},
       {{"op", "insertRun"}, {"after", one}, {"text", "e "}, {"id", "0:1"}},
       {{"op", "splitParagraph"},
        {"paragraph", first},
        {"after", one},
        {"id", "0:2"}},
       {{"op", "setTextStyle"},
        {"id", two},
        {"from", {{"bold", false}}},
        {"style", {{"bold", true}}}},
       {{"op", "mergeParagraph"},
        {"paragraph", "0:2"},
        {"next", paragraph_id(document, 1)}},
       {{"op", "removeElement"}, {"id", "0:1"}}}));
  ASSERT_EQ(texts(document), (std::vector<std::string>{"on", "twothree"}));

  replay.apply(envelope(result.at("inverse")));

  EXPECT_EQ(texts(document), (std::vector<std::string>{"one two", "three"}));
  EXPECT_EQ(run_id(document, 0, 0), one);
  EXPECT_EQ(run_id(document, 0, 1), two);
  EXPECT_EQ(runs(paragraphs(document)[0]).size(), 2U);
}

TEST(EditReplay, a_refusal_takes_back_every_op_before_it) {
  const Document document = text_document();
  const ElementIdentifier first = paragraph_id(document, 0);
  EditReplay replay(document);

  EXPECT_THROW(
      replay.apply(envelope(
          {{{"op", "removeElement"}, {"id", run_id(document, 0, 1)}},
           {{"op", "mergeParagraph"},
            {"paragraph", first},
            {"next", paragraph_id(document, 1)}},
           {{"op", "insertParagraph"}, {"after", first}, {"id", "0:1"}},
           {{"op", "setText"}, {"id", 99999}, {"from", ""}, {"text", "x"}}})),
      std::invalid_argument);

  EXPECT_EQ(texts(document), (std::vector<std::string>{"one two", "three"}));
  // what the refused envelope created is not nameable afterwards
  EXPECT_THROW(replay.apply(envelope({{{"op", "insertRun"},
                                       {"parent", "0:1"},
                                       {"text", "x"},
                                       {"id", "0:2"}}})),
               std::invalid_argument);
}

TEST(EditReplay, fitting_stops_at_any_other_refusal) {
  const Document document = text_document();
  const auto insert = [&](const std::uint32_t offset) {
    return nlohmann::json{{"op", "insertText"},
                          {"id", run_id(document, 0, 0)},
                          {"offset", offset},
                          {"text", "x"}};
  };

  const std::vector<RefusedEdit> refused = document.edit_fitting(
      envelope({insert(0), insert(99), insert(0), 5}).dump());

  ASSERT_EQ(refused.size(), 3);
  EXPECT_EQ(refused[0].index(), 1);
  EXPECT_EQ(refused[1].index(), 2);
  EXPECT_EQ(refused[2].op(), "");
  EXPECT_EQ(texts(document), (std::vector<std::string>{"xone two", "three"}));
}

TEST(EditReplay, fitting_refuses_what_is_no_envelope) {
  const Document document = text_document();
  for (const char *operations : {"", "[]", R"({"version":2,"ops":[]})"}) {
    EXPECT_THROW(std::ignore = document.edit_fitting(operations),
                 std::invalid_argument);
  }
  EXPECT_TRUE(document.edit_fitting(R"({"version":3,"ops":[]})").empty());
}

TEST(EditReplay, a_split_into_a_removed_paragraph_brings_it_back) {
  const Document document = text_document();
  const ElementIdentifier first = paragraph_id(document, 0);
  const ElementIdentifier second = paragraph_id(document, 1);
  const ElementIdentifier two = run_id(document, 0, 1);
  EditReplay replay(document);
  replay.apply(envelope(
      {{{"op", "mergeParagraph"}, {"paragraph", first}, {"next", second}}}));

  replay.apply(envelope({{{"op", "splitParagraph"},
                          {"paragraph", first},
                          {"after", two},
                          {"id", second}}}));

  EXPECT_EQ(texts(document), (std::vector<std::string>{"one two", "three"}));
  EXPECT_EQ(paragraph_id(document, 1), second);
}

TEST(EditReplay, a_removed_element_is_restored_by_an_op) {
  const Document document = text_document();
  const ElementIdentifier second = paragraph_id(document, 1);
  EditReplay replay(document);
  replay.apply(envelope({{{"op", "removeElement"}, {"id", second}}}));
  ASSERT_EQ(texts(document), (std::vector<std::string>{"one two"}));

  const nlohmann::json result =
      replay.apply(envelope({{{"op", "restoreElement"}, {"id", second}}}));

  EXPECT_EQ(texts(document), (std::vector<std::string>{"one two", "three"}));
  EXPECT_EQ(result.at("inverse"),
            nlohmann::json::parse(R"([{"op":"removeElement","id":)" +
                                  std::to_string(second) + "}]"));
}

namespace {

Document two_slides() {
  const Document document =
      create_document(FileType::opendocument_presentation);
  std::ignore = document.as_presentation().insert_slide(1, 5);
  return document;
}

} // namespace

TEST(EditReplay, a_slide_move_states_where_it_was) {
  const Document document = two_slides();
  const ElementIdentifier first =
      (*document.root_element().children().begin()).identifier();
  EditReplay replay(document);

  EXPECT_THROW(
      replay.apply(envelope(
          {{{"op", "moveSlide"}, {"page", first}, {"from", 1}, {"index", 1}}})),
      std::invalid_argument);
  const nlohmann::json result = replay.apply(envelope(
      {{{"op", "moveSlide"}, {"page", first}, {"from", 0}, {"index", 1}}}));
  EXPECT_NE((*document.root_element().children().begin()).identifier(), first);

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ((*document.root_element().children().begin()).identifier(), first);
}

TEST(EditReplay, a_removed_slide_comes_back) {
  const Document document = two_slides();
  const ElementIdentifier first =
      (*document.root_element().children().begin()).identifier();
  EditReplay replay(document);

  const nlohmann::json result =
      replay.apply(envelope({{{"op", "removeSlide"}, {"page", first}}}));
  replay.apply(envelope(result.at("inverse")));

  EXPECT_EQ((*document.root_element().children().begin()).identifier(), first);
}

namespace {

Document one_sheet() {
  const Document document = create_document(FileType::opendocument_spreadsheet);
  std::ignore = document.as_spreadsheet().insert_sheet(1, "B");
  return document;
}

std::string cell_text(const Document &document, const std::uint32_t sheet,
                      const std::uint32_t column, const std::uint32_t row) {
  std::uint32_t seen = 0;
  for (const Element child : document.root_element().children()) {
    if (seen++ == sheet) {
      return child.as_sheet().cell(column, row).value().text();
    }
  }
  return {};
}

} // namespace

TEST(EditReplay, a_cell_write_takes_back_through_its_from) {
  const Document document = one_sheet();
  EditReplay replay(document);

  const nlohmann::json result = replay.apply(
      envelope({{{"op", "setCell"},
                 {"sheet", 0},
                 {"column", 1},
                 {"row", 2},
                 {"from", {{"type", "empty"}}},
                 {"value", {{"type", "string"}, {"text", "x"}}}}}));
  ASSERT_EQ(cell_text(document, 0, 1, 2), "x");

  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(cell_text(document, 0, 1, 2), "");
}

TEST(EditReplay, fitting_skips_a_refused_set_and_goes_on) {
  const Document document = one_sheet();
  const auto cell = [](const std::uint32_t column, const std::string &type) {
    return nlohmann::json{{"op", "setCell"},
                          {"sheet", 0},
                          {"column", column},
                          {"row", 2},
                          {"from", {{"type", "empty"}}},
                          {"value", {{"type", type}, {"text", "x"}}}};
  };
  const std::string operations =
      envelope({cell(1, "string"), cell(2, "picture"), cell(3, "string")})
          .dump();

  const std::vector<RefusedEdit> refused = document.edit_fitting(operations);

  ASSERT_EQ(refused.size(), 1);
  EXPECT_EQ(refused[0].index(), 1);
  EXPECT_EQ(refused[0].op(), "setCell");
  EXPECT_FALSE(refused[0].message().empty());
  EXPECT_EQ(cell_text(document, 0, 1, 2), "x");
  EXPECT_EQ(cell_text(document, 0, 3, 2), "x");
}

TEST(EditReplay, a_removed_sheet_comes_back) {
  const Document document = one_sheet();
  EditReplay replay(document);
  replay.apply(envelope({{{"op", "setCell"},
                          {"sheet", 1},
                          {"column", 0},
                          {"row", 0},
                          {"from", {{"type", "empty"}}},
                          {"value", {{"type", "string"}, {"text", "kept"}}}}}));

  const nlohmann::json result =
      replay.apply(envelope({{{"op", "removeSheet"}, {"sheet", 1}}}));
  replay.apply(envelope(result.at("inverse")));

  EXPECT_EQ(cell_text(document, 1, 0, 0), "kept");
}

TEST(EditReplay, a_refusal_after_a_row_delete_says_it_cannot_take_it_back) {
  const Document document = one_sheet();
  EditReplay replay(document);

  EXPECT_THROW(
      replay.apply(envelope(
          {{{"op", "deleteRows"}, {"sheet", 0}, {"row", 0}, {"count", 1}},
           {{"op", "setCell"},
            {"sheet", 9},
            {"column", 0},
            {"row", 0},
            {"from", {{"type", "empty"}}},
            {"value", {{"type", "empty"}}}}})),
      EditRollbackFailed);
}

TEST(EditReplay, an_envelope_with_an_op_of_no_inverse_answers_none) {
  const Document document = one_sheet();
  EditReplay replay(document);

  const nlohmann::json result = replay.apply(envelope(
      {{{"op", "setCell"},
        {"sheet", 0},
        {"column", 0},
        {"row", 3},
        {"from", {{"type", "empty"}}},
        {"value", {{"type", "string"}, {"text", "x"}}}},
       {{"op", "deleteRows"}, {"sheet", 0}, {"row", 0}, {"count", 1}}}));

  EXPECT_TRUE(result.at("inverse").is_null());
}

TEST(EditReplay, a_removed_xlsx_sheet_comes_back_by_its_inverse) {
  const Document document = create_document(FileType::office_open_xml_workbook);
  const Sheet b = document.as_spreadsheet().insert_sheet(1, "B");
  EditReplay replay(document);

  const nlohmann::json result =
      replay.apply(envelope({{{"op", "removeSheet"}, {"sheet", 1}}}));
  EXPECT_EQ(result.at("inverse"),
            nlohmann::json::array(
                {{{"op", "restoreElement"}, {"id", b.identifier()}}}));

  std::ignore = replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ((*std::next(document.root_element().children().begin()))
                .as_sheet()
                .name(),
            "B");
}

TEST(EditReplay, a_merge_taken_back_keeps_a_removed_run_in_place) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text>)"
      R"(<text:p>head</text:p>)"
      R"(<text:p>one<text:span text:style-name="s">two</text:span></text:p>)"
      R"(</office:text></office:body></office:document>)";
  const Document document =
      open(File::from_memory(source)).as_document_file().document();
  const ElementIdentifier two =
      runs(paragraphs(document)[1])[1].parent().identifier();
  EditReplay replay(document);

  const nlohmann::json result =
      replay.apply(envelope({{{"op", "removeElement"}, {"id", two}},
                             {{"op", "mergeParagraph"},
                              {"paragraph", paragraph_id(document, 0)},
                              {"next", paragraph_id(document, 1)}}}));
  replay.apply(envelope(result.at("inverse")));

  EXPECT_EQ(texts(document), (std::vector<std::string>{"head", "onetwo"}));
  const Document saved =
      open(document.save_to_memory()).as_document_file().document();
  EXPECT_EQ(texts(saved), (std::vector<std::string>{"head", "onetwo"}));
}

TEST(EditReplay, a_deletion_across_paragraphs_puts_every_run_back) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text>)"
      R"(<text:p>a<text:span text:style-name="s">b</text:span>c</text:p>)"
      R"(<text:p><text:a xlink:href="x">d</text:a>e</text:p>)"
      R"(</office:text></office:body></office:document>)";
  const Document document =
      open(File::from_memory(source)).as_document_file().document();
  const ElementIdentifier first = paragraph_id(document, 0);
  const ElementIdentifier second = paragraph_id(document, 1);
  const ElementIdentifier a = run_id(document, 0, 0);
  const ElementIdentifier b = run_id(document, 0, 1);
  const ElementIdentifier c = run_id(document, 0, 2);
  const ElementIdentifier d = run_id(document, 1, 0);
  EditReplay replay(document);

  const nlohmann::json removal = envelope(
      {{{"op", "removeElement"}, {"id", b}},
       {{"op", "removeElement"}, {"id", c}},
       {{"op", "removeElement"}, {"id", d}},
       {{"op", "mergeParagraph"}, {"paragraph", first}, {"next", second}}});
  // the page names the run it ends with, not the span or link left empty
  const nlohmann::json undo = envelope({{{"op", "splitParagraph"},
                                         {"paragraph", first},
                                         {"after", a},
                                         {"id", second}},
                                        {{"op", "restoreElement"}, {"id", d}},
                                        {{"op", "restoreElement"}, {"id", c}},
                                        {{"op", "restoreElement"}, {"id", b}}});
  for (std::size_t i = 0; i < 2; ++i) {
    replay.apply(removal);
    ASSERT_EQ(texts(document), (std::vector<std::string>{"ae"}));
    replay.apply(undo);
    ASSERT_EQ(texts(document), (std::vector<std::string>{"abc", "de"}));
  }

  const Document saved =
      open(document.save_to_memory()).as_document_file().document();
  EXPECT_EQ(texts(saved), (std::vector<std::string>{"abc", "de"}));
  EXPECT_EQ(runs(paragraphs(saved)[0])[1].parent().type(), ElementType::span);
  EXPECT_EQ(runs(paragraphs(saved)[1])[0].parent().type(), ElementType::link);
}

TEST(EditReplay, an_op_missing_a_field_refuses_as_an_invalid_argument) {
  const Document document = text_document();
  EditReplay replay(document);

  EXPECT_THROW(replay.apply(envelope({{{"op", "setText"},
                                       {"id", run_id(document, 1, 0)},
                                       {"text", "x"}}})),
               std::invalid_argument);
  EXPECT_THROW(replay.apply(envelope({nlohmann::json(7)})),
               std::invalid_argument);
  const Document sheets = one_sheet();
  EXPECT_THROW(EditReplay(sheets).apply(envelope(
                   {{{"op", "moveSheet"}, {"sheet", 0}, {"index", 9}}})),
               std::invalid_argument);
}

TEST(EditReplay, a_split_redone_brings_back_the_paragraph_it_created) {
  const Document document = text_document();
  const ElementIdentifier first = paragraph_id(document, 0);
  const ElementIdentifier one = run_id(document, 0, 0);
  EditReplay replay(document);
  const nlohmann::json split = envelope({{{"op", "splitParagraph"},
                                          {"paragraph", first},
                                          {"after", one},
                                          {"id", "0:1"}}});
  const nlohmann::json created = replay.apply(split);
  const ElementIdentifier tail = created.at("ids").at("0:1");

  replay.apply(envelope(
      {{{"op", "mergeParagraph"}, {"paragraph", first}, {"next", "0:1"}}}));
  replay.apply(split);

  EXPECT_EQ(texts(document),
            (std::vector<std::string>{"one ", "two", "three"}));
  EXPECT_EQ(paragraph_id(document, 1), tail);
}

TEST(EditReplay, a_line_break_is_taken_back_by_its_inverse) {
  const Document document = text_document();
  const ElementIdentifier one = run_id(document, 0, 0);
  EditReplay replay(document);

  const nlohmann::json result = replay.apply(
      envelope({{{"op", "insertLineBreak"}, {"after", one}, {"id", "0:1"}}}));
  const ElementIdentifier created = result.at("ids").at("0:1");
  ASSERT_EQ(document.element_by_id(created).type(), ElementType::line_break);
  EXPECT_EQ(
      result.at("inverse"),
      nlohmann::json::array({{{"op", "removeElement"}, {"id", created}}}));

  replay.apply(envelope(result.at("inverse")));

  EXPECT_FALSE(document.element_by_id(created));
}

TEST(EditReplay, a_picture_comes_as_base64_and_goes_by_its_inverse) {
  const Document document = text_document();
  const ElementIdentifier one = run_id(document, 0, 0);
  EditReplay replay(document);
  const auto op = [&](const std::string &data) {
    return envelope({{{"op", "insertImage"},
                      {"before", one},
                      {"id", "0:1"},
                      {"data", data},
                      {"type", "image/png"},
                      {"width", "2cm"},
                      {"height", "1cm"}}});
  };

  const nlohmann::json result = replay.apply(op("cG5n"));
  const ElementIdentifier created = result.at("ids").at("0:1");
  const Element frame = document.element_by_id(created);
  ASSERT_EQ(frame.type(), ElementType::frame);
  EXPECT_EQ(frame.as_frame().width()->to_string(), "2cm");
  const std::unique_ptr<std::istream> bytes =
      frame.first_child().as_image().file()->stream();
  EXPECT_EQ(std::string(std::istreambuf_iterator<char>(*bytes), {}), "png");
  EXPECT_EQ(
      result.at("inverse"),
      nlohmann::json::array({{{"op", "removeElement"}, {"id", created}}}));
  replay.apply(envelope(result.at("inverse")));
  EXPECT_FALSE(document.element_by_id(created));

  EXPECT_THROW(std::ignore = replay.apply(op("not base64!")),
               std::invalid_argument);
  EXPECT_THROW(std::ignore = replay.apply(op(std::string(14 << 20, 'A'))),
               std::invalid_argument);
}

TEST(EditReplay, a_comment_names_its_paragraph_and_run_and_goes_by_inverse) {
  const Document document = text_document();
  EditReplay replay(document);
  const nlohmann::json result =
      replay.apply(envelope({{{"op", "insertAnnotation"},
                              {"after", run_id(document, 0, 0)},
                              {"id", "0:1"},
                              {"paragraph", "0:2"},
                              {"run", "0:3"},
                              {"author", "Ann"},
                              {"text", "note"}}}));
  const ElementIdentifier created = result.at("ids").at("0:1");
  const Annotation annotation = document.element_by_id(created).as_annotation();
  ASSERT_TRUE(annotation);
  EXPECT_EQ(annotation.author(), "Ann");
  EXPECT_EQ(annotation.date(), std::nullopt);
  EXPECT_EQ(annotation.first_child().identifier(), result.at("ids").at("0:2"));
  EXPECT_EQ(annotation.first_child().first_child().identifier(),
            result.at("ids").at("0:3"));
  EXPECT_EQ(
      result.at("inverse"),
      nlohmann::json::array({{{"op", "removeElement"}, {"id", created}}}));
  replay.apply(envelope(result.at("inverse")));
  EXPECT_FALSE(document.element_by_id(created));

  EXPECT_THROW(std::ignore =
                   replay.apply(envelope({{{"op", "insertAnnotation"},
                                           {"after", run_id(document, 0, 0)},
                                           {"id", "0:4"},
                                           {"run", "0:5"}}})),
               std::invalid_argument);
}

TEST(EditReplay, a_table_names_the_paragraph_of_each_cell) {
  const Document document = text_document();
  EditReplay replay(document);
  const auto op = [&](const nlohmann::json &paragraphs) {
    return envelope({{{"op", "insertTable"},
                      {"before", paragraph_id(document, 0)},
                      {"rows", 1},
                      {"columns", 2},
                      {"id", "0:1"},
                      {"paragraphs", paragraphs}}});
  };

  const nlohmann::json result = replay.apply(op({"0:2", "0:3"}));
  const ElementIdentifier table = result.at("ids").at("0:1");
  ASSERT_EQ(document.element_by_id(table).type(), ElementType::table);
  EXPECT_EQ(document.element_by_id(result.at("ids").at("0:3")).type(),
            ElementType::paragraph);
  EXPECT_EQ(result.at("inverse"),
            nlohmann::json::array({{{"op", "removeElement"}, {"id", table}}}));
  replay.apply(envelope(result.at("inverse")));
  EXPECT_FALSE(document.element_by_id(table));

  EXPECT_THROW(std::ignore = replay.apply(op({"0:4"})), std::invalid_argument);
}

TEST(EditReplay, a_text_table_takes_the_row_and_column_ops_by_its_id) {
  const Document document = text_document();
  EditReplay replay(document);
  const ElementIdentifier table =
      replay
          .apply(envelope({{{"op", "insertTable"},
                            {"before", paragraph_id(document, 0)},
                            {"rows", 1},
                            {"columns", 1},
                            {"id", "0:1"},
                            {"paragraphs", {"0:2"}}}}))
          .at("ids")
          .at("0:1");
  const nlohmann::json result =
      replay.apply(envelope({{{"op", "insertRows"},
                              {"id", table},
                              {"row", 1},
                              {"count", 2},
                              {"paragraphs", {"0:3", "0:4"}}},
                             {{"op", "insertColumns"},
                              {"id", table},
                              {"column", 0},
                              {"count", 1},
                              {"paragraphs", {"0:5", "0:6", "0:7"}}}}));
  EXPECT_EQ(document.element_by_id(table).as_table().dimensions().rows, 3);
  EXPECT_EQ(document.element_by_id(table).as_table().dimensions().columns, 2);
  EXPECT_EQ(document.element_by_id(result.at("ids").at("0:6")).type(),
            ElementType::paragraph);
  EXPECT_EQ(
      result.at("inverse").at(1),
      (nlohmann::json{
          {"op", "deleteRows"}, {"id", table}, {"row", 1}, {"count", 2}}));
  replay.apply(envelope(result.at("inverse")));
  EXPECT_EQ(document.element_by_id(table).as_table().dimensions().rows, 1);
  EXPECT_EQ(document.element_by_id(table).as_table().dimensions().columns, 1);
  EXPECT_THROW(std::ignore =
                   replay.apply(envelope({{{"op", "insertRows"},
                                           {"id", table},
                                           {"row", 0},
                                           {"count", 1},
                                           {"paragraphs", {"0:8", "0:9"}}}})),
               std::invalid_argument);
  EXPECT_EQ(document.element_by_id(table).as_table().dimensions().rows, 1);
  EXPECT_THROW(std::ignore =
                   replay.apply(envelope({{{"op", "insertRows"},
                                           {"id", paragraph_id(document, 1)},
                                           {"row", 0},
                                           {"count", 1}}})),
               std::invalid_argument);
}

TEST(EditReplay, a_colour_of_null_is_automatic) {
  EXPECT_EQ(
      internal::parse_text_style(nlohmann::json::parse(R"({"color":null})"))
          .font_color->alpha,
      0);
  EXPECT_EQ(
      internal::parse_cell_style(nlohmann::json::parse(R"({"color":null})"))
          .second.font_color->alpha,
      0);
}

TEST(EditReplay, rollback_resolves_a_table_by_its_created_name) {
  const Document document = text_document();
  EditReplay replay(document);
  const nlohmann::json result =
      replay.apply(envelope({{{"op", "insertTable"},
                              {"before", paragraph_id(document, 0)},
                              {"rows", 1},
                              {"columns", 1},
                              {"id", "0:1"},
                              {"paragraphs", {"0:2"}}}}));
  const Table table =
      document.element_by_id(result.at("ids").at("0:1")).as_table();
  EXPECT_THROW(replay.apply(envelope({{{"op", "insertRows"},
                                       {"id", "0:1"},
                                       {"row", 1},
                                       {"count", 1},
                                       {"paragraphs", {"0:3"}}},
                                      {{"op", "unknown"}}})),
               std::invalid_argument);
  EXPECT_EQ(table.dimensions().rows, 1);
  EXPECT_NO_THROW(replay.apply(envelope({{{"op", "insertRows"},
                                          {"id", "0:1"},
                                          {"row", 1},
                                          {"count", 1},
                                          {"paragraphs", {"0:3"}}}})));
  EXPECT_EQ(table.dimensions().rows, 2);
}

TEST(EditReplay, a_list_change_takes_back_the_style_it_resolved) {
  const Document document = text_document();
  EditReplay replay(document);
  const ElementIdentifier three = paragraph_id(document, 1);

  const nlohmann::json result = replay.apply(
      envelope({{{"op", "setParagraphList"},
                 {"id", three},
                 {"from", nullptr},
                 {"list", {{"type", "unordered"}, {"level", 0}}}}}));
  ASSERT_EQ(paragraphs(document).size(), 1);
  const nlohmann::json &inverse = result.at("inverse").at(0);
  EXPECT_EQ(inverse.at("list"), nullptr);
  EXPECT_EQ(inverse.at("from"),
            nlohmann::json::parse(
                R"({"type":"unordered","level":0,"style":"odrBullets1"})"));

  std::ignore = replay.apply(envelope({inverse}));
  EXPECT_EQ(texts(document), (std::vector<std::string>{"one two", "three"}));

  EXPECT_THROW(std::ignore = replay.apply(
                   envelope({{{"op", "setParagraphList"},
                              {"id", three},
                              {"from", nullptr},
                              {"list", {{"type", "roman"}, {"level", 0}}}}})),
               std::invalid_argument);
}

TEST(EditReplay, a_list_change_over_a_nested_list_is_taken_back) {
  const Document document = nested_list_document();
  const std::vector<std::string> before = listed(document);
  ASSERT_EQ(before,
            (std::vector<std::string>{"a: ordered 0", "b: unordered 1",
                                      "c: unordered 1", "d: ordered 0"}));

  EditReplay replay(document);
  for (const nlohmann::json &list :
       {nlohmann::json(nullptr),
        nlohmann::json{{"type", "unordered"}, {"level", 0}}}) {
    nlohmann::json ops = nlohmann::json::array();
    for (const Paragraph &paragraph : all_paragraphs(document.root_element())) {
      ops.push_back({{"op", "setParagraphList"},
                     {"id", paragraph.identifier()},
                     {"from", nullptr},
                     {"list", list}});
    }
    const nlohmann::json result = replay.apply(envelope(ops));
    EXPECT_NE(listed(document), before);
    replay.apply(envelope(result.at("inverse")));
    EXPECT_EQ(listed(document), before);

    ops.push_back({{"op", "unknown"}});
    EXPECT_THROW(replay.apply(envelope(ops)), std::invalid_argument);
    EXPECT_EQ(listed(document), before);
  }
}

TEST(EditReplay, list_changes_up_the_document_are_taken_back) {
  for (const auto &open_document :
       {nested_list_document, nested_markdown_list_document}) {
    const Document document = open_document();
    const std::vector<std::string> before = listed(document);
    nlohmann::json ops = nlohmann::json::array();
    for (const Paragraph &paragraph : all_paragraphs(document.root_element())) {
      const nlohmann::json op = {{"op", "setParagraphList"},
                                 {"id", paragraph.identifier()},
                                 {"from", nullptr},
                                 {"list", nullptr}};
      ops.insert(ops.begin(), op);
    }
    EditReplay replay(document);
    const nlohmann::json result = replay.apply(envelope(ops));
    EXPECT_NE(listed(document), before);
    replay.apply(envelope(result.at("inverse")));
    EXPECT_EQ(listed(document), before);

    ops.push_back({{"op", "unknown"}});
    EXPECT_THROW(replay.apply(envelope(ops)), std::invalid_argument);
    EXPECT_EQ(listed(document), before);
  }
}

TEST(EditReplay, a_split_is_made_again_beside_a_list_change) {
  const nlohmann::json bullets = {{"type", "unordered"}, {"level", 0}};
  for (const auto &open_document :
       {nested_list_document, nested_markdown_list_document}) {
    for (std::size_t i = 0; i < 64; ++i) {
      const std::size_t changed = i % 4;
      const std::size_t split = i / 4 % 4;
      const Document document = open_document();
      const std::vector<Paragraph> items =
          all_paragraphs(document.root_element());
      const nlohmann::json change = {
          {"op", "setParagraphList"},
          {"id", items[changed].identifier()},
          {"from", nullptr},
          {"list", i / 16 % 2 == 0 ? nlohmann::json(nullptr) : bullets}};
      const nlohmann::json cut = {{"op", "splitParagraph"},
                                  {"paragraph", items[split].identifier()},
                                  {"id", "0:1"}};
      const bool change_first = i / 32 == 0;
      const nlohmann::json first = change_first ? change : cut;
      const nlohmann::json second = change_first ? cut : change;
      SCOPED_TRACE(first.dump() + second.dump());

      EditReplay replay(document);
      const std::vector<std::string> before = listed(document);
      const nlohmann::json undo_first =
          replay.apply(envelope({first})).at("inverse");
      const nlohmann::json undo_second =
          replay.apply(envelope({second})).at("inverse");
      const std::vector<std::string> after = listed(document);

      replay.apply(envelope(undo_second));
      replay.apply(envelope(undo_first));
      EXPECT_EQ(listed(document), before);
      replay.apply(envelope({first}));
      replay.apply(envelope({second}));
      EXPECT_EQ(listed(document), after);
      if (document.file_type() == FileType::opendocument_text) {
        EXPECT_EQ(
            listed(
                open(document.save_to_memory()).as_document_file().document()),
            after);
      }
    }
  }
}

TEST(EditReplay, a_paragraph_added_to_an_item_comes_back_after_a_list_change) {
  const Document document = nested_list_document();
  const ElementIdentifier item =
      all_paragraphs(document.root_element())[1].identifier();
  EditReplay replay(document);
  const auto change = [&](const nlohmann::json &list) {
    return envelope({{{"op", "setParagraphList"},
                      {"id", item},
                      {"from", nullptr},
                      {"list", list}}});
  };
  const nlohmann::json top = {{"type", "ordered"}, {"level", 0}};

  const nlohmann::json undo_change = replay.apply(change(top)).at("inverse");
  const nlohmann::json undo_insert =
      replay
          .apply(envelope(
              {{{"op", "insertParagraph"}, {"after", item}, {"id", "0:1"}},
               {{"op", "insertRun"},
                {"parent", "0:1"},
                {"text", "x"},
                {"id", "0:2"}}}))
          .at("inverse");
  replay.apply(envelope(undo_insert));
  replay.apply(envelope(undo_change));
  replay.apply(change(top));
  replay.apply(envelope({{{"op", "restoreElement"}, {"id", "0:1"}},
                         {{"op", "restoreElement"}, {"id", "0:2"}}}));

  std::string saved;
  for (const Paragraph &paragraph :
       all_paragraphs(open(document.save_to_memory())
                          .as_document_file()
                          .document()
                          .root_element())) {
    saved += text_of(paragraph);
  }
  EXPECT_EQ(saved, "abxcd");
}

TEST(EditReplay, a_run_comes_back_into_a_span_a_split_cut) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text>)"
      R"(<text:p><text:span>a<text:line-break/>b</text:span></text:p>)"
      R"(</office:text></office:body></office:document>)";
  const Document document =
      open(File::from_memory(source)).as_document_file().document();
  const ElementIdentifier first = paragraph_id(document, 0);
  const ElementIdentifier a = run_id(document, 0, 0);
  const Element line_break = runs(document.root_element())[0].next_sibling();
  ASSERT_EQ(line_break.type(), ElementType::line_break);
  EditReplay replay(document);

  const nlohmann::json undo =
      replay
          .apply(envelope(
              {{{"op", "removeElement"}, {"id", line_break.identifier()}},
               {{"op", "splitParagraph"},
                {"paragraph", first},
                {"after", a},
                {"id", "0:1"}}}))
          .at("inverse");
  ASSERT_EQ(texts(document), (std::vector<std::string>{"a", "b"}));
  replay.apply(envelope(undo));

  EXPECT_EQ(texts(document), (std::vector<std::string>{"ab"}));
  EXPECT_EQ(document.element_by_id(a).next_sibling().type(),
            ElementType::line_break);
}

TEST(EditReplay, a_paragraph_loses_its_indents_and_gets_them_back) {
  const Document document = text_document();
  EditReplay replay(document);
  const ElementIdentifier three = paragraph_id(document, 1);
  const Paragraph paragraph = document.element_by_id(three).as_paragraph();
  const nlohmann::json none = {{"indent", nullptr}, {"firstLine", nullptr}};
  const nlohmann::json indents = {{"indent", "3cm"}, {"firstLine", "1cm"}};
  const auto style_op = [&](const nlohmann::json &from,
                            const nlohmann::json &style) {
    return nlohmann::json{{"op", "setParagraphStyle"},
                          {"id", three},
                          {"from", from},
                          {"style", style}};
  };
  std::ignore = replay.apply(envelope({style_op(none, indents)}));

  const nlohmann::json into = replay.apply(envelope(
      {style_op(indents, none),
       {{"op", "setParagraphList"},
        {"id", three},
        {"from", nullptr},
        {"list", {{"type", "unordered"}, {"level", 0}, {"indent", "3cm"}}}}}));
  EXPECT_FALSE(paragraph.style().margin.left.has_value());
  EXPECT_FALSE(paragraph.style().text_indent.has_value());
  EXPECT_TRUE(paragraph.list().has_value());

  std::ignore = replay.apply(envelope(into.at("inverse")));
  EXPECT_FALSE(paragraph.list().has_value());
  EXPECT_EQ(paragraph.style().margin.left->to_string(), "3cm");
  EXPECT_EQ(paragraph.style().text_indent->to_string(), "1cm");

  EXPECT_THROW(std::ignore = replay.apply(envelope({style_op(
                   none, {{"indent", "10%"}, {"firstLine", nullptr}})})),
               std::invalid_argument);
  EXPECT_EQ(paragraph.style().text_indent->to_string(), "1cm");
}

TEST(EditReplay, a_restart_takes_back_to_the_number_it_started_at) {
  const Document document = text_document();
  EditReplay replay(document);
  const ElementIdentifier three = paragraph_id(document, 1);
  std::ignore =
      replay.apply(envelope({{{"op", "setParagraphList"},
                              {"id", three},
                              {"from", nullptr},
                              {"list", {{"type", "ordered"}, {"level", 0}}}}}));

  const nlohmann::json result = replay.apply(envelope(
      {{{"op", "setListStart"}, {"id", three}, {"from", 1}, {"start", 4}}}));
  EXPECT_EQ(
      result.at("inverse").at(0),
      nlohmann::json(
          {{"op", "setListStart"}, {"id", three}, {"from", 4}, {"start", 1}}));
  EXPECT_THROW(std::ignore = replay.apply(envelope({{{"op", "setListStart"},
                                                     {"id", three},
                                                     {"from", 4},
                                                     {"start", 0}}})),
               std::invalid_argument);
}

TEST(EditReplay, a_list_that_comes_to_continue_another_has_no_inverse) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text"><office:automatic-styles>)"
      R"(<text:list-style style:name="L1">)"
      R"(<text:list-level-style-number text:level="1" style:num-format="1"/>)"
      R"(</text:list-style><text:list-style style:name="L2">)"
      R"(<text:list-level-style-number text:level="1" style:num-format="i"/>)"
      R"(</text:list-style></office:automatic-styles>)"
      R"(<office:body><office:text>)"
      R"(<text:list text:style-name="L1"><text:list-item><text:p>a</text:p>)"
      R"(</text:list-item></text:list>)"
      R"(<text:list text:style-name="L2"><text:list-item><text:p>b</text:p>)"
      R"(</text:list-item></text:list>)"
      R"(</office:text></office:body></office:document>)";
  const Document document =
      open(File::from_memory(source)).as_document_file().document();
  const ElementIdentifier b = document.root_element()
                                  .first_child()
                                  .next_sibling()
                                  .first_child()
                                  .first_child()
                                  .identifier();
  EditReplay replay(document);

  const nlohmann::json result = replay.apply(envelope(
      {{{"op", "setListStart"}, {"id", b}, {"from", 1}, {"start", nullptr}}}));
  EXPECT_TRUE(result.at("inverse").is_null());
}

TEST(EditReplay, a_frame_box_takes_back_to_the_one_it_replaced) {
  const Document document =
      create_document(FileType::opendocument_presentation);
  const Frame box = document.as_presentation().insert_text_box(
      *document.root_element().children().begin(), Measure("1cm"),
      Measure("1cm"), Measure("5cm"), Measure("2cm"));
  EditReplay replay(document);
  const ElementIdentifier frame = box.identifier();
  const nlohmann::json result =
      replay.apply(envelope({{{"op", "setFrameBox"},
                              {"id", frame},
                              {"from", {{"x", "1cm"}, {"y", "1cm"}}},
                              {"box", {{"x", "2cm"}, {"y", "3cm"}}}}}));
  EXPECT_EQ(result.at("inverse").at(0).at("box"),
            nlohmann::json({{"x", "1cm"}, {"y", "1cm"}}));
  EXPECT_EQ(box.y()->to_string(), "3cm");
  for (const nlohmann::json &box :
       {nlohmann::json({{"x", "2cm"}}), nlohmann::json::object(),
        nlohmann::json({{"width", "2cm"}, {"height", "0cm"}})}) {
    EXPECT_THROW(std::ignore = replay.apply(envelope({{{"op", "setFrameBox"},
                                                       {"id", frame},
                                                       {"from", box},
                                                       {"box", box}}})),
                 std::invalid_argument);
  }
  // a bad size refuses before the move beside it is written
  EXPECT_THROW(
      std::ignore = replay.apply(envelope(
          {{{"op", "setFrameBox"},
            {"id", frame},
            {"from",
             {{"x", "2cm"}, {"y", "3cm"}, {"width", "5cm"}, {"height", "2cm"}}},
            {"box",
             {{"x", "4cm"},
              {"y", "4cm"},
              {"width", "5cm"},
              {"height", "0cm"}}}}})),
      std::invalid_argument);
  EXPECT_THROW(
      std::ignore = replay.apply(envelope(
          {{{"op", "setFrameBox"},
            {"id", frame},
            {"from",
             {{"x", "2cm"}, {"y", "3cm"}, {"width", "5cm"}, {"height", "2cm"}}},
            {"box",
             {{"x", "4cm"},
              {"y", "4cm"},
              {"width", "50%"},
              {"height", "2cm"}}}}})),
      std::invalid_argument);
  EXPECT_EQ(box.x()->to_string(), "2cm");
}

TEST(EditReplay, a_label_takes_back_to_the_one_it_replaced) {
  const Document document = text_document();
  EditReplay replay(document);
  const ElementIdentifier three = paragraph_id(document, 1);
  std::ignore = replay.apply(
      envelope({{{"op", "setParagraphList"},
                 {"id", three},
                 {"from", nullptr},
                 {"list", {{"type", "unordered"}, {"level", 0}}}}}));

  const nlohmann::json result =
      replay.apply(envelope({{{"op", "setListLabel"},
                              {"id", three},
                              {"from", {{"bullet", "•"}}},
                              {"label", {{"bullet", "✓"}}}}}));
  EXPECT_EQ(result.at("inverse").at(0).at("label"),
            nlohmann::json({{"bullet", "•"}}));
  EXPECT_THROW(std::ignore =
                   replay.apply(envelope({{{"op", "setListLabel"},
                                           {"id", three},
                                           {"from", {{"bullet", "✓"}}},
                                           {"label", {{"format", "greek"}}}}})),
               std::invalid_argument);
}
