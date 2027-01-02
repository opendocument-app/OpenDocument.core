#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <odr/html.hpp>

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/odr.hpp>

#include <odr/internal/common/path.hpp>
#include <odr/internal/util/string_util.hpp>

#include <internal/pdf/pdf_test_file_builder.hpp>

#include <test_util.hpp>

#include <gtest/gtest.h>

using namespace odr;
using namespace odr::internal;
using namespace odr::test;

TEST(html, empty_handles_throw_on_access) {
  EXPECT_THROW(std::ignore = HtmlService().config(), NullPointerError);
  EXPECT_THROW(std::ignore = HtmlView().name(), NullPointerError);
  EXPECT_THROW(std::ignore = HtmlResource().type(), NullPointerError);
  EXPECT_THROW(HtmlService(nullptr), NullPointerError);
  EXPECT_THROW(HtmlView(nullptr), NullPointerError);
  EXPECT_THROW(HtmlResource(nullptr), NullPointerError);
}

TEST(html, copied_views_keep_the_service_alive_without_cycles) {
  const auto check = [](HtmlService service) {
    const std::weak_ptr owner = service.impl();
    HtmlViews views = service.list_views();
    ASSERT_FALSE(views.empty());
    service = HtmlService();
    ASSERT_FALSE(owner.expired());

    for (const HtmlView &view : views) {
      std::ostringstream out;
      view.write_html(out);
      EXPECT_NE(out.str().find("<html"), std::string::npos);
      EXPECT_NO_THROW(std::ignore = view.sheet_cut());
    }

    views.clear();
    EXPECT_TRUE(owner.expired());
  };

  check(html::translate(create_document(FileType::opendocument_text), {}));
  check(
      html::translate(create_document(FileType::opendocument_spreadsheet), {}));
  check(html::translate(open(File::from_memory("hello", "hello.txt")), {}));

  const std::string pdf =
      test::pdf::PdfFileBuilder()
          .object("<< /Type /Catalog /Pages 2 0 R >>")
          .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
          .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] >>")
          .trailer("/Root 1 0 R")
          .build_classic();
  check(html::translate(open(File::from_memory(pdf)), {}));
}

TEST(html, document_view_uses_the_configured_output_name) {
  for (const FileType type :
       {FileType::opendocument_text, FileType::opendocument_spreadsheet}) {
    HtmlConfig config;
    config.document_output_file_name = "custom.html";
    const HtmlService service = html::translate(create_document(type), config);
    const HtmlView &view = service.list_views().front();
    EXPECT_EQ(view.path(), "custom.html");
    EXPECT_TRUE(service.exists("custom.html"));
    EXPECT_FALSE(service.exists("document.html"));
    EXPECT_EQ(service.mimetype("custom.html"), "text/html");

    std::ostringstream rendered;
    view.write_html(rendered);
    EXPECT_NE(rendered.str().find("<html"), std::string::npos);
    std::ostringstream served;
    service.write("custom.html", served);
    EXPECT_EQ(served.str(), rendered.str());
  }
}

namespace {

std::size_t occurrences(const std::string &text, const std::string &part) {
  std::size_t result = 0;
  for (std::size_t at = text.find(part); at != std::string::npos;
       at = text.find(part, at + part.size())) {
    ++result;
  }
  return result;
}

std::string document_html(const Document &document, const bool editable) {
  HtmlConfig config;
  config.editable = editable;
  std::ostringstream out;
  html::translate(document, config, Logger::null())
      .write_html(config.document_output_file_name, out);
  return out.str();
}

} // namespace

// The page draws a new slide or text box from what replay makes of the same
// edit (`structure-editing.md` section 6).
TEST(html, an_editable_presentation_carries_its_edit_templates) {
  for (const FileType type : {FileType::opendocument_presentation,
                              FileType::office_open_xml_presentation}) {
    const Document document = create_document(type);
    const std::string editable = document_html(document, true);
    EXPECT_EQ(occurrences(editable, R"(<template class="odr-slide-template")"),
              6);
    EXPECT_NE(editable.find(R"(data-odr-name="Two Content")"),
              std::string::npos);
    EXPECT_EQ(occurrences(editable, R"(data-odr-usual="")"), 1);
    EXPECT_EQ(occurrences(editable, R"(class="odr-text-box-template")"), 1);
    // the slide, then one per layout
    EXPECT_EQ(occurrences(editable, R"( data-odr-page=")"), 7);
    // rendering the templates inserts no slide
    EXPECT_EQ(document.root_element().first_child().next_sibling(), Element());

    const std::string read_only = document_html(document, false);
    EXPECT_EQ(read_only.find("<template"), std::string::npos);
    EXPECT_EQ(read_only.find("data-odr-page="), std::string::npos);
  }
}

TEST(html, an_editable_workbook_carries_a_sheet_template) {
  for (const FileType type : {FileType::opendocument_spreadsheet,
                              FileType::office_open_xml_workbook}) {
    const Document document = create_document(type);
    const std::string editable = document_html(document, true);
    EXPECT_EQ(occurrences(editable, R"(<template class="odr-sheet-template">)"),
              1);
    EXPECT_EQ(occurrences(editable, R"( data-odr-sheet=")"), 2);
    EXPECT_EQ(document_html(document, false).find("<template"),
              std::string::npos);
  }
}

// The editing mode outlines a box it can type into (`document.css`).
TEST(html, an_editable_text_frame_is_marked_for_its_outline) {
  for (const FileType type : {FileType::opendocument_presentation,
                              FileType::office_open_xml_presentation}) {
    const Document document = create_document(type);
    EXPECT_NE(document_html(document, true).find(R"(class="odr-text-frame")"),
              std::string::npos);
    EXPECT_EQ(document_html(document, false).find(R"(class="odr-text-frame")"),
              std::string::npos);
  }
}

TEST(html, an_editable_drawing_carries_a_text_box_template) {
  const std::string editable =
      document_html(open(TestData::test_file_path("odr-public/odg/empty.odg"))
                        .as_document_file()
                        .document(),
                    true);
  EXPECT_EQ(editable.find(R"(<template class="odr-slide-template")"),
            std::string::npos);
  EXPECT_EQ(occurrences(editable, R"(class="odr-text-box-template")"), 1);
}

// A linked stylesheet is of no use to a host serving the service over http if
// the service cannot answer for the path the markup names.
TEST(html, linked_resources_are_served) {
  const auto logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const auto check = [&](const DecodedFile &file, const std::string &view) {
    HtmlConfig config;
    config.embed_shipped_resources = false;

    const HtmlService service = html::translate(file, config);

    std::ostringstream out;
    const HtmlResources resources = service.list_views().at(0).write_html(out);
    ASSERT_EQ(service.list_views().at(0).path(), view);

    std::size_t linked = 0;
    for (const auto &[resource, location] : resources) {
      if (!resource.is_shipped()) {
        continue;
      }
      ASSERT_TRUE(location.has_value()) << resource.name();
      ++linked;

      EXPECT_TRUE(service.exists(*location)) << *location;
      EXPECT_EQ(service.mimetype(*location), resource.mime_type());

      std::ostringstream served;
      service.write(*location, served);
      EXPECT_FALSE(served.str().empty()) << *location;
    }
    EXPECT_GT(linked, 0);
  };

  check(open(TestData::test_file_path("odr-public/odt/about.odt"),
             DecodeOptions::as(FileType::zip), logger),
        "files.html");
  check(open(TestData::test_file_path("odr-public/txt/lorem ipsum.txt"), {},
             logger),
        "text.html");
  check(open(TestData::test_file_path("odr-public/pdf/empty.pdf"), {}, logger),
        "document.html");
}

// Same for a document resource, which unlike a shipped one is named by the
// engine: the reference output embeds every image, so nothing else renders the
// linked form (opendocument-app/OpenDocument.droid#551).
TEST(html, linked_images_are_served) {
  const auto logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const auto check = [&](const std::string &path) {
    const DecodedFile file = open(TestData::test_file_path(path), {}, logger);

    HtmlConfig config;
    config.embed_images = false;

    const HtmlService service = html::translate(file, config);

    std::ostringstream out;
    const HtmlResources resources = service.list_views().at(0).write_html(out);

    std::size_t linked = 0;
    for (const auto &[resource, location] : resources) {
      if (resource.type() != HtmlResourceType::image ||
          !resource.is_accessible()) {
        continue;
      }
      ASSERT_TRUE(location.has_value()) << resource.name();
      ++linked;

      // an absolute location would resolve against the server root rather than
      // against the document
      EXPECT_TRUE(Path(*location).relative()) << *location;
      EXPECT_TRUE(service.exists(*location)) << *location;

      std::ostringstream served;
      service.write(*location, served);
      EXPECT_FALSE(served.str().empty()) << *location;
    }
    EXPECT_GT(linked, 0) << path;
  };

  check("odr-public/odt/image-text-wrap.odt");
  check("odr-public/docx/file-sample_100kB.docx");
  check("odr-public/xlsx/sample.xlsx");
}

// A linked image holds what its data url would, with its media type, and loads
// once it is near the viewport (`lazy-loading.md` decision 5).
TEST(html, a_linked_image_is_shown_as_its_data_url_shows_it) {
  HtmlConfig config;
  config.embed_images = false;

  // the replacement image of an object is a starview metafile
  const HtmlService svm = html::translate(
      open(TestData::test_file_path("odr-public/odt/XYZ-Rechnung.odt")),
      config);
  std::ostringstream page;
  svm.list_views().at(0).write_html(page);
  EXPECT_NE(
      page.str().find(
          R"(src="ObjectReplacements/Object 1.svg" loading="lazy" decoding="async")"),
      std::string::npos);
  ASSERT_TRUE(svm.exists("ObjectReplacements/Object 1.svg"));
  EXPECT_EQ(svm.mimetype("ObjectReplacements/Object 1.svg"), "image/svg+xml");
  std::ostringstream svg;
  svm.write("ObjectReplacements/Object 1.svg", svg);
  EXPECT_TRUE(svg.str().starts_with("<svg"));

  const HtmlService png = html::translate(
      open(TestData::test_file_path("odr-public/docx/sample4.docx")), config);
  png.list_views().at(0).write_html(page);
  EXPECT_EQ(png.mimetype("word/media/image1.png"), "image/png");

  // a data url is not fetched, so it loads at once
  std::ostringstream embedded;
  html::translate(
      open(TestData::test_file_path("odr-public/odt/XYZ-Rechnung.odt")),
      HtmlConfig())
      .list_views()
      .at(0)
      .write_html(embedded);
  EXPECT_EQ(embedded.str().find(R"(loading="lazy")"), std::string::npos);
  EXPECT_NE(embedded.str().find("data:image/svg+xml;base64,"),
            std::string::npos);
}

TEST(html, document_images_yield_to_shipped_resources) {
  for (const auto &[path, target] : std::array{
           std::pair{"odr-public/odt/image-text-wrap.odt", "search.js"},
           std::pair{"odr-public/odt/image-text-wrap.odt", "Search.JS"},
           std::pair{"odr-public/docx/file-sample_100kB.docx",
                     "host-bridge.js"},
           std::pair{"odr-public/xlsx/sample.xlsx", "spreadsheet.css"}}) {
    SCOPED_TRACE(path);
    SCOPED_TRACE(target);
    HtmlConfig config;
    config.embed_images = false;
    config.embed_shipped_resources = false;
    config.host_message_handler = "host";
    config.resource_locator = [target](const HtmlResource &resource,
                                       const HtmlConfig &options) {
      return resource.type() == HtmlResourceType::image
                 ? HtmlResourceLocation(target)
                 : html::standard_resource_locator()(resource, options);
    };
    const HtmlService service =
        html::translate(open(TestData::test_file_path(path)), config);
    std::ostringstream page;
    const HtmlResources resources = service.list_views().at(0).write_html(page);
    std::size_t images = 0;
    for (const auto &[resource, location] : resources) {
      if (resource.type() == HtmlResourceType::image) {
        ++images;
        EXPECT_FALSE(location.has_value());
      } else if (resource.is_shipped() && location.has_value()) {
        std::ostringstream expected;
        resource.write_resource(expected);
        std::ostringstream served;
        service.write(*location, served);
        EXPECT_EQ(served.str(), expected.str()) << *location;
        EXPECT_EQ(service.mimetype(*location), resource.mime_type());
      }
    }
    EXPECT_GT(images, 0u);
    EXPECT_NE(page.str().find(R"(src="data:image/)"), std::string::npos);
  }
}

TEST(html, archive_entry_yields_to_each_shipped_resource) {
  const DecodedFile file =
      open(TestData::test_file_path("odr-public/odt/about.odt"),
           DecodeOptions::as(FileType::zip));
  for (const std::string asset : {"filesystem.css", "search.js", "viewport.js",
                                  "host-bridge.js", "SEARCH.JS"}) {
    HtmlConfig config;
    config.embed_shipped_resources = false;
    config.host_message_handler = "host";
    config.resource_locator =
        [asset](const HtmlResource &resource,
                const HtmlConfig &) -> HtmlResourceLocation {
      return resource.is_shipped() &&
                     resource.name() ==
                         (asset == "SEARCH.JS" ? "search.js" : asset)
                 ? (asset == "SEARCH.JS" ? "CONTENT.XML" : "content.xml")
                 : resource.path();
    };
    const HtmlService service = html::translate(file, config);
    std::ostringstream out;
    const HtmlResources resources = service.list_views().at(0).write_html(out);
    std::size_t claimants = 0;
    for (const auto &[resource, location] : resources) {
      if (location == "content.xml" || location == "CONTENT.XML") {
        ++claimants;
        EXPECT_TRUE(resource.is_shipped());
        EXPECT_EQ(resource.name(), asset == "SEARCH.JS" ? "search.js" : asset);
      }
    }
    EXPECT_EQ(claimants, 1u);
    std::ostringstream served;
    const std::string path =
        asset == "SEARCH.JS" ? "CONTENT.XML" : "content.xml";
    service.write(path, served);
    EXPECT_FALSE(served.str().starts_with("<?xml"));
    EXPECT_EQ(service.mimetype(path),
              asset.ends_with(".css") ? "text/css" : "text/javascript");
  }
}

TEST(html, archive_entry_links_use_the_uri_policy) {
  const DecodedFile file =
      open(TestData::test_file_path("odr-public/odt/about.odt"),
           DecodeOptions::as(FileType::zip));
  for (const std::string location :
       {"javascript:alert(1)", "files.html", "https://example.com/file"}) {
    HtmlConfig config;
    config.resource_locator =
        [location](const HtmlResource &resource,
                   const HtmlConfig &) -> HtmlResourceLocation {
      return resource.is_shipped() ? std::nullopt : std::optional(location);
    };
    std::ostringstream out;
    html::translate(file, config).list_views().at(0).write_html(out);
    const std::string page = out.str();
    if (location != "https://example.com/file") {
      EXPECT_EQ(page.find(location), std::string::npos);
    } else {
      EXPECT_NE(page.find(R"(href="https://example.com/file")"),
                std::string::npos);
      EXPECT_NE(page.find(R"(target="_blank" rel="noopener noreferrer")"),
                std::string::npos);
    }
  }
}

TEST(html, archive_listing) {
  const auto logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DecodedFile file =
      open(TestData::test_file_path("odr-public/odt/about.odt"),
           DecodeOptions::as(FileType::zip), logger);
  ASSERT_TRUE(file.is_archive_file());

  const std::string output_path =
      (std::filesystem::current_path() / "archive").string();
  const HtmlConfig config(output_path);
  const Html html =
      html::translate(file, config, logger).bring_offline(output_path);

  ASSERT_EQ(html.pages().size(), 1);
  std::ifstream in(html.pages().front().path);
  const std::string page((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());

  EXPECT_NE(page.find(R"(<table class="odr-files">)"), std::string::npos);
  // no header row: the listing carries no words to translate
  EXPECT_EQ(page.find("<thead>"), std::string::npos);
  // directories are not listed; every entry names its own whole path
  EXPECT_EQ(page.find("Configurations2/menubar/<"), std::string::npos);
  EXPECT_NE(page.find("/Configurations2/accelerator/current.xml"),
            std::string::npos);

  // entries are written beside the listing and linked, rather than base64'd
  // into it, so the path opens one and the glyph saves it
  EXPECT_EQ(page.find("data:"), std::string::npos);
  EXPECT_NE(page.find(R"(<a href="content.xml" title="content.xml">)"),
            std::string::npos);
  EXPECT_NE(
      page.find(
          R"(<a href="content.xml" download="content.xml" title="content.xml">)"),
      std::string::npos);
  EXPECT_TRUE(std::filesystem::is_regular_file(
      std::filesystem::path(output_path) / "content.xml"));
  EXPECT_TRUE(std::filesystem::is_regular_file(
      std::filesystem::path(output_path) / "Pictures" /
      "10000000000001F4000001FF1D2394A8.jpg"));
}

namespace {

std::string render(const std::string &path, const HtmlConfig &config) {
  const DecodedFile file =
      open(TestData::test_file_path(path), {}, Logger::null());

  std::ostringstream out;
  html::translate(file, config).list_views().at(0).write_html(out);
  return out.str();
}

std::string render_odt(const HtmlConfig &config) {
  return render("odr-public/odt/about.odt", config);
}

/// Whether any `<@p tag …>` in @p page states @p attribute. The writer puts
/// class and style first, so the two are not adjacent.
bool a_tag_states(const std::string &page, const std::string &tag,
                  const std::string &attribute) {
  const std::string open = "<" + tag + " ";
  for (std::size_t at = page.find(open); at != std::string::npos;
       at = page.find(open, at + 1)) {
    const std::size_t end = page.find('>', at);
    if (end == std::string::npos) {
      return false;
    }
    if (page.find(attribute, at) < end) {
      return true;
    }
  }
  return false;
}

} // namespace

// The cover paints its title through a `7 Tr` text clip.
TEST(html, a_pdf_text_clip_is_drawn_in_the_embedded_font) {
  const std::string path = "odr-private/pdf/Classical Music - Sheet Music for "
                           "Piano Intermediate Level.pdf";
  if (!std::filesystem::exists(TestData::test_file_path(path))) {
    GTEST_SKIP() << "private fixture not available";
  }
  const std::string page = render(path, HtmlConfig());

  const std::string open = "<clipPath id=\"";
  const std::size_t clip = page.find(open);
  ASSERT_NE(clip, std::string::npos);
  const std::size_t id_end = page.find('"', clip + open.size());
  const std::string id =
      page.substr(clip + open.size(), id_end - clip - open.size());
  ASSERT_EQ(page.compare(id_end, 8, "\"><text "), 0);

  const std::string family = "font-family=\"";
  const std::size_t family_at = page.find(family, id_end);
  ASSERT_NE(family_at, std::string::npos);
  const std::string name = page.substr(
      family_at + family.size(),
      page.find('"', family_at + family.size()) - family_at - family.size());
  EXPECT_NE(page.find("@font-face{font-family:'" + name + "'"),
            std::string::npos);
  EXPECT_NE(page.find("clip-path=\"url(#" + id + ")\""), std::string::npos);
}

TEST(html, pdf_paths_of_one_clip_share_a_group) {
  const std::string pdf =
      test::pdf::PdfFileBuilder()
          .object("<< /Type /Catalog /Pages 2 0 R >>")
          .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
          .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 99 99] "
                  "/Contents 4 0 R "
                  "/Resources << /ExtGState << /M << /BM /Multiply >> >> >> >>")
          .stream_object("", "0 0 9 9 re f "
                             "q 0 0 50 50 re W n 1 1 2 2 re f 3 3 2 2 re f "
                             "/M gs 5 5 2 2 re f 6 6 2 2 re f Q "
                             "0 0 60 60 re W n 7 7 2 2 re f")
          .trailer("/Root 1 0 R")
          .build_classic();
  std::ostringstream out;
  html::translate(open(File::from_memory(pdf)), {})
      .list_views()
      .at(0)
      .write_html(out);
  const std::string page = std::move(out).str();

  const std::size_t begin = page.find("<svg class=\"s\"");
  ASSERT_NE(begin, std::string::npos);
  std::string shape;
  for (std::size_t at = begin; at < page.find("</svg>", begin); ++at) {
    const std::string_view rest = std::string_view(page).substr(at);
    if (rest.starts_with("<path")) {
      shape += 'p';
    } else if (rest.starts_with("<g clip-path=\"url(#c1_1)\">")) {
      shape += "1(";
    } else if (rest.starts_with("<g clip-path=\"url(#c1_1)\" "
                                "style=\"mix-blend-mode:multiply\">")) {
      shape += "1m(";
    } else if (rest.starts_with("<g clip-path=\"url(#c1_2)\">")) {
      shape += "2(";
    } else if (rest.starts_with("</g>")) {
      shape += ')';
    }
  }
  // what blends keeps a group of its own, which would isolate it otherwise
  EXPECT_EQ(shape, "p1(pp)1m(p)1m(p)2(p)");
}

// Reflowed to the viewport there is no page box to inset the text.
TEST(html, flowing_text_is_inset_from_the_screen_edge) {
  HtmlConfig config;
  config.text_document_margin = false;

  const std::string page = render_odt(config);

  EXPECT_NE(page.find(R"(<div class="odr-text-flow">)"), std::string::npos);
  EXPECT_NE(odr::test::compact_css(page).find(".odr-text-flow{padding:"),
            std::string::npos);
}

// The text a host's voice reads comes from the page, which knows its blocks
// and where they are shown (`read-aloud.md` decision 1).
TEST(html, a_reading_view_carries_read_aloud) {
  HtmlConfig config;
  config.embed_shipped_resources = false;
  for (const std::string path :
       {"odr-public/odt/about.odt", "odr-public/ods/empty.ods",
        "odr-public/odp/style-various-1.odp", "odr-public/txt/lorem ipsum.txt",
        "odr-public/pdf/empty.pdf"}) {
    SCOPED_TRACE(path);
    const std::string page = render(path, config);
    EXPECT_EQ(occurrences(page, "search.js\""), 1);
    EXPECT_EQ(occurrences(page, "read-aloud.js\""), 1);
    EXPECT_EQ(occurrences(page, "base.js\""), 1);
    EXPECT_LT(page.find("base.js\""), page.find("search.js\""));
    // after the walker it takes
    EXPECT_LT(page.find("search.js\""), page.find("read-aloud.js\""));
  }

  const DecodedFile archive =
      open(TestData::test_file_path("odr-public/odt/about.odt"),
           DecodeOptions::as(FileType::zip), Logger::null());
  std::ostringstream listing;
  html::translate(archive, config).list_views().at(0).write_html(listing);
  EXPECT_EQ(occurrences(listing.str(), "search.js\""), 1);
  EXPECT_EQ(listing.str().find("read-aloud.js\""), std::string::npos);
}

// Hosts offer reading aloud by `translate_text`, before there is a page to ask.
TEST(html, every_type_with_text_carries_read_aloud) {
  HtmlConfig config;
  config.embed_shipped_resources = false;
  for (const FileType type : all_file_types()) {
    if (!capabilities_by_file_type(type).translate_text) {
      continue;
    }
    SCOPED_TRACE(file_type_to_string(type));

    File source;
    if (type == FileType::rich_text_format) {
      source = File::from_memory(R"({\rtf1\ansi text\par})");
    } else {
      std::vector<TestFile> files = TestData::test_files(type);
      std::erase_if(files, [](const TestFile &file) {
        return file.password.has_value();
      });
      ASSERT_FALSE(files.empty());
      source = File(std::ranges::min_element(files, {}, [](const auto &file) {
                      return std::filesystem::file_size(file.absolute_path);
                    })->absolute_path);
    }

    const DecodedFile file =
        open(source, DecodeOptions::as(type), Logger::null());
    std::ostringstream page;
    html::translate(file, config).list_views().at(0).write_html(page);
    EXPECT_EQ(occurrences(page.str(), "read-aloud.js\""), 1);
  }
}

// Every view that insets its content declares the floor it was given; unset it
// declares nothing, which leaves the shipped stylesheets alone.
TEST(html, min_content_margin_reaches_every_view) {
  HtmlConfig config;

  const auto render_as = [&](const std::string &path, const FileType as) {
    const DecodedFile file = open(TestData::test_file_path(path),
                                  DecodeOptions::as(as), Logger::null());
    std::ostringstream out;
    html::translate(file, config).list_views().at(0).write_html(out);
    return std::move(out).str();
  };

  const auto xml = [&] {
    const DecodedFile file = open(File::from_memory("<a><b>c</b></a>"),
                                  DecodeOptions::as(FileType::xml));
    std::ostringstream out;
    html::translate(file, config).list_views().at(0).write_html(out);
    return std::move(out).str();
  };

  const auto every_view = [&] {
    return std::array{
        // a document, and the page column it stacks
        render_odt(config),
        render("odr-public/txt/lorem ipsum.txt", config),
        xml(),
        // a file listing: the archive view of a zip
        render_as("odr-public/odt/about.odt", FileType::zip),
        render_as("odr-public/png/tango-example-icons.png",
                  FileType::portable_network_graphics),
        render_as("odr-public/pdf/empty.pdf",
                  FileType::portable_document_format),
        render_as("odr-private/otf/OpenSans-Regular.otf",
                  FileType::opentype_font),
    };
  };

  for (const std::string &page : every_view()) {
    EXPECT_EQ(page.find("--odr-min-margin-left:"), std::string::npos);
  }

  config.min_content_margin.left = Measure("7px");
  for (const std::string &page : every_view()) {
    EXPECT_NE(page.find(".odr-document{--odr-min-margin-left:7px;}"),
              std::string::npos);
  }
}

namespace {

/// The `--odr-fit` @p page states as a factor, or nothing where it names who
/// measures it instead.
std::optional<double> fit_of(const std::string &page) {
  constexpr std::string_view key = "--odr-fit:";
  const std::size_t at = page.find(key);
  if (at == std::string::npos) {
    return {};
  }
  // `auto` and `view` name a measurer rather than stating a factor
  const std::size_t begin = at + key.length();
  if (begin >= page.length() ||
      std::isdigit(static_cast<unsigned char>(page[begin])) == 0) {
    return {};
  }
  return std::stod(page.substr(begin));
}

/// The `content` of the page's viewport meta, or "" where it states none.
std::string viewport_of(const std::string &page) {
  constexpr std::string_view key = "name=\"viewport\" content=\"";
  const std::size_t at = page.find(key);
  if (at == std::string::npos) {
    return {};
  }
  const std::size_t begin = at + key.length();
  return page.substr(begin, page.find('"', begin) - begin);
}

} // namespace

TEST(html, a_text_page_prints_with_its_margins_on_the_sheet) {
  HtmlConfig config;
  config.text_document_margin = true;
  const std::string paged = render_odt(config);
  EXPECT_NE(paged.find("@page{size:"), std::string::npos);
  EXPECT_NE(paged.find(".odr-page-inner{margin:0!important}"),
            std::string::npos);

  config.text_document_margin = false;
  EXPECT_EQ(render_odt(config).find("<style>@page{"), std::string::npos);
}

TEST(html, a_text_page_with_a_frame_on_the_page_prints_whole) {
  const auto render = [](const std::string &anchor) {
    const std::string fodt =
        R"(<?xml version="1.0" encoding="UTF-8"?>)"
        R"(<office:document)"
        R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
        R"( xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0")"
        R"( xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0")"
        R"( xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0")"
        R"( office:version="1.3")"
        R"( office:mimetype="application/vnd.oasis.opendocument.text">)"
        R"(<office:body><office:text><draw:frame text:anchor-type=")" +
        anchor +
        R"(" svg:x="1cm" svg:y="1cm" svg:width="2cm" svg:height="1cm">)"
        R"(<draw:text-box><text:p>head</text:p></draw:text-box></draw:frame>)"
        R"(<text:p>body</text:p></office:text></office:body></office:document>)";
    HtmlConfig config;
    config.text_document_margin = true;
    std::ostringstream out;
    html::translate(open(File::from_memory(fodt),
                         DecodeOptions::as(FileType::opendocument_text)),
                    config)
        .list_views()
        .at(0)
        .write_html(out);
    return std::move(out).str();
  };

  const std::string page = render("page");
  EXPECT_NE(page.find("<style>@page{margin:0}"), std::string::npos);
  EXPECT_EQ(page.find(".odr-page-inner{margin:0!important}"),
            std::string::npos);
  EXPECT_NE(render("paragraph").find(".odr-page-inner{margin:0!important}"),
            std::string::npos);
}

