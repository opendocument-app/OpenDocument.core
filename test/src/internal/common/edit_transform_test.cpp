#include <odr/internal/common/edit_replay.hpp>
#include <odr/internal/common/edit_transform.hpp>

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <odr/internal/util/string_util.hpp>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace odr;
using namespace odr::internal;
namespace {

/// One paragraph of one run, `hello world`.
Document text_document() {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text>)"
      R"(<text:p>hello world</text:p><text:p>second</text:p>)"
      R"(</office:text></office:body></office:document>)";
  return open(File::from_memory(source)).as_document_file().document();
}

std::string text_of(const Element &element) {
  std::string result;
  if (element.type() == ElementType::text) {
    result += element.as_text().content();
  }
  for (const Element child : element.children()) {
    result += text_of(child);
  }
  return result;
}

std::vector<std::string> texts(const Document &document) {
  std::vector<std::string> result;
  for (const Element child : document.root_element().children()) {
    result.push_back(text_of(child));
  }
  return result;
}

ElementIdentifier run_id(const Document &document, const std::size_t at) {
  std::size_t seen = 0;
  for (const Element paragraph : document.root_element().children()) {
    if (seen++ == at) {
      return (*paragraph.children().begin()).identifier();
    }
  }
  return 0;
}

nlohmann::json envelope(nlohmann::json ops) {
  return {{"version", 3}, {"ops", std::move(ops)}};
}

/// The two orders of @p a and @p b, each made on a fresh document, the
/// second transformed past the first, @p a ordered first by the session.
std::pair<std::vector<std::string>, std::vector<std::string>>
both_orders(const nlohmann::json &a, const nlohmann::json &b) {
  const Document first = text_document();
  EditReplay one(first);
  one.apply(envelope(a));
  one.apply(envelope(transform(b, a)));

  // the session ordered @p a first, so it goes first either way round
  const Document second = text_document();
  EditReplay other(second);
  other.apply(envelope(b));
  other.apply(envelope(transform(a, b, false)));

  return {texts(first), texts(second)};
}

nlohmann::json insert(const ElementIdentifier id, const std::uint64_t offset,
                      const std::string &text) {
  return {{"op", "insertText"}, {"id", id}, {"offset", offset}, {"text", text}};
}

nlohmann::json erase(const ElementIdentifier id, const std::uint64_t offset,
                     const std::string &text) {
  return {{"op", "deleteText"}, {"id", id}, {"offset", offset}, {"text", text}};
}

} // namespace

TEST(EditTransform,
     an_overflow_cannot_turn_an_invalid_position_into_a_valid_one) {
  const auto maximum = std::numeric_limits<std::uint64_t>::max();
  EXPECT_THROW(transform(nlohmann::json::array({insert(1, maximum, "x")}),
                         nlohmann::json::array({insert(1, 0, "y")})),
               std::invalid_argument);
  EXPECT_THROW(transform_position({{"element", 1}, {"offset", maximum}},
                                  nlohmann::json::array({insert(1, 0, "y")}),
                                  true),
               std::invalid_argument);
  EXPECT_THROW(transform(nlohmann::json::array({{{"op", "setCell"},
                                                 {"sheet", 0},
                                                 {"row", maximum},
                                                 {"column", 0},
                                                 {"from", nullptr},
                                                 {"value", "x"}}}),
                         nlohmann::json::array({{{"op", "insertRows"},
                                                 {"sheet", 0},
                                                 {"row", 0},
                                                 {"count", 1}}})),
               std::invalid_argument);
}

TEST(EditTransform, two_inserts_into_one_run_keep_both) {
  const ElementIdentifier id = run_id(text_document(), 0);
  const auto [one, other] =
      both_orders(nlohmann::json::array({insert(id, 0, ">")}),
                  nlohmann::json::array({insert(id, 11, "!")}));

  EXPECT_EQ(one, other);
  EXPECT_EQ(one.front(), ">hello world!");
}

TEST(EditTransform, inserts_at_one_place_order_by_who_came_first) {
  const ElementIdentifier id = run_id(text_document(), 0);
  const nlohmann::json a = nlohmann::json::array({insert(id, 5, "A")});
  const nlohmann::json b = nlohmann::json::array({insert(id, 5, "B")});

  // what the session ordered first stays first, either way round
  EXPECT_EQ(transform(b, a).at(0).at("offset"), 6);
  EXPECT_EQ(transform(a, b, false).at(0).at("offset"), 5);
  const Document document = text_document();
  EditReplay replay(document);
  replay.apply(envelope(a));
  replay.apply(envelope(transform(b, a)));
  EXPECT_EQ(texts(document).front(), "helloAB world");
}

