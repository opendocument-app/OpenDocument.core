#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>
#include <odr/style.hpp>

#include <internal/odf/odf_sheet_test_util.hpp>

#include <gtest/gtest.h>

#include <string>

using namespace odr;
using namespace odr::test::odf;

namespace {

std::string flat_text(const std::string &content,
                      const std::string &before_body = "") {
  return R"(<?xml version="1.0" encoding="UTF-8"?>)"
         R"(<office:document office:mimetype=")"
         R"(application/vnd.oasis.opendocument.text">)" +
         before_body + "<office:body><office:text>" + content +
         "</office:text></office:body></office:document>";
}

std::string text_under(const Element element) {
  std::string result;
  for (const Element child : element.children()) {
    if (child.type() == ElementType::text) {
      result += child.as_text().content();
    } else if (child.type() == ElementType::line_break) {
      result += '|';
    } else if (child.type() != ElementType::annotation) {
      result += text_under(child);
    }
  }
  return result;
}

Paragraph first_paragraph(const Document &document) {
  return document.root_element().first_child().as_paragraph();
}

std::string text_of(const std::string &paragraph) {
  return text_under(first_paragraph(
      document_of(flat_text("<text:p>" + paragraph + "</text:p>"))));
}

/// The body a save without an edit writes for @p content.
std::string saved_body(const std::string &content) {
  const std::string result = saved(document_of(flat_text(content)));
  const std::string open = "<office:text>";
  const std::size_t begin = result.find(open) + open.size();
  return result.substr(begin, result.find("</office:text>") - begin);
}

const std::string two_words =
    "<text:span>a</text:span> <text:span>b</text:span>";

} // namespace

TEST(OdfWhiteSpace, a_space_between_inline_elements_is_shown_and_saved) {
  for (const std::string &content :
       {"<text:p>" + two_words + "</text:p>",
        "<text:h>" + two_words + "</text:h>",
        "<text:p><text:span>" + two_words + "</text:span></text:p>",
        "<text:p><text:a>" + two_words + "</text:a></text:p>",
        "<text:p><text:meta-field>" + two_words + "</text:meta-field></text:p>",
        std::string("<text:p><text:a>a</text:a> <text:a>b</text:a></text:p>"),
        std::string("<text:p><text:span><text:a>a</text:a> </text:span>b"
                    "</text:p>")}) {
    EXPECT_EQ(text_under(first_paragraph(document_of(flat_text(content)))),
              "a b")
        << content;
    EXPECT_EQ(saved_body(content), content);
  }
}

TEST(OdfWhiteSpace, a_save_keeps_the_space_in_content_that_is_not_shown) {
  const std::string content = "<text:p>x<loext:content-control>" + two_words +
                              "</loext:content-control></text:p>";
  EXPECT_EQ(saved_body(content), content);
}

TEST(OdfWhiteSpace, a_run_is_one_space_across_elements) {
  const std::string a = "<text:span>a</text:span>";
  const std::string b = "<text:span>b</text:span>";
  EXPECT_EQ(text_of(a + "\n   " + b), "a b");
  EXPECT_EQ(text_of("a<text:span>\n</text:span>b"), "a b");
  EXPECT_EQ(text_of("<text:span>a </text:span> " + b), "a b");
  EXPECT_EQ(text_of(a + " <text:span> b</text:span>"), "a b");
  EXPECT_EQ(text_of(a + " <text:span> </text:span>b"), "a b");
  EXPECT_EQ(text_of(a + " <text:span/> " + b), "a b");
  EXPECT_EQ(text_of(a + R"( <text:bookmark text:name="m"/> )" + b), "a b");
}

TEST(OdfWhiteSpace, what_is_no_text_ends_a_run) {
  const std::string b = "<text:span>b</text:span>";
  EXPECT_EQ(text_of("a <text:page-number>7</text:page-number> " + b), "a 7 b");
  EXPECT_EQ(text_of("a <office:annotation/> " + b), "a  b");
  EXPECT_EQ(text_of("a<text:line-break/> " + b), "a| b");
  EXPECT_EQ(text_of("a<text:tab/> " + b), "a\t b");
  EXPECT_EQ(text_of("a<text:s/> " + b), "a  b");
}