// A browser floors the page scale at 0.25, so a page more than four screens
// wide cannot be zoomed out to. A wider page states a floor of its own.
TEST(html, fitting_the_width_states_a_floor_a_wide_page_needs) {
  HtmlConfig config;
  config.text_document_margin = true;

  EXPECT_EQ(viewport_of(render_odt(config)),
            "width=device-width,user-scalable=yes");

  // the gutter is part of the width, so this is a page column four screens
  // and more wide
  config.min_content_margin.left = Measure("800px");
  config.min_content_margin.right = Measure("800px");

  const std::string wide = viewport_of(render_odt(config));
  EXPECT_TRUE(wide.starts_with("width=device-width,minimum-scale=0.")) << wide;
  EXPECT_TRUE(wide.ends_with(",user-scalable=yes")) << wide;
}

// The gutter around the page column is part of the width the view is fitted
// to, so raising it fits the pages smaller.
TEST(html, min_content_margin_widens_the_page_column_fit) {
  HtmlConfig config;
  config.text_document_margin = true;
  config.viewport_width = 400;

  const std::optional<double> narrow = fit_of(render_odt(config));
  ASSERT_TRUE(narrow.has_value());

  config.min_content_margin.left = Measure("100px");
  config.min_content_margin.right = Measure("100px");
  const std::optional<double> wide = fit_of(render_odt(config));
  ASSERT_TRUE(wide.has_value());

  EXPECT_LT(*wide, *narrow);

  // A unit the fit cannot convert leaves it where it was; the css still
  // applies the margin.
  config.min_content_margin.left = Measure("100em");
  config.min_content_margin.right = Measure("100em");
  EXPECT_EQ(fit_of(render_odt(config)), narrow);
}

// For `system` it is the element carrying the dark style that is gated, not a
// rule inside it.
TEST(html, color_scheme_writes_the_dark_style) {
  HtmlConfig config;

  EXPECT_EQ(config.color_scheme, HtmlColorScheme::light);
  EXPECT_EQ(
      odr::test::compact_css(render_odt(config)).find("{color-scheme:dark"),
      std::string::npos);

  config.color_scheme = HtmlColorScheme::dark;
  const std::string dark = render_odt(config);
  EXPECT_NE(odr::test::compact_css(dark).find("{color-scheme:dark"),
            std::string::npos);
  EXPECT_EQ(dark.find("media=\"screen and (prefers-color-scheme"),
            std::string::npos);
  EXPECT_NE(dark.find(R"html(<style media="screen">)html"), std::string::npos);

  config.color_scheme = HtmlColorScheme::system;
  const std::string system = render_odt(config);
  EXPECT_NE(
      system.find(
          R"html(<style media="screen and (prefers-color-scheme: dark)">)html"),
      std::string::npos);
}

// A linked stylesheet keeps its media query, and the service answers for it.
TEST(html, linked_dark_style_is_served) {
  HtmlConfig config;
  config.embed_shipped_resources = false;
  config.color_scheme = HtmlColorScheme::system;

  const DecodedFile file = open(
      TestData::test_file_path("odr-public/odt/about.odt"), {}, Logger::null());
  const HtmlService service = html::translate(file, config);

  std::ostringstream out;
  const HtmlResources resources = service.list_views().at(0).write_html(out);

  EXPECT_NE(
      out.str().find(
          R"html(<link rel="stylesheet" href="document-dark.css" media="screen and (prefers-color-scheme: dark)"/>)html"),
      std::string::npos);
  EXPECT_TRUE(std::ranges::any_of(resources, [](const auto &entry) {
    return entry.second.has_value() && *entry.second == "document-dark.css";
  }));
  EXPECT_TRUE(service.exists("document-dark.css"));
}

// A cell fill turns dark rather than giving way, so the cells stay apart.
TEST(html, a_cell_fill_turns_over_in_the_dark) {
  HtmlConfig config;
  const std::string path = "odr-public/ods/Senza nome 1.ods";

  EXPECT_EQ(render(path, config).find("--odr-dark-fill"), std::string::npos);

  config.color_scheme = HtmlColorScheme::dark;
  const std::string dark = render(path, config);
  EXPECT_NE(dark.find("background-color:#ffff00;--odr-auto-color:initial;--odr-"
                      "dark-fill:#"),
            std::string::npos);
  EXPECT_NE(dark.find(";--odr-fill:#ffff00;"), std::string::npos);
  EXPECT_NE(
      odr::test::compact_css(dark).find(
          "td{background-color:var(--odr-dark-fill,transparent)!important}"),
      std::string::npos);
}

// The browser lays out only the chunks near the viewport. A chunk's first line
// states the number it counts from, and a short chunk how many lines it holds.
TEST(html, a_text_file_writes_its_lines_in_chunks) {
  std::string text;
  for (std::uint32_t line = 0; line < 299; ++line) {
    text += "line\n";
  }
  const HtmlService service = html::translate(
      open(File::from_memory(text), DecodeOptions::as(FileType::text_file)),
      HtmlConfig(), Logger::null());
  std::ostringstream out;
  service.write("text.html", out);
  const std::string page = out.str();

  EXPECT_NE(page.find("--odr-text-digits:3"), std::string::npos);
  // the first chunk is shown before the script runs, and every one without it
  EXPECT_NE(page.find(R"(class="odr-text-lines odr-chunk odr-chunk-near")"),
            std::string::npos);
  EXPECT_NE(page.find("<noscript>"), std::string::npos);
  EXPECT_NE(page.find(R"(<div style="counter-reset:odr-line 0">)"),
            std::string::npos);
  // 299 line breaks end 300 lines, the last one empty
  EXPECT_NE(
      page.find(
          R"(class="odr-text-lines odr-chunk" style="--odr-text-lines:44")"),
      std::string::npos);
  EXPECT_NE(page.find(R"(<div style="counter-reset:odr-line 256">)"),
            std::string::npos);
  EXPECT_EQ(page.find("odr-line 512"), std::string::npos);
}

TEST(html, a_text_line_of_dropped_characters_keeps_its_height) {
  const HtmlService service =
      html::translate(open(File::from_memory("one\n\f\nthree"),
                           DecodeOptions::as(FileType::text_file)),
                      HtmlConfig(), Logger::null());
  std::ostringstream out;
  service.write_html("text.html", out);
  EXPECT_NE(out.str().find("<div><br/></div><div>three</div>"),
            std::string::npos);
}

// `lazy-loading.md` decision 2: the chunks after the first are scripts of
// their own, which the page loads, and the service serves.
// The file changes under the service, so a render after an edit shows it.
TEST(html, a_text_file_renders_the_text_of_an_edit) {
  const DecodedFile file = open(File::from_memory("lorem ipsum"),
                                DecodeOptions::as(FileType::text_file));
  const HtmlService service =
      html::translate(file, HtmlConfig(), Logger::null());
  std::ostringstream before;
  service.write_html("text.html", before);

  file.as_text_file().edit(
      R"({"version":3,"ops":[{"op":"setContent","from":"","text":"edited"}]})");
  std::ostringstream after;
  service.write_html("text.html", after);
  EXPECT_NE(after.str().find(">edited<"), std::string::npos);
}

