#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/odr.hpp>

#include <odr/internal/common/file.hpp>
#include <odr/internal/common/filesystem.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/ooxml/text/ooxml_text_document.hpp>

#include <internal/ooxml/ooxml_spreadsheet_test_util.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <sstream>
#include <string>

using namespace odr;

namespace {

std::string fodt(const std::string &frame_children) {
  return R"(<?xml version="1.0" encoding="UTF-8"?>)"
         R"(<office:document)"
         R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
         R"( xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0")"
         R"( xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0")"
         R"( xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0")"
         R"( xmlns:xlink="http://www.w3.org/1999/xlink")"
         R"( office:version="1.3")"
         R"( office:mimetype="application/vnd.oasis.opendocument.text">)"
         R"(<office:body><office:text><text:p>)"
         R"(<draw:frame svg:width="1in" svg:height="1in">)"
         R"(<draw:image xlink:href="https://x.example/a.png"/>)" +
         frame_children +
         R"(</draw:frame></text:p></office:text></office:body></office:document>)";
}

DecodedFile open_fodt(const std::string &frame_children) {
  return open(File::from_memory(fodt(frame_children)),
              DecodeOptions::as(FileType::opendocument_text));
}

Image first_image(const Element root) {
  Element element = root;
  while (element && element.type() != ElementType::image) {
    element = element.first_child();
  }
  return element.as_image();
}

std::string render(const std::string &frame_children,
                   const bool external_content = true) {
  HtmlConfig config;
  config.allow_external_content = external_content;
  std::ostringstream out;
  html::translate(open_fodt(frame_children), config)
      .list_views()
      .at(0)
      .write_html(out);
  return std::move(out).str();
}

std::optional<std::string> odt_description(const std::string &frame_children) {
  return first_image(open_fodt(frame_children)
                         .as_document_file()
                         .document()
                         .root_element())
      .description();
}

std::optional<std::string> docx_description(const std::string &doc_pr) {
  using namespace odr::internal;
  auto files = std::make_shared<VirtualFilesystem>();
  files->copy(
      std::make_shared<MemoryFile>(
          R"(<w:document><w:body><w:p><w:r><w:drawing><wp:inline>)" + doc_pr +
          R"(<a:graphic><a:graphicData><pic:pic/></a:graphicData></a:graphic>)"
          R"(</wp:inline></w:drawing></w:r></w:p></w:body></w:document>)"),
      AbsPath("/word/document.xml"));
  const odr::Document document(std::make_shared<ooxml::text::Document>(
      files, EncryptionState::not_encrypted));
  return first_image(document.root_element()).description();
}

std::optional<std::string> xlsx_description(const std::string &c_nv_pr) {
  const odr::Document document =
      test::ooxml::decode(test::ooxml::workbook_with_parts(
          "",
          R"(<xdr:twoCellAnchor><xdr:from><xdr:col>0</xdr:col><xdr:row>0</xdr:row>)"
          R"(</xdr:from><xdr:to><xdr:col>1</xdr:col><xdr:row>1</xdr:row></xdr:to>)"
          R"(<xdr:pic><xdr:nvPicPr>)" +
              c_nv_pr +
              R"(</xdr:nvPicPr><xdr:blipFill><a:blip r:embed="rId9"/>)"
              R"(</xdr:blipFill></xdr:pic><xdr:clientData/></xdr:twoCellAnchor>)",
          "", ""));
  const Sheet sheet = test::ooxml::first_sheet(document);
  for (const Element shape : sheet.shapes()) {
    return first_image(shape).description();
  }
  return std::nullopt;
}

} // namespace

TEST(ImageDescription, odf_takes_the_title_then_the_description) {
  EXPECT_EQ(odt_description("<svg:title>A cat</svg:title>"
                            "<svg:desc>A grey cat on a mat</svg:desc>"),
            "A cat");
  EXPECT_EQ(odt_description("<svg:title>IMG_1234.JPG</svg:title>"
                            "<svg:desc>A grey cat</svg:desc>"),
            "A grey cat");
  EXPECT_EQ(odt_description("<svg:desc> A grey cat </svg:desc>"), "A grey cat");
  EXPECT_FALSE(odt_description("<svg:title> </svg:title>").has_value());
  EXPECT_FALSE(odt_description("").has_value());
}

TEST(ImageDescription, docx_takes_descr_then_title_unless_decorative) {
  EXPECT_EQ(docx_description(
                R"(<wp:docPr id="1" name="p" descr="A cat" title="t"/>)"),
            "A cat");
  EXPECT_EQ(docx_description(R"(<wp:docPr id="1" name="p" title="A cat"/>)"),
            "A cat");
  EXPECT_EQ(
      docx_description(
          R"(<wp:docPr id="1" name="p" descr="download.jfif" title="A cat"/>)"),
      "A cat");
  EXPECT_FALSE(
      docx_description(R"(<wp:docPr id="1" name="Picture 1"/>)").has_value());
  EXPECT_FALSE(
      docx_description(
          R"(<wp:docPr id="1" name="p" descr="A cat"><a:extLst>)"
          R"(<a:ext uri="{C183D7F6-B498-43B3-948B-1728B52AA6E4}">)"
          R"(<adec:decorative val="1"/></a:ext></a:extLst></wp:docPr>)")
          .has_value());
}

TEST(ImageDescription, xlsx_takes_descr_then_title_unless_decorative) {
  EXPECT_EQ(
      xlsx_description(R"(<xdr:cNvPr id="2" name="Picture 1" descr="A cat"/>)"),
      "A cat");
  EXPECT_EQ(
      xlsx_description(R"(<xdr:cNvPr id="2" name="Picture 1" title="A cat"/>)"),
      "A cat");
  EXPECT_FALSE(
      xlsx_description(R"(<xdr:cNvPr id="2" name="Picture 1"/>)").has_value());
  EXPECT_FALSE(
      xlsx_description(
          R"(<xdr:cNvPr id="2" name="p" descr="Logo"><a:extLst><a:ext>)"
          R"(<adec:decorative val="1"/></a:ext></a:extLst></xdr:cNvPr>)")
          .has_value());
}

TEST(ImageDescription, the_html_alt_is_the_escaped_description) {
  EXPECT_NE(render(R"(<svg:title>A "cat" &amp; a &lt;dog&gt;</svg:title>)")
                .find(R"(alt="A &quot;cat&quot; &amp; a &lt;dog&gt;")"),
            std::string::npos);
}

TEST(ImageDescription, a_file_name_is_no_description) {
  EXPECT_FALSE(
      odt_description("<svg:title>Holiday 2024.JPG</svg:title>").has_value());
  const std::string page = render("<svg:title>Holiday 2024.JPG</svg:title>");
  EXPECT_NE(page.find(R"(alt="")"), std::string::npos);
  EXPECT_EQ(page.find("Holiday"), std::string::npos);
}

TEST(ImageDescription, a_failed_load_keeps_the_description) {
  EXPECT_NE(render("<svg:title>A cat</svg:title>")
                .find(R"(onerror="if(!this.alt)this.alt=)"),
            std::string::npos);
}

TEST(ImageDescription, an_external_image_not_loaded_keeps_its_description) {
  EXPECT_NE(
      render("<svg:title>A cat</svg:title>", false).find(R"(alt="A cat")"),
      std::string::npos);
  EXPECT_NE(render("", false).find(R"(alt="external image not loaded")"),
            std::string::npos);
}
