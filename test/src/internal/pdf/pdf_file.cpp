#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/logger.hpp>

#include <odr/internal/common/file.hpp>
#include <odr/internal/crypto/crypto_util.hpp>
#include <odr/internal/html/pdf_file.hpp>
#include <odr/internal/pdf/pdf_encryption.hpp>
#include <odr/internal/pdf/pdf_file.hpp>

#include <internal/pdf/pdf_test_file_builder.hpp>

#include <cstddef>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace odr;
using namespace odr::internal;
using PdfFileBuilder = odr::test::pdf::PdfFileBuilder;

namespace {

std::shared_ptr<pdf::PdfFile> open_pdf(const std::string &bytes) {
  return std::make_shared<pdf::PdfFile>(std::make_shared<MemoryFile>(bytes));
}

HtmlService make_service(const std::string &bytes, const HtmlConfig &config) {
  const odr::PdfFile file(open_pdf(bytes));
  const Logger logger = Logger::null();
  return internal::html::create_pdf_service(file, config, logger);
}

std::string render_path(const HtmlService &service, const std::string &path) {
  std::ostringstream out;
  service.write(path, out);
  return std::move(out).str();
}

std::string render_html(const std::string &bytes, const PdfTextMode mode,
                        const std::string &path = "document.html") {
  HtmlConfig config;
  config.pdf_text_mode = mode;
  return render_path(make_service(bytes, config), path);
}

bool contains(const std::string &haystack, const std::string &needle) {
  return haystack.find(needle) != std::string::npos;
}

std::size_t count(const std::string &haystack, const std::string &needle) {
  std::size_t result = 0;
  for (std::size_t i = haystack.find(needle); i != std::string::npos;
       i = haystack.find(needle, i + needle.size())) {
    ++result;
  }
  return result;
}

/// A three-page mini-PDF whose first page carries five `/Link` annotations: a
/// `/URI` action, a direct `/Dest` array to page 2, a `/GoTo` action to a named
/// destination (`chap3` → page 3, via the catalog `/Dests`), a `/URI` action
/// with a `javascript:` scheme (which must not become a live link), and a
/// relative `/URI`.
std::string link_annotations_mini_pdf() {
  PdfFileBuilder builder;
  builder
      .object("<< /Type /Catalog /Pages 2 0 R "
              "/Dests << /chap3 [5 0 R /Fit] >> >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Annots [6 0 R 7 0 R 8 0 R 9 0 R 10 0 R] >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>")
      .object("<< /Type /Annot /Subtype /Link /Rect [100 700 200 720] "
              "/A << /S /URI /URI (http://example.com/?a=1&b=2) >> >>")
      .object("<< /Type /Annot /Subtype /Link /Rect [100 600 200 620] "
              "/Dest [4 0 R /Fit] >>")
      .object("<< /Type /Annot /Subtype /Link /Rect [100 500 200 520] "
              "/A << /S /GoTo /D (chap3) >> >>")
      .object("<< /Type /Annot /Subtype /Link /Rect [100 400 200 420] "
              "/A << /S /URI /URI (javascript:alert\\(1\\)) >> >>")
      .object("<< /Type /Annot /Subtype /Link /Rect [100 300 200 320] "
              "/A << /S /URI /URI (other.pdf) >> >>");
  return builder.trailer("/Root 1 0 R").build_classic();
}

/// A one-page mini-PDF under a revision 2 `/Encrypt` with the empty user
/// password and permissions @p p. It holds no string or stream to encrypt.
std::string permissions_mini_pdf(const std::int64_t p) {
  const std::string o(32, 'o');
  const std::string id0 = "0123456789abcdef";
  const std::string key =
      pdf::standard_security::compute_key_r2_r4("", o, p, id0, 2, 5, true);
  const std::string u = pdf::standard_security::compute_u_r2_r4(key, id0, 2);
  const std::string id = "<" + crypto::util::hex_encode(id0) + ">";

  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>")
      .object("<< /Filter /Standard /V 1 /R 2 /O <" +
              crypto::util::hex_encode(o) + "> /U <" +
              crypto::util::hex_encode(u) + "> /P " + std::to_string(p) +
              " >>");
  return builder
      .trailer("/Root 1 0 R /Encrypt 4 0 R /ID [" + id + " " + id + "]")
      .build_classic();
}

/// A two-page mini-PDF with an `/Info` dictionary. `/Title` is a UTF-16BE
/// (BOM) hex string ("HI"), the rest literal (PDFDocEncoding) strings.
std::string info_mini_pdf() {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>")
      .object("<< /Title <FEFF00480049> /Author (Ada Lovelace) "
              "/Producer (odr-test) >>");
  return builder.trailer("/Root 1 0 R /Info 5 0 R").build_classic();
}

/// A one-page mini-PDF drawing `content` with a non-embedded Helvetica as
/// `/F1`, whose standard-14 metrics give the glyph advances without a font
/// program.
std::string text_mini_pdf(const std::string &content) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>")
      .stream_object("", content)
      .object("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>");
  return builder.trailer("/Root 1 0 R").build_classic();
}

