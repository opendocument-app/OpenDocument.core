#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <tuple>
#include <vector>

using namespace odr;

namespace {

Document fodt(const std::string &body) {
  return open(File::from_memory(
                  R"(<?xml version="1.0" encoding="UTF-8"?>)"
                  R"(<office:document office:mimetype=")"
                  R"(application/vnd.oasis.opendocument.text">)"
                  R"(<office:body><office:text>)" +
                  body + R"(</office:text></office:body></office:document>)"))
      .as_document_file()
      .document();
}

std::vector<Text> runs(const Element &element) {
  std::vector<Text> result;
  for (const Element child : element.children()) {
    if (child.type() == ElementType::text) {
      result.push_back(child.as_text());
    }
    for (const Text &run : runs(child)) {
      result.push_back(run);
    }
  }
  return result;
}

Paragraph paragraph(const Document &document, const std::size_t index) {
  std::vector<Paragraph> result;
  for (const Element child : document.root_element().children()) {
    result.push_back(child.as_paragraph());
  }
  return result.at(index);
}

/// The saved xml, with `_` for each `text:s` of one space.
std::string saved(const Document &document) {
  const std::string space = R"(<text:s text:c="1"/>)";
  std::string result(document.save_to_memory().memory_data().value());
  for (std::size_t at = result.find(space); at != std::string::npos;
       at = result.find(space, at)) {
    result.replace(at, space.size(), "_");
  }
  return result;
}

/// What the only text of the document is after a save.
std::string rewritten(const std::string &text) {
  const Document document = fodt("<text:p>x</text:p>");
  runs(paragraph(document, 0)).front().set_content(text);
  return saved(document);
}

bool holds(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
}

} // namespace

TEST(OdfTextSpaces, a_space_beside_a_tab_or_at_an_end_is_kept) {
  EXPECT_TRUE(holds(rewritten("a\t b"), "a<text:tab/>_b</text:p>"));
  EXPECT_TRUE(holds(rewritten("a \tb"), "a_<text:tab/>b</text:p>"));
  EXPECT_TRUE(holds(rewritten(" a b "), "_a b_</text:p>"));
  EXPECT_TRUE(holds(rewritten(" "), "<text:p>_</text:p>"));
}

TEST(OdfTextSpaces, a_tab_before_a_span_keeps_the_space_after_it) {
  const Document document =
      fodt("<text:p>two <text:span>bold</text:span></text:p>");
  runs(paragraph(document, 0)).front().set_content("two\t ");

  const Document reopened =
      open(document.save_to_memory()).as_document_file().document();

  EXPECT_EQ(runs(paragraph(reopened, 0)).front().content(), "two\t ");
}

TEST(OdfTextSpaces, a_split_keeps_the_spaces_at_the_cut) {
  const Document document =
      fodt("<text:p>one <text:span> two</text:span> three</text:p>");
  const Paragraph first = paragraph(document, 0);

  std::ignore = document.split_paragraph(first, runs(first).front());

  EXPECT_TRUE(holds(saved(document), "<text:p>one_</text:p>"
                                     "<text:p><text:span>_two</text:span>"
                                     " three</text:p>"));
}

TEST(OdfTextSpaces, spaces_an_edit_joins_stay_two) {
  const Document removed =
      fodt("<text:p>a <text:span>x</text:span> b</text:p>");
  removed.remove(runs(paragraph(removed, 0))[1]);
  EXPECT_TRUE(holds(saved(removed), "a <text:span></text:span>_b") ||
              holds(saved(removed), "a <text:span/>_b"));

  const Document merged = fodt("<text:p>a </text:p><text:p> b</text:p>");
  merged.merge_paragraph_with_next(paragraph(merged, 0));
  EXPECT_TRUE(holds(saved(merged), "a _b</text:p>"));
}

TEST(OdfTextSpaces, a_line_break_keeps_the_spaces_beside_it) {
  const Document document = fodt("<text:p>a <text:span>b</text:span></text:p>");
  std::ignore =
      document.insert_line_break_after(runs(paragraph(document, 0)).front());

  EXPECT_TRUE(holds(saved(document), "a_<text:line-break/>"));
}

TEST(OdfTextSpaces, the_layout_of_the_file_is_no_space_to_keep) {
  const Document document = fodt("<text:p>\n  a\n  </text:p>");
  std::ignore = document.insert_paragraph_after(paragraph(document, 0));
  const Paragraph first = paragraph(document, 0);
  std::ignore = document.split_paragraph(first, runs(first).front());

  EXPECT_FALSE(holds(saved(document), "text:s"));
}