TEST(html, a_text_file_loads_its_later_chunks) {
  std::string text;
  for (std::uint32_t line = 0; line < 299; ++line) {
    text += "line " + std::to_string(line + 1) + "\n";
  }
  const DecodedFile file =
      open(File::from_memory(text), DecodeOptions::as(FileType::text_file));
  HtmlConfig config;
  config.lazy_loading = true;
  const HtmlService service = html::translate(file, config, Logger::null());

  std::ostringstream page;
  const HtmlResources resources = service.write_html("text.html", page);
  EXPECT_NE(page.str().find(">line 256<"), std::string::npos);
  EXPECT_EQ(page.str().find(">line 257<"), std::string::npos);
  EXPECT_NE(page.str().find(
                R"(data-odr-chunk="1" data-odr-chunk-src="text-chunks/1.js")"),
            std::string::npos);
  EXPECT_TRUE(std::ranges::any_of(resources, [](const auto &resource) {
    return resource.second == "text-chunks/1.js";
  }));

  ASSERT_TRUE(service.exists("text-chunks/1.js"));
  EXPECT_FALSE(service.exists("text-chunks/0.js"));
  EXPECT_FALSE(service.exists("text-chunks/2.js"));
  // one path for each chunk
  EXPECT_FALSE(service.exists("text-chunks/01.js"));
  EXPECT_FALSE(service.exists("text-chunks/18446744073709551617.js"));
  EXPECT_EQ(service.mimetype("text-chunks/1.js"), "text/javascript");
  std::ostringstream chunk;
  service.write("text-chunks/1.js", chunk);
  EXPECT_TRUE(chunk.str().starts_with("odr.chunks.fill(1,"));
  EXPECT_NE(chunk.str().find("counter-reset:odr-line 256"), std::string::npos);
  EXPECT_NE(chunk.str().find(">line 299\\u003c/div>"), std::string::npos);

  // an editable render writes every line into the page
  config.editable = true;
  std::ostringstream editable;
  html::translate(file, config, Logger::null())
      .write_html("text.html", editable);
  EXPECT_NE(editable.str().find(">line 299<"), std::string::npos);
  EXPECT_EQ(editable.str().find(R"(data-odr-chunk-src=")"), std::string::npos);
}

// The text of the chunks that load is in the scripts of a search index, 64
// chunks in each, so a search counts them before they load.
TEST(html, a_text_file_writes_a_search_index) {
  std::string text;
  // chunks 0 to 64, the last one of two lines
  for (std::uint32_t line = 0; line < 64 * 256 + 2; ++line) {
    text += "line " + std::to_string(line + 1) + "\n";
  }
  text.back() = '\t';
  text += "<b>";
  const DecodedFile file =
      open(File::from_memory(text), DecodeOptions::as(FileType::text_file));
  HtmlConfig config;
  config.lazy_loading = true;
  const HtmlService service = html::translate(file, config, Logger::null());

  std::ostringstream page;
  const HtmlResources resources = service.write_html("text.html", page);
  EXPECT_NE(
      page.str().find(
          R"(data-odr-chunk="1" data-odr-chunk-src="text-chunks/1.js" data-odr-chunk-text="text-search/0.js")"),
      std::string::npos);
  EXPECT_NE(
      page.str().find(
          R"(data-odr-chunk="64" data-odr-chunk-src="text-chunks/64.js" data-odr-chunk-text="text-search/1.js")"),
      std::string::npos);
  // a chunk inside a group names no script
  EXPECT_NE(page.str().find(
                R"(data-odr-chunk="2" data-odr-chunk-src="text-chunks/2.js">)"),
            std::string::npos);
  EXPECT_EQ(
      std::ranges::count_if(resources,
                            [](const auto &resource) {
                              return resource.second.value_or("").starts_with(
                                  "text-search/");
                            }),
      2);

  ASSERT_TRUE(service.exists("text-search/0.js"));
  ASSERT_TRUE(service.exists("text-search/1.js"));
  EXPECT_FALSE(service.exists("text-search/2.js"));
  EXPECT_FALSE(service.exists("text-search/00.js"));
  // 2^58 groups of 64 chunks wrap a 64-bit product to 0
  EXPECT_FALSE(service.exists("text-search/288230376151711744.js"));
  EXPECT_EQ(service.mimetype("text-search/1.js"), "text/javascript");

  std::ostringstream first;
  service.write("text-search/0.js", first);
  // the first chunk is in the page
  EXPECT_TRUE(
      first.str().starts_with(R"(odr.chunks.text({"1":"line 257\nline 258\n)"));
  EXPECT_NE(first.str().find(R"(\nline 512","2":"line 513\n)"),
            std::string::npos);
  EXPECT_NE(first.str().find(R"("63":)"), std::string::npos);
  EXPECT_EQ(first.str().find(R"("64":)"), std::string::npos);

  std::ostringstream second;
  service.write("text-search/1.js", second);
  EXPECT_EQ(
      second.str(),
      "odr.chunks.text({\"64\":\"line 16385\\nline 16386\\t\\u003cb>\"});\n");

  // a page with every line in it has no index
  config.lazy_loading = false;
  EXPECT_FALSE(
      html::translate(file, config, Logger::null()).exists("text-search/0.js"));
}

// The rows of a sheet after its first chunk load as scripts too, which the
// document service serves.
TEST(html, a_sheet_loads_its_later_chunks) {
  std::string csv;
  for (std::uint32_t row = 0; row < 300; ++row) {
    for (std::uint32_t column = 0; column < 20; ++column) {
      csv += (column == 0 ? "" : ",") + std::string("r") +
             std::to_string(row + 1) + "c" + std::to_string(column + 1);
    }
    csv += "\n";
  }
  const DecodedFile file =
      open(File::from_memory(csv), DecodeOptions::as_csv({}));
  HtmlConfig config;
  config.lazy_loading = true;
  const HtmlService service = html::translate(file, config, Logger::null());
  const std::string path = service.list_views().at(1).path();

  std::ostringstream page;
  const HtmlResources resources = service.write_html(path, page);
  // 4096 cells over 20 columns make chunks of 204 rows
  EXPECT_NE(page.str().find(">r204c1<"), std::string::npos);
  EXPECT_EQ(page.str().find(">r205c1<"), std::string::npos);
  EXPECT_NE(page.str().find(R"(data-odr-chunk="0-1")"), std::string::npos);
  EXPECT_TRUE(std::ranges::any_of(resources, [](const auto &resource) {
    return resource.second == "sheet0-chunks/1.js";
  }));

  ASSERT_TRUE(service.exists("sheet0-chunks/1.js"));
  std::ostringstream chunk;
  service.write("sheet0-chunks/1.js", chunk);
  EXPECT_TRUE(chunk.str().starts_with(R"(odr.chunks.fill("0-1",)"));
  EXPECT_NE(chunk.str().find(">205\\u003c/th>"), std::string::npos);
  EXPECT_NE(chunk.str().find(">r300c20\\u003c/"), std::string::npos);

  // an editable render writes every row into the page
  config.editable = true;
  std::ostringstream editable;
  html::translate(file, config, Logger::null()).write_html(path, editable);
  EXPECT_NE(editable.str().find(">r300c20<"), std::string::npos);
  EXPECT_EQ(editable.str().find(R"(data-odr-chunk-src=")"), std::string::npos);
}

// The text of the rows that load is in the scripts of a search index: a block
// for each cell, and no header.
TEST(html, a_sheet_writes_a_search_index) {
  std::string csv;
  // 64 cells a row make chunks of 64 rows, so chunks 0 to 64
  for (std::uint32_t row = 0; row < 64 * 64 + 1; ++row) {
    for (std::uint32_t column = 0; column < 64; ++column) {
      csv += (column == 0 ? "" : ",") + std::string("r") +
             std::to_string(row + 1) + "c" + std::to_string(column + 1);
    }
    csv += "\n";
  }
  const DecodedFile file =
      open(File::from_memory(csv), DecodeOptions::as_csv({}));
  HtmlConfig config;
  config.lazy_loading = true;
  const HtmlService service = html::translate(file, config, Logger::null());
  const std::string path = service.list_views().at(1).path();

  std::ostringstream page;
  service.write_html(path, page);
  EXPECT_NE(
      page.str().find(
          R"(data-odr-chunk="0-1" data-odr-chunk-src="sheet0-chunks/1.js" data-odr-chunk-text="sheet0-search/0.js")"),
      std::string::npos);
  EXPECT_NE(
      page.str().find(
          R"(data-odr-chunk-src="sheet0-chunks/64.js" data-odr-chunk-text="sheet0-search/1.js")"),
      std::string::npos);
  EXPECT_NE(page.str().find(R"(data-odr-chunk-src="sheet0-chunks/2.js">)"),
            std::string::npos);

  ASSERT_TRUE(service.exists("sheet0-search/0.js"));
  std::ostringstream first;
  service.write("sheet0-search/0.js", first);
  EXPECT_TRUE(
      first.str().starts_with(R"(odr.chunks.text({"0-1":"r65c1\nr65c2\n)"));
  EXPECT_NE(first.str().find(R"(\nr128c64","0-2":"r129c1\n)"),
            std::string::npos);
  EXPECT_EQ(first.str().find(R"("0-64":)"), std::string::npos);

  std::ostringstream second;
  service.write("sheet0-search/1.js", second);
  EXPECT_TRUE(
      second.str().starts_with(R"(odr.chunks.text({"0-64":"r4097c1\n)"));
  EXPECT_TRUE(second.str().ends_with("\\nr4097c64\"});\n"));
}

// `single-page-layout.md` decision 2: every page is an `odr-page` in both
// layouts, and only `single` states itself and the rule that hides the rest.
TEST(html, a_single_page_layout_marks_the_pages_and_the_body) {
  const auto render = [](const auto &input, const HtmlPageLayout layout) {
    HtmlConfig config;
    config.page_layout = layout;
    std::ostringstream out;
    html::translate(input, config, Logger::null())
        .write_html(config.document_output_file_name, out);
    return out.str();
  };
  const auto check = [&](const auto &input) {
    const std::string single = render(input, HtmlPageLayout::single);
    EXPECT_NE(single.find(R"(data-odr-page-layout="single")"),
              std::string::npos);
    EXPECT_NE(single.find(".odr-page:not(.odr-page-current){display:none}"),
              std::string::npos);

    const std::string continuous = render(input, HtmlPageLayout::continuous);
    EXPECT_EQ(continuous.find(R"(data-odr-page-layout="single")"),
              std::string::npos);
    EXPECT_EQ(continuous.find(".odr-page:not(.odr-page-current){display:none}"),
              std::string::npos);
    EXPECT_EQ(occurrences(continuous, " odr-page"),
              occurrences(single, " odr-page"));
    EXPECT_GE(occurrences(continuous, " odr-page"), 1);
  };
  check(create_document(FileType::office_open_xml_presentation));
  check(create_document(FileType::office_open_xml_workbook));
  check(open(
      TestData::test_file_path("odr-public/pdf/opendocument-app-website.pdf"),
      {}, Logger::null()));

  // a text document's pages are the script's: the boxes or what it paginates
  const std::string text = render(create_document(FileType::opendocument_text),
                                  HtmlPageLayout::single);
  EXPECT_NE(text.find(R"(data-odr-page-layout="single")"), std::string::npos);
  EXPECT_NE(text.find(".odr-page:not(.odr-page-current){display:none}"),
            std::string::npos);
}

TEST(html, pages_without_borders_run_edge_to_edge) {
  const auto render = [](const auto &input, const bool borders) {
    HtmlConfig config;
    config.page_borders = borders;
    std::ostringstream out;
    html::translate(input, config, Logger::null())
        .write_html(config.document_output_file_name, out);
    return out.str();
  };
  const auto check = [&](const auto &input, const std::string_view column) {
    const std::string borderless = render(input, false);
    EXPECT_NE(borderless.find("@media screen{.odr-document.odr-document " +
                              std::string(column) + "{gap:0;"),
              std::string::npos);
    EXPECT_NE(borderless.find(".odr-document.odr-document .odr-page{margin:0 "),
              std::string::npos);

    EXPECT_EQ(render(input, true).find(".odr-document.odr-document .odr-page{"),
              std::string::npos);
  };
  check(create_document(FileType::office_open_xml_presentation), ".odr-pages");
  check(open(TestData::test_file_path(
                 "odr-public/pdf/opendocument-app-website.pdf"),
             {}, Logger::null()),
        ".d");

  // a sheet is an `odr-page` too, and has no border to take away
  EXPECT_EQ(render(create_document(FileType::office_open_xml_workbook), false)
                .find(".odr-document.odr-document .odr-page{"),
            std::string::npos);
}

// `lazy-loading.md` decision 3: a pdf page after the first renders alone, and
// the fonts are files that every page links.
TEST(html, a_pdf_loads_its_later_pages) {
  const DecodedFile file = open(
      TestData::test_file_path("odr-public/pdf/opendocument-app-website.pdf"),
      {}, Logger::null());
  HtmlConfig config;
  config.lazy_loading = true;
  const HtmlService service = html::translate(file, config, Logger::null());

  std::ostringstream page;
  const HtmlResources resources = service.write_html("document.html", page);
  EXPECT_NE(page.str().find(
                R"(data-odr-chunk="p2" data-odr-chunk-src="pdf-pages/2.js")"),
            std::string::npos);
  // a page that loads later is a page of the layout from the start
  EXPECT_NE(page.str().find(R"(class="p odr-page odr-chunk" style=)"),
            std::string::npos);
  EXPECT_NE(page.str().find("src:url(pdf-fonts/"), std::string::npos);
  EXPECT_EQ(page.str().find("src:url(data:font"), std::string::npos);
  EXPECT_TRUE(std::ranges::any_of(resources, [](const auto &resource) {
    return resource.second == "pdf-pages/8.js";
  }));
  const auto font = std::ranges::find_if(resources, [](const auto &resource) {
    return resource.second.has_value() &&
           resource.second->starts_with("pdf-fonts/");
  });
  ASSERT_NE(font, resources.end());

  ASSERT_TRUE(service.exists("pdf-pages/2.js"));
  std::ostringstream script;
  service.write("pdf-pages/2.js", script);
  EXPECT_TRUE(script.str().starts_with(R"(odr.chunks.fill("p2",)"));
  // its classes cannot clash with the first page's, nor its fonts repeat
  EXPECT_NE(script.str().find("_2"), std::string::npos);
  EXPECT_EQ(script.str().find("data:font"), std::string::npos);

  ASSERT_TRUE(service.exists(*font->second));
  std::ostringstream font_file;
  service.write(*font->second, font_file);
  EXPECT_FALSE(font_file.str().empty());

  // without it, every page is in the page
  std::ostringstream inline_page;
  html::translate(file, HtmlConfig(), Logger::null())
      .write_html("document.html", inline_page);
  EXPECT_EQ(inline_page.str().find(R"(data-odr-chunk-src=")"),
            std::string::npos);
}

// The text of the pages that load is in a script of a search index: the lines
// of the selection layer of each page.
TEST(html, a_pdf_writes_a_search_index) {
  const DecodedFile file = open(
      TestData::test_file_path("odr-public/pdf/opendocument-app-website.pdf"),
      {}, Logger::null());
  HtmlConfig config;
  config.lazy_loading = true;
  const HtmlService service = html::translate(file, config, Logger::null());

  std::ostringstream page;
  const HtmlResources resources = service.write_html("document.html", page);
  EXPECT_NE(
      page.str().find(
          R"(data-odr-chunk-src="pdf-pages/2.js" data-odr-chunk-text="pdf-search/0.js")"),
      std::string::npos);
  EXPECT_NE(page.str().find(R"(data-odr-chunk-src="pdf-pages/3.js" )"),
            std::string::npos);
  EXPECT_TRUE(std::ranges::any_of(resources, [](const auto &resource) {
    return resource.second == "pdf-search/0.js";
  }));

  ASSERT_TRUE(service.exists("pdf-search/0.js"));
  EXPECT_FALSE(service.exists("pdf-search/1.js"));
  std::ostringstream index;
  service.write("pdf-search/0.js", index);
  EXPECT_TRUE(index.str().starts_with(R"(odr.chunks.text({"p2":")"));
  EXPECT_NE(index.str().find(R"(without uploading \nanything. \n)"),
            std::string::npos);
  EXPECT_NE(index.str().find(R"("p9":")"), std::string::npos);
  EXPECT_EQ(index.str().find(R"("p1":")"), std::string::npos);
  // the markup of the page escapes it; the index states it
  EXPECT_EQ(index.str().find("&amp;"), std::string::npos);
}

TEST(html, a_pdf_search_index_decodes_no_image) {
  const std::string pdf =
      test::pdf::PdfFileBuilder()
          .object("<< /Type /Catalog /Pages 2 0 R >>")
          .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 "
                  "/MediaBox [0 0 100 100] >>")
          .object("<< /Type /Page /Parent 2 0 R >>")
          .object("<< /Type /Page /Parent 2 0 R /Contents 5 0 R "
                  "/Resources << /XObject << /Im0 6 0 R >> >> >>")
          .stream_object("", "/Im0 Do")
          .stream_object("/Type /XObject /Subtype /Image /Width 2 /Height 2 "
                         "/BitsPerComponent 8 /ColorSpace /DeviceRGB "
                         "/Filter /FlateDecode",
                         "not zlib")
          .trailer("/Root 1 0 R")
          .build_classic();
  auto output = std::make_unique<std::ostringstream>();
  const std::ostringstream &log = *output;
  const Logger logger = Logger::create_stdio("test", LogLevel::warning,
                                             LogFormat(), std::move(output));
  HtmlConfig config;
  config.lazy_loading = true;
  const HtmlService service =
      html::translate(open(File::from_memory(pdf, "scan.pdf")), config, logger);

  std::ostringstream out;
  service.write("document.html", out);
  service.write("pdf-search/0.js", out);
  EXPECT_EQ(log.str().find("does not decode"), std::string::npos);
  service.write("pdf-pages/2.js", out);
  EXPECT_NE(log.str().find("does not decode"), std::string::npos);
}

// Without lazy layout the browser lays out everything, so no view writes a
// chunk, nor the style that hides one.
TEST(html, lazy_layout_off_writes_no_chunk) {
  HtmlConfig config;
  config.lazy_layout = false;

  for (const char *path :
       {"odr-public/txt/lorem ipsum.txt", "odr-public/ods/span.ods",
        "odr-public/pdf/style-various-1.pdf",
        "odr-public/odp/presentation-yunation.odp",
        "odr-public/odg/sample.odg"}) {
    const std::string page = render(path, config);
    // the shipped scripts name the class, so only the markup counts
    EXPECT_FALSE(
        std::regex_search(page, std::regex(R"(class="[^"]*\bodr-chunk\b)")))
        << path;
    EXPECT_EQ(page.find("content-visibility:hidden"), std::string::npos)
        << path;
  }
}

// A slide and a drawing page state their size, so each one is a chunk of the
// whole document, and the first one is near the viewport in the markup
// (`lazy-loading.md` decision 3).
TEST(html, a_slide_is_a_chunk_of_the_document) {
  for (const char *path : {"odr-public/odp/presentation-yunation.odp",
                           "odr-public/odg/sample.odg"}) {
    SCOPED_TRACE(path);
    const HtmlService service = html::translate(
        open(TestData::test_file_path(path), {}, Logger::null()), HtmlConfig());

    std::ostringstream document;
    service.list_views().at(0).write_html(document);
    const std::string page = document.str();
    EXPECT_EQ(
        page.find(
            R"(class="odr-page-outer odr-page odr-chunk odr-chunk-near")"),
        page.find(R"(class="odr-page-outer)"));
    EXPECT_NE(page.find(R"(class="odr-page-outer odr-page odr-chunk")"),
              std::string::npos);
    EXPECT_NE(page.find(".odr-chunk{content-visibility:hidden}"),
              std::string::npos);

    // a view of one slide has nothing to skip
    std::ostringstream one;
    service.list_views().at(2).write_html(one);
    EXPECT_NE(one.str().find(R"(class="odr-page-outer odr-page")"),
              std::string::npos);
    EXPECT_FALSE(std::regex_search(one.str(),
                                   std::regex(R"(class="[^"]*\bodr-chunk\b)")));
  }
}

// Every view but the pdf one turns over.
TEST(html, color_scheme_reaches_every_view) {
  HtmlConfig config;
  config.color_scheme = HtmlColorScheme::dark;

  // a text file, and the gutter it numbers its lines in
  const std::string text =
      odr::test::compact_css(render("odr-public/txt/lorem ipsum.txt", config));
  EXPECT_NE(text.find("--odr-text-gutter:#161b22"), std::string::npos);

  // a source view
  const DecodedFile xml_file = open(File::from_memory("<a><b>c</b></a>"),
                                    DecodeOptions::as(FileType::xml));
  std::ostringstream xml;
  html::translate(xml_file, config).list_views().at(0).write_html(xml);
  EXPECT_NE(odr::test::compact_css(xml.str()).find("--odr-xml-name:#7ee787"),
            std::string::npos);

  // a file listing: the archive view of a zip
  const DecodedFile archive =
      open(TestData::test_file_path("odr-public/odt/about.odt"),
           DecodeOptions::as(FileType::zip), Logger::null());
  std::ostringstream listing;
  html::translate(archive, config).list_views().at(0).write_html(listing);
  const std::string files = odr::test::compact_css(listing.str());
  EXPECT_NE(files.find("--odr-files-link:#6cb6ff"), std::string::npos);

  // the search mark turns its text over wherever a view paints one
  EXPECT_NE(text.find("mark{color:#0d1117!important}"), std::string::npos);
  EXPECT_NE(files.find("mark{color:#0d1117!important}"), std::string::npos);
}

TEST(html, views) {
  const auto logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DocumentFile document_file =
      open(TestData::test_file_path("odr-public/ods/Senza nome 1.ods"), {},
           logger)
          .as_document_file();

  const Document document = document_file.document();

  const HtmlConfig config;
  const HtmlService service = html::translate(document, config);

  const HtmlViews &views = service.list_views();

  EXPECT_EQ(views.size(), 3);
  EXPECT_EQ(views.at(0).name(), "document");
  EXPECT_EQ(views.at(1).name(), "Foglio1");
  EXPECT_EQ(views.at(2).name(), "Foglio2");
}

// #708 (a meta tag does not fit a framed document) and #706 (the fit has to
// hold the reading position).
TEST(html, paged_output_fits_the_viewport) {
  const auto logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DecodedFile file =
      open(TestData::test_file_path("odr-public/odp/style-various-1.odp"), {},
           logger);

  const auto render = [&](const HtmlConfig &config) {
    std::ostringstream out;
    html::translate(file, config).list_views().at(0).write_html(out);
    return std::move(out).str();
  };

  {
    // Nothing said how wide the output will be shown, so it measures itself.
    const std::string html = render(HtmlConfig());
    EXPECT_NE(html.find("--odr-fit:auto"), std::string::npos);
    // nothing to apply yet: the view measures the fit and applies it itself
    EXPECT_EQ(html.find("--odr-zoom:0"), std::string::npos);
  }

  {
    // A slide is 28cm wide here, well over the 400 css pixels configured.
    HtmlConfig config;
    config.viewport_width = 400;
    const std::string html = render(config);
    EXPECT_NE(html.find("--odr-fit:0."), std::string::npos);
    EXPECT_NE(html.find(".odr-document{zoom:0."), std::string::npos);
    // the factor is in the css, which is the point of configuring the width;
    // the script is written for the zoom api, not to measure anything
    EXPECT_EQ(html.find("--odr-fit:auto"), std::string::npos);
  }

  {
    // 28cm is 1058.3 css pixels: it fits 1059 only without the gutters.
    HtmlConfig config;
    config.viewport_width = 1059;
    EXPECT_NE(render(config).find("--odr-fit:0."), std::string::npos);
    config.page_borders = false;
    EXPECT_EQ(render(config).find("--odr-fit:"), std::string::npos);
  }

  {
    // Told not to fit, neither half applies.
    HtmlConfig config;
    config.viewport_mode = HtmlViewportMode::actual_size;
    config.viewport_width = 400;
    const std::string html = render(config);
    // no fit stated at all, and so nothing but the print rule to apply
    EXPECT_EQ(html.find("--odr-fit:"), std::string::npos);
    EXPECT_EQ(html.find(".odr-document{zoom:0."), std::string::npos);
  }

  {
    // The meta tag pins the scale so the browser does not fit it as well.
    HtmlConfig config;
    config.viewport_mode = HtmlViewportMode::fit_width_by_view;
    config.viewport_width = 400;
    const std::string html = render(config);
    EXPECT_NE(html.find("--odr-fit:view"), std::string::npos);
    EXPECT_NE(html.find("initial-scale=1.0"), std::string::npos);
    // nothing to open at: the view measures and applies it
    EXPECT_EQ(html.find(".odr-document{zoom:0."), std::string::npos);
  }

  {
    // A pinned zoom is what the view opens at, fit or no fit.
    HtmlConfig config;
    config.initial_zoom = 2;
    const std::string html = render(config);
    EXPECT_NE(html.find("--odr-zoom:2"), std::string::npos);
    EXPECT_NE(html.find(".odr-document{zoom:2}"), std::string::npos);
    // still measured, so `resetZoom()` has a fit to go back to
    EXPECT_NE(html.find("--odr-fit:auto"), std::string::npos);
  }
}

// `/Rotate` is how one document comes to hold pages of differing width.
TEST(html, each_view_fits_the_page_it_renders) {
  test::pdf::PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>")
      // 612pt wide as it stands
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>")
      // a quarter turn makes this 1224pt wide on screen
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 792 1224] "
              "/Rotate 90 >>");

  const std::string path =
      (std::filesystem::current_path() / "mixed_rotation.pdf").string();
  {
    std::ofstream out(path, std::ios::binary);
    out << builder.trailer("/Root 1 0 R").build_classic();
  }

  HtmlConfig config;
  config.viewport_width = 400;

  const DecodedFile file = open(path);
  const HtmlService service = html::translate(file, config);

  const auto factor_of = [&](const std::size_t view) {
    std::ostringstream out;
    service.list_views().at(view).write_html(out);
    const std::string html = std::move(out).str();
    constexpr std::string_view rule = ".odr-document{zoom:";
    const std::size_t at = html.find(rule);
    if (at == std::string::npos) {
      throw std::runtime_error("missing page zoom");
    }
    return std::stod(html.substr(at + rule.size()));
  };

  const double document_view = factor_of(0);
  const double narrow_page = factor_of(1);
  const double wide_page = factor_of(2);

  // the narrow page is scaled down less than the wide one
  EXPECT_GT(narrow_page, wide_page);
  // and the view holding both is fitted to the wide one
  EXPECT_DOUBLE_EQ(document_view, wide_page);
  // 400 / (612pt + 32px) and 400 / (1224pt + 32px), in css pixels
  EXPECT_NEAR(narrow_page, 400.0 / (612 * 96.0 / 72 + 32), 1e-6);
  EXPECT_NEAR(wide_page, 400.0 / (1224 * 96.0 / 72 + 32), 1e-6);
}

// An image overflowed its frame the same way a page did. Css alone fits it —
// it has no layout width to preserve — and the reader's zoom rides on top.
TEST(html, an_image_fits_the_viewport) {
  const auto logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  const DecodedFile file =
      open(TestData::test_file_path("odr-public/png/tango-example-icons.png"),
           {}, logger);

  const auto render = [&](const HtmlConfig &config) {
    std::ostringstream out;
    html::translate(file, config).list_views().at(0).write_html(out);
    return std::move(out).str();
  };

  EXPECT_NE(render(HtmlConfig()).find("img{max-width:calc(100% *"),
            std::string::npos);

  HtmlConfig actual_size;
  actual_size.viewport_mode = HtmlViewportMode::actual_size;
  EXPECT_EQ(render(actual_size).find("img{max-width:"), std::string::npos);
}

// A page whose `<img>` no browser decodes is blank with nothing to report, so
// the table declares none and `translate` holds to it.
TEST(html, an_image_no_browser_decodes_is_not_translated) {
  const auto logger = Logger::create_stdio("odr-test", LogLevel::verbose);

  for (const FileType type :
       {FileType::jpeg_2000, FileType::photoshop_document,
        FileType::windows_metafile, FileType::enhanced_metafile}) {
    const FileTypeCapabilities capabilities = capabilities_by_file_type(type);
    EXPECT_TRUE(capabilities.open) << file_type_to_string(type);
    EXPECT_FALSE(capabilities.translate_html) << file_type_to_string(type);

    // nothing decodes the bytes, so any will do
    const DecodedFile file =
        open(File::from_memory("image bytes"), DecodeOptions::as(type), logger);
    ASSERT_TRUE(file.is_image_file()) << file_type_to_string(type);
    EXPECT_THROW(std::ignore = html::translate(file, HtmlConfig()),
                 UnsupportedFileType)
        << file_type_to_string(type);
  }
}

namespace {

std::string render_markdown(const std::string &markdown,
                            const HtmlConfig &config = HtmlConfig()) {
  const DecodedFile file =
      open(File::from_memory(markdown), DecodeOptions::as(FileType::markdown));
  std::ostringstream out;
  html::translate(file, config).list_views().at(0).write_html(out);
  return std::move(out).str();
}

HtmlConfig external_content_config() {
  HtmlConfig config;
  config.allow_external_content = true;
  return config;
}

/// A sheet of exactly @p rows by @p columns, with no trailing empty cells.
DecodedFile csv_file(const std::uint32_t rows, const std::uint32_t columns) {
  std::string csv;
  for (std::uint32_t row = 0; row < rows; ++row) {
    for (std::uint32_t column = 0; column < columns; ++column) {
      csv += (column == 0 ? "" : ",") + std::to_string(row * columns + column);
    }
    csv += "\n";
  }
  return open(File::from_memory(csv),
              DecodeOptions::as(FileType::comma_separated_values));
}

/// A flat ODF sheet holding @p rows, each a `table:table-row`, under the
/// `table:table-column`s in @p columns, and the further `table:table`s in
/// @p sheets. The one cell style, `ce1`, aligns a cell to the top, so every
/// cell that names it writes the same style block.
DecodedFile fods_file(const std::string &rows, const std::string &columns = "",
                      const std::string &sheets = "") {
  const std::string fods =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document)"
      R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
      R"( xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0")"
      R"( xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0")"
      R"( xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0")"
      R"( xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0")"
      R"( office:version="1.3")"
      R"( office:mimetype="application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:automatic-styles>)"
      R"(<style:style style:name="ce1" style:family="table-cell">)"
      R"(<style:table-cell-properties style:vertical-align="top"/>)"
      R"(</style:style>)"
      R"(<style:style style:name="co1" style:family="table-column">)"
      R"(<style:table-column-properties style:column-width="1in"/>)"
      R"(</style:style>)"
      R"(<style:style style:name="ce2" style:family="table-cell">)"
      R"(<style:table-cell-properties style:vertical-align="top")"
      R"( fo:wrap-option="wrap"/>)"
      R"(</style:style>)"
      R"(<style:style style:name="ro1" style:family="table-row">)"
      R"(<style:table-row-properties style:row-height="0.2in"/>)"
      R"(</style:style>)"
      R"(</office:automatic-styles>)"
      R"(<office:body><office:spreadsheet><table:table table:name="Sheet1">)" +
      columns + rows + R"(</table:table>)" + sheets +
      R"(</office:spreadsheet></office:body>)"
      R"(</office:document>)";
  return open(File::from_memory(fods),
              DecodeOptions::as(FileType::opendocument_spreadsheet));
}

/// A cell holding @p text, styled by `ce1`, or by `ce2` where it wraps.
std::string fods_cell(const std::string &text, const bool wraps = false) {
  return R"(<table:table-cell table:style-name=")" +
         std::string(wraps ? "ce2" : "ce1") +
         R"(" office:value-type="string"><text:p>)" + text +
         R"(</text:p></table:table-cell>)";
}

/// An empty cell, which the cell beside it may spill over.
std::string fods_blank() { return "<table:table-cell/>"; }

/// @p count columns of one inch, which is 96 css pixels. Without them a column
/// takes the width of its longest text, and nothing overflows it.
std::string fods_columns(const std::uint32_t count) {
  return R"(<table:table-column table:style-name="co1")"
         R"( table:number-columns-repeated=")" +
         std::to_string(count) + R"("/>)";
}