std::string shared_image_mini_pdf() {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>");               // 1
  builder.object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>"); // 2
  const std::string page = "<< /Type /Page /Parent 2 0 R "
                           "/MediaBox [0 0 200 200] "
                           "/Resources << /XObject << /Im0 5 0 R >> >> "
                           "/Contents 6 0 R >>";
  builder.object(page); // 3
  builder.object(page); // 4
  // pass through undecoded, so the payload only has to be distinguishable
  builder.stream_object("/Type /XObject /Subtype /Image /Width 1 /Height 1 "
                        "/ColorSpace /DeviceRGB /BitsPerComponent 8 "
                        "/Filter /DCTDecode",
                        "\xff\xd8\xff\xd9-not-really-a-jpeg");   // 5
  builder.stream_object("", "q 100 0 0 100 10 10 cm /Im0 Do Q"); // 6
  builder.trailer("/Root 1 0 R");
  return builder.build_classic();
}

std::string two_image_mini_pdf() {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>");               // 1
  builder.object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>"); // 2
  const auto page = [](const std::string &image, const std::string &content) {
    return "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] "
           "/Resources << /XObject << /Im0 " +
           image + " >> >> /Contents " + content + " >>";
  };
  builder.object(page("5 0 R", "7 0 R")); // 3
  builder.object(page("6 0 R", "7 0 R")); // 4
  const std::string image = "/Type /XObject /Subtype /Image /Width 1 /Height 1 "
                            "/ColorSpace /DeviceRGB /BitsPerComponent 8 "
                            "/Filter /DCTDecode";
  builder.stream_object(image, "\xff\xd8\xff\xd9-first");        // 5
  builder.stream_object(image, "\xff\xd8\xff\xd9-second");       // 6
  builder.stream_object("", "q 100 0 0 100 10 10 cm /Im0 Do Q"); // 7
  builder.trailer("/Root 1 0 R");
  return builder.build_classic();
}

} // namespace

TEST(PdfFile, file_meta_carries_info_and_page_count) {
  const std::shared_ptr<pdf::PdfFile> file = open_pdf(info_mini_pdf());
  const FileMeta meta = file->file_meta();

  EXPECT_EQ(meta.type, FileType::portable_document_format);
  EXPECT_EQ(meta.document_type, DocumentType::text);
  ASSERT_TRUE(meta.entry_count.has_value());
  EXPECT_EQ(*meta.entry_count, 2u);

  ASSERT_TRUE(meta.title.has_value());
  EXPECT_EQ(*meta.title, "HI");
  ASSERT_TRUE(meta.author.has_value());
  EXPECT_EQ(*meta.author, "Ada Lovelace");
  ASSERT_TRUE(meta.producer.has_value());
  EXPECT_EQ(*meta.producer, "odr-test");
  EXPECT_FALSE(meta.subject.has_value());
  EXPECT_FALSE(meta.keywords.has_value());
}

TEST(PdfFile, file_meta_without_info) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>");
  const std::string pdf = builder.trailer("/Root 1 0 R").build_classic();

  const std::shared_ptr<pdf::PdfFile> file = open_pdf(pdf);
  const FileMeta meta = file->file_meta();

  EXPECT_EQ(meta.document_type, DocumentType::text);
  ASSERT_TRUE(meta.entry_count.has_value());
  EXPECT_EQ(*meta.entry_count, 1u);
  EXPECT_FALSE(meta.title.has_value());
  EXPECT_FALSE(meta.author.has_value());
}