TEST(EditTransform, an_insert_into_a_deleted_range_keeps_its_text) {
  const ElementIdentifier id = run_id(text_document(), 0);
  const auto [one, other] =
      both_orders(nlohmann::json::array({erase(id, 2, "llo w")}),
                  nlohmann::json::array({insert(id, 4, "X")}));

  EXPECT_EQ(one, other);
  EXPECT_EQ(one.front(), "heXorld");
}

TEST(EditTransform, overlapping_deletes_delete_the_union_once) {
  const ElementIdentifier id = run_id(text_document(), 0);
  const auto [one, other] =
      both_orders(nlohmann::json::array({erase(id, 2, "llo w")}),
                  nlohmann::json::array({erase(id, 4, "o wor")}));

  EXPECT_EQ(one, other);
  EXPECT_EQ(one.front(), "held");
}

TEST(EditTransform, a_delete_around_an_insert_keeps_the_insert) {
  const ElementIdentifier id = run_id(text_document(), 0);
  const nlohmann::json around = nlohmann::json::array({erase(id, 0, "hello")});
  const nlohmann::json inside = nlohmann::json::array({insert(id, 2, "+")});

  EXPECT_EQ(transform(around, inside).size(), 2U);
  const auto [one, other] = both_orders(around, inside);
  EXPECT_EQ(one, other);
  EXPECT_EQ(one.front(), "+ world");
}

TEST(EditTransform, offsets_count_utf16_code_units) {
  const ElementIdentifier id = run_id(text_document(), 0);
  const auto [one, other] = both_orders(
      nlohmann::json::array({insert(id, 0, "😀"), insert(id, 2, "é")}),
      nlohmann::json::array({erase(id, 0, "hello")}));

  EXPECT_EQ(one, other);
  EXPECT_EQ(one.front(), "😀é world");
}

TEST(EditTransform, edits_of_different_runs_pass_unchanged) {
  const Document document = text_document();
  const nlohmann::json a =
      nlohmann::json::array({insert(run_id(document, 0), 0, "1")});
  const nlohmann::json b =
      nlohmann::json::array({insert(run_id(document, 1), 0, "2")});

  EXPECT_EQ(transform(a, b), a);
  const auto [one, other] = both_orders(a, b);
  EXPECT_EQ(one, (std::vector<std::string>{"1hello world", "2second"}));
  EXPECT_EQ(one, other);
}

TEST(EditTransform, an_edit_of_what_was_removed_conflicts) {
  const ElementIdentifier id = run_id(text_document(), 0);

  EXPECT_THROW(
      std::ignore = transform(
          nlohmann::json::array({insert(id, 0, "x")}),
          nlohmann::json::array({{{"op", "removeElement"}, {"id", id}}})),
      EditConflict);
}

TEST(EditTransform, a_whole_run_replacement_conflicts_with_a_text_change) {
  const ElementIdentifier id = run_id(text_document(), 0);
  const nlohmann::json replace = {
      {"op", "setText"}, {"id", id}, {"from", "hello world"}, {"text", "bye"}};

  EXPECT_THROW(std::ignore =
                   transform(nlohmann::json::array({insert(id, 0, "x")}),
                             nlohmann::json::array({replace})),
               EditConflict);
  EXPECT_THROW(std::ignore =
                   transform(nlohmann::json::array({replace}),
                             nlohmann::json::array({insert(id, 0, "x")})),
               EditConflict);
}

TEST(EditTransform, two_list_changes_of_one_paragraph_conflict) {
  const nlohmann::json restart = {
      {"op", "setListStart"}, {"id", 7}, {"from", nullptr}, {"start", 3}};
  const nlohmann::json unlist = {{"op", "setParagraphList"},
                                 {"id", 7},
                                 {"from", {{"type", "ordered"}, {"level", 0}}},
                                 {"list", nullptr}};
  for (const auto &[op, applied] :
       {std::pair(restart, restart), std::pair(restart, unlist),
        std::pair(unlist, restart)}) {
    EXPECT_THROW(std::ignore = transform(nlohmann::json::array({op}),
                                         nlohmann::json::array({applied})),
                 EditConflict);
  }
  nlohmann::json other = restart;
  other["id"] = 8;
  EXPECT_EQ(transform(nlohmann::json::array({other}),
                      nlohmann::json::array({unlist})),
            nlohmann::json::array({other}));
}

