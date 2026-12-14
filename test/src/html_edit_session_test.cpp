#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/odr.hpp>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace odr;
namespace {

const std::string flat_text =
    R"(<?xml version="1.0" encoding="UTF-8"?>)"
    R"(<office:document office:mimetype=")"
    R"(application/vnd.oasis.opendocument.text">)"
    R"(<office:body><office:text><text:p>hello</text:p>)"
    R"(</office:text></office:body></office:document>)";

ElementIdentifier first_run(const Document &document) {
  return (*(*document.root_element().children().begin()).children().begin())
      .identifier();
}

std::string page_of(const HtmlService &service) {
  std::ostringstream out;
  service.write_html(service.list_views().front().path(), out);
  return out.str();
}

std::string envelope(const nlohmann::json &ops) {
  return nlohmann::json{{"version", 3}, {"ops", ops}}.dump();
}

} // namespace

TEST(HtmlEditSession, applies_a_transaction_and_counts_it) {
  const DocumentFile file =
      open(File::from_memory(flat_text)).as_document_file();
  const Document document = file.document();
  const HtmlService service = html::translate(document, HtmlConfig());
  ASSERT_TRUE(service.is_editable());
  const HtmlEditSession session = service.edit_session();
  EXPECT_EQ(session.revision(), 0U);

  const nlohmann::json result = nlohmann::json::parse(
      session.apply(envelope({{{"op", "insertText"},
                               {"id", first_run(document)},
                               {"offset", 5},
                               {"text", " world"}}})));

  EXPECT_EQ(result.at("revision"), 1);
  EXPECT_EQ(result.at("inverse").at(0).at("op"), "deleteText");
  EXPECT_EQ(session.revision(), 1U);
  EXPECT_NE(page_of(service).find("hello world"), std::string::npos);
}

TEST(HtmlEditSession, every_call_hands_out_the_same_session) {
  const Document document =
      open(File::from_memory(flat_text)).as_document_file().document();
  const HtmlService service = html::translate(document, HtmlConfig());

  const nlohmann::json created = nlohmann::json::parse(
      service.edit_session().apply(envelope({{{"op", "insertRun"},
                                              {"after", first_run(document)},
                                              {"text", "!"},
                                              {"id", "2:1"}}})));
  std::ignore = service.edit_session().apply(envelope(
      {{{"op", "insertText"}, {"id", "2:1"}, {"offset", 1}, {"text", "?"}}}));

  EXPECT_EQ(service.edit_session().revision(), 2U);
  EXPECT_TRUE(created.at("ids").contains("2:1"));
  EXPECT_NE(page_of(service).find("!?"), std::string::npos);
}

TEST(HtmlEditSession, a_refused_transaction_leaves_the_revision) {
  const Document document =
      open(File::from_memory(flat_text)).as_document_file().document();
  const HtmlEditSession session =
      html::translate(document, HtmlConfig()).edit_session();

  EXPECT_THROW(std::ignore =
                   session.apply(envelope({{{"op", "insertText"},
                                            {"id", first_run(document)},
                                            {"offset", 5},
                                            {"text", "!"}},
                                           {{"op", "deleteText"},
                                            {"id", first_run(document)},
                                            {"offset", 0},
                                            {"text", "x"}}})),
               std::invalid_argument);
  EXPECT_THROW(std::ignore = session.apply("not json"), std::invalid_argument);
  EXPECT_EQ(session.revision(), 0U);
  EXPECT_EQ(document.element_by_id(first_run(document)).as_text().content(),
            "hello");
}

TEST(HtmlEditSession, what_renders_no_editable_document_has_none) {
  const HtmlService service = html::translate(
      open(File::from_memory("%PDF-1.4\n%%EOF\n")), HtmlConfig());

  EXPECT_FALSE(service.is_editable());
  EXPECT_THROW(std::ignore = service.edit_session(), UnsupportedOperation);
}

TEST(HtmlEditSession, a_failed_rollback_invalidates_the_session) {
  const Document document =
      open(File::from_memory(flat_text)).as_document_file().document();
  const HtmlEditSession session =
      html::translate(document, HtmlConfig()).edit_session();
  const auto paragraph = document.root_element().first_child().identifier();
  const auto result = nlohmann::json::parse(
      session.apply(envelope({{{"op", "insertTable"},
                               {"before", paragraph},
                               {"rows", 2},
                               {"columns", 1},
                               {"id", "0:1"},
                               {"paragraphs", {"0:2", "0:3"}}}})));
  const Table table =
      document.element_by_id(result.at("ids").at("0:1")).as_table();
  EXPECT_THROW(
      std::ignore = session.apply(envelope(
          {{{"op", "deleteRows"}, {"id", "0:1"}, {"row", 1}, {"count", 1}},
           {{"op", "unknown"}}})),
      std::invalid_argument);
  EXPECT_EQ(table.dimensions().rows, 1);
  EXPECT_EQ(session.revision(), 1);
  EXPECT_THROW(std::ignore = session.apply(envelope(nlohmann::json::array())),
               std::invalid_argument);
}

