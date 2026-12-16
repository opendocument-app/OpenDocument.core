#include <odr/document.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/odr.hpp>

#include <odr/internal/common/file.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/open_strategy.hpp>
#include <odr/internal/zip/zip_archive.hpp>

#include <internal/font/sfnt_test_util.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using namespace odr;
using namespace odr::test::font;

namespace {

/// A directory holding a regular and a bold Carlito, and a file no font.
std::string font_directory() {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "odr_font_faces_test";
  std::filesystem::create_directories(path / "bold");
  std::ofstream(path / "Carlito-Regular.ttf", std::ios::binary)
      << face_font("Carlito");
  std::ofstream(path / "bold" / "Carlito-Bold.ttf", std::ios::binary)
      << face_font("Carlito", 700);
  std::ofstream(path / "notes.ttf", std::ios::binary) << "not a font";
  return path.string();
}

std::string render(const std::vector<HtmlFontSource> &sources,
                   const bool embed = false) {
  HtmlConfig config;
  config.embed_fonts = embed;
  config.font_sources = sources;
  std::ostringstream html;
  html::translate(create_document(FileType::opendocument_text), config)
      .list_views()
      .at(0)
      .write_html(html);
  return html.str();
}

std::string font_face(const std::string &html, const std::string &weight) {
  const std::size_t at =
      html.find("@font-face{font-family:'Carlito';font-weight:" + weight);
  if (at == std::string::npos) {
    return "";
  }
  return html.substr(at, html.find('}', at) - at);
}

} // namespace

TEST(HtmlFontFaces, a_directory_offers_each_face_it_holds) {
  const std::string html =
      render({HtmlFontSource::directory(font_directory())});

  const std::string regular = font_face(html, "normal;font-style:normal");
  EXPECT_NE(regular.find("src:url('fonts/0/0/Carlito-Regular.ttf')"),
            std::string::npos);
  const std::string bold = font_face(html, "bold;font-style:normal");
  EXPECT_NE(bold.find("src:url('fonts/0/1/Carlito-Bold.ttf')"),
            std::string::npos);
  EXPECT_EQ(font_face(html, "normal;font-style:italic"), "");
  EXPECT_EQ(html.find("local("), std::string::npos);
}

TEST(HtmlFontFaces, sources_are_asked_in_their_order) {
  const std::string first = font_face(
      render({HtmlFontSource::system(),
              HtmlFontSource::faces({HtmlFontFace::url(
                  "Carlito", "https://fonts.example/carlito.woff2")})}),
      "normal;font-style:normal");
  EXPECT_NE(first.find("src:local('Carlito'),local('Carlito Regular'),"
                       "local('Carlito-Regular'),"
                       "url('https://fonts.example/carlito.woff2')"),
            std::string::npos);

  const std::string last =
      font_face(render({HtmlFontSource::faces({HtmlFontFace::url(
                            "Carlito", "https://fonts.example/carlito.woff2")}),
                        HtmlFontSource::system()}),
                "normal;font-style:normal");
  EXPECT_NE(last.find("src:url('https://fonts.example/carlito.woff2'),local("),
            std::string::npos);
}

TEST(HtmlFontFaces, an_embedded_face_carries_its_file) {
  const std::string html =
      render({HtmlFontSource::directory(font_directory())}, true);
  EXPECT_NE(font_face(html, "normal;font-style:normal")
                .find("src:url('data:font/ttf;base64,"),
            std::string::npos);
  EXPECT_EQ(html.find("fonts/0/"), std::string::npos);
}

TEST(HtmlFontFaces, no_file_source_writes_no_rule) {
  EXPECT_EQ(render({HtmlFontSource::document(), HtmlFontSource::system()})
                .find("@font-face"),
            std::string::npos);
}

TEST(HtmlFontFaces, font_names_and_urls_cannot_end_the_style_element) {
  const std::string html = render({HtmlFontSource::faces({HtmlFontFace::url(
      "</style><script>alert(1)</script>",
      "https://fonts.example/</style><script>alert(2)</script>.woff2")})});
  EXPECT_EQ(html.find("</style><script>alert("), std::string::npos);
  EXPECT_NE(html.find("\\3c /style>"), std::string::npos);
}