TEST(EditTransform, the_later_mark_wins_and_takes_back_to_the_earlier) {
  const ElementIdentifier id = run_id(text_document(), 0);
  const nlohmann::json earlier = {{"op", "setTextStyle"},
                                  {"id", id},
                                  {"from", {{"bold", false}}},
                                  {"style", {{"bold", true}}}};
  const nlohmann::json later = {{"op", "setTextStyle"},
                                {"id", id},
                                {"from", {{"bold", false}}},
                                {"style", {{"bold", false}}}};

  const nlohmann::json moved = transform(nlohmann::json::array({later}),
                                         nlohmann::json::array({earlier}));

  EXPECT_EQ(moved.at(0).at("from").at("bold"), true);
  EXPECT_EQ(moved.at(0).at("style").at("bold"), false);
}

TEST(EditTransform, the_later_box_wins_and_takes_back_to_the_earlier) {
  const ElementIdentifier id = run_id(text_document(), 0);
  const nlohmann::json earlier = {{"op", "setFrameBox"},
                                  {"id", id},
                                  {"from", {{"x", "1cm"}, {"y", "1cm"}}},
                                  {"box", {{"x", "2cm"}, {"y", "2cm"}}}};
  const nlohmann::json later = {
      {"op", "setFrameBox"},
      {"id", id},
      {"from",
       {{"x", "1cm"}, {"y", "1cm"}, {"width", "1cm"}, {"height", "1cm"}}},
      {"box",
       {{"x", "3cm"}, {"y", "3cm"}, {"width", "4cm"}, {"height", "4cm"}}}};

  const nlohmann::json moved = transform(nlohmann::json::array({later}),
                                         nlohmann::json::array({earlier}));

  EXPECT_EQ(moved.at(0).at("from").at("x"), "2cm");
  EXPECT_EQ(moved.at(0).at("from").at("width"), "1cm");
  EXPECT_EQ(moved.at(0).at("box").at("x"), "3cm");
}

TEST(EditTransform, the_mark_ordered_first_gives_way_either_way_round) {
  const ElementIdentifier id = run_id(text_document(), 0);
  const nlohmann::json first = {{"op", "setTextStyle"},
                                {"id", id},
                                {"from", {{"bold", false}, {"italic", false}}},
                                {"style", {{"bold", true}, {"italic", true}}}};
  const nlohmann::json second = {{"op", "setTextStyle"},
                                 {"id", id},
                                 {"from", {{"bold", false}}},
                                 {"style", {{"bold", false}}}};

  // ordered first and applied after the second, it keeps only what the
  // second left alone
  const nlohmann::json moved = transform(
      nlohmann::json::array({first}), nlohmann::json::array({second}), false);

  EXPECT_EQ(moved,
            nlohmann::json::parse(
                R"([{"op":"setTextStyle","id":)" + std::to_string(id) +
                R"(,"from":{"italic":false},"style":{"italic":true}}])"));
}

TEST(EditTransform, a_cell_follows_the_rows_inserted_above_it) {
  const nlohmann::json cell = {{"op", "setCell"},
                               {"sheet", 0},
                               {"column", 1},
                               {"row", 4},
                               {"from", {{"type", "empty"}}},
                               {"value", {{"type", "string"}, {"text", "x"}}}};
  const nlohmann::json rows = {
      {"op", "insertRows"}, {"sheet", 0}, {"row", 2}, {"count", 3}};
  const nlohmann::json deleted = {
      {"op", "deleteRows"}, {"sheet", 0}, {"row", 3}, {"count", 2}};

  EXPECT_EQ(
      transform(nlohmann::json::array({cell}), nlohmann::json::array({rows}))
          .at(0)
          .at("row"),
      7);
  EXPECT_THROW(std::ignore = transform(nlohmann::json::array({cell}),
                                       nlohmann::json::array({deleted})),
               EditConflict);
}

