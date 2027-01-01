#include <odr/internal/ooxml/ooxml_namespace.hpp>

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/table_position.hpp>

#include <odr/internal/xml/xml_util.hpp>

#include <internal/ooxml/ooxml_spreadsheet_test_util.hpp>

#include <gtest/gtest.h>

#include <sstream>
#include <string>

#include <pugixml.hpp>

using namespace odr;
using namespace odr::test::ooxml;

namespace {

const std::string s_main =
    "http://schemas.openxmlformats.org/spreadsheetml/2006/main";
const std::string w_main =
    "http://schemas.openxmlformats.org/wordprocessingml/2006/main";
const std::string a_main =
    "http://schemas.openxmlformats.org/drawingml/2006/main";
const std::string p_main =
    "http://schemas.openxmlformats.org/presentationml/2006/main";
const std::string r_main =
    "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
const std::string mc_main =
    "http://schemas.openxmlformats.org/markup-compatibility/2006";
const std::string wps_main =
    "http://schemas.microsoft.com/office/word/2010/wordprocessingShape";

std::string normalized(const std::string &xml) {
  pugi::xml_document document = internal::xml::parse(xml);
  internal::ooxml::normalize_prefixes(document);
  std::ostringstream out;
  internal::xml::print_document(document, out);
  return out.str();
}

std::string ns(const std::string &prefix, const std::string &uri) {
  return (prefix.empty() ? " xmlns" : " xmlns:" + prefix) + "=\"" + uri + "\"";
}

/// A workbook that prefixes every element of its own, as the Open XML SDK does.
std::shared_ptr<internal::abstract::File> prefixed_workbook() {
  internal::zip::ZipArchive zip;
  insert(
      zip, "[Content_Types].xml",
      R"(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">)"
      R"(<Override PartName="/xl/workbook.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml"/>)"
      R"(</Types>)");
  insert(
      zip, "_rels/.rels",
      R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
      R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="/xl/workbook.xml"/>)"
      R"(</Relationships>)");
  insert(zip, "xl/workbook.xml",
         "<x:workbook" + ns("x", s_main) +
             R"(><x:sheets><x:sheet name="s" sheetId="1" rel:id="R1")" +
             ns("rel", r_main) + "/></x:sheets></x:workbook>");
  insert(
      zip, "xl/_rels/workbook.xml.rels",
      R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
      R"(<Relationship Id="R1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet" Target="/xl/worksheets/sheet1.xml"/>)"
      R"(</Relationships>)");
  insert(
      zip, "xl/worksheets/sheet1.xml",
      "<x:worksheet" + ns("x", s_main) +
          R"(><x:sheetData><x:row r="1"><x:c r="A1" t="str"><x:v>hello</x:v></x:c>)"
          R"(<x:c r="B1"><x:f>1+1</x:f><x:v>2</x:v></x:c></x:row></x:sheetData></x:worksheet>)");

  std::stringstream out;
  zip.save(out);
  return std::make_shared<internal::MemoryFile>(out.str());
}

} // namespace

TEST(ooxml_namespace, usual_prefixes_stay) {
  const std::string xml = "<w:p" + ns("w", w_main) + ns("x", "urn:other") +
                          R"(><w:r w:id="1"/><x:y/></w:p>)";
  EXPECT_EQ(normalized(xml), xml);
  EXPECT_EQ(normalized("<w:p><w:r/></w:p>"), "<w:p><w:r/></w:p>");
}

TEST(ooxml_namespace, a_prefix_becomes_the_default_namespace) {
  EXPECT_EQ(
      normalized("<x:sst" + ns("x", s_main) + R"(><x:si a="b"/></x:sst>)"),
      "<sst" + ns("", s_main) + R"(><si a="b"/></sst>)");
}

TEST(ooxml_namespace, a_default_namespace_gets_its_prefix) {
  // an attribute without a prefix has no namespace, whatever its element's is
  EXPECT_EQ(
      normalized("<p" + ns("", w_main) + ns("q", w_main) +
                 R"( q:id="1" b="2"><graphic)" + ns("", a_main) + "/><r/></p>"),
      "<w:p" + ns("w", w_main) + ns("q", w_main) +
          R"( w:id="1" b="2"><a:graphic)" + ns("a", a_main) + "/><w:r/></w:p>");
}