std::string fods_row(const std::string &cells) {
  return "<table:table-row>" + cells + "</table:table-row>";
}

// A search of a page that loaded reads a `<br>` as a space, so its index does.
TEST(html, a_search_index_takes_a_line_break_as_a_space) {
  std::string rows;
  for (std::uint32_t row = 0; row < 64 * 64 * 2; ++row) {
    rows += fods_row(fods_cell("alpha<text:line-break/>beta"));
  }
  HtmlConfig config;
  config.lazy_loading = true;
  const HtmlService service =
      html::translate(fods_file(rows), config, Logger::null());
  // writing the page tells which chunks are indexed
  for (const HtmlView &view : service.list_views()) {
    std::ostringstream page;
    view.write_html(page);
  }

  std::ostringstream index;
  service.write("sheet0-search/0.js", index);
  EXPECT_NE(index.str().find(R"(alpha beta\nalpha beta)"), std::string::npos);
  EXPECT_EQ(index.str().find("alphabeta"), std::string::npos);
}

/// How many times @p needle occurs in @p haystack, without overlap.
std::size_t count(const std::string &haystack, const std::string_view needle) {
  std::size_t result = 0;
  for (std::size_t at = haystack.find(needle); at != std::string::npos;
       at = haystack.find(needle, at + needle.size())) {
    ++result;
  }
  return result;
}

/// The scaffolding the mode needs is written only under this config.
HtmlConfig editing_config() {
  HtmlConfig config;
  config.editable = true;
  return config;
}

std::string render_sheet(const DecodedFile &file, const HtmlConfig &config) {
  std::ostringstream out;
  html::translate(file, config).list_views().at(0).write_html(out);
  return std::move(out).str();
}

const HtmlView &view_at(const HtmlService &service,
                        const std::string_view path) {
  const auto it =
      std::ranges::find_if(service.list_views(), [path](const HtmlView &view) {
        return view.path() == path;
      });
  if (it == service.list_views().end()) {
    throw std::runtime_error("missing HTML view: " + std::string(path));
  }
  return *it;
}

} // namespace

namespace {

/// The classes, the font faces and the ids of svg definitions that @p page
/// makes up, those that end in @p suffix only, without it.
std::set<std::string> generated_names(const std::string &page,
                                      const std::string &suffix) {
  std::set<std::string> result;
  for (const std::regex &pattern :
       {std::regex(R"re(\n(?:\.odr-document )?\.([a-z]+[0-9][0-9a-z_]*))re" +
                   suffix + "[.{]"),
        std::regex(R"re(\.(f[vn][0-9]+))re" + suffix + "[{:]"),
        std::regex(R"re(font-family:'(odr-[fs][0-9]+[0-9_]*))re" + suffix +
                   "'"),
        std::regex(R"re( id="((?:c|g|m|pat)[0-9]+_[0-9]+c?))re" + suffix +
                   "\"")}) {
    for (std::sregex_iterator it(page.begin(), page.end(), pattern), end;
         it != end; ++it) {
      result.insert((*it)[1]);
    }
  }
  return result;
}

} // namespace

TEST(html, a_name_suffix_ends_every_generated_name) {
  const auto check_file = [](const DecodedFile &file, const std::string &path,
                             HtmlConfig config) {
    const auto pages = [&](const std::string &suffix) {
      config.name_suffix = suffix;
      const HtmlService service = html::translate(file, config);
      std::vector<std::string> result;
      std::ostringstream first;
      service.write_html(service.list_views().at(0).path(), first);
      result.push_back(std::move(first).str());
      if (service.exists("pdf-pages/2.js")) {
        std::ostringstream second;
        service.write("pdf-pages/2.js", second);
        result.push_back(std::move(second).str());
      }
      return result;
    };
    const std::vector<std::string> plain = pages("");
    const std::vector<std::string> suffixed = pages("-qq");
    ASSERT_EQ(plain.size(), suffixed.size());
    for (std::size_t i = 0; i < plain.size(); ++i) {
      std::string without = suffixed[i];
      util::string::replace_all(without, "-qq", "");
      EXPECT_TRUE(without == plain[i]) << path << ' ' << i;

      const std::set<std::string> names = generated_names(plain[i], "");
      EXPECT_FALSE(names.empty()) << path << ' ' << i;
      EXPECT_EQ(names, generated_names(suffixed[i], "-qq")) << path << ' ' << i;
    }
  };

  const auto check = [&](const std::string &path, const HtmlConfig &config) {
    check_file(open(TestData::test_file_path(path), {}, Logger::null()), path,
               config);
  };

  // a tiling pattern, whose clip has an id of its own
  const std::string pattern =
      test::pdf::PdfFileBuilder()
          .object("<< /Type /Catalog /Pages 2 0 R >>")
          .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
          .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 99 99] "
                  "/Contents 4 0 R "
                  "/Resources << /Pattern << /P 5 0 R >> >> >>")
          .stream_object("", "/Pattern cs /P scn 0 0 90 90 re f")
          .stream_object("/PatternType 1 /PaintType 1 /TilingType 1 "
                         "/BBox [0 0 9 9] /XStep 9 /YStep 9 /Resources << >>",
                         "1 0 0 rg 0 0 5 5 re f")
          .trailer("/Root 1 0 R")
          .build_classic();
  const DecodedFile pattern_file = open(File::from_memory(pattern));
  std::ostringstream pattern_page;
  html::translate(pattern_file, {}).list_views().at(0).write_html(pattern_page);
  EXPECT_NE(pattern_page.str().find("url(#pat1_1c)"), std::string::npos);
  check_file(pattern_file, "pattern", {});

  check("odr-public/ods/Senza nome 1.ods", {});
  for (const PdfTextMode mode :
       {PdfTextMode::dual_layer, PdfTextMode::single_layer}) {
    HtmlConfig config;
    config.pdf_text_mode = mode;
    check("odr-public/pdf/style-various-1.pdf", config);
    check("odr-public/pdf/opendocument-app-website.pdf", config);
  }
  HtmlConfig lazy;
  lazy.lazy_loading = true;
  check("odr-public/pdf/opendocument-app-website.pdf", lazy);
}

TEST(html, a_fragment_has_its_styles_and_no_scripts) {
  const auto render = [](const std::string &path, const HtmlConfig &config) {
    const HtmlService service = html::translate(
        open(TestData::test_file_path(path), {}, Logger::null()), config);
    std::ostringstream out;
    HtmlResources resources =
        service.write_html(service.list_views().at(0).path(), out);
    return std::pair(std::move(out).str(), std::move(resources));
  };

  for (const std::string path :
       {"odr-public/odt/style-various-1.odt", "odr-public/ods/Senza nome 1.ods",
        "odr-public/odp/style-various-1.odp",
        "odr-public/pdf/style-various-1.pdf", "odr-public/txt/lorem ipsum.txt",
        "odr-public/png/tango-example-icons.png"}) {
    HtmlConfig config;
    config.fragment = true;
    config.name_suffix = "-qq";
    config.editable = true;
    config.color_scheme = HtmlColorScheme::system;
    config.host_origin = "https://example.org";
    config.embed_shipped_resources = false;
    const auto [html, resources] = render(path, config);

    EXPECT_TRUE(html.starts_with(R"(<div class="odr-fragment")")) << path;
    EXPECT_TRUE(html.ends_with("</div>")) << path;
    EXPECT_NE(html.find(R"(<div class="odr-document odr-document-qq)"),
              std::string::npos)
        << path;
    for (const std::string_view none :
         {"<html", "<head", "<body", "<meta", "<title", "<link", "<!DOCTYPE",
          ".odr-document{", ".odr-document ", "window.odr"}) {
      EXPECT_EQ(html.find(none), std::string::npos) << path << ' ' << none;
    }
    EXPECT_NE(html.find(".odr-document-qq"), std::string::npos) << path;

    std::vector<std::string> scripts;
    for (const auto &[resource, location] : resources) {
      EXPECT_FALSE(resource.is_shipped() &&
                   resource.type() == HtmlResourceType::css)
          << path;
      if (resource.type() == HtmlResourceType::js) {
        scripts.push_back(resource.name());
      }
    }
    // the order in which a page loads them
    config.fragment = false;
    config.host_origin.clear();
    const std::string page = render(path, config).first;
    std::vector<std::string> loaded;
    const std::regex script(R"re(<script[^>]* src="[^"]*?([\w-]+\.js)")re");
    for (std::sregex_iterator it(page.begin(), page.end(), script), end;
         it != end; ++it) {
      loaded.push_back((*it)[1]);
    }
    EXPECT_EQ(scripts, loaded) << path;
  }
}

// The names of a fragment's files are the same for every file of a kind, so its
// host has a say in where the page finds them.
TEST(html, a_fragment_loads_from_where_the_locator_says) {
  std::string text;
  std::string csv;
  for (std::uint32_t line = 0; line < 5000; ++line) {
    text += "line\n";
    csv += "a,b\n";
  }
  const std::vector<std::pair<DecodedFile, std::string>> files{
      {open(File::from_memory(text), DecodeOptions::as(FileType::text_file)),
       "text-chunks/2.js"},
      {open(File::from_memory(csv), DecodeOptions::as_csv({})),
       "sheet0-chunks/2.js"},
      {open(TestData::test_file_path(
                "odr-public/pdf/opendocument-app-website.pdf"),
            {}, Logger::null()),
       "pdf-pages/2.js"}};
  const auto count = [](const std::string &in, const std::string &what) {
    std::size_t result = 0;
    for (std::size_t at = in.find(what); at != std::string::npos;
         at = in.find(what, at + 1)) {
      ++result;
    }
    return result;
  };
  for (const auto &[file, script] : files) {
    HtmlConfig config;
    config.fragment = true;
    config.name_suffix = "-qq";
    config.lazy_loading = true;
    config.resource_locator =
        [](const HtmlResource &resource,
           const HtmlConfig &options) -> HtmlResourceLocation {
      return resource.is_shipped()
                 ? html::standard_resource_locator()(resource, options)
                 : "/a?x=1&f=" + resource.path();
    };
    const HtmlService service = html::translate(file, config, Logger::null());
    std::ostringstream out;
    const HtmlResources resources = service.list_views().at(0).write_html(out);
    const std::string page = std::move(out).str();
    const std::string source = R"(data-odr-chunk-src=")";
    EXPECT_GT(count(page, source), 1u) << script;
    EXPECT_EQ(count(page, source), count(page, source + "/a?x=1&amp;f="))
        << script;
    const std::string index = R"(data-odr-chunk-text=")";
    EXPECT_GT(count(page, index), 0u) << script;
    EXPECT_EQ(count(page, index), count(page, index + "/a?x=1&amp;f="))
        << script;
    EXPECT_EQ(page.find("url(pdf-fonts/"), std::string::npos);

    std::size_t loaded = 0;
    for (const auto &[resource, location] : resources) {
      if (resource.is_shipped()) {
        continue;
      }
      ++loaded;
      ASSERT_EQ(location, "/a?x=1&f=" + resource.path());
      EXPECT_TRUE(service.exists(*location)) << *location;
      EXPECT_EQ(service.mimetype(*location), resource.mime_type());
    }
    EXPECT_GT(loaded, 2u) << script;
    std::ostringstream served;
    service.write("/a?x=1&f=" + script, served);
    EXPECT_TRUE(served.str().starts_with("odr.chunks.fill(")) << script;
    EXPECT_EQ(served.str().find("url(pdf-fonts/"), std::string::npos);

    // where the host has no say, and in a page of its own
    config.resource_locator = html::standard_resource_locator();
    std::ostringstream beside;
    html::translate(file, config, Logger::null())
        .list_views()
        .at(0)
        .write_html(beside);
    EXPECT_NE(beside.str().find(source + script), std::string::npos) << script;
  }
}

TEST(html, a_fragment_states_the_text_styles_of_its_root) {
  const auto render = [](const std::string &name, const FileType type,
                         const bool fragment) {
    HtmlConfig config;
    config.fragment = fragment;
    config.name_suffix = "-qq";
    std::ostringstream out;
    html::translate(open(File::from_memory(name), DecodeOptions::as(type)),
                    config, Logger::null())
        .list_views()
        .at(0)
        .write_html(out);
    return std::move(out).str();
  };
  for (const FileType type : {FileType::text_file, FileType::markdown,
                              FileType::comma_separated_values}) {
    const std::string html = render("a,b\nc,d\n", type, true);
    const std::size_t root =
        html.find(".odr-document-qq{color-scheme:light;color:initial;");
    EXPECT_NE(root, std::string::npos);
    // ahead of the rules of the view
    EXPECT_LT(root, html.find("margin:0"));
    EXPECT_EQ(render("a,b\nc,d\n", type, false).find("font:initial"),
              std::string::npos);
  }
}

TEST(html, a_fragment_leaves_the_paper_to_its_host) {
  for (const FileType type :
       {FileType::opendocument_text, FileType::opendocument_presentation}) {
    HtmlConfig config;
    config.text_document_margin = true;
    const auto render = [&] {
      std::ostringstream out;
      html::translate(create_document(type), config)
          .list_views()
          .at(0)
          .write_html(out);
      return std::move(out).str();
    };
    EXPECT_NE(render().find("@page"), std::string::npos);
    config.fragment = true;
    EXPECT_EQ(render().find("@page"), std::string::npos);
  }
}

// Beside a presentation, whose script shows whatever has slides.
TEST(html, a_fragment_of_a_drawing_says_so) {
  const DecodedFile file =
      open(TestData::test_file_path("odr-public/odg/sample.odg"), {},
           Logger::null());
  HtmlConfig config;
  for (const bool fragment : {false, true}) {
    config.fragment = fragment;
    std::ostringstream out;
    html::translate(file, config).list_views().at(0).write_html(out);
    EXPECT_EQ(out.str().find("data-odr-drawing") != std::string::npos,
              fragment);
  }
}

TEST(html, a_name_suffix_is_part_of_a_name) {
  for (const std::string suffix : {"-a{}", "a", "1"}) {
    HtmlConfig config;
    config.name_suffix = suffix;
    EXPECT_THROW(std::ignore = html::translate(
                     create_document(FileType::opendocument_text), config),
                 std::invalid_argument)
        << suffix;
  }
}

// #737. The entity forms are resolved before the href is stored, so the filter
// has to run after that resolution.
TEST(html, a_link_the_page_must_not_navigate_to_loses_its_href) {
  for (const std::string_view target :
       {"javascript:alert(document.cookie)", "&#106;avascript:alert(1)",
        "&#x6a;avascript:alert(1)", "JAVASCRIPT:alert(1)",
        "data:text/html,<script>alert(1)</script>", "vbscript:msgbox(1)",
        "file:///etc/passwd"}) {
    const std::string page =
        render_markdown("[click me](" + std::string(target) + ")\n");

    EXPECT_NE(page.find("<a><x-s>click me</x-s></a>"), std::string::npos)
        << target;
    EXPECT_EQ(page.find("alert"), std::string::npos) << target;
    EXPECT_EQ(page.find("msgbox"), std::string::npos) << target;
    EXPECT_EQ(page.find("passwd"), std::string::npos) << target;
  }
}