TEST(EditTransform, a_sheet_is_renamed_by_its_new_place) {
  const nlohmann::json cell = {{"op", "setCell"},
                               {"sheet", 1},
                               {"column", 0},
                               {"row", 0},
                               {"from", {{"type", "empty"}}},
                               {"value", {{"type", "empty"}}}};

  EXPECT_EQ(
      transform(nlohmann::json::array({cell}),
                nlohmann::json::array({{{"op", "insertSheet"}, {"index", 0}}}))
          .at(0)
          .at("sheet"),
      2);
  EXPECT_EQ(transform(nlohmann::json::array({cell}),
                      nlohmann::json::array(
                          {{{"op", "moveSheet"}, {"sheet", 1}, {"index", 3}}}))
                .at(0)
                .at("sheet"),
            3);
  EXPECT_THROW(
      std::ignore = transform(
          nlohmann::json::array({cell}),
          nlohmann::json::array({{{"op", "removeSheet"}, {"sheet", 1}}})),
      EditConflict);
}

namespace {

/// Up to three text ops on run @p id, each valid on the text the ones before
/// it leave of @p text.
nlohmann::json random_edits(std::mt19937 &random, const ElementIdentifier id,
                            std::u16string text) {
  nlohmann::json ops = nlohmann::json::array();
  const std::u16string alphabet = u"abé";
  const auto count = std::uniform_int_distribution<int>(1, 3)(random);
  for (int i = 0; i < count; ++i) {
    const bool deletes =
        !text.empty() && std::uniform_int_distribution<int>(0, 1)(random) == 1;
    if (deletes) {
      const auto offset = std::uniform_int_distribution<std::size_t>(
          0, text.size() - 1)(random);
      const auto length = std::uniform_int_distribution<std::size_t>(
          1, text.size() - offset)(random);
      ops.push_back(erase(
          id, offset,
          util::string::u16string_to_string(text.substr(offset, length))));
      text.erase(offset, length);
    } else {
      const auto offset =
          std::uniform_int_distribution<std::size_t>(0, text.size())(random);
      std::u16string inserted;
      const auto length = std::uniform_int_distribution<int>(1, 3)(random);
      for (int j = 0; j < length; ++j) {
        inserted += alphabet[std::uniform_int_distribution<std::size_t>(
            0, alphabet.size() - 1)(random)];
      }
      ops.push_back(
          insert(id, offset, util::string::u16string_to_string(inserted)));
      text.insert(offset, inserted);
    }
  }
  return ops;
}

} // namespace

TEST(EditTransform, concurrent_text_edits_of_one_run_converge) {
  const ElementIdentifier id = run_id(text_document(), 0);
  std::mt19937 random(1401);
  for (int round = 0; round < 300; ++round) {
    const nlohmann::json a = random_edits(random, id, u"hello world");
    const nlohmann::json b = random_edits(random, id, u"hello world");
    const auto [one, other] = both_orders(a, b);
    ASSERT_EQ(one, other) << a.dump() << " / " << b.dump();
  }
}

namespace {

/// One sheet whose first column holds `1` to `5`.
Document five_rows() {
  const Document document = create_document(FileType::opendocument_spreadsheet);
  const Sheet sheet = (*document.root_element().children().begin()).as_sheet();
  for (std::uint32_t row = 0; row < 5; ++row) {
    sheet.set_cell(0, row, CellValue(std::to_string(row + 1)));
  }
  return document;
}

std::vector<std::string> column_of(const Document &document) {
  const Sheet sheet = (*document.root_element().children().begin()).as_sheet();
  std::vector<std::string> result;
  for (std::uint32_t row = 0; row < 10; ++row) {
    const CellValue value = sheet.cell(0, row).value();
    result.push_back(value.has_text() ? value.text() : "");
  }
  return result;
}

/// The two orders of @p a and @p b on the sheet, @p a ordered first.
std::pair<std::vector<std::string>, std::vector<std::string>>
both_orders_on_rows(const nlohmann::json &a, const nlohmann::json &b) {
  const Document first = five_rows();
  EditReplay one(first);
  one.apply(envelope(a));
  one.apply(envelope(transform(b, a)));

  const Document second = five_rows();
  EditReplay other(second);
  other.apply(envelope(b));
  other.apply(envelope(transform(a, b, false)));

  return {column_of(first), column_of(second)};
}

nlohmann::json rows(const char *op, const std::uint32_t row,
                    const std::uint32_t count) {
  return {{"op", op}, {"sheet", 0}, {"row", row}, {"count", count}};
}

nlohmann::json cell(const std::uint32_t row, const std::string &from,
                    const std::string &text) {
  return {{"op", "setCell"},
          {"sheet", 0},
          {"column", 0},
          {"row", row},
          {"from", {{"type", "string"}, {"text", from}}},
          {"value", {{"type", "string"}, {"text", text}}}};
}

} // namespace

