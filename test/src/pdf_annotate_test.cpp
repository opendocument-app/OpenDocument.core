#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/odr.hpp>

#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>

#include <odr/internal/util/file_util.hpp>

#include <test_util.hpp>

#include <algorithm>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace odr;
using namespace odr::internal;
using namespace odr::test;
using odr::internal::pdf::DocumentParser;
using odr::internal::pdf::Page;
using InternalDocument = odr::internal::pdf::Document;

namespace {

PdfFile open_fixture(const std::string &short_path) {
  return open(File(TestData::test_file_path(short_path)), DecodeOptions{},
              Logger::null())
      .as_pdf_file();
}

std::string annotate(const std::string &json) {
  std::ostringstream out;
  open_fixture("odr-public/pdf/style-various-1.pdf").annotate(json, out);
  return std::move(out).str();
}

std::vector<Page *> pages_of(DocumentParser &parser,
                             std::unique_ptr<InternalDocument> &document) {
  document = parser.parse_document();
  return document->collect_pages();
}

constexpr std::string_view one_highlight = R"json({
  "version": 1,
  "annotations": [
    {
      "page": 0,
      "type": "highlight",
      "quads": [[72, 700, 300, 700, 72, 688, 300, 688]],
      "color": [1, 0.9, 0.2]
    }
  ]
})json";

} // namespace

TEST(PdfAnnotate, capability_is_declared) {
  EXPECT_TRUE(
      capabilities_by_file_type(FileType::portable_document_format).annotate);
}

// The static table is an upper bound for the format; the file narrows it to
// what this file can actually take.
TEST(PdfAnnotate, capability_narrows_to_the_file) {
  const PdfFile plain = open_fixture("odr-public/pdf/style-various-1.pdf");
  EXPECT_TRUE(plain.is_annotatable());
  EXPECT_TRUE(plain.capabilities().annotate);

  // Owner-locked: the empty password opens it, so it reports itself
  // unencrypted — but the `/Encrypt` is still there and we cannot append.
  const PdfFile locked = open_fixture("odr-public/pdf/Casio_WVA-M650-7AJF.pdf");
  EXPECT_EQ(locked.encryption_state(), EncryptionState::not_encrypted);
  EXPECT_FALSE(locked.is_annotatable());
  EXPECT_FALSE(locked.capabilities().annotate);

  std::ostringstream out;
  EXPECT_ANY_THROW(locked.annotate(std::string(one_highlight), out));
}

// A file whose cross-reference table had to be rebuilt cannot take an
// incremental update either, and says so before it is asked.
TEST(PdfAnnotate, capability_is_false_for_a_recovered_file) {
  // the header still claims a pdf, so it is detected; the `startxref` points
  // nowhere, so the table has to be rebuilt by scanning
  std::string source = util::file::read(
      TestData::test_file_path("odr-public/pdf/style-various-1.pdf"));
  const std::size_t position =
      source.rfind("startxref\n") + std::strlen("startxref\n");
  source.replace(position, source.find('\n', position) - position, "999999");

  const PdfFile file =
      open(File::from_memory(source), DecodeOptions{}, Logger::null())
          .as_pdf_file();
  EXPECT_FALSE(file.is_annotatable());
  EXPECT_FALSE(file.capabilities().annotate);

  std::ostringstream out;
  EXPECT_ANY_THROW(file.annotate(std::string(one_highlight), out));
}

TEST(PdfAnnotate, writes_a_highlight) {
  const std::string result = annotate(std::string(one_highlight));

  DocumentParser parser(std::make_unique<std::istringstream>(result));
  std::unique_ptr<InternalDocument> document;
  const std::vector<Page *> pages = pages_of(parser, document);
  ASSERT_EQ(pages.size(), 2);

  // the fixture's own link annotations plus ours
  const auto &annotations = pages[0]->annotations;
  ASSERT_FALSE(annotations.empty());
  const auto &dictionary = annotations.back()->object.as_dictionary();
  EXPECT_EQ(dictionary.get("Subtype").as_string(), "Highlight");
  EXPECT_NE(annotations.back()->appearance, nullptr);
}