// #730
TEST(html, a_link_that_is_navigable_keeps_its_href) {
  const std::string away = R"( target="_blank" rel="noopener noreferrer")";

  EXPECT_NE(render_markdown("[a](https://x.example/?u=1&amp;v=2)\n")
                .find(R"(<a href="https://x.example/?u=1&amp;v=2")" + away +
                      "><x-s>a</x-s></a>"),
            std::string::npos);
  EXPECT_NE(render_markdown("[a](mailto:someone@x.example)\n")
                .find(R"(<a href="mailto:someone@x.example")" + away +
                      "><x-s>a</x-s></a>"),
            std::string::npos);

  EXPECT_NE(render_markdown("[a](#bookmark)\n")
                .find(R"(<a href="#bookmark"><x-s>a</x-s></a>)"),
            std::string::npos);
}

TEST(html, a_relative_link_keeps_its_href_only_with_external_content) {
  for (const std::string_view target : {"other.html", "a/b.html"}) {
    const std::string markdown = "[a](" + std::string(target) + ")\n";
    EXPECT_NE(render_markdown(markdown).find("<a><x-s>a</x-s></a>"),
              std::string::npos)
        << target;

    const std::string page =
        render_markdown(markdown, external_content_config());
    EXPECT_NE(page.find(R"(<a href=")" + std::string(target) +
                        R"("><x-s>a</x-s></a>)"),
              std::string::npos)
        << target;
    EXPECT_EQ(page.find("_blank"), std::string::npos) << target;
  }
}

/// A text document with one frame that shows the image at @p source.
std::string render_image_odt(const std::string &source,
                             const HtmlConfig &config = HtmlConfig()) {
  const std::string fodt =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document)"
      R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
      R"( xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0")"
      R"( xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0")"
      R"( xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0")"
      R"( xmlns:xlink="http://www.w3.org/1999/xlink")"
      R"( office:version="1.3")"
      R"( office:mimetype="application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text><text:p>)"
      R"(<draw:frame svg:width="1in" svg:height="1in"><draw:image xlink:href=")" +
      source +
      R"("/></draw:frame></text:p></office:text></office:body></office:document>)";
  std::ostringstream out;
  html::translate(open(File::from_memory(fodt),
                       DecodeOptions::as(FileType::opendocument_text)),
                  config)
      .list_views()
      .at(0)
      .write_html(out);
  return std::move(out).str();
}

// A comment shows as a marker; its text, in the popover, is not editable yet
// and stays out of the text it marks.
TEST(html, a_comment_is_a_marker_with_its_text_beside_it) {
  const std::string fodt =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document)"
      R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
      R"( xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0")"
      R"( xmlns:dc="http://purl.org/dc/elements/1.1/")"
      R"( office:version="1.3")"
      R"( office:mimetype="application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text><text:p>a<office:annotation>)"
      R"(<dc:creator>Ann &amp; Bo</dc:creator>)"
      R"(<dc:date>2024-05-01T09:30:00</dc:date><text:p>note</text:p>)"
      R"(</office:annotation>b</text:p></office:text></office:body>)"
      R"(</office:document>)";
  HtmlConfig config;
  config.editable = true;
  std::ostringstream out;
  html::translate(open(File::from_memory(fodt),
                       DecodeOptions::as(FileType::opendocument_text)),
                  config)
      .list_views()
      .at(0)
      .write_html(out);
  const std::string html = std::move(out).str();
  const std::size_t marker = html.find("<x-annotation");
  const std::size_t end = html.find("</x-annotation>");
  ASSERT_NE(marker, std::string::npos);
  ASSERT_NE(end, std::string::npos);
  const std::size_t open = html.find('>', marker) + 1;
  const std::string tag = html.substr(marker, open - marker);
  const std::string inside = html.substr(open, end - open);
  EXPECT_NE(tag.find("data-odr-id"), std::string::npos);
  EXPECT_NE(inside.find("Ann &amp; Bo, 2024-05-01 09:30"), std::string::npos);
  EXPECT_NE(inside.find("note"), std::string::npos);
  EXPECT_NE(inside.find(R"(<aside contenteditable="true">)"),
            std::string::npos);
  EXPECT_NE(inside.find(R"(<x-s data-odr-id=)"), std::string::npos);
}

// The page still lists the resources of the rows that load later, so
// `bring_offline` writes them.
TEST(html, a_sheet_lists_the_images_of_a_chunk_that_loads_later) {
  std::string rows;
  for (std::uint32_t row = 0; row < 300; ++row) {
    rows += fods_row(
        row == 280 ? R"(<table:table-cell><text:p><draw:frame svg:width="1in")"
                     R"( svg:height="1in"><draw:image)"
                     R"( xlink:href="https://x.example/a.png"/></draw:frame>)"
                     R"(</text:p></table:table-cell>)"
                   : fods_cell("x"));
  }
  HtmlConfig config = external_content_config();
  config.lazy_loading = true;
  const HtmlService service =
      html::translate(fods_file(rows), config, Logger::null());
  std::ostringstream page;
  const HtmlResources resources =
      service.write_html(service.list_views().at(0).path(), page);

  ASSERT_EQ(page.str().find("a.png"), std::string::npos);
  EXPECT_TRUE(std::ranges::any_of(resources, [](const auto &resource) {
    return resource.second == "https://x.example/a.png";
  }));
}

TEST(html, an_image_has_an_empty_alt_until_it_fails_to_load) {
  const std::string page =
      render_image_odt("https://x.example/a.png", external_content_config());
  EXPECT_NE(page.find(R"(alt="")"), std::string::npos);
  EXPECT_NE(
      page.find(
          R"(onerror="if(!this.alt)this.alt='Error: image not found or unsupported'")"),
      std::string::npos);
}

TEST(html, an_external_image_loads_only_with_external_content) {
  for (const std::string source :
       {"https://x.example/a.png", "a.png", "file:///etc/passwd"}) {
    const std::string page = render_image_odt(source);
    EXPECT_EQ(page.find(source), std::string::npos) << source;
    EXPECT_NE(page.find(R"(alt="external image not loaded")"),
              std::string::npos)
        << source;
  }

  EXPECT_NE(
      render_image_odt("https://x.example/a.png", external_content_config())
          .find(R"(src="https://x.example/a.png")"),
      std::string::npos);
  EXPECT_EQ(render_image_odt("file:///etc/passwd", external_content_config())
                .find("passwd"),
            std::string::npos);
}

TEST(html, an_image_data_url_always_loads) {
  EXPECT_NE(render_image_odt("data:image/png;base64,AAAA")
                .find(R"(src="data:image/png;base64,AAAA")"),
            std::string::npos);
}

// #730
TEST(html, no_view_declares_a_document_wide_link_target) {
  const auto render = [](const DecodedFile &file) {
    std::ostringstream out;
    html::translate(file, HtmlConfig()).list_views().at(0).write_html(out);
    return std::move(out).str();
  };

  const std::array views{
      render(open(File::from_memory("a,b\n1,2\n"),
                  DecodeOptions::as(FileType::comma_separated_values))),
      render(open(File::from_memory("<a><b>c</b></a>"),
                  DecodeOptions::as(FileType::xml))),
      render(open(File::from_memory("plain text"),
                  DecodeOptions::as(FileType::text_file))),
      render(open(File::from_memory("[a](https://x.example)\n"),
                  DecodeOptions::as(FileType::markdown))),
  };

  for (const std::string &view : views) {
    EXPECT_EQ(view.find("<base"), std::string::npos);
  }
}

// #740: a sheet that ran into a limit used to end without saying so.
TEST(html, a_sheet_written_in_full_reports_no_cut) {
  HtmlConfig config;
  config.spreadsheet_limit = TableDimensions(100, 100);
  config.spreadsheet_cell_limit = 10000;

  const HtmlService service = html::translate(csv_file(4, 5), config);

  EXPECT_FALSE(view_at(service, "sheet0.html").sheet_cut().has_value());
  EXPECT_FALSE(view_at(service, "document.html").sheet_cut().has_value());
}

TEST(html, a_sheet_cut_by_the_rectangle_reports_what_it_left_out) {
  HtmlConfig config;
  config.spreadsheet_limit = TableDimensions(3, 4);
  config.spreadsheet_cell_limit = std::nullopt;

  const HtmlService service = html::translate(csv_file(10, 6), config);

  const std::optional<HtmlSheetCut> &cut =
      view_at(service, "sheet0.html").sheet_cut();
  ASSERT_TRUE(cut.has_value());
  EXPECT_EQ(cut->content.rows, 10);
  EXPECT_EQ(cut->content.columns, 6);
  EXPECT_EQ(cut->rendered.rows, 3);
  EXPECT_EQ(cut->rendered.columns, 4);
}

TEST(html, an_editable_cut_sheet_states_its_whole_extent) {
  HtmlConfig config;
  config.spreadsheet_limit = TableDimensions(3, 4);
  config.spreadsheet_cell_limit = std::nullopt;

  const auto page = [&config](const DecodedFile &file) {
    std::ostringstream out;
    view_at(html::translate(file, config), "sheet0.html").write_html(out);
    return std::move(out).str();
  };

  // the grid stops at a cut edge, so a read-only page states the cut for it
  EXPECT_NE(page(csv_file(10, 6)).find(R"(data-odr-cut="6,10")"),
            std::string::npos);
  config.spreadsheet_grid = false;
  EXPECT_EQ(page(csv_file(10, 6)).find(R"(data-odr-cut=")"), std::string::npos);
  config.editable = true;
  EXPECT_NE(page(csv_file(10, 6)).find(R"(data-odr-cut="6,10")"),
            std::string::npos);
  EXPECT_EQ(page(csv_file(3, 4)).find(R"(data-odr-cut=")"), std::string::npos);
}

// `spreadsheet-editing.md` decision 13: what the page draws the empty grid
// from.
TEST(html, a_sheet_states_what_its_grid_is_drawn_from) {
  HtmlConfig config;
  const auto page = [&config](const DecodedFile &file) {
    std::ostringstream out;
    view_at(html::translate(file, config), "sheet0.html").write_html(out);
    return std::move(out).str();
  };

  const std::string csv = page(csv_file(3, 4));
  EXPECT_NE(csv.find(R"(data-odr-sheet-extent="4,3")"), std::string::npos);
  EXPECT_NE(csv.find(R"(data-odr-sheet-max="16384,1048576")"),
            std::string::npos);
  EXPECT_NE(csv.find(R"(data-odr-sheet-default-size="64,20")"),
            std::string::npos);

  const std::string ods = page(
      open(TestData::test_file_path("odr-public/ods/file_example_ODS_10.ods")));
  // the format's, not the 1024 columns the file states
  EXPECT_NE(ods.find(R"(data-odr-sheet-max="16384,1048576")"),
            std::string::npos);
  // the size of the columns and rows the file declares past its content
  EXPECT_NE(ods.find(R"(data-odr-sheet-default-size="85.34,19.54")"),
            std::string::npos);

  // a file that states only its used range has the same grid, at the
  // application's size
  const std::string used_range = page(fods_file(
      fods_row(R"(<table:table-cell><text:p>a</text:p></table:table-cell>)")));
  EXPECT_NE(used_range.find(R"(data-odr-sheet-extent="1,1")"),
            std::string::npos);
  EXPECT_NE(used_range.find(R"(data-odr-sheet-max="16384,1048576")"),
            std::string::npos);
  EXPECT_NE(used_range.find(R"(data-odr-sheet-default-size="85.42,17.01")"),
            std::string::npos);

  config.spreadsheet_grid = false;
  EXPECT_EQ(page(csv_file(3, 4)).find(R"(data-odr-sheet-max=")"),
            std::string::npos);
}

TEST(html, a_page_states_the_language_of_its_document) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document)"
      R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
      R"( xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0")"
      R"( xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0")"
      R"( xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0")"
      R"( office:mimetype="application/vnd.oasis.opendocument.text">)"
      R"(<office:styles><style:default-style style:family="paragraph">)"
      R"(<style:text-properties fo:language="de" fo:country="DE"/>)"
      R"(</style:default-style></office:styles>)"
      R"(<office:body><office:text><text:p>a</text:p></office:text>)"
      R"(</office:body></office:document>)";

  const auto render = [](const std::string &document) {
    std::ostringstream out;
    html::translate(open(File::from_memory(document)), HtmlConfig())
        .list_views()
        .at(0)
        .write_html(out);
    return out.str();
  };
  EXPECT_NE(render(source).find(R"( lang="de-DE")"), std::string::npos);

  std::string none = source;
  none.replace(none.find(R"(fo:language="de")"), 16, R"(fo:language="zxx")");
  EXPECT_EQ(render(none).find(R"( lang=")"), std::string::npos);
}

TEST(html, an_editable_sheet_states_its_locale) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document)"
      R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
      R"( xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0")"
      R"( xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0")"
      R"( xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0")"
      R"( office:mimetype="application/vnd.oasis.opendocument.spreadsheet">)"
      R"(<office:styles><style:default-style style:family="table-cell">)"
      R"(<style:text-properties fo:language="de" fo:country="DE"/>)"
      R"(</style:default-style></office:styles>)"
      R"(<office:body><office:spreadsheet><table:table table:name="s">)"
      R"(<table:table-row><table:table-cell/></table:table-row>)"
      R"(</table:table></office:spreadsheet></office:body></office:document>)";

  const DecodedFile file = open(File::from_memory(source));
  EXPECT_NE(
      render_sheet(file, editing_config()).find(R"(data-odr-locale="de-DE")"),
      std::string::npos);
  EXPECT_EQ(render_sheet(file, HtmlConfig()).find(R"(data-odr-locale=")"),
            std::string::npos);
  std::string malformed = source;
  const std::string language = R"(fo:language="de")";
  malformed.replace(malformed.find(language), language.size(),
                    R"(fo:language="de&amp;&quot; data-injected=&quot;yes")");
  const std::string page =
      render_sheet(open(File::from_memory(malformed)), editing_config());
  EXPECT_NE(
      page.find(
          R"(data-odr-locale="de&amp;&quot; data-injected=&quot;yes-DE")"),
      std::string::npos);
  EXPECT_EQ(page.find(R"( data-injected="yes)"), std::string::npos);
}

TEST(html, a_formatted_number_states_its_value) {
  const DecodedFile file = fods_file(fods_row(
      R"(<table:table-cell office:value-type="float" office:value="1234.5">)"
      R"(<text:p>1.234,50 €</text:p></table:table-cell>)"
      R"(<table:table-cell office:value-type="float" office:value="7">)"
      R"(<text:p>7</text:p></table:table-cell>)"
      R"(<table:table-cell office:value-type="float" office:value="0.6666666666666666">)"
      R"(<text:p/></table:table-cell>)"));
  const std::string page = render_sheet(file, editing_config());

  EXPECT_NE(page.find(R"(data-odr-value="1234.5")"), std::string::npos);
  EXPECT_EQ(page.find(R"(data-odr-value="7")"), std::string::npos);
  EXPECT_NE(page.find(R"(data-odr-value="0.6666666666666666")"),
            std::string::npos);
  EXPECT_NE(render_sheet(file, HtmlConfig()).find(R"(data-odr-value="1234.5")"),
            std::string::npos);
}