TEST(EditTransform, row_changes_and_cell_writes_converge_either_way_round) {
  const std::vector<std::pair<nlohmann::json, nlohmann::json>> pairs{
      {nlohmann::json::array({rows("insertRows", 2, 1)}),
       nlohmann::json::array({rows("insertRows", 2, 2)})},
      {nlohmann::json::array({rows("deleteRows", 0, 2)}),
       nlohmann::json::array({rows("insertRows", 4, 1)})},
      {nlohmann::json::array({rows("deleteRows", 3, 2)}),
       nlohmann::json::array({rows("insertRows", 3, 1)})},
      {nlohmann::json::array({cell(1, "2", "a")}),
       nlohmann::json::array({cell(1, "2", "b")})},
      {nlohmann::json::array({cell(4, "5", "a")}),
       nlohmann::json::array({rows("insertRows", 0, 2)})},
  };
  for (const auto &[a, b] : pairs) {
    const auto [one, other] = both_orders_on_rows(a, b);
    EXPECT_EQ(one, other) << a.dump() << " / " << b.dump();
  }
}

TEST(EditTransform, overlapping_row_changes_conflict) {
  EXPECT_THROW(std::ignore =
                   transform(nlohmann::json::array({rows("deleteRows", 0, 3)}),
                             nlohmann::json::array({rows("deleteRows", 2, 2)})),
               EditConflict);
  EXPECT_THROW(std::ignore =
                   transform(nlohmann::json::array({rows("insertRows", 3, 1)}),
                             nlohmann::json::array({rows("deleteRows", 2, 2)})),
               EditConflict);
}

TEST(EditTransform, a_text_table_moves_its_rows_apart_from_a_sheet) {
  const auto table = [](const char *op, const std::uint32_t row,
                        const std::uint32_t id) {
    return nlohmann::json{{"op", op}, {"id", id}, {"row", row}, {"count", 1}};
  };
  EXPECT_EQ(transform(nlohmann::json::array({table("insertRows", 2, 7)}),
                      nlohmann::json::array({table("insertRows", 0, 7)}))
                .at(0)
                .at("row"),
            3);
  EXPECT_EQ(transform(nlohmann::json::array({table("insertRows", 2, 7)}),
                      nlohmann::json::array({table("insertRows", 0, 8)}))
                .at(0)
                .at("row"),
            2);
  EXPECT_EQ(transform(nlohmann::json::array({rows("insertRows", 2, 1)}),
                      nlohmann::json::array({table("deleteRows", 0, 7)}))
                .at(0)
                .at("row"),
            2);
}

namespace {

nlohmann::json style(const char *op, const std::optional<std::uint32_t> column,
                     const std::optional<std::uint32_t> row,
                     nlohmann::json from, nlohmann::json to) {
  nlohmann::json result = {
      {"op", op}, {"sheet", 0}, {"from", std::move(from)}, {"style", to}};
  if (column.has_value()) {
    result["column"] = *column;
  }
  if (row.has_value()) {
    result["row"] = *row;
  }
  return result;
}

/// The keys one cell ends with after @p ops, each overwriting the last.
nlohmann::json styled(const nlohmann::json &ops) {
  nlohmann::json result = nlohmann::json::object();
  for (const nlohmann::json &op : ops) {
    result.update(op.at("style"));
  }
  return result;
}

} // namespace

TEST(EditTransform, two_styles_of_one_cell_keep_the_later_keys) {
  const nlohmann::json a = nlohmann::json::array(
      {style("setCellStyle", 1, 1, {{"bold", false}}, {{"bold", true}})});
  const nlohmann::json b = nlohmann::json::array(
      {style("setCellStyle", 1, 1, {{"bold", false}, {"italic", false}},
             {{"bold", false}, {"italic", true}})});

  nlohmann::json one = a;
  const nlohmann::json later = transform(b, a);
  one.insert(one.end(), later.begin(), later.end());
  nlohmann::json other = b;
  const nlohmann::json earlier = transform(a, b, false);
  other.insert(other.end(), earlier.begin(), earlier.end());

  EXPECT_EQ(styled(one), styled(other));
  EXPECT_EQ(styled(one), (nlohmann::json{{"bold", false}, {"italic", true}}));
  // the later takes over the earlier's value as what it replaces
  EXPECT_EQ(later[0].at("from").at("bold"), true);
}