TEST(HtmlEditSession,
     rebasing_does_not_make_fractional_table_coordinates_valid) {
  for (const bool rows : {false, true}) {
    const Document document =
        open(File::from_memory(flat_text)).as_document_file().document();
    const HtmlEditSession session =
        html::translate(document, HtmlConfig()).edit_session();
    const auto paragraph = document.root_element().first_child().identifier();
    const auto created =
        nlohmann::json::parse(session.apply(envelope({{{"op", "insertTable"},
                                                       {"before", paragraph},
                                                       {"rows", 2},
                                                       {"columns", 2},
                                                       {"id", "0:1"}}})));
    const Table table =
        document.element_by_id(created.at("ids").at("0:1")).as_table();
    const char *axis = rows ? "row" : "column";
    const char *name = rows ? "insertRows" : "insertColumns";
    std::ignore = session.apply(
        envelope({{{"op", name}, {"id", "0:1"}, {axis, 0}, {"count", 1}}}));
    for (const double at : {-0.5, 0.5, 1.5}) {
      EXPECT_THROW(
          std::ignore = session.apply(nlohmann::json{
              {"version", 3},
              {"base", 1},
              {"ops",
               {{{"op", name}, {"id", "0:1"}, {axis, at}, {"count", 1}}}}}
                                          .dump()),
          std::invalid_argument);
      EXPECT_EQ(session.revision(), 2);
      EXPECT_EQ(table.dimensions().rows, rows ? 3 : 2);
      EXPECT_EQ(table.dimensions().columns, rows ? 2 : 3);
    }
  }
}

namespace {

nlohmann::json text_op(const char *op, const std::uint64_t offset,
                       const std::string &text) {
  return {{"op", op}, {"offset", offset}, {"text", text}};
}

} // namespace

TEST(HtmlEditSession, a_plain_file_takes_text_at_offsets_of_its_whole_text) {
  const TextFile file = open(File::from_memory("one\r\ntwo\n"),
                             DecodeOptions::as(FileType::text_file))
                            .as_text_file();
  const HtmlService service = html::translate(file, HtmlConfig());
  ASSERT_TRUE(service.is_editable());
  const HtmlEditSession session = service.edit_session();

  // a line ends with one `\n`, as the view joins its lines
  const nlohmann::json result = nlohmann::json::parse(session.apply(envelope(
      {text_op("deleteText", 3, "\nt"), text_op("insertText", 3, " ")})));

  EXPECT_EQ(file.text(), "one wo\n");
  EXPECT_EQ(result.at("inverse"),
            nlohmann::json::array({text_op("deleteText", 3, " "),
                                   text_op("insertText", 3, "\nt")}));
}

TEST(HtmlEditSession, a_plain_file_refuses_a_delete_of_what_it_does_not_hold) {
  const TextFile file =
      open(File::from_memory("abc"), DecodeOptions::as(FileType::text_file))
          .as_text_file();
  const HtmlEditSession session =
      html::translate(file, HtmlConfig()).edit_session();

  EXPECT_THROW(std::ignore =
                   session.apply(envelope({text_op("insertText", 0, "x"),
                                           text_op("deleteText", 1, "z")})),
               std::invalid_argument);
  EXPECT_THROW(std::ignore =
                   session.apply(envelope({text_op("insertText", 9, "x")})),
               std::invalid_argument);
  EXPECT_EQ(file.text(), "abc");
  EXPECT_EQ(session.revision(), 0U);
}

TEST(HtmlEditSession, a_late_text_edit_of_a_plain_file_moves_past_the_rest) {
  const TextFile file =
      open(File::from_memory("abc"), DecodeOptions::as(FileType::text_file))
          .as_text_file();
  const HtmlEditSession session =
      html::translate(file, HtmlConfig()).edit_session();

  std::ignore = session.apply(
      envelope(nlohmann::json::array({text_op("insertText", 0, "12")})));
  std::ignore = session.apply(nlohmann::json{
      {"version", 3},
      {"base", 0},
      {"ops", nlohmann::json::array({text_op("insertText", 3, "!")})}}
                                  .dump());

  EXPECT_EQ(file.text(), "12abc!");
}

