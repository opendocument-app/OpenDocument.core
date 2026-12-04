#include <odr/document.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>
#include <odr/text.hpp>

#include <test_util.hpp>

#include <string>
#include <tuple>

#include <gtest/gtest.h>

using namespace odr;
using namespace odr::test;

namespace {

std::string text_of(const std::string &content, const FileType type) {
  return text::translate(
      open(File::from_memory(content), DecodeOptions::as(type)));
}

} // namespace

TEST(Text, text_document_writes_a_line_per_paragraph) {
  const std::string odt =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text>)"
      R"(<text:p>one <text:span>two</text:span></text:p>)"
      R"(<text:p/>)"
      R"(<text:p>three<text:line-break/>four</text:p>)"
      R"(<table:table><table:table-row>)"
      R"(<table:table-cell><text:p>cell</text:p></table:table-cell>)"
      R"(</table:table-row></table:table>)"
      R"(</office:text></office:body></office:document>)";

  EXPECT_EQ(text_of(odt, FileType::opendocument_text),
            "one two\nthree\nfour\ncell\n");
}

TEST(Text, list_numbers_are_read_and_bullets_are_not) {
  EXPECT_EQ(
      text_of("# Title\n\n1. first\n2. second\n\n- dot\n", FileType::markdown),
      "Title\n1. first\n2. second\ndot\n");
}

TEST(Text, an_empty_list_item_does_not_number_the_following_block) {
  EXPECT_EQ(text_of("1.\n\nAfter\n", FileType::markdown), "After\n");
  EXPECT_EQ(text_of("1.\n\n# After\n", FileType::markdown), "After\n");
}

TEST(Text, a_list_item_keeps_its_number_past_an_empty_first_block) {
  const std::string odt =
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text">)"
      R"(<office:automatic-styles><text:list-style style:name="L">)"
      R"(<text:list-level-style-number text:level="1" style:num-format="1")"
      R"( style:num-suffix="."/></text:list-style></office:automatic-styles>)"
      R"(<office:body><office:text><text:list text:style-name="L">)"
      R"(<text:list-item><text:p/><text:p>one</text:p></text:list-item>)"
      R"(<text:list-item><text:p><draw:frame/>two</text:p></text:list-item>)"
      R"(</text:list></office:text></office:body></office:document>)";

  EXPECT_EQ(text_of(odt, FileType::opendocument_text), "1. one\n2. two\n");
}

TEST(Text, presentation_leaves_an_empty_line_between_slides) {
  const std::string odp =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.presentation">)"
      R"(<office:body><office:presentation>)"
      R"(<draw:page draw:name="a"><draw:frame><draw:text-box>)"
      R"(<text:p>title</text:p><text:p>body</text:p>)"
      R"(</draw:text-box></draw:frame></draw:page>)"
      R"(<draw:page draw:name="b"/>)"
      R"(<draw:page draw:name="c"><draw:frame><draw:text-box>)"
      R"(<text:p>last</text:p>)"
      R"(</draw:text-box></draw:frame></draw:page>)"
      R"(</office:presentation></office:body></office:document>)";

  EXPECT_EQ(text_of(odp, FileType::opendocument_presentation),
            "title\nbody\n\nlast\n");
}

TEST(Text, sheet_writes_a_row_per_line_and_skips_empty_cells) {
  EXPECT_EQ(
      text_of("a,b,c\n1,,3\n,,\nx y,,\n", FileType::comma_separated_values),
      "a\tb\tc\n1\t3\nx y\n");
}

TEST(Text, text_file_is_written_as_it_is) {
  EXPECT_EQ(text_of("plain\n\ntext", FileType::text_file), "plain\n\ntext");
}

TEST(Text, sheet_preserves_values_without_paragraphs) {
  const std::string ods =
      R"(<office:document office:mimetype="application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:body><office:spreadsheet><table:table table:name="s">)"
      R"(<table:table-row>)"
      R"(<table:table-cell office:value-type="float" office:value="42"/>)"
      R"(<table:table-cell office:value-type="boolean" office:boolean-value="true"/>)"
      R"(<table:table-cell office:value-type="float" office:value="7">)"
      R"(<text:p>seven</text:p></table:table-cell>)"
      R"(</table:table-row></table:table></office:spreadsheet>)"
      R"(</office:body></office:document>)";

  EXPECT_EQ(text_of(ods, FileType::opendocument_spreadsheet),
            "42\tTRUE\tseven\n");
}

TEST(Text, a_type_without_text_throws) {
  const DecodedFile file =
      open(File::from_memory("<svg xmlns=\"http://www.w3.org/2000/svg\"/>"),
           DecodeOptions::as(FileType::scalable_vector_graphics));

  EXPECT_FALSE(file.capabilities().translate_text);
  EXPECT_THROW(std::ignore = text::translate(file), UnsupportedFileType);
}

TEST(Text, pdf_writes_its_pages) {
  const std::string text = text::translate(
      open(TestData::test_file_path("odr-public/pdf/style-various-1.pdf")));

  EXPECT_NE(text.find("Hyperlink google"), std::string::npos) << text;
}