TEST(PdfAnnotate, writes_every_type) {
  const std::string result = annotate(R"json({
    "version": 1,
    "annotations": [
      {"page": 0, "type": "highlight",
       "quads": [[72, 700, 300, 700, 72, 688, 300, 688]], "color": [1, 1, 0]},
      {"page": 0, "type": "underline",
       "quads": [[72, 660, 300, 660, 72, 648, 300, 648]], "color": [0, 0, 1]},
      {"page": 0, "type": "strikeOut",
       "quads": [[72, 630, 300, 630, 72, 618, 300, 618]], "color": [1, 0, 0]},
      {"page": 1, "type": "squiggly",
       "quads": [[72, 600, 300, 600, 72, 588, 300, 588]], "color": [0, 1, 0]},
      {"page": 1, "type": "ink", "strokes": [[100, 500, 130, 540, 160, 490]],
       "width": 2, "color": [0, 0, 0]}
    ]
  })json");

  DocumentParser parser(std::make_unique<std::istringstream>(result));
  std::unique_ptr<InternalDocument> document;
  const std::vector<Page *> pages = pages_of(parser, document);
  ASSERT_EQ(pages.size(), 2);

  const auto subtypes = [](const Page &page) {
    std::vector<std::string> result;
    result.reserve(page.annotations.size());
    for (const auto *annotation : page.annotations) {
      result.push_back(
          annotation->object.as_dictionary().get("Subtype").as_string());
    }
    return result;
  };

  const std::vector<std::string> first = subtypes(*pages[0]);
  EXPECT_NE(std::ranges::find(first, "Highlight"), first.end());
  EXPECT_NE(std::ranges::find(first, "Underline"), first.end());
  EXPECT_NE(std::ranges::find(first, "StrikeOut"), first.end());

  const std::vector<std::string> second = subtypes(*pages[1]);
  EXPECT_NE(std::ranges::find(second, "Squiggly"), second.end());
  EXPECT_NE(std::ranges::find(second, "Ink"), second.end());
}

TEST(PdfAnnotate, author_and_contents_reach_the_file) {
  const std::string result = annotate(R"json({
    "version": 1,
    "annotations": [
      {"page": 0, "type": "highlight",
       "quads": [[72, 700, 300, 700, 72, 688, 300, 688]],
       "color": [1, 1, 0], "opacity": 0.5,
       "author": "a reviewer", "contents": "look (here)"}
    ]
  })json");

  DocumentParser parser(std::make_unique<std::istringstream>(result));
  std::unique_ptr<InternalDocument> document;
  const std::vector<Page *> pages = pages_of(parser, document);
  const auto &dictionary = pages[0]->annotations.back()->object.as_dictionary();
  EXPECT_EQ(dictionary.get("T").as_string(), "a reviewer");
  EXPECT_EQ(dictionary.get("Contents").as_string(), "look (here)");
  EXPECT_DOUBLE_EQ(dictionary.get("CA").as_real(), 0.5);
}

// An empty payload is legal and writes an update that changes nothing.
TEST(PdfAnnotate, empty_payload_is_a_no_op_update) {
  const std::string result =
      annotate(R"json({"version": 1, "annotations": []})json");

  DocumentParser parser(std::make_unique<std::istringstream>(result));
  std::unique_ptr<InternalDocument> document;
  const std::vector<Page *> pages = pages_of(parser, document);
  EXPECT_EQ(pages.size(), 2);
}

TEST(PdfAnnotate, malformed_payloads_are_refused) {
  EXPECT_THROW(annotate("not json"), std::invalid_argument);
  EXPECT_THROW(annotate(R"json({"annotations": []})json"),
               std::invalid_argument);
  EXPECT_THROW(annotate(R"json({"version": 3, "annotations": []})json"),
               std::invalid_argument);
  // a type we do not write
  EXPECT_THROW(annotate(R"json({"version": 1, "annotations":
      [{"page": 0, "type": "stamp", "color": [0, 0, 0]}]})json"),
               std::invalid_argument);
  // a page that is not there
  EXPECT_THROW(annotate(R"json({"version": 1, "annotations":
      [{"page": 99, "type": "highlight", "quads": [[0,0,0,0,0,0,0,0]],
        "color": [0, 0, 0]}]})json"),
               std::invalid_argument);
  // a quad that is not eight coordinates
  EXPECT_THROW(annotate(R"json({"version": 1, "annotations":
      [{"page": 0, "type": "highlight", "quads": [[0, 0]],
        "color": [0, 0, 0]}]})json"),
               std::invalid_argument);
  // a required member missing
  EXPECT_THROW(annotate(R"json({"version": 1, "annotations":
      [{"page": 0, "type": "highlight",
        "quads": [[0,0,0,0,0,0,0,0]]}]})json"),
               std::invalid_argument);
  // a member of the wrong type, which nlohmann reports in its own hierarchy
  EXPECT_THROW(annotate(R"json({"version": "1", "annotations": []})json"),
               std::invalid_argument);
  EXPECT_THROW(annotate(R"json({"version": 1, "annotations":
      [{"page": "0", "type": "highlight", "quads": [[0,0,0,0,0,0,0,0]],
        "color": [0, 0, 0]}]})json"),
               std::invalid_argument);
  EXPECT_THROW(annotate(R"json({"version": 1, "annotations":
      [{"page": 0, "type": "highlight", "quads": [[0,0,0,0,0,0,0,0]],
        "color": ["a", "b", "c"]}]})json"),
               std::invalid_argument);
}