TEST(PdfFile, link_annotations_render_as_anchors) {
  const std::string pdf = link_annotations_mini_pdf();
  for (const PdfTextMode mode :
       {PdfTextMode::dual_layer, PdfTextMode::single_layer}) {
    const std::string html = render_html(pdf, mode);
    EXPECT_TRUE(contains(html, R"(id="p1")"))
        << "mode " << static_cast<int>(mode);
    EXPECT_TRUE(contains(html, R"(id="p3")"))
        << "mode " << static_cast<int>(mode);
    EXPECT_TRUE(contains(
        html,
        R"(href="http://example.com/?a=1&amp;b=2" target="_blank" rel="noopener noreferrer")"))
        << "mode " << static_cast<int>(mode);
    EXPECT_TRUE(contains(html, R"(href="#p2" style=)"))
        << "mode " << static_cast<int>(mode);
    EXPECT_TRUE(contains(html, R"(href="#p3" style=)"))
        << "mode " << static_cast<int>(mode);
    // The `javascript:` action is not emitted as a link.
    EXPECT_FALSE(contains(html, "javascript:alert"))
        << "mode " << static_cast<int>(mode);
  }
}

// A `/Rect` with an indirect corner still links. An `/Annots` entry that is
// no dictionary, or an `/Annots` that is no array, is skipped.
TEST(PdfFile, malformed_annotations_are_skipped) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Annots [9 0 R 5 0 R null] >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Annots 6 0 R >>")
      .object("<< /Type /Annot /Subtype /Link /Rect [6 0 R 700 200 720] "
              "/A << /S /URI /URI (http://example.com/) >> >>")
      .object("100");
  const std::string html = render_html(
      builder.trailer("/Root 1 0 R").build_classic(), PdfTextMode::dual_layer);
  EXPECT_TRUE(contains(html, R"(href="http://example.com/")"));
  EXPECT_TRUE(contains(html, R"(id="p2")"));
}

TEST(PdfFile, a_relative_uri_links_only_with_external_content) {
  const std::string pdf = link_annotations_mini_pdf();
  EXPECT_FALSE(
      contains(render_html(pdf, PdfTextMode::dual_layer), "other.pdf"));

  HtmlConfig config;
  config.allow_external_content = true;
  const std::string html =
      render_path(make_service(pdf, config), "document.html");
  EXPECT_TRUE(contains(html, R"(href="other.pdf" style=)"));
}

TEST(PdfFile, anisotropic_placement_does_not_space_out_glyphs) {
  const std::string tight = render_html(
      text_mini_pdf("BT /F1 12 Tf 0.9 0 0 1 72 700 Tm (H) Tj (i) Tj ET"),
      PdfTextMode::dual_layer);
  EXPECT_TRUE(contains(tight, ">H</span>"));
  EXPECT_TRUE(contains(tight, ">i</span>"));
  EXPECT_FALSE(contains(tight, R"(<span class="sg)"));

  const std::string spaced =
      render_html(text_mini_pdf("BT /F1 12 Tf 0.9 0 0 1 72 700 Tm (H) Tj (i) "
                                "Tj 0.9 0 0 1 200 700 Tm (t) Tj (o) Tj ET"),
                  PdfTextMode::dual_layer);
  EXPECT_TRUE(contains(spaced, R"(<span class="sg)"));
}

// Runs one CSS matrix can place share a selection block and carry the PDF's
// advances as widths, rather than each getting a box shrink-wrapped around the
// fallback font. A whitespace-only run has no `.sr`, so the spacer takes its
// advance.
TEST(PdfFile, matrix_runs_flow_into_one_selection_block) {
  const std::string html =
      render_html(text_mini_pdf("BT /F1 12 Tf 0.9 0 0 1 72 700 Tm "
                                "(H) Tj (i) Tj ( ) Tj (t) Tj (o) Tj ET"),
                  PdfTextMode::dual_layer);

  // `.t ... i` is the selection layer's block; the glyph layer keeps one per
  // matrix run and is not what this asserts.
  EXPECT_EQ(count(html, R"( i">)"), 1u);
  EXPECT_TRUE(contains(html, ">Hi</span>"));
  EXPECT_TRUE(contains(html, ">to</span>"));
  // Both words and the space between them carry a PDF-derived width.
  EXPECT_EQ(count(html, R"(<span class="sr f0 w)"), 2u);
  EXPECT_EQ(count(html, R"(<span class="sg f0 w)"), 1u);
}

// A word break with no gap in the PDF still gets a spacer of a stated width:
// without one the spacer takes the space advance of the fallback font, and the
// selection drifts off the glyphs by that much at every word.
TEST(PdfFile, gapless_word_break_spacer_has_a_width) {
  const std::string html = render_html(
      text_mini_pdf("BT /F1 12 Tf 72 700 Td (Hello) Tj ( world) Tj ET"),
      PdfTextMode::dual_layer);

  EXPECT_EQ(count(html, R"(<span class="sg f0 w)"), 1u);
  EXPECT_FALSE(contains(html, R"(<span class="sg f0">)"));
}

// A run that starts inside the previous one pulls the selection back by the
// overlap, rather than being pushed to the previous run's end.
TEST(PdfFile, overlapping_run_pulls_the_selection_back) {
  const std::string html = render_html(
      text_mini_pdf("BT /F1 12 Tf 72 700 Td (Hello) Tj 22 0 Td ( world) Tj ET"),
      PdfTextMode::dual_layer);

  EXPECT_TRUE(contains(html, R"(<span class="sr f0 ml)"));
  EXPECT_TRUE(contains(html, "margin-left:-"));
}

// The advance of a real leading space goes to the spacer, not to the run that
// drops the space from its text: one letter cannot be justified over it.
TEST(PdfFile, leading_space_advance_goes_to_the_spacer) {
  const std::string html =
      render_html(text_mini_pdf("BT /F1 12 Tf 72 700 Td (Hello) Tj ( a) Tj ET"),
                  PdfTextMode::dual_layer);

  // Helvetica: the space is 278 and the `a` is 556 units wide, at 12pt and
  // in the layer's local scale of 1.5
  EXPECT_TRUE(contains(html, "{width:5pt}"));
  EXPECT_TRUE(contains(html, "{width:10.01pt}"));
  EXPECT_FALSE(contains(html, "{width:15.01pt}"));
}

// A gap after a space widens the span that holds the space. A margin on the
// next run is not highlighted, so the space shows narrower than the gap.
TEST(PdfFile, gap_after_a_space_widens_the_spacer) {
  const std::string html = render_html(
      text_mini_pdf(
          "BT /F1 12 Tf 72 700 Td (Hello) Tj ( ) Tj 40 0 Td (world) Tj ET"),
      PdfTextMode::dual_layer);

  EXPECT_TRUE(contains(html, "{width:19pt}"));
  EXPECT_FALSE(contains(html, R"(<span class="sr f0 ml)"));
}

TEST(PdfFile, gap_after_a_trailing_space_widens_the_run) {
  const std::string html = render_html(
      text_mini_pdf("BT /F1 12 Tf 72 700 Td (Hello ) Tj 40 0 Td (world) Tj ET"),
      PdfTextMode::dual_layer);

  EXPECT_TRUE(contains(html, "{width:60pt}"));
  EXPECT_FALSE(contains(html, R"(<span class="sr f0 ml)"));
}

// A run of one letter cannot be justified to its width without a second
// justification opportunity, which the pseudo-element gives and copy skips.
TEST(PdfFile, selection_run_is_justified_after_its_last_letter) {
  const std::string html =
      render_html(text_mini_pdf("BT /F1 12 Tf 72 700 Td (a) Tj ET"),
                  PdfTextMode::dual_layer);

  EXPECT_TRUE(contains(html, R"(.sr::after{content:"";display:inline-block})"));
}

TEST(PdfFile, page_views_link_between_page_files) {
  const std::string pdf = link_annotations_mini_pdf();
  const std::string html = render_html(pdf, PdfTextMode::dual_layer,
                                       /*path=*/"page0.html");
  EXPECT_TRUE(contains(html, R"(id="p1")"));
  EXPECT_FALSE(contains(html, R"(id="p2")"));
  EXPECT_TRUE(contains(html, R"(href="page1.html" style=)"));
  EXPECT_TRUE(contains(html, R"(href="page2.html" style=)"));

  const std::string page3 = render_html(pdf, PdfTextMode::dual_layer,
                                        /*path=*/"page2.html");
  EXPECT_TRUE(contains(page3, R"(id="p3")"));
}

TEST(PdfFile, page_views_are_listed) {
  const HtmlService service =
      make_service(link_annotations_mini_pdf(), HtmlConfig());
  const HtmlViews &views = service.list_views();
  ASSERT_EQ(views.size(), 4);
  EXPECT_EQ(views.at(0).name(), "document");
  EXPECT_EQ(views.at(0).path(), "document.html");
  EXPECT_EQ(views.at(1).name(), "page1");
  EXPECT_EQ(views.at(1).path(), "page0.html");
  EXPECT_EQ(views.at(3).name(), "page3");
  EXPECT_EQ(views.at(3).path(), "page2.html");
}

// With a nested `page_output_file_name`, cross-page hrefs are emitted
// relative to the current page's own directory (the browser resolves them
// against the current document, not the output root).
TEST(PdfFile, page_views_nested_output_pattern_links_relatively) {
  const std::string pdf = link_annotations_mini_pdf();

  {
    // Constant directory: siblings link by bare file name.
    HtmlConfig config;
    config.page_output_file_name = "pages/page{index}.html";
    const HtmlService service = make_service(pdf, config);
    EXPECT_EQ(service.list_views().at(1).path(), "pages/page0.html");
    const std::string html = render_path(service, "pages/page0.html");
    EXPECT_TRUE(contains(html, R"(href="page1.html" style=)"));
    EXPECT_FALSE(contains(html, R"(href="pages/page1.html")"));
  }

  {
    // Per-page directory: siblings climb out of their own directory.
    HtmlConfig config;
    config.page_output_file_name = "p{index}/index.html";
    const HtmlService service = make_service(pdf, config);
    const std::string html = render_path(service, "p0/index.html");
    EXPECT_TRUE(contains(html, R"(href="../p1/index.html" style=)"));
    EXPECT_TRUE(contains(html, R"(href="../p2/index.html" style=)"));
  }
}

// `page_range_end` caps the rendered pages and views; internal links to pages
// beyond the range are dropped rather than left dangling.
TEST(PdfFile, page_range_end_caps_pages_views_and_links) {
  HtmlConfig config;
  config.page_range_end = 2;
  const HtmlService service = make_service(link_annotations_mini_pdf(), config);

  const HtmlViews &views = service.list_views();
  ASSERT_EQ(views.size(), 3);
  EXPECT_EQ(views.at(2).path(), "page1.html");

  const std::string html = render_path(service, "document.html");
  EXPECT_TRUE(contains(html, R"(id="p2")"));
  EXPECT_FALSE(contains(html, R"(id="p3")"));
  // The direct `/Dest` to page 2 stays; the `/GoTo` to page 3 is dropped.
  EXPECT_TRUE(contains(html, R"(href="#p2")"));
  EXPECT_FALSE(contains(html, R"(href="#p3")"));

  EXPECT_THROW(render_path(service, "page2.html"), FileNotFound);
}

TEST(PdfFile, page_range_begin_keeps_global_numbering) {
  HtmlConfig config;
  config.page_range_begin = 1;
  const HtmlService service = make_service(link_annotations_mini_pdf(), config);

  const HtmlViews &views = service.list_views();
  ASSERT_EQ(views.size(), 3);
  EXPECT_EQ(views.at(1).name(), "page2");
  EXPECT_EQ(views.at(1).path(), "page1.html");
  EXPECT_EQ(views.at(2).name(), "page3");
  EXPECT_EQ(views.at(2).path(), "page2.html");

  const std::string html = render_path(service, "document.html");
  EXPECT_FALSE(contains(html, R"(id="p1")"));
  EXPECT_TRUE(contains(html, R"(id="p2")"));
  EXPECT_TRUE(contains(html, R"(id="p3")"));

  EXPECT_THROW(render_path(service, "page0.html"), FileNotFound);
}

TEST(PdfFile, one_image_on_two_pages_is_one_resource) {
  for (const PdfTextMode mode :
       {PdfTextMode::dual_layer, PdfTextMode::single_layer}) {
    HtmlConfig config;
    config.pdf_text_mode = mode;
    config.embed_images = false;

    const HtmlService service = make_service(shared_image_mini_pdf(), config);
    std::ostringstream out;
    const HtmlResources resources = service.write_html("document.html", out);

    std::vector<std::string> images;
    for (const auto &[resource, location] : resources) {
      if (resource.type() == HtmlResourceType::image) {
        images.push_back(resource.path());
        EXPECT_TRUE(location.has_value()) << "mode " << static_cast<int>(mode);
      }
    }
    ASSERT_EQ(images.size(), 1) << "mode " << static_cast<int>(mode);

    const std::string html = std::move(out).str();
    EXPECT_EQ(count(html, images.front()), 2)
        << "mode " << static_cast<int>(mode);
    EXPECT_EQ(count(html, "data:image"), 0)
        << "mode " << static_cast<int>(mode);
  }
}

TEST(PdfFile, embedded_images_stay_inline) {
  HtmlConfig config;
  config.embed_images = true;

  const HtmlService service = make_service(shared_image_mini_pdf(), config);
  std::ostringstream out;
  const HtmlResources resources = service.write_html("document.html", out);

  std::size_t images = 0;
  for (const auto &[resource, location] : resources) {
    if (resource.type() == HtmlResourceType::image) {
      ++images;
      EXPECT_FALSE(location.has_value());
    }
  }
  ASSERT_EQ(images, 1);

  const std::string html = std::move(out).str();
  EXPECT_EQ(count(html, "data:image/jpeg;base64,"), 2);
}

// A linked image is served back by the service, which is how the http server
// hands it to a browser.
TEST(PdfFile, linked_image_is_served_by_the_service) {
  HtmlConfig config;
  config.embed_images = false;

  const HtmlService service = make_service(shared_image_mini_pdf(), config);
  std::ostringstream out;
  const HtmlResources resources = service.write_html("document.html", out);

  std::string location;
  for (const auto &[resource, resource_location] : resources) {
    if (resource.type() == HtmlResourceType::image) {
      ASSERT_TRUE(resource_location.has_value());
      location = *resource_location;
    }
  }
  ASSERT_FALSE(location.empty());

  EXPECT_TRUE(service.exists(location));
  EXPECT_EQ(service.mimetype(location), "image/jpeg");
  EXPECT_EQ(render_path(service, location),
            "\xff\xd8\xff\xd9-not-really-a-jpeg");
}

// Every view names an image the same, so a host rendering them into one
// directory does not have one view's image overwrite another's.
TEST(PdfFile, views_agree_on_an_image_name) {
  HtmlConfig config;
  config.embed_images = false;

  const HtmlService service = make_service(two_image_mini_pdf(), config);

  // path -> the bytes served under it, across every view
  std::map<std::string, std::string> bytes_by_path;
  for (const auto *const view : {"document.html", "page0.html", "page1.html"}) {
    std::ostringstream out;
    for (const auto &[resource, location] : service.write_html(view, out)) {
      if (resource.type() != HtmlResourceType::image) {
        continue;
      }
      ASSERT_TRUE(location.has_value()) << view;
      std::ostringstream bytes;
      resource.write_resource(bytes);
      const auto [it, fresh] =
          bytes_by_path.try_emplace(*location, bytes.str());
      EXPECT_EQ(it->second, bytes.str())
          << "path " << *location << " means two images, seen in " << view;
    }
  }

  EXPECT_EQ(bytes_by_path.size(), 2);
}

// A `1 Tf` run with its size in `Tm` must not come out at `font-size:1pt`,
// which a browser's minimum font size would clamp up.
TEST(PdfFile, matrix_run_font_size_clears_a_minimum_font_size) {
  const std::string html =
      render_html(text_mini_pdf("BT /F1 1 Tf 10 0 0 20 50 700 Tm (Hi) Tj ET"),
                  PdfTextMode::dual_layer);

  EXPECT_FALSE(contains(html, "font-size:1pt"));
  EXPECT_TRUE(contains(html, "font-size:18pt"));
  // 10/18 and 20/18: the size the file asks for survives the blow-up.
  EXPECT_TRUE(contains(html, "matrix(0.555556,0,0,1.11111,0,0)"));
}

// A uniform run states its own size, and a small one is clamped just the same,
// so its block is laid out at the floor and scaled back by `.t`'s transform.
TEST(PdfFile, small_uniform_run_is_laid_out_at_the_floor_and_scaled_back) {
  const std::string html =
      render_html(text_mini_pdf("BT /F1 12 Tf 1 0 0 1 72 700 Tm (Hi) Tj ET"),
                  PdfTextMode::dual_layer);

  EXPECT_FALSE(contains(html, "font-size:12pt"));
  EXPECT_TRUE(contains(html, "font-size:18pt"));
  EXPECT_TRUE(contains(html, "transform:scale(0.666667)"));
}

// At the floor no browser clamps it, so the run is laid out and placed exactly
// as it asks to be — the blow-up is what a run needs, not what every run pays.
TEST(PdfFile, uniform_run_at_the_floor_keeps_its_own_font_size) {
  const std::string html =
      render_html(text_mini_pdf("BT /F1 24 Tf 1 0 0 1 72 700 Tm (Hi) Tj ET"),
                  PdfTextMode::dual_layer);

  EXPECT_TRUE(contains(html, "font-size:24pt"));
  // Only the print page scales; the text run keeps its font size.
  EXPECT_EQ(count(html, "transform:scale("), 1);
}

// A JPEG cannot hold an alpha, and the browser decodes it, so its `/SMask`
// travels apart as a png the image is masked with. Without it the transparent
// pixels show the colour the JPEG holds there, often black.
TEST(PdfFile, a_jpeg_keeps_its_soft_mask) {
  const std::string jpeg("\xff\xd8\xff\xd9", 4);
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] "
              "/Resources << /XObject << /Im1 5 0 R /Im2 7 0 R >> >> "
              "/Contents 4 0 R >>")
      .stream_object("", "q 50 0 0 50 10 10 cm /Im1 Do Q "
                         "q 50 0 0 50 100 10 cm /Im2 Do Q")
      .stream_object("/Type /XObject /Subtype /Image /Width 2 /Height 2 "
                     "/ColorSpace /DeviceRGB /BitsPerComponent 8 "
                     "/Filter /DCTDecode /SMask 6 0 R",
                     jpeg)
      .stream_object("/Type /XObject /Subtype /Image /Width 2 /Height 2 "
                     "/ColorSpace /DeviceGray /BitsPerComponent 8",
                     std::string("\x00\xff\xff\x00", 4))
      .stream_object("/Type /XObject /Subtype /Image /Width 2 /Height 2 "
                     "/ColorSpace /DeviceRGB /BitsPerComponent 8 "
                     "/Filter /DCTDecode",
                     jpeg);
  const std::string bytes = builder.trailer("/Root 1 0 R").build_classic();

  for (const PdfTextMode mode :
       {PdfTextMode::dual_layer, PdfTextMode::single_layer}) {
    const std::string html = render_html(bytes, mode);
    EXPECT_EQ(count(html, R"(mask-type="alpha" maskContentUnits)"), 1);
    EXPECT_EQ(count(html, R"( mask="url(#)"), 1);
    EXPECT_EQ(count(html, "data:image/jpeg"), 2);
  }
}

TEST(PdfFile, each_page_prints_on_a_sheet_of_its_own_size) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 792 612] >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>");
  const std::string bytes = builder.trailer("/Root 1 0 R").build_classic();

  for (const PdfTextMode mode :
       {PdfTextMode::dual_layer, PdfTextMode::single_layer}) {
    const std::string html = render_html(bytes, mode);
    EXPECT_EQ(count(html, "@page odr-61200x79200{size:8.5in 11in}"), 1);
    EXPECT_EQ(count(html, "@page odr-79200x61200{size:11in 8.5in}"), 1);
    EXPECT_EQ(count(html, "{page:odr-61200x79200}"), 1);
    EXPECT_EQ(count(html, "{page:odr-79200x61200}"), 1);
    EXPECT_TRUE(contains(html, "break-after:page"));

    HtmlConfig config;
    config.pdf_text_mode = mode;
    config.fragment = true;
    EXPECT_FALSE(contains(
        render_path(make_service(bytes, config), "document.html"), "@page"));
  }
}

TEST(PdfFile, fractional_page_heights_fit_print_without_clipping_content) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 >>")
      .object(
          "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595.2756 841.8898] >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 21 21] >>");
  const std::string bytes = builder.trailer("/Root 1 0 R").build_classic();
  for (const PdfTextMode mode :
       {PdfTextMode::dual_layer, PdfTextMode::single_layer}) {
    const std::string html = render_html(bytes, mode);
    EXPECT_EQ(count(html, R"(class="pc")"), 3);
    EXPECT_TRUE(
        contains(html, "height:11.6929in;--odr-pdf-height:11.6929138888889in"));
    EXPECT_TRUE(
        contains(html, ".pc{position:relative;width:100%;height:100%}"));
    EXPECT_TRUE(contains(html, "--odr-pdf-print-height:1122px"));
    EXPECT_TRUE(contains(html, "--odr-pdf-print-scale:0.999536994034136"));
    EXPECT_TRUE(contains(
        html, "--odr-pdf-print-height:1056px;--odr-pdf-print-scale:1"));
    EXPECT_TRUE(
        contains(html, "--odr-pdf-print-height:28px;--odr-pdf-print-scale:1"));
    EXPECT_TRUE(contains(html, "height:var(--odr-pdf-print-height)!important"));
    EXPECT_TRUE(contains(html, ".pc,.p>svg.an{height:var(--odr-pdf-height)}"));
    EXPECT_TRUE(contains(
        html, ".pc,.p>svg.an{transform:scale(var(--odr-pdf-print-scale))"));
  }
}

TEST(PdfFile, an_unencrypted_file_states_no_permissions) {
  const odr::PdfFile file(open_pdf(info_mini_pdf()));
  EXPECT_FALSE(file.has_permissions());
  EXPECT_THROW((void)file.permissions(), ValueNotStated);
}

// Revision 2 defines only bits 3 to 6: print allowed, the rest refused.
TEST(PdfFile, revision_2_permissions_stand_for_the_later_bits) {
  const odr::PdfFile file(open_pdf(permissions_mini_pdf(-60)));
  ASSERT_TRUE(file.has_permissions());
  const PdfPermissions permissions = file.permissions();
  EXPECT_TRUE(permissions.print);
  EXPECT_TRUE(permissions.print_high_quality);
  EXPECT_FALSE(permissions.copy);
  EXPECT_FALSE(permissions.copy_for_accessibility);
  EXPECT_FALSE(permissions.modify_contents);
  EXPECT_FALSE(permissions.assemble);
  EXPECT_FALSE(permissions.modify_annotations);
  EXPECT_FALSE(permissions.fill_forms);
}

TEST(PdfFile, permissions_are_ignored_unless_enforced) {
  const std::string html =
      render_html(permissions_mini_pdf(-64), PdfTextMode::dual_layer);
  EXPECT_FALSE(contains(html, "@media print{.odr-document{display:none"));
  EXPECT_FALSE(contains(html, R"(addEventListener("copy")"));
}

TEST(PdfFile, enforced_permissions_refuse_what_the_file_refuses) {
  HtmlConfig config;
  config.pdf_enforce_permissions = true;
  for (const PdfTextMode mode :
       {PdfTextMode::dual_layer, PdfTextMode::single_layer}) {
    config.pdf_text_mode = mode;

    const std::string none = render_path(
        make_service(permissions_mini_pdf(-64), config), "document.html");
    EXPECT_TRUE(contains(none, "@media print{.odr-document{display:none"));
    EXPECT_TRUE(contains(none, R"(addEventListener("copy")"));

    // -44 sets bits 3 and 5: print and copy
    const std::string all = render_path(
        make_service(permissions_mini_pdf(-44), config), "document.html");
    EXPECT_FALSE(contains(all, "@media print{.odr-document{display:none"));
    EXPECT_FALSE(contains(all, R"(addEventListener("copy")"));

    config.fragment = true;
    EXPECT_TRUE(
        contains(render_path(make_service(permissions_mini_pdf(-64), config),
                             "document.html"),
                 R"( oncopy="event.preventDefault();)"));
    EXPECT_FALSE(
        contains(render_path(make_service(permissions_mini_pdf(-44), config),
                             "document.html"),
                 " oncopy="));
    config.fragment = false;
  }
}