TEST(HtmlEditSession, a_plain_file_refuses_invalid_versions_and_offsets) {
  const TextFile file =
      open(File::from_memory("abc"), DecodeOptions::as(FileType::text_file))
          .as_text_file();
  const HtmlEditSession session =
      html::translate(file, HtmlConfig()).edit_session();

  for (const nlohmann::json &version :
       {nlohmann::json(3.9), nlohmann::json("3"), nlohmann::json()}) {
    EXPECT_THROW(std::ignore = session.apply(nlohmann::json{
                     {"version", version},
                     {"ops",
                      nlohmann::json::array()}}.dump()),
                 std::invalid_argument);
  }
  for (const bool late : {false, true}) {
    if (late) {
      std::ignore = session.apply(
          envelope(nlohmann::json::array({text_op("insertText", 0, "X")})));
    }
    for (const nlohmann::json &offset :
         {nlohmann::json(1.5), nlohmann::json(-0.5), nlohmann::json(-1),
          nlohmann::json("1")}) {
      nlohmann::json op = text_op("insertText", 0, "x");
      op["offset"] = offset;
      nlohmann::json transaction{{"version", 3},
                                 {"ops", nlohmann::json::array({op})}};
      if (late) {
        transaction["base"] = 0;
      }
      EXPECT_THROW(std::ignore = session.apply(transaction.dump()),
                   std::invalid_argument);
    }
    EXPECT_EQ(file.text(), late ? "Xabc" : "abc");
    EXPECT_EQ(session.revision(), late ? 1U : 0U);
  }
}

TEST(HtmlEditSession,
     takes_a_transaction_on_an_older_revision_past_what_came_since) {
  const Document document =
      open(File::from_memory(flat_text)).as_document_file().document();
  const HtmlEditSession session =
      html::translate(document, HtmlConfig()).edit_session();
  const auto typed = [&](const std::uint64_t base, const std::uint64_t offset,
                         const std::string &text) {
    return nlohmann::json{{"version", 3},
                          {"base", base},
                          {"ops",
                           {{{"op", "insertText"},
                             {"id", first_run(document)},
                             {"offset", offset},
                             {"text", text}}}}}
        .dump();
  };

  std::ignore = session.apply(typed(0, 0, ">"));
  // made on revision 0 at the end of `hello`, which is now one further
  const nlohmann::json late =
      nlohmann::json::parse(session.apply(typed(0, 5, "!")));

  EXPECT_EQ(late.at("revision"), 2);
  EXPECT_EQ(late.at("ops").at(0).at("offset"), 6);
  EXPECT_EQ(document.element_by_id(first_run(document)).as_text().content(),
            ">hello!");
  EXPECT_THROW(std::ignore = session.apply(typed(5, 0, "x")),
               std::invalid_argument);
}

TEST(HtmlEditSession, a_created_name_and_its_numeric_id_share_a_target) {
  for (const bool named_first : {false, true}) {
    const Document document =
        open(File::from_memory(flat_text)).as_document_file().document();
    const HtmlEditSession session =
        html::translate(document, HtmlConfig()).edit_session();
    const nlohmann::json created = nlohmann::json::parse(
        session.apply(envelope({{{"op", "insertRun"},
                                 {"after", first_run(document)},
                                 {"text", "abc"},
                                 {"id", "2:1"}}})));
    const nlohmann::json numeric = created.at("ids").at("2:1");
    const nlohmann::json name = "2:1";
    const auto insert = [&](const nlohmann::json &id,
                            const std::uint64_t offset,
                            const std::string &text) {
      return nlohmann::json{{"version", 3},
                            {"base", 1},
                            {"ops",
                             {{{"op", "insertText"},
                               {"id", id},
                               {"offset", offset},
                               {"text", text}}}}}
          .dump();
    };
    std::ignore = session.apply(insert(named_first ? name : numeric, 0, "X"));
    const nlohmann::json late_id = named_first ? numeric : name;
    const nlohmann::json result =
        nlohmann::json::parse(session.apply(insert(late_id, 3, "!")));
    EXPECT_EQ(document.element_by_id(numeric.get<ElementIdentifier>())
                  .as_text()
                  .content(),
              "Xabc!");
    EXPECT_EQ(result.at("ops").at(0).at("offset"), 4);
    EXPECT_EQ(result.at("ops").at(0).at("id"), late_id);

    std::ignore =
        session.apply(envelope({{{"op", "removeElement"}, {"id", name}}}));
    EXPECT_THROW(std::ignore = session.apply(insert(numeric, 0, "?")),
                 EditConflict);
    EXPECT_EQ(session.revision(), 4U);
  }
}

TEST(HtmlEditSession, refuses_a_late_transaction_that_conflicts) {
  const Document document =
      open(File::from_memory(flat_text)).as_document_file().document();
  const HtmlEditSession session =
      html::translate(document, HtmlConfig()).edit_session();
  const ElementIdentifier run = first_run(document);
  std::ignore = session.apply(nlohmann::json{
      {"version", 3}, {"ops", {{{"op", "removeElement"}, {"id", run}}}}}
                                  .dump());

  EXPECT_THROW(
      std::ignore = session.apply(nlohmann::json{
          {"version", 3},
          {"base", 0},
          {"ops",
           {{{"op", "insertText"}, {"id", run}, {"offset", 0}, {"text", "x"}}}}}
                                      .dump()),
      EditConflict);
  EXPECT_EQ(session.revision(), 1U);
}