TEST(EditTransform,
     a_row_style_crossing_a_cell_style_conflicts_on_a_shared_key) {
  const nlohmann::json row = nlohmann::json::array({style(
      "setRowStyle", std::nullopt, 1, {{"bold", false}}, {{"bold", true}})});
  const nlohmann::json bold = nlohmann::json::array(
      {style("setCellStyle", 3, 1, {{"bold", false}}, {{"bold", true}})});
  const nlohmann::json italic = nlohmann::json::array(
      {style("setCellStyle", 3, 1, {{"italic", false}}, {{"italic", true}})});
  const nlohmann::json elsewhere = nlohmann::json::array(
      {style("setCellStyle", 3, 2, {{"bold", false}}, {{"bold", true}})});

  EXPECT_THROW(std::ignore = transform(bold, row), EditConflict);
  EXPECT_EQ(transform(italic, row), italic);
  EXPECT_EQ(transform(elsewhere, row), elsewhere);
}

TEST(EditTransform, a_position_moves_with_the_text_before_it) {
  const nlohmann::json at = {{"element", 7}, {"offset", 5}};
  const auto moved = [&](const nlohmann::json &op, const bool with_insert) {
    return transform_position(at, nlohmann::json::array({op}), with_insert)
        ->at("offset");
  };

  EXPECT_EQ(moved(insert(7, 2, "ab"), false), 7);
  EXPECT_EQ(moved(insert(7, 6, "ab"), false), 5);
  EXPECT_EQ(moved(insert(8, 2, "ab"), false), 5);
  // an edge does not grow
  EXPECT_EQ(moved(insert(7, 5, "ab"), false), 5);
  EXPECT_EQ(moved(insert(7, 5, "ab"), true), 7);
  EXPECT_EQ(moved(erase(7, 1, "ab"), false), 3);
  // inside a deleted range: at its start
  EXPECT_EQ(moved(erase(7, 3, "abcd"), false), 3);
  EXPECT_EQ(moved(insert(7, 0, "\xF0\x9F\x98\x80"), false), 7);
}

TEST(EditTransform, a_position_in_a_removed_element_is_gone) {
  const nlohmann::json at = {{"element", 7}, {"offset", 5}};

  EXPECT_FALSE(transform_position(
      at, nlohmann::json::array({{{"op", "removeElement"}, {"id", 7}}}),
      false));
  EXPECT_FALSE(transform_position(
      at,
      nlohmann::json::array(
          {{{"op", "mergeParagraph"}, {"paragraph", 6}, {"next", 7}}}),
      false));
  EXPECT_EQ(transform_position(
                at,
                nlohmann::json::array({{{"op", "removeElement"}, {"id", 8}}}),
                false),
            at);
}

TEST(EditTransform, a_plain_file_position_counts_into_the_whole_text) {
  const nlohmann::json at = {{"offset", 5}};
  const nlohmann::json typed = {
      {"op", "insertText"}, {"offset", 0}, {"text", "ab\ncd"}};

  EXPECT_EQ(transform_position(at, nlohmann::json::array({typed}), false)
                ->at("offset"),
            10);
}

