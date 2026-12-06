#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <odr/internal/common/file.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/zip/zip_archive.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace odr;
using namespace odr::internal;

namespace {

/// An OpenOffice.org 1.x document of @p office_class whose body holds @p body.
odr::Document open_legacy(const std::string &name, const std::string &mimetype,
                          const std::string &office_class,
                          const std::string &body) {
  const std::string content =
      R"(<?xml version="1.0" encoding="UTF-8"?><office:document-content )"
      R"(xmlns:office="http://openoffice.org/2000/office" )"
      R"(xmlns:text="http://openoffice.org/2000/text" )"
      R"(xmlns:table="http://openoffice.org/2000/table" office:class=")" +
      office_class + R"(" office:version="1.0"><office:body>)" + body +
      R"(</office:body></office:document-content>)";

  const std::string path =
      (std::filesystem::temp_directory_path() / name).string();
  zip::ZipArchive zip;
  zip.insert_file(std::end(zip), RelPath("mimetype"),
                  std::make_shared<MemoryFile>(mimetype));
  zip.insert_file(std::end(zip), RelPath("content.xml"),
                  std::make_shared<MemoryFile>(content));
  std::ofstream out(path, std::ios::binary);
  zip.save(out);
  out.close();

  return odr::open(path).as_document_file().document();
}

std::vector<ElementType> child_types(const Element element) {
  std::vector<ElementType> result;
  for (const Element child : element.children()) {
    result.push_back(child.type());
  }
  return result;
}

} // namespace

TEST(OdfLegacyBody, every_paragraph_of_a_text_body_is_read) {
  const odr::Document document = open_legacy(
      "odf_legacy_body.sxw", "application/vnd.sun.xml.writer", "text",
      R"(<text:sequence-decls><text:sequence-decl )"
      R"(text:display-outline-level="0" text:name="Text"/>)"
      R"(</text:sequence-decls>)"
      R"(<text:p>Hello</text:p><text:p>World</text:p>)");

  const Element root = document.root_element();
  EXPECT_EQ(root.type(), ElementType::root);
  EXPECT_EQ(child_types(root),
            (std::vector{ElementType::paragraph, ElementType::paragraph}));
  EXPECT_EQ(root.first_child().first_child().as_text().content(), "Hello");
}

TEST(OdfLegacyBody, a_spreadsheet_body_holds_its_sheets) {
  const odr::Document document = open_legacy(
      "odf_legacy_body.sxc", "application/vnd.sun.xml.calc", "spreadsheet",
      R"(<table:table table:name="A"><table:table-row><table:table-cell>)"
      R"(<text:p>1</text:p></table:table-cell></table:table-row></table:table>)"
      R"(<table:table table:name="B"/>)");

  const Element root = document.root_element();
  EXPECT_EQ(child_types(root),
            (std::vector{ElementType::sheet, ElementType::sheet}));
  EXPECT_EQ(root.first_child().as_sheet().name(), "A");
}