TEST(html, a_date_and_a_time_state_their_value) {
  const DecodedFile file = fods_file(
      fods_row(R"(<table:table-cell office:value-type="date")"
               R"( office:date-value="2025-01-01"><text:p>01.01.2025</text:p>)"
               R"(</table:table-cell>)"
               R"(<table:table-cell office:value-type="time")"
               R"( office:time-value="PT18H00M00S"><text:p>18:00</text:p>)"
               R"(</table:table-cell>)"));

  // the editor opens on it, and a sort orders by it
  for (const HtmlConfig &config : {editing_config(), HtmlConfig()}) {
    const std::string page = render_sheet(file, config);
    EXPECT_NE(page.find(R"(class="odr-value-type-date)"), std::string::npos);
    EXPECT_NE(page.find(R"(data-odr-value="45658")"), std::string::npos);
    EXPECT_NE(page.find(R"(class="odr-value-type-time)"), std::string::npos);
    EXPECT_NE(page.find(R"(data-odr-value="0.75")"), std::string::npos);
  }
}

TEST(html, an_editable_csv_states_that_it_takes_no_style) {
  HtmlConfig config;
  config.editable = true;
  std::ostringstream out;
  view_at(html::translate(csv_file(2, 2), config), "sheet0.html")
      .write_html(out);

  EXPECT_NE(out.str().find(R"(data-odr-editable="true")"), std::string::npos);
  EXPECT_NE(out.str().find(R"(data-odr-sheet-styles="false")"),
            std::string::npos);
}

TEST(html, an_editable_page_states_what_an_automatic_colour_shows) {
  HtmlConfig config;
  config.editable = true;
  const auto body_of = [&](const FileType type) {
    std::ostringstream out;
    const HtmlService service = html::translate(create_document(type), config);
    service.list_views().front().write_html(out);
    return out.str();
  };

  EXPECT_NE(body_of(FileType::opendocument_text)
                .find(R"(data-odr-automatic-color="link")"),
            std::string::npos);
  EXPECT_NE(body_of(FileType::office_open_xml_workbook)
                .find(R"(data-odr-automatic-color="none")"),
            std::string::npos);
  EXPECT_NE(body_of(FileType::office_open_xml_document)
                .find(R"(data-odr-automatic-color="link")"),
            std::string::npos);
}

TEST(html, an_editable_odt_states_the_layout_of_a_new_table) {
  HtmlConfig config;
  config.editable = true;
  const auto states_fixed = [&](const FileType type) {
    std::ostringstream out;
    const HtmlService service = html::translate(create_document(type), config);
    service.list_views().front().write_html(out);
    return out.str().find(R"(data-odr-table-layout="fixed")") !=
           std::string::npos;
  };

  EXPECT_TRUE(states_fixed(FileType::opendocument_text));
  EXPECT_FALSE(states_fixed(FileType::office_open_xml_document));
}

// The rows a sheet keeps follow how wide it turns out to be.
TEST(html, the_cell_budget_bounds_columns_and_rows) {
  HtmlConfig config;
  config.spreadsheet_limit = TableDimensions(1000, 1000);
  config.spreadsheet_cell_limit = 60;

  const auto rendered = [&config](const std::uint32_t rows,
                                  const std::uint32_t columns) {
    const HtmlService service =
        html::translate(csv_file(rows, columns), config);
    const std::optional<HtmlSheetCut> &cut =
        view_at(service, "sheet0.html").sheet_cut();
    return cut.has_value() ? cut->rendered : TableDimensions(rows, columns);
  };

  // 3 wide: 20 rows fit the budget, and 30 do not
  EXPECT_EQ(rendered(20, 3).rows, 20);
  EXPECT_EQ(rendered(30, 3).rows, 20);
  // 6 wide: the same budget is half the rows
  EXPECT_EQ(rendered(30, 6).rows, 10);
  // the rectangle still caps a sheet the budget would let through
  config.spreadsheet_limit = TableDimensions(5, 1000);
  EXPECT_EQ(rendered(30, 3).rows, 5);
  config.spreadsheet_limit.reset();
  EXPECT_EQ(rendered(2, 80).columns, 60);
  EXPECT_EQ(rendered(2, 80).rows, 1);
  config.spreadsheet_cell_limit = 0;
  EXPECT_EQ(rendered(2, 80).columns, 1);
  EXPECT_EQ(rendered(2, 80).rows, 1);
}

// #822: an inline `style` is the one shape a browser cannot share across the
// cells of a sheet.
TEST(html, a_sheet_defines_a_repeated_style_once_and_names_it) {
  const std::string page =
      render_sheet(fods_file(fods_row(fods_cell("one") + fods_cell("two") +
                                      fods_cell("three"))),
                   HtmlConfig());

  // Named three times: the class stands in for an inline style, which outranks
  // every rule the sheet stylesheets carry. `c0` and `c1` are the widths the
  // columns get from their text, and the last cell spills where the two before
  // it are cut.
  EXPECT_NE(
      page.find(".c2.c2.c2{vertical-align:top;max-width:0;white-space:nowrap;"
                "overflow:hidden}"),
      std::string::npos);
  EXPECT_EQ(count(page, R"(<td class="c2">)"), 2);
}

// #822: a block is named the first time it is written, because the view is
// walked once — nothing knows yet that this one will not be written again.
TEST(html, a_sheet_names_a_style_it_writes_only_once_too) {
  const std::string page =
      render_sheet(fods_file(fods_row(fods_cell("one"))), HtmlConfig());

  EXPECT_NE(
      page.find(".c1.c1.c1{vertical-align:top;max-width:0;white-space:nowrap}"),
      std::string::npos);
  EXPECT_EQ(page.find(R"(<td style=")"), std::string::npos);
}

// #822: `td > x-p > x-s > text` is four nodes per cell before any content.
TEST(html, a_cell_holding_one_plain_string_writes_no_box_of_its_own) {
  const std::string page =
      render_sheet(fods_file(fods_row(fods_cell("one"))), HtmlConfig());

  EXPECT_NE(page.find(">one</td>"), std::string::npos);
  EXPECT_EQ(page.find("<x-s"), std::string::npos);
  EXPECT_EQ(page.find("<x-p"), std::string::npos);
}

// The sheet editor reads a cell's text back, so the page holds it as the file
// does, and a cell preserves its white space.
TEST(html, a_cell_holds_its_spaces_as_is) {
  const std::string page = render_sheet(
      fods_file(fods_row(fods_cell(R"(a<text:s text:c="2"/>b<text:s/>)"))),
      editing_config());

  EXPECT_NE(page.find(">a  b </td>"), std::string::npos);
}

// Anything indented into a cell would show.
TEST(html, a_cell_of_several_paragraphs_is_not_indented) {
  HtmlConfig config = editing_config();
  config.format_html = true;
  const std::string page = render_sheet(
      fods_file(fods_row(fods_cell("one</text:p><text:p>two"))), config);

  const std::size_t begin = page.find("<td");
  ASSERT_NE(begin, std::string::npos);
  const std::size_t end = page.find("</td>", begin);
  ASSERT_NE(end, std::string::npos);
  EXPECT_EQ(page.find('\n', begin), page.find('\n', end));
}

// A sheet's editing is an overlay, so no run of it says so in the markup.
TEST(html, an_editable_sheet_writes_no_contenteditable) {
  const std::string page =
      render_sheet(fods_file(fods_row(fods_cell("one") + fods_cell("two"))),
                   editing_config());

  EXPECT_EQ(page.find(R"(contenteditable="true")"), std::string::npos);
}

TEST(html, an_editable_sheet_carries_no_text_editor) {
  HtmlConfig config = editing_config();
  config.embed_shipped_resources = false;
  const std::string sheet =
      render_sheet(fods_file(fods_row(fods_cell("one"))), config);
  const std::string text = render("odr-public/odt/about.odt", config);

  EXPECT_EQ(sheet.find("document-editor.js"), std::string::npos);
  EXPECT_NE(sheet.find("sheet-editor.js"), std::string::npos);
  EXPECT_NE(text.find("document-editor.js"), std::string::npos);
}

// Which sheet an op names is a fact about the view, not about editing.
TEST(html, a_sheet_states_its_index_whatever_the_config) {
  const std::string page =
      render_sheet(fods_file(fods_row(fods_cell("one"))), HtmlConfig());

  EXPECT_NE(page.find(R"(data-odr-sheet="0")"), std::string::npos);
}

// Whether `enable()` may say yes, which the page cannot work out itself.
TEST(html, a_document_states_on_its_body_whether_it_can_be_edited) {
  const std::string page =
      render_sheet(fods_file(fods_row(fods_cell("one"))), editing_config());

  EXPECT_NE(page.find(R"(data-odr-editable="true")"), std::string::npos);
}

// The scope is host policy, so the page states it beside the editing state.
TEST(html, an_editable_render_states_its_editing_scope) {
  EXPECT_NE(
      render_odt(editing_config()).find(R"(data-odr-editing-scope="document")"),
      std::string::npos);

  HtmlConfig narrowed = editing_config();
  narrowed.editing_scope = HtmlEditingScope::paragraph;
  EXPECT_NE(render_odt(narrowed).find(R"(data-odr-editing-scope="paragraph")"),
            std::string::npos);
}

// The attribute, not the name: the script names it too.
TEST(html, a_read_only_render_states_no_editing_scope) {
  HtmlConfig config;
  config.editing_scope = HtmlEditingScope::paragraph;

  EXPECT_EQ(render_odt(config).find(R"(data-odr-editing-scope=")"),
            std::string::npos);
}

// The script reads it on load, so a host without one still words the prompt.
TEST(html, an_editable_render_states_its_frame_prompt) {
  EXPECT_EQ(render_odt(editing_config()).find(R"(data-odr-frame-prompt=")"),
            std::string::npos);

  HtmlConfig worded = editing_config();
  worded.editing_frame_prompt = R"(Tippen "hier" & <los>)";
  EXPECT_NE(
      render_odt(worded).find(
          R"(data-odr-frame-prompt="Tippen &quot;hier&quot; &amp; &lt;los&gt;")"),
      std::string::npos);

  HtmlConfig silent = editing_config();
  silent.editing_frame_prompt = "";
  EXPECT_NE(render_odt(silent).find(R"(data-odr-frame-prompt="")"),
            std::string::npos);
}

TEST(html, a_read_only_render_states_no_frame_prompt) {
  HtmlConfig config;
  config.editing_frame_prompt = "Tippen";

  EXPECT_EQ(render_odt(config).find(R"(data-odr-frame-prompt=")"),
            std::string::npos);
}

// A read-only render carries no state, no lock and no address.
TEST(html, a_read_only_render_writes_no_editing_scaffolding) {
  HtmlConfig config;
  config.embed_shipped_resources = false;
  const std::string page = render_sheet(
      fods_file(fods_row(
          R"xml(<table:table-cell table:formula="of:=SUM([.B1:.C1])")xml"
          R"( office:value-type="float" office:value="7">)"
          R"(<text:p>7</text:p></table:table-cell>)")),
      config);

  EXPECT_EQ(page.find(R"(data-odr-editable=")"), std::string::npos);
  EXPECT_EQ(page.find(R"(data-odr-lock=")"), std::string::npos);
  EXPECT_EQ(page.find(R"(data-odr-formula=")"), std::string::npos);
  EXPECT_EQ(page.find(R"(data-odr-reads=")"), std::string::npos);
  // The mode itself stays, so a host asks the page rather than tracking what
  // it rendered with.
  EXPECT_NE(page.find("editing.js\""), std::string::npos);
}

// The classes the scripts may take, which a host with its own bindings keeps.
TEST(html, a_document_states_the_key_classes_its_scripts_take) {
  const std::string page =
      render_sheet(fods_file(fods_row(fods_cell("one"))), HtmlConfig());

  EXPECT_NE(page.find(R"(data-odr-keyboard="navigation shortcuts")"),
            std::string::npos);
}

TEST(html, a_config_takes_the_key_classes_away) {
  HtmlConfig config;
  config.keyboard_navigation = false;
  config.keyboard_shortcuts = false;

  const std::string page =
      render_sheet(fods_file(fods_row(fods_cell("one"))), config);

  EXPECT_NE(page.find(R"(data-odr-keyboard="")"), std::string::npos);
}

TEST(html, a_config_takes_one_key_class_away) {
  HtmlConfig config;
  config.keyboard_navigation = false;

  const std::string page =
      render_sheet(fods_file(fods_row(fods_cell("one"))), config);

  EXPECT_NE(page.find(R"(data-odr-keyboard="shortcuts")"), std::string::npos);
}

// The attribute, not the name: the script names it too.
TEST(html, a_sheet_states_the_edit_gesture_only_where_the_config_sets_it) {
  const DecodedFile file = fods_file(fods_row(fods_cell("one")));
  EXPECT_EQ(render_sheet(file, editing_config())
                .find(R"(data-odr-sheet-edit-on-click=")"),
            std::string::npos);

  HtmlConfig config = editing_config();
  config.sheet_edit_on_click = false;
  EXPECT_NE(render_sheet(file, config)
                .find(R"(data-odr-sheet-edit-on-click="false")"),
            std::string::npos);

  config.sheet_edit_on_click = true;
  EXPECT_NE(
      render_sheet(file, config).find(R"(data-odr-sheet-edit-on-click="true")"),
      std::string::npos);
}

TEST(html, a_pdf_states_mark_on_selection_in_both_text_modes) {
  for (const PdfTextMode mode :
       {PdfTextMode::dual_layer, PdfTextMode::single_layer}) {
    HtmlConfig config;
    config.pdf_text_mode = mode;
    EXPECT_EQ(render("odr-public/pdf/style-various-1.pdf", config)
                  .find(R"(data-odr-annotation-mark-on-selection=")"),
              std::string::npos);

    config.pdf_annotation_mark_on_selection = true;
    EXPECT_NE(render("odr-public/pdf/style-various-1.pdf", config)
                  .find(R"(data-odr-annotation-mark-on-selection="true")"),
              std::string::npos);
  }
}

TEST(html, a_render_without_a_host_bridge_writes_none) {
  const std::string page = render_odt(HtmlConfig());
  EXPECT_EQ(page.find("odr.hostMessageHandler"), std::string::npos);
  EXPECT_EQ(page.find("odr.hostOrigin"), std::string::npos);
}

TEST(html, a_host_origin_alone_writes_the_host_bridge) {
  HtmlConfig config;
  config.host_origin = "https://example.org</script>";

  const std::string page = render_odt(config);
  EXPECT_NE(
      page.find(
          R"(window.odr.hostOrigin = "https://example.org\u003c/script>";)"),
      std::string::npos);
  EXPECT_EQ(page.find("window.odr.hostMessageHandler = "), std::string::npos);
}

TEST(html, the_host_bridge_comes_after_every_other_script) {
  HtmlConfig config;
  config.host_message_handler = "webkit.messageHandlers.reader.postMessage";

  for (const std::string path :
       {"odr-public/odt/about.odt", "odr-public/pdf/style-various-1.pdf",
        "odr-public/txt/lorem ipsum.txt"}) {
    const std::string page = render(path, config);
    const std::size_t at = page.find(
        R"(window.odr.hostMessageHandler = "webkit.messageHandlers.reader.postMessage";)");
    ASSERT_NE(at, std::string::npos) << path;
    EXPECT_EQ(page.find("<script", page.find("<script", at) + 1),
              std::string::npos)
        << path;
  }
}

TEST(html, a_host_message_handler_cannot_end_its_script) {
  HtmlConfig config;
  config.host_message_handler = "</script>";

  EXPECT_NE(render_odt(config).find(R"(= "\u003c/script>";)"),
            std::string::npos);
}

TEST(html, a_linked_host_bridge_is_served) {
  HtmlConfig config;
  config.embed_shipped_resources = false;
  config.host_message_handler = "reader.postMessage";

  for (const std::string path :
       {"odr-public/odt/about.odt", "odr-public/pdf/style-various-1.pdf",
        "odr-public/txt/lorem ipsum.txt"}) {
    const HtmlService service = html::translate(
        open(TestData::test_file_path(path), {}, Logger::null()), config);
    std::ostringstream out;
    const HtmlResources resources = service.list_views().at(0).write_html(out);

    const auto it = std::ranges::find_if(resources, [](const auto &entry) {
      return entry.first.name() == "host-bridge.js";
    });
    ASSERT_NE(it, resources.end()) << path;
    ASSERT_TRUE(it->second.has_value()) << path;
    EXPECT_TRUE(service.exists(*it->second)) << path;
  }
}

// Without the page module a formula cell is locked: overwriting it would
// leave its dependants stale.
TEST(html, a_formula_cell_states_its_lock_expression_and_dependencies) {
  const std::string page = render_sheet(
      fods_file(fods_row(
          R"xml(<table:table-cell table:formula="of:=SUM([.B1:.C1])")xml"
          R"( office:value-type="float" office:value="7">)"
          R"(<text:p>7</text:p></table:table-cell>)")),
      editing_config());

  // the emscripten glue of the module, which only a page that carries it holds
  if (page.find("readyPromiseResolve") != std::string::npos) {
    EXPECT_EQ(page.find(R"(data-odr-lock=)"), std::string::npos);
  } else {
    EXPECT_NE(page.find(R"(data-odr-lock="formula")"), std::string::npos);
    EXPECT_NE(page.find("odr-locked"), std::string::npos);
  }
  EXPECT_NE(page.find(R"xml(data-odr-formula="of:=SUM([.B1:.C1])")xml"),
            std::string::npos);
  EXPECT_NE(page.find(R"xml(data-odr-reads="0,1,2,0,0")xml"),
            std::string::npos);
}

// A formula typed into a formatted cell shows its result in the format.
TEST(html, an_editable_page_states_the_format_of_every_cell) {
  const DecodedFile file = open(
      File::from_memory(
          R"(<?xml version="1.0" encoding="UTF-8"?>)"
          R"(<office:document)"
          R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
          R"( xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0")"
          R"( xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0")"
          R"( xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0")"
          R"( xmlns:number="urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0")"
          R"( office:version="1.3")"
          R"( office:mimetype="application/vnd.oasis.opendocument.spreadsheet">)"
          R"(<office:automatic-styles>)"
          R"(<number:number-style style:name="N1">)"
          R"(<number:number number:decimal-places="2")"
          R"( number:min-integer-digits="1"/></number:number-style>)"
          R"(<style:style style:name="ce1" style:family="table-cell")"
          R"( style:data-style-name="N1"/>)"
          R"(</office:automatic-styles>)"
          R"(<office:body><office:spreadsheet><table:table table:name="S">)"
          R"(<table:table-row><table:table-cell table:style-name="ce1"/>)"
          R"(</table:table-row>)"
          R"(</table:table></office:spreadsheet></office:body>)"
          R"(</office:document>)"),
      DecodeOptions::as(FileType::opendocument_spreadsheet));

  EXPECT_NE(
      render_sheet(file, editing_config()).find(R"(data-odr-format="0.00")"),
      std::string::npos);
  EXPECT_EQ(render_sheet(file, HtmlConfig()).find("data-odr-format"),
            std::string::npos);
}

// The page computes an array formula's range, and edits no part of it.
TEST(html, an_array_formula_states_its_range_and_locks_it) {
  const DecodedFile file = fods_file(
      fods_row(R"(<table:table-cell office:value-type="float")"
               R"( office:value="1"><text:p>1</text:p></table:table-cell>)"
               R"xml(<table:table-cell table:formula="of:=[.A1:.A2]*2")xml"
               R"( table:number-matrix-columns-spanned="1")"
               R"( table:number-matrix-rows-spanned="2")"
               R"( office:value-type="float" office:value="2">)"
               R"(<text:p>2</text:p></table:table-cell>)") +
      fods_row(R"(<table:table-cell office:value-type="float")"
               R"( office:value="2"><text:p>2</text:p></table:table-cell>)"
               R"(<table:table-cell office:value-type="float")"
               R"( office:value="4"><text:p>4</text:p></table:table-cell>)"));

  const std::string page = render_sheet(file, editing_config());
  EXPECT_NE(page.find(R"(data-odr-array="1,2")"), std::string::npos);
  EXPECT_EQ(count(page, R"(data-odr-lock="array")"), 2u);
  EXPECT_EQ(render_sheet(file, HtmlConfig()).find("data-odr-array"),
            std::string::npos);
}

// A formula that reads a name computes in the page too.
TEST(html, an_editable_page_states_the_names_of_the_document) {
  const DecodedFile file = fods_file(
      fods_row(R"xml(<table:table-cell table:formula="of:=Total*2")xml"
               R"( office:value-type="float" office:value="2">)"
               R"(<text:p>2</text:p></table:table-cell>)"),
      "",
      R"(<table:named-expressions><table:named-range)"
      R"( table:name="Total" table:base-cell-address="$Sheet1.$A$1")"
      R"( table:cell-range-address="$Sheet1.$B$1"/>)"
      R"(</table:named-expressions>)");

  const std::string page = render_sheet(file, editing_config());
  EXPECT_NE(page.find(R"(data-odr-formula-names="[{&quot;expression&quot;:)"
                      R"(&quot;[$Sheet1.$B$1]&quot;,&quot;name&quot;:)"
                      R"(&quot;Total&quot;,&quot;sheet&quot;:null}]")"),
            std::string::npos);
  // the name is put in, so the formula reads B1 alone
  EXPECT_NE(page.find(R"(data-odr-reads="0,1,1,0,0")"), std::string::npos);
  EXPECT_EQ(render_sheet(file, HtmlConfig()).find("data-odr-formula-names"),
            std::string::npos);
}

// The page computes a formula cell with what the body and the cell state.
TEST(html, a_formula_page_states_what_its_evaluator_reads) {
  const std::string page = render_sheet(
      fods_file(fods_row(
          R"xml(<table:table-cell table:formula="of:=[.B1]")xml"
          R"( office:value-type="boolean" office:boolean-value="true">)"
          R"(<text:p>TRUE</text:p></table:table-cell>)"
          R"(<table:table-cell office:value-type="boolean")"
          R"( office:boolean-value="false"><text:p>FALSE</text:p>)"
          R"(</table:table-cell>)")),
      editing_config());

  EXPECT_NE(page.find(R"(data-odr-formula-syntax="opendocument")"),
            std::string::npos);
  EXPECT_NE(page.find(R"(data-odr-formula-settings="{&quot;)"),
            std::string::npos);
  EXPECT_NE(page.find(R"(&quot;dialect&quot;:&quot;libreoffice&quot;)"),
            std::string::npos);
  EXPECT_NE(page.find(R"(data-odr-sheet-name="Sheet1")"), std::string::npos);
  EXPECT_NE(page.find(R"(data-odr-type="boolean" data-odr-value="1")"),
            std::string::npos);
  EXPECT_NE(page.find(R"(data-odr-type="boolean" data-odr-value="0")"),
            std::string::npos);
  // no data style: `General`
  EXPECT_EQ(page.find(R"(data-odr-format=")"), std::string::npos);

  const std::string read_only =
      render_sheet(fods_file(fods_row(R"(<table:table-cell)"
                                      R"( office:value-type="boolean")"
                                      R"( office:boolean-value="false">)"
                                      R"(<text:p>FALSE</text:p>)"
                                      R"(</table:table-cell>)")),
                   HtmlConfig());
  // as attributes, not a script that names them
  EXPECT_EQ(read_only.find(R"(data-odr-formula-syntax=")"), std::string::npos);
  EXPECT_EQ(read_only.find(R"(data-odr-type=")"), std::string::npos);
}

// A quote in an expression would close the attribute early.
TEST(html, an_expression_is_escaped_into_its_attribute) {
  const std::string page = render_sheet(
      fods_file(fods_row(
          R"xml(<table:table-cell table:formula="of:=IF([.B1];&quot;a&quot;;&quot;b&quot;)")xml"
          R"( office:value-type="string">)"
          R"(<text:p>a</text:p></table:table-cell>)")),
      editing_config());

  const std::string expected =
      R"xml(data-odr-formula="of:=IF([.B1];&quot;a&quot;;&quot;b&quot;)")xml";
  EXPECT_NE(page.find(expected), std::string::npos);
}

// A reference into another sheet resolves to the ordinal an op names it by,
// and a sheet name is matched without case.
TEST(html, a_formula_reading_another_sheet_states_its_ordinal) {
  const std::string page = render_sheet(
      fods_file(
          fods_row(R"xml(<table:table-cell table:formula="of:=[$sheet2.B1]")xml"
                   R"( office:value-type="float" office:value="7">)"
                   R"(<text:p>7</text:p></table:table-cell>)"),
          "",
          R"(<table:table table:name="Sheet2"><table:table-row>)"
          R"(<table:table-cell office:value-type="float" office:value="7">)"
          R"(<text:p>7</text:p></table:table-cell></table:table-row>)"
          R"(</table:table>)"),
      editing_config());

  const std::string expected = R"xml(data-odr-reads="1,1,1,0,0")xml";
  EXPECT_NE(page.find(expected), std::string::npos);
}

// A formula naming no position states no rectangle, not an empty one.
TEST(html, a_formula_reading_nothing_states_no_rectangle) {
  const std::string page = render_sheet(
      fods_file(fods_row(R"xml(<table:table-cell table:formula="of:=PI()")xml"
                         R"( office:value-type="float" office:value="7">)"
                         R"(<text:p>7</text:p></table:table-cell>)")),
      editing_config());

  const std::string expected = R"xml(data-odr-formula="of:=PI()")xml";
  EXPECT_NE(page.find(expected), std::string::npos);
  EXPECT_EQ(page.find(R"(data-odr-reads=")"), std::string::npos);
}

TEST(html, unresolved_formula_reads_cover_every_edited_position) {
  for (const std::string expression :
       {"of:=INDIRECT(&quot;B1&quot;)", "of:=OFFSET([.A1];0;1)",
        "of:=SUM($$Sales)", "of:=[.A1]+", "of:=SUM([Missing.A1])",
        "of:=TODAY()", "of:=RAND()*[.A1]"}) {
    const std::string page = render_sheet(
        fods_file(fods_row(R"(<table:table-cell table:formula=")" + expression +
                           R"(" office:value-type="float" office:value="7">)"
                           R"(<text:p>7</text:p></table:table-cell>)")),
        editing_config());
    EXPECT_NE(page.find(R"(data-odr-reads="0,0,*,0,*")"), std::string::npos)
        << expression;
  }
}

// Several runs of one paragraph are one line, which a write replaces.
TEST(html, a_cell_of_several_runs_carries_no_lock) {
  const std::string page = render_sheet(
      fods_file(fods_row(R"(<table:table-cell office:value-type="string">)"
                         R"(<text:p>two <text:span>runs</text:span></text:p>)"
                         R"(</table:table-cell>)")),
      editing_config());

  EXPECT_EQ(page.find(R"(data-odr-lock=")"), std::string::npos);
}

// The target of a link is not what the cell shows, so a write would take it
// away without the user seeing it go.
TEST(html, a_cell_holding_a_link_is_locked_rich) {
  const std::string page = render_sheet(
      fods_file(fods_row(R"(<table:table-cell office:value-type="string">)"
                         R"(<text:p><text:a xlink:href="https://x.example">)"
                         R"(x</text:a></text:p></table:table-cell>)")),
      editing_config());

  EXPECT_NE(page.find(R"(data-odr-lock="rich")"), std::string::npos);
}

TEST(html, a_cell_of_several_lines_carries_no_lock) {
  const std::string page = render_sheet(
      fods_file(fods_row(R"(<table:table-cell office:value-type="string">)"
                         R"(<text:p>a</text:p><text:p>b<text:line-break/>c)"
                         R"(</text:p></table:table-cell>)")),
      editing_config());

  EXPECT_EQ(page.find(R"(data-odr-lock=")"), std::string::npos);
}

// The cost is a class on the locked cells only, nothing on the others.
TEST(html, a_plain_cell_carries_no_lock) {
  const std::string page =
      render_sheet(fods_file(fods_row(fods_cell("one"))), editing_config());

  EXPECT_EQ(page.find(R"(data-odr-lock=")"), std::string::npos);
  // the stylesheet names the class either way
  EXPECT_EQ(page.find(R"(class="odr-locked")"), std::string::npos);
}

// The mode writes the `contenteditable`, so one page serves both modes.
TEST(html, an_editable_text_document_addresses_its_runs_and_paragraphs) {
  const std::string page = render_odt(editing_config());

  EXPECT_TRUE(a_tag_states(page, "x-s", "data-odr-id="));
  EXPECT_TRUE(a_tag_states(page, "x-p", "data-odr-id="));
  EXPECT_EQ(page.find(R"(contenteditable="true")"), std::string::npos);
}

// The address is the expensive half, and a read-only render pays none of it.
TEST(html, a_read_only_text_document_addresses_no_run) {
  HtmlConfig config;
  config.embed_shipped_resources = false;
  const std::string page = render_odt(config);

  EXPECT_EQ(page.find("data-odr-id"), std::string::npos);
}

// The editor saves a run's text as the page holds it, so a `&nbsp;` or an
// `&emsp;` there would replace a space or a tab in the document.
TEST(html, a_run_holds_its_spaces_and_tabs_as_is) {
  const std::string fodt =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document)"
      R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
      R"( xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0")"
      R"( office:version="1.3")"
      R"( office:mimetype="application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text><text:p>)"
      R"(<text:s/>a<text:s text:c="2"/>b<text:tab/>c<text:s/>)"
      R"(</text:p></office:text></office:body></office:document>)";
  std::ostringstream out;
  html::translate(open(File::from_memory(fodt),
                       DecodeOptions::as(FileType::opendocument_text)),
                  editing_config())
      .list_views()
      .at(0)
      .write_html(out);

  EXPECT_NE(out.str().find("> a  b\tc </x-s>"), std::string::npos);
}

// #822: and it keeps the block it breaks into lines in, which is what holds the
// row to the height the file states. The cell cuts what runs past its bottom
// rather than letting it paint over the row below.
// A chunk of one column holds 256 rows, but ends only where no merge is open.
TEST(html, a_sheet_ends_a_chunk_only_where_no_merge_is_open) {
  std::string rows;
  for (std::uint32_t row = 0; row < 300; ++row) {
    rows += fods_row(row == 250
                         ? R"(<table:table-cell table:number-rows-spanned="10")"
                           R"( office:value-type="string"><text:p>x</text:p>)"
                           R"(</table:table-cell>)"
                         : fods_cell("x"));
  }
  const std::string page = render_sheet(fods_file(rows), HtmlConfig());

  // the first chunk takes the 10 rows of the merge, the second the 40 left
  EXPECT_EQ(count(page, R"(<table class="odr-sheet-rows odr-chunk)"), 2);
  EXPECT_NE(
      page.find(R"(<table class="odr-sheet-rows odr-chunk odr-chunk-near")"
                R"( style="contain-intrinsic-size:0 5120px;)"
                R"(contain-intrinsic-height:auto 5120px">)"),
      std::string::npos);
  const std::size_t second =
      page.find(R"(<table class="odr-sheet-rows odr-chunk")"
                R"( style="contain-intrinsic-size:0 800px;)"
                R"(contain-intrinsic-height:auto 800px">)");
  ASSERT_NE(second, std::string::npos);
  EXPECT_EQ(count(page.substr(second), "<tr"), 40);
}

TEST(html, a_cell_the_file_says_to_wrap_wraps) {
  const std::string page =
      render_sheet(fods_file(fods_row(fods_cell("one", true))), HtmlConfig());

  EXPECT_NE(
      page.find(".c1.c1.c1{vertical-align:top;max-width:0;overflow:hidden;"
                "overflow-wrap:break-word}"),
      std::string::npos);
  EXPECT_NE(page.find(R"(<td class="c1"><x-p )"), std::string::npos);
}

TEST(html, a_number_in_a_cell_that_wraps_stays_on_one_line) {
  const std::string page = render_sheet(
      fods_file(fods_row(R"(<table:table-cell table:style-name="ce2")"
                         R"( office:value-type="float" office:value="1234567">)"
                         R"(<text:p>1 234 567</text:p></table:table-cell>)")),
      HtmlConfig());

  EXPECT_NE(page.find("max-width:0;white-space:nowrap"), std::string::npos);
  EXPECT_EQ(page.find("overflow-wrap:break-word"), std::string::npos);
}

TEST(html, a_column_fits_a_number_in_a_cell_that_wraps) {
  const auto page = [](const std::string &style) {
    return render_sheet(
        fods_file(fods_row(R"(<table:table-cell table:style-name=")" + style +
                           R"(" office:value-type="float")"
                           R"( office:value="1234567890">)"
                           R"(<text:p>1 234 567 890</text:p>)"
                           R"(</table:table-cell>)")),
        HtmlConfig());
  };
  const auto width = [](const std::string &html) {
    const std::size_t begin = html.find("{width:");
    return begin == std::string::npos
               ? std::string()
               : html.substr(begin, html.find('}', begin) - begin);
  };

  EXPECT_NE(width(page("ce1")), "");
  EXPECT_EQ(width(page("ce2")), width(page("ce1")));
}

TEST(html, wrapped_text_takes_the_height_of_a_merged_cell) {
  const std::string page = render_sheet(
      fods_file(fods_row(R"(<table:table-cell table:style-name="ce2")"
                         R"( table:number-rows-spanned="2")"
                         R"( table:number-columns-spanned="1")"
                         R"( office:value-type="string"><text:p>one</text:p>)"
                         R"(</table:table-cell>)") +
                fods_row("<table:covered-table-cell/>")),
      HtmlConfig());

  EXPECT_NE(page.find("--odr-text-height:auto"), std::string::npos);
}

TEST(html, a_merge_far_past_the_rendered_rows_sums_no_heights) {
  const auto page = [](const std::string &rows) {
    HtmlConfig config;
    config.spreadsheet_limit = TableDimensions(2, 1);
    return render_sheet(
        fods_file(R"(<table:table-row table:style-name="ro1">)"
                  R"(<table:table-cell table:style-name="ce2")"
                  R"( table:number-rows-spanned=")" +
                  rows +
                  R"(" office:value-type="string"><text:p>one</text:p>)"
                  R"(</table:table-cell></table:table-row>)"
                  R"(<table:table-row table:style-name="ro1")"
                  R"( table:number-rows-repeated="1048575">)"
                  R"(<table:covered-table-cell/></table:table-row>)"),
        config);
  };

  EXPECT_NE(page("3").find("--odr-text-max-height:"), std::string::npos);
  EXPECT_EQ(page("1048576").find("--odr-text-max-height:"), std::string::npos);
}

// #822: what a spreadsheet does with a line too long for its cell — over the
// cell beside it while that one is empty, cut where the next one has something
// to show. The spill is bounded, so it never paints over that content.
TEST(html, a_cell_spills_over_a_blank_neighbour_and_is_cut_by_a_full_one) {
  const std::string cut = render_sheet(
      fods_file(fods_row(fods_cell("one") + fods_cell("two")), fods_columns(2)),
      HtmlConfig());
  const std::string spills = render_sheet(
      fods_file(fods_row(fods_cell("one") + fods_blank() + fods_cell("three")),
                fods_columns(3)),
      HtmlConfig());

  EXPECT_NE(cut.find("max-width:0;white-space:nowrap;overflow:hidden"),
            std::string::npos);
  EXPECT_NE(spills.find("max-width:0;white-space:nowrap;"
                        "clip-path:inset(0 -96px 0 0)"),
            std::string::npos);
  EXPECT_EQ(spills.find("max-width:0;white-space:nowrap;overflow:hidden"),
            std::string::npos);
}

// A covered cell shows the merged cell from the row above, so a spill stops
// before it.
TEST(html, a_cell_does_not_spill_into_a_merged_cell) {
  const std::string page = render_sheet(
      fods_file(fods_row(fods_blank() + fods_blank() +
                         R"(<table:table-cell table:number-rows-spanned="2">)"
                         R"(<text:p>merged</text:p></table:table-cell>)") +
                    fods_row(fods_cell("one") + fods_blank() +
                             "<table:covered-table-cell/>"),
                fods_columns(3)),
      HtmlConfig());

  EXPECT_NE(page.find("max-width:0;white-space:nowrap;"
                      "clip-path:inset(0 -96px 0 0)"),
            std::string::npos);
  EXPECT_EQ(page.find("clip-path:inset(0 -192px 0 0)"), std::string::npos);
}

// #822: and where nothing follows it at all, out onto the canvas — there is no
// content to the right of the last column for it to paint over.
TEST(html, a_cell_at_the_end_of_its_row_is_not_cut) {
  const std::string page = render_sheet(
      fods_file(fods_row(fods_cell("one")), fods_columns(1)), HtmlConfig());

  EXPECT_EQ(page.find("max-width:0;white-space:nowrap;overflow:hidden"),
            std::string::npos);
  EXPECT_EQ(page.find("max-width:0;white-space:nowrap;clip-path"),
            std::string::npos);
}

// #822 is a sheet's problem: nothing else repeats a style block often enough.
TEST(html, a_text_document_keeps_its_styles_inline) {
  const std::string page = render_markdown("one\n\ntwo\n");

  EXPECT_NE(page.find(R"(<x-p style="display:block;")"), std::string::npos);
  EXPECT_EQ(page.find(".c1.c1.c1"), std::string::npos);
}

TEST(html, markdown_list_defaults_are_one_escaped_attribute) {
  HtmlConfig config;
  config.editable = true;
  const std::string page = render_markdown("one\n", config);
  EXPECT_NE(page.find("data-odr-list-defaults=\"{&quot;numbers&quot;:"
                      "[&quot;decimal&quot;],&quot;bullets&quot;:"
                      "[&quot;•&quot;]}\""),
            std::string::npos);
}

TEST(html, a_sheets_drawings_stand_beside_its_rows) {
  HtmlConfig config;
  config.editable = true;
  const std::string sheet = render("odr-public/ods/draw.ods", config);

  const std::size_t layer = sheet.find("<div class=\"odr-sheet-shapes\">");
  const std::size_t rows = sheet.find("<table class=\"odr-sheet-rows");
  ASSERT_NE(layer, std::string::npos);
  ASSERT_NE(rows, std::string::npos);
  EXPECT_LT(layer, sheet.find("<svg", layer));
  EXPECT_LT(sheet.rfind("</svg>"), rows);
  EXPECT_EQ(sheet.find("<td data-odr-lock"), std::string::npos);
}

TEST(html, a_line_over_an_empty_paragraph_leaves_it_its_line) {
  for (const FileType type :
       {FileType::opendocument_text, FileType::office_open_xml_document}) {
    const Document document = create_document(type);
    std::ignore = document.insert_stroke(
        document.root_element().first_child().as_paragraph(),
        std::vector<double>{1, 2, 30, 40}, Color(1, 2, 3), Measure("2pt"));
    std::ostringstream out;
    html::translate(document, HtmlConfig()).list_views().at(0).write_html(out);
    const std::string page = std::move(out).str();
    const std::size_t line = page.find("<div class=\"odr-stroke\"");
    ASSERT_NE(line, std::string::npos);
    EXPECT_LT(page.find("<br>", line), page.find("</x-p>", line));
  }
}

TEST(html, a_line_drawn_on_a_sheet_can_be_erased) {
  HtmlConfig config;
  config.editable = true;
  for (const FileType type : {FileType::opendocument_spreadsheet,
                              FileType::office_open_xml_workbook}) {
    const Document document = create_document(type);
    const auto layer = [&] {
      std::ostringstream out;
      html::translate(document, config).list_views().at(0).write_html(out);
      const std::string page = std::move(out).str();
      return page.substr(page.find("<div class=\"odr-sheet-shapes\">"), 600);
    };
    // the pen draws in it, so an empty one is there too
    EXPECT_NE(layer().find("odr-sheet-shapes\"></div>"), std::string::npos);
    const Frame line = document.as_spreadsheet().insert_stroke(
        document.root_element().first_child().as_sheet(),
        std::vector<double>{1, 2, 30, 40}, Color(1, 2, 3), Measure("2pt"));
    EXPECT_NE(layer().find("data-odr-id=\"" +
                           std::to_string(line.identifier()) + "\""),
              std::string::npos);
  }
}

TEST(html, a_straight_line_of_a_sheet_can_be_erased) {
  HtmlConfig config;
  config.editable = true;
  // LibreOffice writes a stroke of two points so
  const auto lines = [](const std::string &text) {
    return R"(<table:shapes xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" )"
           R"(xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0">)"
           R"(<draw:line svg:x1="1cm" svg:y1="1cm" svg:x2="3cm" svg:y2="1cm"><text:p>)" +
           text + "</text:p></draw:line></table:shapes>";
  };
  const auto layer = [&](const std::string &text) {
    const std::string page = render_sheet(
        fods_file(fods_row(fods_cell("first")), lines(text)), config);
    return page.substr(page.find(R"(<div class="odr-sheet-shapes">)"), 600);
  };
  EXPECT_NE(layer("").find("data-odr-id"), std::string::npos);
  const std::string labelled = layer("label");
  EXPECT_NE(labelled.find("<line"), std::string::npos);
  EXPECT_EQ(labelled.find("data-odr-id"), std::string::npos);
}

// #816
TEST(html, a_printed_sheet_drops_the_ruler_and_fits_the_page) {
  const std::string sheet =
      render("odr-public/ods/file_example_ODS_10.ods", HtmlConfig());
  const std::string style = odr::test::compact_css(sheet);

  // on screen the sheet keeps its stated width and its ruler. Every column of
  // this sheet is the same width, so that width is a class (#822).
  EXPECT_NE(sheet.find("<col class=\"c"), std::string::npos);
  EXPECT_NE(sheet.find("{width:"), std::string::npos);
  EXPECT_NE(style.find("table-layout:fixed"), std::string::npos);
  EXPECT_NE(sheet.find("class=\"odr-sheet-column-header\""), std::string::npos);

  EXPECT_NE(style.find(".odr-sheet-head{display:none}"), std::string::npos);
  EXPECT_NE(style.find(".odr-sheet-gutter{visibility:collapse"),
            std::string::npos);
  EXPECT_NE(
      style.find(".odr-sheet{zoom:var(--odr-print-fit,1);max-width:100%}"),
      std::string::npos);
  EXPECT_NE(style.find(".odr-sheet col{min-width:0!important}"),
            std::string::npos);
}

namespace {

/// The print fit the sheet states, or nothing where it states none.
std::optional<double> print_fit_of(const std::string &page) {
  constexpr std::string_view key = "--odr-print-fit:";
  const std::size_t at = page.find(key);
  if (at == std::string::npos) {
    return {};
  }
  return std::stod(page.substr(at + key.length()));
}

} // namespace

// #816
TEST(html, a_sheet_is_fitted_to_the_paper_the_file_states) {
  // 8 columns of 0.889in against A4 less 0.7874in margins
  const std::optional<double> fit = print_fit_of(
      render("odr-public/ods/file_example_ODS_100.ods", HtmlConfig()));
  ASSERT_TRUE(fit.has_value());
  EXPECT_NEAR((8.2681 - 2 * 0.7874) / (8 * 0.889), *fit, 1e-4);
}

// Without a stated paper there is nothing to fit against.
TEST(html, a_sheet_that_states_no_paper_states_no_fit) {
  EXPECT_FALSE(print_fit_of(render("odr-public/ods/file_example_ODS_10.ods",
                                   HtmlConfig()))
                   .has_value());
}

namespace {

/// A one-column flat ods on 8.5in paper with 1in margins.
std::string flat_ods_sheet(const std::string &width) {
  return R"(<?xml version="1.0" encoding="UTF-8"?>
<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0" office:version="1.2" office:mimetype="application/vnd.oasis.opendocument.spreadsheet">
<office:automatic-styles>
<style:page-layout style:name="pm1"><style:page-layout-properties fo:page-width="8.5in" fo:page-height="11in" fo:margin-top="1in" fo:margin-bottom="1in" fo:margin-left="1in" fo:margin-right="1in"/></style:page-layout>
<style:style style:name="co1" style:family="table-column"><style:table-column-properties style:column-width=")" +
         width + R"("/></style:style>
<style:style style:name="ta1" style:family="table" style:master-page-name="Paper"/>
</office:automatic-styles>
<office:master-styles><style:master-page style:name="Paper" style:page-layout-name="pm1"/></office:master-styles>
<office:body><office:spreadsheet><table:table table:name="Sheet" table:style-name="ta1">
<table:table-column table:style-name="co1"/>
<table:table-row><table:table-cell office:value-type="string"><text:p>a</text:p></table:table-cell></table:table-row>
</table:table></office:spreadsheet></office:body></office:document>)";
}

std::optional<double> flat_ods_fit(const std::string &width) {
  const DecodedFile file =
      open(File::from_memory(flat_ods_sheet(width)),
           DecodeOptions::as(FileType::opendocument_spreadsheet));
  std::ostringstream out;
  html::translate(file, HtmlConfig()).list_views().at(0).write_html(out);
  return print_fit_of(std::move(out).str());
}

} // namespace

// The printable width is 6.5in.
TEST(html, a_sheet_is_only_ever_fitted_down) {
  EXPECT_FALSE(flat_ods_fit("3in").has_value());
  EXPECT_FALSE(flat_ods_fit("6.5in").has_value());

  const std::optional<double> wide = flat_ods_fit("13in");
  ASSERT_TRUE(wide.has_value());
  EXPECT_NEAR(0.5, *wide, 1e-6);
}

TEST(html, a_view_that_renders_no_sheet_has_no_cut) {
  const DecodedFile file = open(File::from_memory("<a><b>c</b></a>"),
                                DecodeOptions::as(FileType::xml));
  const HtmlService service = html::translate(file, HtmlConfig());

  EXPECT_FALSE(service.list_views().at(0).sheet_cut().has_value());
}

TEST(html, document_lengths_cannot_inject_styles_or_attributes) {
  const std::string styles =
      R"(<office:automatic-styles>)"
      R"(<style:style style:name="p" style:family="paragraph">)"
      R"(<style:text-properties fo:font-size="1px&quot; data-odr-injected=&quot;yes"/>)"
      R"(</style:style><style:style style:name="r" style:family="table-row">)"
      R"(<style:table-row-properties style:row-height="1px;&lt;/style&gt;&lt;b id='odr-injected'&gt;"/>)"
      R"(</style:style></office:automatic-styles>)";
  for (
      const std::string body :
      {R"(<office:text><text:p text:style-name="p">text</text:p>)"
       R"(<draw:line svg:x1="1px&quot; data-odr-injected=&quot;yes"/>)"
       R"(</office:text>)",
       R"(<office:spreadsheet><table:table table:name="s">)"
       R"(<table:table-column/><table:table-row table:style-name="r">)"
       R"(<table:table-cell><text:p text:style-name="p">text</text:p>)"
       R"(</table:table-cell></table:table-row></table:table></office:spreadsheet>)"}) {
    const std::string source =
        R"(<?xml version="1.0"?><office:document office:mimetype="application/vnd.oasis.opendocument.)" +
        std::string(body.starts_with("<office:text>") ? "text"
                                                      : "spreadsheet") +
        R"(">)" + styles + "<office:body>" + body +
        "</office:body></office:document>";
    const DecodedFile file = open(File::from_memory(source));
    const std::string page = render_sheet(file, HtmlConfig());
    EXPECT_EQ(page.find("odr-injected"), std::string::npos);
    EXPECT_NE(page.find("text"), std::string::npos);
  }
}