TEST(EditTransform, a_cell_moves_with_its_rows_columns_and_sheet) {
  const nlohmann::json at = {{"sheet", 1}, {"column", 2}, {"row", 5}};
  const auto moved = [&](const nlohmann::json &op) {
    return transform_position(at, nlohmann::json::array({op}), false);
  };
  const auto axis = [](const std::string &name, const std::string &field,
                       const std::uint64_t sheet, const std::uint64_t index,
                       const std::uint64_t count) {
    return nlohmann::json{
        {"op", name}, {"sheet", sheet}, {field, index}, {"count", count}};
  };

  EXPECT_EQ(moved(axis("insertRows", "row", 1, 5, 2))->at("row"), 7);
  EXPECT_EQ(moved(axis("insertRows", "row", 1, 6, 2))->at("row"), 5);
  EXPECT_EQ(moved(axis("insertRows", "row", 0, 0, 2))->at("row"), 5);
  EXPECT_EQ(moved(axis("deleteRows", "row", 1, 0, 2))->at("row"), 3);
  // a deleted cell lands on what takes its place
  EXPECT_EQ(moved(axis("deleteRows", "row", 1, 4, 3))->at("row"), 4);
  EXPECT_EQ(moved(axis("insertColumns", "column", 1, 0, 1))->at("column"), 3);
  EXPECT_EQ(moved(axis("deleteColumns", "column", 1, 0, 1))->at("column"), 1);

  EXPECT_EQ(moved({{"op", "insertSheet"}, {"index", 0}})->at("sheet"), 2);
  EXPECT_EQ(
      moved({{"op", "moveSheet"}, {"sheet", 1}, {"index", 3}})->at("sheet"), 3);
  EXPECT_FALSE(moved({{"op", "removeSheet"}, {"sheet", 1}}));
  EXPECT_EQ(moved({{"op", "removeSheet"}, {"sheet", 0}})->at("sheet"), 0);
}

TEST(EditTransform, what_the_order_decides_conflicts_either_way_round) {
  const nlohmann::json split = {{"op", "splitParagraph"},
                                {"paragraph", 1},
                                {"after", 2},
                                {"newParagraph", -1}};
  const nlohmann::json merge = {
      {"op", "mergeParagraph"}, {"paragraph", 1}, {"next", 5}};
  const nlohmann::json insert_paragraph = {
      {"op", "insertParagraph"}, {"after", 1}, {"newParagraph", -2}};
  const nlohmann::json append_text = {
      {"op", "insertRun"}, {"parent", 1}, {"newRun", -3}, {"text", "x"}};
  const nlohmann::json align = {{"op", "setParagraphStyle"},
                                {"id", 1},
                                {"from", nlohmann::json::object()},
                                {"style", nlohmann::json::object()}};
  nlohmann::json indent = align;
  indent["style"]["indent"] = "1in";
  const nlohmann::json list = {{"op", "setParagraphList"},
                               {"id", 1},
                               {"from", nullptr},
                               {"list", {{"type", "ordered"}, {"level", 0}}}};
  EXPECT_NO_THROW(std::ignore = transform(nlohmann::json::array({align}),
                                          nlohmann::json::array({list})));
  const nlohmann::json label = {
      {"op", "setListLabel"}, {"id", 1}, {"from", nullptr}, {"label", "a"}};
  nlohmann::json other_label = label;
  other_label["id"] = 9;
  const nlohmann::json formula = {
      {"op", "setCell"},
      {"sheet", 1},
      {"column", 0},
      {"row", 0},
      {"from", {{"type", "empty"}}},
      {"value", {{"type", "formula"}, {"formula", "Sheet1!A9"}}}};
  const nlohmann::json rows = {
      {"op", "insertRows"}, {"sheet", 0}, {"row", 2}, {"count", 3}};

  const nlohmann::json stroke = {{"op", "insertStroke"},
                                 {"paragraph", 1},
                                 {"id", "0:1"},
                                 {"points", {1, 2}}};
  for (const nlohmann::json &op : {indent, list, stroke}) {
    EXPECT_NO_THROW(std::ignore = transform(nlohmann::json::array({stroke}),
                                            nlohmann::json::array({op})))
        << op;
  }

  // the split names the run only to cut after it
  const nlohmann::json bold = {{"op", "setTextStyle"},
                               {"id", 2},
                               {"from", nlohmann::json::object()},
                               {"style", {{"bold", true}}}};
  EXPECT_NO_THROW(std::ignore = transform(nlohmann::json::array({bold}),
                                          nlohmann::json::array({split})));

  for (const auto &[a, b] :
       {std::pair(insert_paragraph, split), std::pair(append_text, split),
        std::pair(insert_paragraph, merge), std::pair(append_text, merge),
        std::pair(align, split), std::pair(align, insert_paragraph),
        std::pair(indent, list), std::pair(label, other_label),
        std::pair(stroke, split), std::pair(stroke, merge),
        std::pair(formula, rows)}) {
    for (const auto &[op, applied] : {std::pair(a, b), std::pair(b, a)}) {
      EXPECT_THROW(std::ignore = transform(nlohmann::json::array({op}),
                                           nlohmann::json::array({applied})),
                   EditConflict)
          << op << applied;
    }
  }
}
