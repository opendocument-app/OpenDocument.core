#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/odr.hpp>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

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
  for (const DecodedFile &file :
       {open(File::from_memory("%PDF-1.4\n%%EOF\n")),
        open(File::from_memory("one\ntwo\n"),
             DecodeOptions::as(FileType::text_file))}) {
    const HtmlService service = html::translate(file, HtmlConfig());

    EXPECT_FALSE(service.is_editable());
    EXPECT_THROW(std::ignore = service.edit_session(), UnsupportedOperation);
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

TEST(HtmlEditSession, refuses_a_late_transaction_that_conflicts) {
  const Document document =
      open(File::from_memory(flat_text)).as_document_file().document();
  const HtmlEditSession session =
      html::translate(document, HtmlConfig()).edit_session();
  std::ignore = session.apply(nlohmann::json{
      {"version", 3},
      {"ops", {{{"op", "removeElement"}, {"id", first_run(document)}}}}}
                                  .dump());

  EXPECT_THROW(std::ignore = session.apply(nlohmann::json{
                   {"version", 3},
                   {"base", 0},
                   {"ops",
                    {{{"op", "insertText"},
                      {"id", first_run(document)},
                      {"offset", 0},
                      {"text", "x"}}}}}.dump()),
               std::invalid_argument);
  EXPECT_EQ(session.revision(), 1U);
}