TEST(html, a_sheet_named_document_keeps_its_own_view) {
  const auto file = fods_file(
      fods_row(fods_cell("first")), "",
      R"(<table:table table:name="document"><table:table-row><table:table-cell>)"
      R"(<text:p>second</text:p></table:table-cell></table:table-row></table:table>)");
  const HtmlService service = html::translate(file, HtmlConfig());
  ASSERT_EQ(service.list_views().size(), 3u);
  const HtmlView &view = view_at(service, "sheet1.html");
  EXPECT_EQ(view.name(), "document");
  EXPECT_TRUE(service.exists(view.path()));
  std::ostringstream page;
  service.write(view.path(), page);
  EXPECT_NE(page.str().find("second</td>"), std::string::npos);
  EXPECT_EQ(page.str().find("first</td>"), std::string::npos);
}

TEST(html, text_pagination_options_and_templates_are_available_when_disabled) {
  HtmlConfig config;
  config.embed_shipped_resources = false;
  const std::string initial = render_odt(config);
  EXPECT_NE(initial.find("data-odr-pagination=\"false\""), std::string::npos);
  EXPECT_NE(initial.find("data-odr-page-fit=\"auto\""), std::string::npos);
  EXPECT_NE(initial.find("data-odr-page-template=\"root\""), std::string::npos);
  EXPECT_NE(initial.find("pagination.js"), std::string::npos);
  EXPECT_NE(initial.find("text-scale.js"), std::string::npos);
  EXPECT_EQ(initial.find("--odr-text-scale:"), std::string::npos);

  config.text_document_pagination = true;
  config.text_document_page_breaks = false;
  config.text_document_page_borders = false;
  config.text_document_page_animation = false;
  const std::string paged = render_odt(config);
  EXPECT_NE(paged.find("data-odr-pagination=\"true\""), std::string::npos);
  EXPECT_NE(paged.find("data-odr-page-breaks=\"false\""), std::string::npos);
  EXPECT_NE(paged.find("data-odr-page-borders=\"false\""), std::string::npos);
  EXPECT_NE(paged.find("data-odr-page-animation=\"false\""), std::string::npos);

  config.text_scale = 1.25;
  EXPECT_NE(render_odt(config).find("--odr-text-scale:1.25"),
            std::string::npos);
}

