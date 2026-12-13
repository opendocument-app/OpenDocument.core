#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/logger.hpp>

#include <odr/internal/common/file.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/open_strategy.hpp>
#include <odr/internal/zip/zip_archive.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace odr;

namespace {

using Parts = std::vector<std::pair<std::string, std::string>>;

DecodedFile package(const Parts &parts) {
  internal::zip::ZipArchive zip;
  for (const auto &[path, content] : parts) {
    zip.insert_file(std::end(zip), internal::RelPath(path),
                    std::make_shared<internal::MemoryFile>(content));
  }
  std::stringstream out;
  zip.save(out);
  return DecodedFile(internal::open_strategy::open_file(
      std::make_shared<internal::MemoryFile>(out.str()), {}, Logger::null()));
}

/// Two slides, the second hidden.
DecodedFile pptx() {
  const std::string relationships =
      R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)";
  const std::string type =
      "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";
  const auto slide = [](const std::string &attributes) {
    return R"(<p:sld xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )" +
           attributes + R"(><p:cSld><p:spTree/></p:cSld></p:sld>)";
  };
  return package({
      {"[Content_Types].xml",
       R"(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">)"
       R"(<Override PartName="/ppt/presentation.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml"/>)"
       R"(</Types>)"},
      {"_rels/.rels",
       relationships + R"(<Relationship Id="rId1" Type=")" + type +
           R"(officeDocument" Target="ppt/presentation.xml"/></Relationships>)"},
      {"ppt/presentation.xml",
       R"(<p:presentation xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
       R"(xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">)"
       R"(<p:sldIdLst><p:sldId id="256" r:id="rId1"/><p:sldId id="257" r:id="rId2"/>)"
       R"(</p:sldIdLst></p:presentation>)"},
      {"ppt/_rels/presentation.xml.rels",
       relationships + R"(<Relationship Id="rId1" Type=")" + type +
           R"(slide" Target="slides/slide1.xml"/><Relationship Id="rId2" Type=")" +
           type + R"(slide" Target="slides/slide2.xml"/></Relationships>)"},
      {"ppt/slides/slide1.xml", slide(R"(show="1")")},
      {"ppt/slides/slide2.xml", slide(R"(show="0")")},
  });
}

/// Two slides, the second hidden by its drawing page style.
DecodedFile odp() {
  return package({
      {"mimetype", "application/vnd.oasis.opendocument.presentation"},
      {"content.xml",
       R"(<office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" )"
       R"(xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" )"
       R"(xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" )"
       R"(xmlns:presentation="urn:oasis:names:tc:opendocument:xmlns:presentation:1.0">)"
       R"(<office:automatic-styles><style:style style:name="dp2" style:family="drawing-page">)"
       R"(<style:drawing-page-properties presentation:visibility="hidden"/></style:style>)"
       R"(</office:automatic-styles><office:body><office:presentation>)"
       R"(<draw:page draw:name="a"/><draw:page draw:name="b" draw:style-name="dp2"/>)"
       R"(</office:presentation></office:body></office:document-content>)"},
  });
}

std::vector<bool> hidden(const DecodedFile &file) {
  std::vector<bool> result;
  for (const Element slide :
       file.as_document_file().document().root_element().children()) {
    result.push_back(slide.as_slide().hidden());
  }
  return result;
}

std::string render(const DecodedFile &file) {
  std::ostringstream html;
  html::translate(file, HtmlConfig()).list_views().at(0).write_html(html);
  return html.str();
}

} // namespace

TEST(HtmlPresentation, a_slide_a_show_skips_says_so) {
  EXPECT_EQ(hidden(pptx()), (std::vector<bool>{false, true}));
  EXPECT_EQ(hidden(odp()), (std::vector<bool>{false, true}));
}

TEST(HtmlPresentation, the_view_marks_hidden_slides_and_can_present) {
  const std::string html = render(pptx());
  const std::size_t first = html.find("odr-page-outer odr-page");
  const std::size_t second = html.find("odr-page-outer odr-page", first + 1);
  ASSERT_NE(second, std::string::npos);
  EXPECT_EQ(html.substr(first, second - first).find("data-odr-hidden"),
            std::string::npos);
  EXPECT_NE(html.find("data-odr-hidden", second), std::string::npos);
  EXPECT_NE(html.find("odr.presentation"), std::string::npos);
}