TEST(ooxml_namespace, a_prefix_of_the_file_is_not_taken_over) {
  // `a` is taken
  const std::string taken = "<a:x" + ns("a", "urn:other") + "><d:p" +
                            ns("d", a_main) + "><a:y/></d:p></a:x>";
  EXPECT_EQ(normalized(taken), taken);
  // an element without a namespace stays without one
  EXPECT_EQ(normalized("<x:sst" + ns("x", s_main) + "><plain/></x:sst>"),
            "<sst" + ns("", s_main) + "><plain" + ns("", "") + "/></sst>");
  // the usual prefix means something else further in
  EXPECT_EQ(normalized("<d:p" + ns("d", a_main) + "><a:y" +
                       ns("a", "urn:other") + "><d:r/></a:y></d:p>"),
            "<a:p" + ns("a", a_main) + "><a:y" + ns("a", "urn:other") +
                "><d:r" + ns("d", a_main) + "/></a:y></a:p>");
}

TEST(ooxml_namespace, markup_compatibility_lists_follow) {
  EXPECT_EQ(normalized("<w:p" + ns("w", w_main) + ns("ve", mc_main) +
                       ns("s", wps_main) + ns("z", "urn:other") +
                       R"( ve:Ignorable="s z"><ve:AlternateContent>)"
                       R"(<ve:Choice Requires="s"><s:wsp/></ve:Choice>)"
                       R"(</ve:AlternateContent></w:p>)"),
            "<w:p" + ns("w", w_main) + ns("mc", mc_main) + ns("wps", wps_main) +
                ns("z", "urn:other") +
                R"( mc:Ignorable="wps z"><mc:AlternateContent>)"
                R"(<mc:Choice Requires="wps"><wps:wsp/></mc:Choice>)"
                R"(</mc:AlternateContent></w:p>)");
}

TEST(ooxml_namespace, a_prefixed_workbook_opens_and_saves) {
  const Document document = decode(prefixed_workbook());
  const Sheet sheet = first_sheet(document);
  EXPECT_EQ(sheet.name(), "s");
  EXPECT_EQ(sheet.cell(0, 0).value().text(), "hello");
  EXPECT_EQ(sheet.cell(1, 0).value().number(), 2);

  sheet.set_cell(0, 1, CellValue("new"));
  const Document saved = saved_document(document);
  EXPECT_EQ(first_sheet(saved).cell(0, 0).value().text(), "hello");
  EXPECT_EQ(first_sheet(saved).cell(0, 1).value().text(), "new");
  EXPECT_FALSE(
      saved_part(document, "/xl/worksheets/sheet1.xml").contains("<x:"));
}

TEST(ooxml_namespace, a_document_without_prefixes_opens) {
  internal::zip::ZipArchive zip;
  insert(zip, "word/document.xml",
         "<document" + ns("", w_main) +
             "><body><p><r><t>hello</t></r></p></body></document>");
  insert(zip, "word/styles.xml", "<styles" + ns("", w_main) + "/>");
  std::stringstream out;
  zip.save(out);
  const Document document =
      decode(std::make_shared<internal::MemoryFile>(out.str()));
  const Element paragraph = document.root_element().first_child();
  ASSERT_EQ(paragraph.type(), ElementType::paragraph);
  EXPECT_EQ(paragraph.first_child().first_child().as_text().content(), "hello");
}

TEST(ooxml_namespace, a_presentation_with_other_prefixes_opens) {
  internal::zip::ZipArchive zip;
  const std::string names = ns("n0", p_main) + ns("n1", a_main);
  insert(zip, "ppt/presentation.xml",
         "<n0:presentation" + names + ns("n2", r_main) +
             R"(><n0:sldIdLst><n0:sldId id="256" n2:id="rId1"/></n0:sldIdLst>)"
             R"(<n0:sldSz cx="9144000" cy="6858000"/></n0:presentation>)");
  insert(
      zip, "ppt/_rels/presentation.xml.rels",
      R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
      R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide" Target="slides/slide1.xml"/>)"
      R"(</Relationships>)");
  insert(zip, "ppt/slides/slide1.xml",
         "<n0:sld" + names +
             "><n0:cSld><n0:spTree><n0:sp><n0:spPr/><n0:txBody><n1:p><n1:r>"
             "<n1:t>hello</n1:t></n1:r></n1:p></n0:txBody></n0:sp></n0:spTree>"
             "</n0:cSld></n0:sld>");
  std::stringstream out;
  zip.save(out);
  const Document document =
      decode(std::make_shared<internal::MemoryFile>(out.str()));
  const Element frame = document.root_element().first_child().first_child();
  ASSERT_EQ(frame.type(), ElementType::frame);
  const Element paragraph = frame.first_child().first_child();
  ASSERT_EQ(paragraph.type(), ElementType::paragraph);
  EXPECT_EQ(paragraph.first_child().first_child().as_text().content(), "hello");
}