// Decision 6: an encrypted file cannot take an incremental update, because the
// key its new objects would need is not retained.
TEST(PdfAnnotate, refuses_an_encrypted_file) {
  std::ostringstream out;
  EXPECT_THROW(open_fixture("odr-public/pdf/Casio_WVA-M650-7AJF.pdf")
                   .annotate(std::string(one_highlight), out),
               std::runtime_error);
}

TEST(PdfAnnotate, rejects_fractional_indices_and_non_array_payloads) {
  for (const bool ink : {false, true}) {
    auto payload = nlohmann::json::parse(one_highlight);
    auto &annotation = payload["annotations"][0];
    annotation["type"] = ink ? "ink" : "highlight";
    annotation[ink ? "strokes" : "quads"] = {
        {"unexpected", {0, 0, 0, 0, 0, 0, 0, 0}}};
    EXPECT_THROW(annotate(payload.dump()), std::invalid_argument);
  }
  for (const nlohmann::json &value :
       {nlohmann::json(0.5), nlohmann::json(-1),
        nlohmann::json(18446744073709551615ULL)}) {
    auto payload = nlohmann::json::parse(one_highlight);
    payload["annotations"][0]["page"] = value;
    EXPECT_THROW(annotate(payload.dump()), std::invalid_argument);
  }
  for (const std::string payload :
       {R"({"version":1.5,"annotations":[]})",
        R"({"version":4294967297,"annotations":[]})",
        R"({"version":1,"annotations":{}})",
        R"({"version":1,"annotations":null})"}) {
    EXPECT_THROW(annotate(payload), std::invalid_argument);
  }
  EXPECT_NO_THROW(annotate(R"({"version":1})"));
}

// What the view names is what an erase takes: the saved mark's object, read
// back out of the html.
TEST(PdfAnnotate, erases_a_saved_mark_the_view_names) {
  const auto reopen = [](const std::string &pdf) {
    return open(File::from_memory(pdf), DecodeOptions{}, Logger::null())
        .as_pdf_file();
  };
  const auto html_of = [](const PdfFile &file) {
    HtmlConfig config;
    config.embed_images = true;
    const HtmlService service = html::translate(file, config);
    std::ostringstream out;
    service.list_views().at(0).write_html(out);
    return std::move(out).str();
  };

  const PdfFile stamped = reopen(annotate(R"json({
    "version": 1,
    "annotations": [
      {"page": 0, "type": "ink", "strokes": [[100, 500, 200, 500]],
       "stamp": true, "width": 2, "color": [0, 0, 1]}
    ]
  })json"));

  const std::string before = html_of(stamped);
  const std::string attribute = "<g data-odr-saved=\"";
  const std::size_t at = before.find(attribute);
  ASSERT_NE(at, std::string::npos);
  EXPECT_NE(before.find("&quot;stamp&quot;:true", at), std::string::npos);
  std::istringstream reference(before.substr(at + attribute.size(), 20));
  std::uint32_t id = 0;
  std::uint32_t generation = 0;
  reference >> id >> generation;

  const auto erase = [&](const std::size_t page, const std::uint32_t object) {
    const nlohmann::json payload{{"version", 1},
                                 {"annotations",
                                  {{{"page", page},
                                    {"type", "erase"},
                                    {"reference", {object, generation}}}}}};
    std::ostringstream out;
    stamped.annotate(payload.dump(), out);
    return std::move(out).str();
  };
  EXPECT_EQ(html_of(reopen(erase(0, id))).find(attribute), std::string::npos);
  EXPECT_THROW(erase(1, id), std::invalid_argument) << "another page's";
  EXPECT_THROW(erase(0, 1), std::invalid_argument) << "no annotation";
}