TEST(OdfWhiteSpace, indentation_in_a_paragraph_is_no_space_at_its_ends) {
  EXPECT_EQ(text_of("\n  <text:span>a</text:span>\n  "
                    "<text:span>b</text:span>\n"),
            "a b");
  EXPECT_EQ(text_of(" <text:span>a</text:span>"), "a");
  EXPECT_EQ(text_of("\n  <text:ruby>\n <text:ruby-base>a</text:ruby-base>\n "
                    "<text:ruby-text>r</text:ruby-text>\n </text:ruby>\n"),
            "a");
}

TEST(OdfWhiteSpace, a_space_that_ends_a_paragraph_stays) {
  EXPECT_EQ(text_of("<text:span>a</text:span> "), "a ");
}

TEST(OdfWhiteSpace, indentation_between_structural_elements_is_dropped) {
  EXPECT_EQ(saved_body("\n <text:list>\n  <text:list-item>\n   <text:p>a"
                       "</text:p>\n  </text:list-item>\n </text:list>\n"),
            "<text:list><text:list-item><text:p>a</text:p></text:list-item>"
            "</text:list>");
  EXPECT_EQ(saved_body("<text:p>\n <draw:frame>\n  <draw:text-box>\n   "
                       "<text:p>a</text:p>\n  </draw:text-box>\n "
                       "</draw:frame>\n</text:p>"),
            "<text:p><draw:frame><draw:text-box><text:p>a</text:p>"
            "</draw:text-box></draw:frame></text:p>");
}

TEST(OdfWhiteSpace, a_space_that_is_all_an_element_holds_stays) {
  const std::string styles =
      "<office:automatic-styles><number:date-style><number:day/>"
      "<number:text> </number:text><number:month/></number:date-style>"
      "</office:automatic-styles>";
  const std::string result =
      saved(document_of(flat_text("<text:p>a</text:p>", styles)));
  EXPECT_NE(result.find("<number:text> </number:text>"), std::string::npos);
}

TEST(OdfWhiteSpace, a_cell_shows_the_space_and_an_indented_one_is_empty) {
  const Document document = document_of(flat_spreadsheet(
      table("s", row(string_cell(two_words) +
                     "\n<table:table-cell>\n </table:table-cell>\n"))));
  const Sheet sheet = sheet_at(document, 0);
  EXPECT_EQ(text_at(sheet, 0, 0), "a b");
  EXPECT_FALSE(sheet.cell(1, 0).first_child());
}

TEST(OdfWhiteSpace, a_header_shows_the_space) {
  const Document document = document_of(flat_text(
      "<text:p>x</text:p>",
      R"(<office:master-styles><style:master-page style:name="Standard">)"
      "<style:header><text:p>" +
          two_words +
          "</text:p></style:header></style:master-page>"
          "</office:master-styles>"));
  const MasterPage master =
      document.root_element().as_text_root().first_master_page();
  EXPECT_EQ(text_under(master.header()), "a b");
}

TEST(OdfWhiteSpace, an_edit_beside_the_space_keeps_it) {
  const auto open_words = [] {
    return document_of(flat_text("<text:p>" + two_words + "</text:p>"));
  };
  const auto reopened = [](const Document &document) {
    return text_under(first_paragraph(document_of(saved(document))));
  };

  {
    const Document document = open_words();
    const Element space =
        first_paragraph(document).first_child().next_sibling();
    ASSERT_EQ(space.as_text().content(), " ");
    TextStyle bold;
    bold.font_weight = FontWeight::bold;
    space.as_text().set_style(bold);
    EXPECT_EQ(reopened(document), "a b");
  }
  {
    const Document document = open_words();
    const Paragraph paragraph = first_paragraph(document);
    const Element space = paragraph.first_child().next_sibling();
    const Paragraph next = document.split_paragraph(paragraph, space);
    EXPECT_EQ(text_under(paragraph), "a ");
    EXPECT_EQ(text_under(next), "b");
    document.merge_paragraph_with_next(paragraph);
    EXPECT_EQ(reopened(document), "a b");
  }
  {
    const Document document = open_words();
    const Element space =
        first_paragraph(document).first_child().next_sibling();
    const ElementIdentifier id = space.identifier();
    document.remove(space);
    EXPECT_EQ(reopened(document), "ab");
    EXPECT_EQ(document.restore(id).as_text().content(), " ");
    EXPECT_EQ(reopened(document), "a b");
  }
  {
    const Document document = open_words();
    const Element word = first_paragraph(document).first_child();
    word.first_child().as_text().set_content("c");
    EXPECT_EQ(reopened(document), "c b");
  }
}