TEST(html, text_pagination_preserves_viewport_policy_when_disabled) {
  HtmlConfig config;
  config.embed_shipped_resources = false;
  config.viewport_width = 320;
  EXPECT_NE(render_odt(config).find("data-odr-page-fit-width=\"320\""),
            std::string::npos);
  config.viewport_mode = HtmlViewportMode::fit_width_by_view;
  const std::string by_view = render_odt(config);
  EXPECT_NE(by_view.find("data-odr-page-fit=\"view\""), std::string::npos);
  EXPECT_NE(by_view.find("data-odr-page-fit-width=\"\""), std::string::npos);
  for (const auto mode :
       {HtmlViewportMode::actual_size, HtmlViewportMode::none}) {
    config.viewport_mode = mode;
    EXPECT_NE(render_odt(config).find("data-odr-page-fit=\"none\""),
              std::string::npos);
  }
  config.viewport_mode = HtmlViewportMode::fit_width;
  config.viewport_content = "width=640";
  EXPECT_NE(render_odt(config).find("data-odr-page-fit=\"none\""),
            std::string::npos);
}

TEST(html, pagination_exports_reachable_layouts_and_marginals_once) {
  const std::string source = R"(<office:document
    xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"
    xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"
    xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"
    xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0"
    office:mimetype="application/vnd.oasis.opendocument.text" office:version="1.3">
    <office:automatic-styles>
      <style:style style:name="Wide" style:family="paragraph" style:master-page-name="Landscape"/>
      <style:page-layout style:name="Portrait"><style:page-layout-properties
        fo:page-width="21cm" fo:page-height="29.7cm" fo:margin-top="2cm"/></style:page-layout>
      <style:page-layout style:name="Landscape"><style:page-layout-properties
        fo:page-width="29.7cm" fo:page-height="21cm" fo:margin-bottom="1cm"/></style:page-layout>
    </office:automatic-styles>
    <office:master-styles>
      <style:master-page style:name="Standard" style:page-layout-name="Portrait">
        <style:header><text:p>Running marginal</text:p></style:header>
        <style:header-first><text:p>First marginal</text:p></style:header-first>
        <style:footer><text:p>Footer marginal</text:p></style:footer>
      </style:master-page>
      <style:master-page style:name="Landscape" style:page-layout-name="Landscape"/>
    </office:master-styles>
    <office:body><office:text><text:p>Portrait body</text:p>
      <text:p text:style-name="Wide">Landscape body</text:p>
    </office:text></office:body></office:document>)";
  const Document document =
      open(File::from_memory(source)).as_document_file().document();
  const TextRoot root = document.root_element().as_text_root();
  const MasterPage first = root.first_master_page();
  const MasterPage wide = document.root_element()
                              .first_child()
                              .next_sibling()
                              .as_paragraph()
                              .master_page();
  HtmlConfig config;
  config.editable = true;
  config.embed_shipped_resources = false;
  std::ostringstream out;
  html::translate(document, config).list_views().at(0).write_html(out);
  const std::string page = out.str();
  const auto occurrences = [&](const std::string &part) {
    std::size_t n = 0;
    for (std::size_t pos = page.find(part); pos != std::string::npos;
         pos = page.find(part, pos + part.size())) {
      ++n;
    }
    return n;
  };
  EXPECT_EQ(occurrences("Running marginal"), 1U);
  EXPECT_EQ(occurrences("First marginal"), 1U);
  EXPECT_EQ(occurrences("Footer marginal"), 1U);
  EXPECT_NE(page.find("width:21cm;height:29.7cm"), std::string::npos);
  EXPECT_NE(page.find("width:29.7cm;height:21cm"), std::string::npos);
  EXPECT_NE(page.find("margin-top:2cm"), std::string::npos);
  EXPECT_NE(page.find("margin-bottom:1cm"), std::string::npos);
  EXPECT_NE(page.find("data-odr-next-layout=\"" +
                      std::to_string(first.identifier()) + "\""),
            std::string::npos);
  EXPECT_NE(page.find("data-odr-page-template=\"" +
                      std::to_string(wide.identifier()) + "-first\""),
            std::string::npos);
  const std::size_t begin = page.find("<template");
  const std::size_t end = page.rfind("</template>");
  ASSERT_NE(begin, std::string::npos);
  ASSERT_NE(end, std::string::npos);
  EXPECT_EQ(page.substr(begin, end - begin).find("data-odr-id"),
            std::string::npos);
}

TEST(html, a_collaborative_page_carries_the_transform_module) {
  // only the module itself names it; the page scripts call `createOdrPage`
  const std::string module = "WebAssembly";
  HtmlConfig config;
  config.editable = true;
  EXPECT_EQ(render_odt(config).find(module), std::string::npos);

  // the module an editable sheet carries, where the build has one
  const bool carried =
      render_sheet(fods_file(fods_row(fods_cell("one"))), config)
          .find(module) != std::string::npos;
  EXPECT_EQ(render_sheet(csv_file(2, 2), config).find(module),
            std::string::npos);

  config.collaborative_editing = true;
  const std::string text = render_odt(config);
  EXPECT_EQ(text.find(module) != std::string::npos, carried);

  // once, though a sheet with a formula carries it for its own sake too
  const auto count = [&](const std::string &page) {
    std::size_t result = 0;
    for (std::size_t at = page.find(module); at != std::string::npos;
         at = page.find(module, at + 1)) {
      ++result;
    }
    return result;
  };
  EXPECT_EQ(count(render_sheet(fods_file(fods_row(fods_cell("one"))), config)),
            count(text));
  EXPECT_EQ(render_sheet(csv_file(2, 2), config).find(module) !=
                std::string::npos,
            carried);

  const HtmlService plain =
      html::translate(open(File::from_memory("one\ntwo"),
                           DecodeOptions::as(FileType::text_file)),
                      config, Logger::null());
  std::ostringstream out;
  plain.write("text.html", out);
  EXPECT_EQ(out.str().find(module) != std::string::npos, carried);
}

// A paragraph's last line holds nothing after a trailing line break, so its
// line box is a `br`; an editable page addresses the break itself.
TEST(html, a_trailing_line_break_leaves_a_blank_last_line) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document)"
      R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
      R"( xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0")"
      R"( office:mimetype="application/vnd.oasis.opendocument.text">)"
      R"(<office:body><office:text>)"
      R"(<text:p>one<text:line-break/></text:p>)"
      R"(<text:p>two<text:line-break/>three</text:p>)"
      R"(</office:text></office:body></office:document>)";
  std::ostringstream out;
  html::translate(open(File::from_memory(source)), editing_config())
      .list_views()
      .at(0)
      .write_html(out);
  const std::string page = out.str();

  EXPECT_EQ(count(page, "<br data-odr-id="), 2U);
  EXPECT_NE(page.find("</x-s><br>"), std::string::npos) << page;
  EXPECT_NE(page.find("three</x-s><wbr>"), std::string::npos) << page;
}

// The page counts a moved or new item from what its top-level list states.
TEST(html, an_editable_list_states_its_style_and_levels) {
  const std::string source =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document office:mimetype=")"
      R"(application/vnd.oasis.opendocument.text"><office:automatic-styles>)"
      R"(<text:list-style style:name="L1"><text:list-level-style-bullet )"
      R"(text:level="1" text:bullet-char="-"/></text:list-style>)"
      R"(</office:automatic-styles><office:body><office:text>)"
      R"(<text:list text:style-name="L1"><text:list-item><text:p>a</text:p>)"
      R"(<text:list><text:list-item><text:p>b</text:p></text:list-item>)"
      R"(</text:list></text:list-item></text:list>)"
      R"(</office:text></office:body></office:document>)";
  const Document document =
      open(File::from_memory(source)).as_document_file().document();
  const std::string editable = document_html(document, true);
  EXPECT_EQ(occurrences(editable, "data-odr-list="), 1);
  EXPECT_NE(editable.find(R"(data-odr-list="{&quot;levels&quot;:[{)"
                          R"(&quot;format&quot;:&quot;bullet&quot;,)"
                          R"(&quot;label&quot;:&quot;-&quot;)"),
            std::string::npos);
  EXPECT_NE(editable.find(R"(&quot;style&quot;:&quot;L1&quot;}")"),
            std::string::npos);
  EXPECT_EQ(document_html(document, false).find("data-odr-list="),
            std::string::npos);
}

TEST(html, hidden_text_takes_no_room) {
  const Document document =
      open(
          File::from_memory(
              R"(<?xml version="1.0" encoding="UTF-8"?>)"
              R"(<office:document office:mimetype=")"
              R"(application/vnd.oasis.opendocument.text">)"
              R"(<office:automatic-styles>)"
              R"(<style:style style:name="H" style:family="text">)"
              R"(<style:text-properties text:display="none"/></style:style>)"
              R"(<style:style style:name="V" style:family="text">)"
              R"(<style:text-properties text:display="true"/></style:style>)"
              R"(<style:style style:name="P" style:family="paragraph">)"
              R"(<style:text-properties text:display="none"/></style:style>)"
              R"(</office:automatic-styles><office:body><office:text>)"
              R"(<text:p><text:span text:style-name="H">all</text:span></text:p>)"
              R"(<text:p>some<text:span text:style-name="H">part</text:span></text:p>)"
              R"(<text:p text:style-name="P">out)"
              R"(<text:span text:style-name="V">in</text:span></text:p>)"
              R"(<text:p/></office:text></office:body></office:document>)",
              "hidden.fodt"))
          .as_document_file()
          .document();

  std::ostringstream out;
  html::translate(document, {}).list_views().at(0).write_html(out);
  const std::string page = out.str();
  // whether the `tag` that opens last before `text` is hidden
  const auto is_hidden = [&](const std::string &tag, const std::string &text) {
    const std::size_t at = page.find(">" + text + "<");
    EXPECT_NE(at, std::string::npos) << text;
    const std::size_t begin = page.rfind("<" + tag, at);
    return page.substr(begin, page.find('>', begin) - begin).find(" hidden") !=
           std::string::npos;
  };
  EXPECT_TRUE(is_hidden("x-p", "all"));
  EXPECT_TRUE(is_hidden("x-s", "all"));
  EXPECT_FALSE(is_hidden("x-p", "some"));
  EXPECT_FALSE(is_hidden("x-s", "some"));
  EXPECT_TRUE(is_hidden("x-s", "part"));
  EXPECT_FALSE(is_hidden("x-p", "out"));
  EXPECT_TRUE(is_hidden("x-s", "out"));
  EXPECT_FALSE(is_hidden("x-s", "in"));
}

TEST(html, a_view_tells_what_it_shows) {
  const auto kinds = [](const HtmlService &service) {
    std::vector<HtmlViewKind> result;
    for (const HtmlView &view : service.list_views()) {
      result.push_back(view.kind());
    }
    return result;
  };
  using enum HtmlViewKind;
  EXPECT_EQ(
      kinds(html::translate(create_document(FileType::opendocument_text), {})),
      std::vector{document});
  EXPECT_EQ(kinds(html::translate(
                create_document(FileType::opendocument_spreadsheet), {})),
            (std::vector{document, sheet}));
  EXPECT_EQ(kinds(html::translate(
                create_document(FileType::opendocument_presentation), {})),
            (std::vector{document, slide}));
  EXPECT_EQ(
      kinds(html::translate(open(File::from_memory("hello", "a.txt")), {})),
      std::vector{document});
  const std::string pdf =
      test::pdf::PdfFileBuilder()
          .object("<< /Type /Catalog /Pages 2 0 R >>")
          .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
          .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] >>")
          .trailer("/Root 1 0 R")
          .build_classic();
  EXPECT_EQ(kinds(html::translate(open(File::from_memory(pdf)), {})),
            (std::vector{document, page}));
}

TEST(html, a_view_tells_its_page_size) {
  const auto size = [](const HtmlService &service, const std::size_t view) {
    return service.list_views().at(view).page_size();
  };
  const HtmlService slides =
      html::translate(create_document(FileType::opendocument_presentation), {});
  ASSERT_TRUE(size(slides, 0).has_value());
  EXPECT_EQ(size(slides, 0), size(slides, 1));
  EXPECT_GT(size(slides, 0)->width, size(slides, 0)->height);
  EXPECT_FALSE(
      size(html::translate(create_document(FileType::opendocument_spreadsheet),
                           {}),
           1)
          .has_value());
  EXPECT_FALSE(
      size(html::translate(open(File::from_memory("hello", "a.txt")), {}), 0)
          .has_value());

  // the crop box, turned
  const std::string pdf =
      test::pdf::PdfFileBuilder()
          .object("<< /Type /Catalog /Pages 2 0 R >>")
          .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
          .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 300] "
                  "/CropBox [10 20 110 220] /Rotate 90 >>")
          .trailer("/Root 1 0 R")
          .build_classic();
  const HtmlService pages = html::translate(open(File::from_memory(pdf)), {});
  EXPECT_EQ(size(pages, 0), (HtmlPageSize{200, 100}));
  EXPECT_EQ(size(pages, 1), (HtmlPageSize{200, 100}));
}

TEST(html, a_text_chunk_that_loads_states_its_length) {
  std::string text;
  for (int i = 0; i < 256; ++i) {
    text += "a\n";
  }
  // 1 + 1 + 2 code units, a line break and a letter
  text += "a\u00e4\U0001f600\n\nb";
  HtmlConfig config;
  config.lazy_loading = true;
  std::ostringstream page;
  html::translate(open(File::from_memory(text, "a.txt")), config)
      .list_views()
      .at(0)
      .write_html(page);
  EXPECT_NE(page.str().find(R"(data-odr-chunk-length="6" data-odr-chunk="1" )"),
            std::string::npos);
}

TEST(html, an_editable_page_lists_the_looks_joined_text_swaps) {
  const std::string fodt =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document)"
      R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
      R"( xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0")"
      R"( xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0")"
      R"( xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0")"
      R"( office:version="1.3")"
      R"( office:mimetype="application/vnd.oasis.opendocument.text">)"
      R"(<office:styles><style:style style:name="H" style:family="paragraph">)"
      R"(<style:text-properties fo:font-weight="bold"/></style:style>)"
      R"(</office:styles><office:automatic-styles>)"
      R"(<style:style style:name="D" style:family="paragraph")"
      R"( style:parent-style-name="H"><style:text-properties)"
      R"( fo:font-style="italic"/></style:style></office:automatic-styles>)"
      R"(<office:body><office:text><text:p>a</text:p>)"
      R"(<text:p text:style-name="H">b</text:p>)"
      R"(<text:p text:style-name="D">c</text:p>)"
      R"(</office:text></office:body></office:document>)";
  for (const bool editable : {true, false}) {
    HtmlConfig config;
    config.editable = editable;
    std::ostringstream out;
    html::translate(open(File::from_memory(fodt),
                         DecodeOptions::as(FileType::opendocument_text)),
                    config)
        .list_views()
        .at(0)
        .write_html(out);
    const std::string page = std::move(out).str();
    std::size_t stated = 0;
    for (std::size_t at = page.find(R"(data-odr-text-style="0")");
         at != std::string::npos;
         at = page.find(R"(data-odr-text-style="0")", at + 1)) {
      ++stated;
    }
    EXPECT_EQ(stated, editable ? 2 : 0);
    EXPECT_EQ(page.find(R"(<x-s style="font-weight:bold;"></x-s>)") !=
                  std::string::npos,
              editable);
  }
}

TEST(html, a_picture_stands_in_the_middle_of_the_screen) {
  const std::string svg =
      R"(<svg xmlns="http://www.w3.org/2000/svg" width="9" height="9"/>)";
  std::ostringstream page;
  html::translate(open(File::from_memory(svg, "a.svg")), HtmlConfig())
      .list_views()
      .at(0)
      .write_html(page);
  EXPECT_NE(page.str().find(R"(<body class="odr-document odr-picture")"),
            std::string::npos);
  EXPECT_NE(page.str().find("@media screen{.odr-document{display:flex;"),
            std::string::npos);
}

TEST(html, a_span_draws_no_line_that_a_run_in_it_goes_without) {
  const std::string fodt =
      R"(<?xml version="1.0" encoding="UTF-8"?>)"
      R"(<office:document)"
      R"( xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0")"
      R"( xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0")"
      R"( xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0")"
      R"( office:version="1.3")"
      R"( office:mimetype="application/vnd.oasis.opendocument.text">)"
      R"(<office:automatic-styles>)"
      R"(<style:style style:name="U" style:family="text"><style:text-properties)"
      R"( style:text-underline-style="solid")"
      R"( style:text-line-through-style="solid"/></style:style>)"
      R"(<style:style style:name="N" style:family="text"><style:text-properties)"
      R"( style:text-underline-style="none"/></style:style>)"
      R"(</office:automatic-styles><office:body><office:text>)"
      R"(<text:p><text:span text:style-name="U">a)"
      R"(<text:span text:style-name="N">b</text:span></text:span></text:p>)"
      R"(<text:p><text:span text:style-name="U">c</text:span></text:p>)"
      R"(<text:p><text:span text:style-name="U"><text:ruby><text:ruby-base>)"
      R"(<text:span text:style-name="N">d</text:span>)"
      R"(</text:ruby-base></text:ruby></text:span></text:p>)"
      R"(</office:text></office:body></office:document>)";
  std::ostringstream out;
  html::translate(open(File::from_memory(fodt),
                       DecodeOptions::as(FileType::opendocument_text)),
                  HtmlConfig())
      .list_views()
      .at(0)
      .write_html(out);
  const std::string page = std::move(out).str();
  const std::string both =
      R"(<x-s style="text-decoration:underline line-through;">)";
  const std::string through = R"(<x-s style="text-decoration:line-through;">)";
  EXPECT_NE(page.find(through + both + "a</x-s>" + through + through +
                      "b</x-s></x-s></x-s>"),
            std::string::npos);
  EXPECT_NE(page.find(both + both + "c</x-s></x-s>"), std::string::npos);
  EXPECT_NE(page.find(through + through + through + "d</x-s></x-s></x-s>"),
            std::string::npos);

  // its runs state nothing: the span alone draws the line
  EXPECT_NE(render_markdown("~~a~~").find(through + "<x-s>a</x-s></x-s>"),
            std::string::npos);
}
