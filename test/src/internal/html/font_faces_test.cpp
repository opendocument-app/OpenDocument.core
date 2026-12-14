#include <odr/document.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/odr.hpp>

#include <internal/font/sfnt_test_util.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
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

std::string render(const std::vector<HtmlFontSource> &sources) {
  HtmlConfig config;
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

TEST(HtmlFontFaces, no_file_source_writes_no_rule) {
  EXPECT_EQ(render({HtmlFontSource::document(), HtmlFontSource::system()})
                .find("@font-face"),
            std::string::npos);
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