TEST(HtmlFontFaces, files_of_one_name_stay_apart) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "odr_font_faces_same_name";
  std::filesystem::create_directories(path / "a");
  std::filesystem::create_directories(path / "b");
  std::ofstream(path / "a" / "Font.ttf", std::ios::binary)
      << face_font("Carlito");
  std::ofstream(path / "b" / "Font.ttf", std::ios::binary)
      << face_font("Carlito", 700);

  const std::string html = render({HtmlFontSource::directory(path.string())});
  const std::string regular = font_face(html, "normal;font-style:normal");
  const std::string bold = font_face(html, "bold;font-style:normal");
  const auto url_of = [](const std::string &rule) {
    const std::size_t at = rule.find("url(");
    return rule.substr(at, rule.find(')', at) - at);
  };
  ASSERT_NE(regular.find("url("), std::string::npos);
  ASSERT_NE(bold.find("url("), std::string::npos);
  EXPECT_NE(url_of(regular), url_of(bold));
}

TEST(HtmlFontFaces, a_source_states_only_what_its_type_has) {
  EXPECT_THROW(static_cast<void>(HtmlFontSource::system().path()),
               ValueNotStated);
  EXPECT_THROW(static_cast<void>(HtmlFontSource::directory("x").faces()),
               ValueNotStated);
}

namespace {

/// A text document embedding @p font as Carlito's bold face, as LibreOffice
/// writes it.
std::shared_ptr<odr::internal::abstract::File>
odt_embedding(const std::string &font) {
  odr::internal::zip::ZipArchive zip;
  const auto insert = [&](const std::string &path, const std::string &content) {
    zip.insert_file(std::end(zip), odr::internal::RelPath(path),
                    std::make_shared<odr::internal::MemoryFile>(content));
  };
  insert("mimetype", "application/vnd.oasis.opendocument.text");
  insert("Fonts/Font_Carlito_2.ttf", font);
  insert(
      "content.xml",
      R"(<office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" )"
      R"(xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" )"
      R"(xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0" )"
      R"(xmlns:xlink="http://www.w3.org/1999/xlink" )"
      R"(xmlns:loext="urn:org:documentfoundation:names:experimental:office:xmlns:loext:1.0" )"
      R"(xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0">)"
      R"(<office:font-face-decls><style:font-face style:name="Carlito" svg:font-family="Carlito">)"
      R"(<svg:font-face-src><svg:font-face-uri xlink:href="Fonts/Font_Carlito_2.ttf" )"
      R"(loext:font-style="normal" loext:font-weight="bold"/>)"
      R"(<svg:font-face-uri xlink:href="Fonts/missing.ttf"/></svg:font-face-src>)"
      R"(</style:font-face><style:font-face style:name="Alias" svg:font-family="Alias">)"
      R"(<svg:font-face-src><svg:font-face-uri xlink:href="Fonts/Font_Carlito_2.ttf" )"
      R"(loext:font-style="normal" loext:font-weight="bold"/></svg:font-face-src>)"
      R"(</style:font-face></office:font-face-decls>)"
      R"(<office:body><office:text><text:p>Carlito</text:p></office:text></office:body>)"
      R"(</office:document-content>)");
  std::stringstream out;
  zip.save(out);
  return std::make_shared<odr::internal::MemoryFile>(out.str());
}

} // namespace

TEST(HtmlFontFaces, the_document_offers_the_fonts_it_embeds) {
  HtmlConfig config;
  // embedded, so the face is in the html
  config.resource_locator = [](const HtmlResource &resource,
                               const HtmlConfig &) -> HtmlResourceLocation {
    if (resource.type() == HtmlResourceType::font) {
      return std::nullopt;
    }
    return resource.path();
  };
  std::ostringstream html;
  html::translate(
      DecodedFile(odr::internal::open_strategy::open_file(
          odt_embedding(face_font("Carlito", 700)), {}, Logger::null())),
      config)
      .list_views()
      .at(0)
      .write_html(html);

  const std::string bold = font_face(html.str(), "bold;font-style:normal");
  EXPECT_NE(bold.find("src:url('data:font/ttf;base64,AAEAAA"),
            std::string::npos);
  EXPECT_NE(bold.find("local('Carlito Bold')"), std::string::npos);
  EXPECT_EQ(font_face(html.str(), "normal;font-style:normal"), "");
  EXPECT_NE(html.str().find("@font-face{font-family:'Alias';"),
            std::string::npos);
}

TEST(HtmlFontFaces, the_nearest_weight_is_the_face) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "odr_font_faces_weights";
  std::filesystem::create_directories(path);
  for (const int weight : {100, 300, 400, 700, 900}) {
    std::ofstream(path / (std::to_string(weight) + ".ttf"), std::ios::binary)
        << face_font("Carlito", static_cast<std::uint16_t>(weight));
  }
  const std::string html = render({HtmlFontSource::directory(path.string())});

  EXPECT_NE(font_face(html, "normal").find("400.ttf"), std::string::npos)
      << html;
  EXPECT_NE(font_face(html, "bold").find("700.ttf"), std::string::npos) << html;
}
