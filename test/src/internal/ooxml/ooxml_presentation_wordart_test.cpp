#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>

#include <internal/ooxml/ooxml_spreadsheet_test_util.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <sstream>
#include <string>

using namespace odr;
using namespace odr::test::ooxml;

namespace {

/// A slide holding one shape, boxed in blue, whose text body states
/// @p body_properties and whose run is red.
std::shared_ptr<internal::abstract::File>
slide_with_shape(const std::string &body_properties) {
  internal::zip::ZipArchive zip;
  insert(
      zip, "[Content_Types].xml",
      R"(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">)"
      R"(<Override PartName="/ppt/presentation.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml"/>)"
      R"(<Override PartName="/ppt/slides/slide1.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.slide+xml"/>)"
      R"(</Types>)");
  insert(
      zip, "_rels/.rels",
      R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
      R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="ppt/presentation.xml"/>)"
      R"(</Relationships>)");
  insert(
      zip, "ppt/presentation.xml",
      R"(<p:presentation xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
      R"(xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">)"
      R"(<p:sldIdLst><p:sldId id="256" r:id="rId1"/></p:sldIdLst>)"
      R"(<p:sldSz cx="9144000" cy="6858000"/></p:presentation>)");
  insert(
      zip, "ppt/_rels/presentation.xml.rels",
      R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)"
      R"(<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/slide" Target="slides/slide1.xml"/>)"
      R"(</Relationships>)");
  insert(
      zip, "ppt/slides/slide1.xml",
      R"(<p:sld xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
      R"(xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main">)"
      R"(<p:cSld><p:spTree><p:sp><p:nvSpPr><p:cNvPr id="2" name="WordArt"/>)"
      R"(<p:cNvSpPr txBox="1"/><p:nvPr/></p:nvSpPr><p:spPr><a:xfrm>)"
      R"(<a:off x="914400" y="914400"/><a:ext cx="3657600" cy="914400"/></a:xfrm>)"
      R"(<a:prstGeom prst="rect"><a:avLst/></a:prstGeom>)"
      R"(<a:solidFill><a:srgbClr val="0000FF"/></a:solidFill></p:spPr>)"
      R"(<p:txBody>)" +
          body_properties +
          R"(<a:p><a:r><a:rPr lang="en-US"><a:solidFill><a:srgbClr val="FF0000"/>)"
          R"(</a:solidFill></a:rPr><a:t>Courtesy</a:t></a:r></a:p>)"
          R"(</p:txBody></p:sp></p:spTree></p:cSld></p:sld>)");
  std::stringstream out;
  zip.save(out);
  return std::make_shared<internal::MemoryFile>(out.str());
}

DocumentFile open(const std::string &body_properties) {
  return DecodedFile(internal::open_strategy::open_file(
                         slide_with_shape(body_properties), {}, Logger::null()))
      .as_document_file();
}

std::optional<TextPathMode> text_path_of(const std::string &body_properties) {
  return decode(slide_with_shape(body_properties))
      .root_element()
      .first_child()
      .first_child()
      .as_frame()
      .text_path();
}

std::string render(const std::string &body_properties,
                   const bool editable = false) {
  HtmlConfig config;
  config.editable = editable;
  std::ostringstream html;
  html::translate(open(body_properties), config)
      .list_views()
      .at(0)
      .write_html(html);
  return html.str();
}

std::string warp(const std::string &preset) {
  return R"(<a:bodyPr wrap="none"><a:prstTxWarp prst=")" + preset +
         R"("><a:avLst/></a:prstTxWarp></a:bodyPr>)";
}

} // namespace

TEST(OoxmlPresentationWordArt, a_warp_states_how_the_text_fits) {
  EXPECT_EQ(text_path_of(warp("textPlain")), TextPathMode::shape);
  EXPECT_EQ(text_path_of(warp("textWave1")), TextPathMode::shape);
  EXPECT_EQ(text_path_of(warp("textArchUp")), TextPathMode::path);
  EXPECT_EQ(text_path_of(warp("textCirclePour")), TextPathMode::path);
  EXPECT_FALSE(text_path_of(warp("textNoShape")).has_value());
  EXPECT_FALSE(text_path_of("<a:bodyPr/>").has_value());
}

TEST(OoxmlPresentationWordArt, the_box_keeps_its_fill_and_the_text_its_color) {
  const std::string html = render(warp("textPlain"));

  EXPECT_NE(html.find("background-color:#0000ff"), std::string::npos);
  const std::size_t text = html.find("<text ");
  ASSERT_NE(text, std::string::npos);
  const std::string element =
      html.substr(text, html.find("</text>", text) - text);
  EXPECT_NE(element.find(R"(lengthAdjust="spacingAndGlyphs")"),
            std::string::npos);
  EXPECT_NE(element.find("fill:#ff0000"), std::string::npos);
  EXPECT_EQ(element.find("stroke:"), std::string::npos);
  EXPECT_NE(element.find(">Courtesy"), std::string::npos);
}

TEST(OoxmlPresentationWordArt, plain_text_stays_text) {
  const std::string html = render("<a:bodyPr/>");

  EXPECT_EQ(html.find("<text "), std::string::npos);
  EXPECT_NE(html.find("Courtesy"), std::string::npos);
}

TEST(OoxmlPresentationWordArt, text_being_edited_stays_text) {
  const std::string html = render(warp("textPlain"), true);

  EXPECT_EQ(html.find("<text "), std::string::npos);
  EXPECT_NE(html.find("Courtesy"), std::string::npos);
}
