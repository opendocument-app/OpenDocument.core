#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>
#include <odr/pdf.hpp>

#include <odr/internal/crypto/crypto_util.hpp>
#include <odr/internal/pdf/pdf_encryption.hpp>

#include <internal/pdf/pdf_test_file_builder.hpp>
#include <test_util.hpp>

#include <algorithm>
#include <map>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

#include <gtest/gtest.h>

using namespace odr;
using namespace odr::test;

namespace {

/// Two pages under one inheriting `Pages`; the first paints a line, a curve,
/// a run of text and an image, and carries two annotations.
std::string two_pages() {
  return pdf::PdfFileBuilder()
      .object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 "
              "/MediaBox [0 0 200 300] >>")
      .object("<< /Type /Page /Parent 2 0 R /CropBox [190 290 10 10] "
              "/Rotate 90 /Resources << /Font << /F1 5 0 R >> "
              "/XObject << /Im1 7 0 R >> >> /Contents 6 0 R "
              "/Annots [8 0 R << /Type /Annot /Subtype /Link "
              "/Rect [0 0 1 1] /Contents <FEFF00E4> >>] >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] "
              "/Resources << >> >>")
      .object("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
      .stream_object("", "q 1 0 0 RG 2 w 1 J 10 10 m 50 50 l S Q\n"
                         "q 0 0 1 rg 10 10 m 20 30 30 30 40 10 c f Q\n"
                         "BT /F1 12 Tf 20 30 Td (Hello) Tj ET\n"
                         "q 10 0 0 10 60 60 cm /Im1 Do Q\n")
      .stream_object("/Type /XObject /Subtype /Image /Width 1 /Height 1 "
                     "/ColorSpace /DeviceRGB /BitsPerComponent 8",
                     std::string("\xff\x00\x00", 3))
      .object("<< /Type /Annot /Subtype /Highlight /Rect [100 50 10 20] "
              "/Contents (Note) /C [1 0 0] >>")
      .trailer("/Root 1 0 R")
      .build_classic();
}

/// One page under a revision 2 `/Encrypt` with the user password `secret`.
std::string locked_page() {
  namespace security = internal::pdf::standard_security;
  const std::string o(32, 'o');
  const std::string id0 = "0123456789abcdef";
  const std::string key =
      security::compute_key_r2_r4("secret", o, -4, id0, 2, 5, true);
  const std::string u = security::compute_u_r2_r4(key, id0, 2);
  const std::string id = "<" + internal::crypto::util::hex_encode(id0) + ">";
  return pdf::PdfFileBuilder()
      .object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] >>")
      .object("<< /Filter /Standard /V 1 /R 2 /O <" +
              internal::crypto::util::hex_encode(o) + "> /U <" +
              internal::crypto::util::hex_encode(u) + "> /P -4 >>")
      .trailer("/Root 1 0 R /Encrypt 4 0 R /ID [" + id + " " + id + "]")
      .build_classic();
}

PdfDocument open_document(const std::string &bytes) {
  return open(File::from_memory(bytes)).as_pdf_file().document();
}

template <typename T>
std::vector<T> content_of(const std::vector<PdfContent> &content) {
  std::vector<T> result;
  for (const PdfContent &item : content) {
    if (const T *found = std::get_if<T>(&item)) {
      result.push_back(*found);
    }
  }
  return result;
}

} // namespace

TEST(PdfDocument, reads_the_page_tree) {
  const PdfDocument document = open_document(two_pages());

  ASSERT_EQ(document.page_count(), 2);
  const PdfPage first = document.page(0);
  EXPECT_EQ(first.index(), 0);
  EXPECT_EQ(first.reference(), PdfObjectReference(3, 0));
  EXPECT_EQ(first.media_box(), (PdfRect{0, 0, 200, 300}));
  EXPECT_EQ(first.crop_box(), (PdfRect{10, 10, 190, 290}));
  EXPECT_EQ(first.rotation(), 90);

  const PdfPage second = document.pages()[1];
  EXPECT_EQ(second.media_box(), (PdfRect{0, 0, 100, 100}));
  EXPECT_EQ(second.crop_box(), second.media_box());
  EXPECT_EQ(second.rotation(), 0);
  EXPECT_TRUE(second.annotations().empty());
  EXPECT_TRUE(second.content().empty());

  EXPECT_EQ(document.page(0), first);
  EXPECT_FALSE(first == second);
  EXPECT_THROW(std::ignore = document.page(2), std::out_of_range);
}

TEST(PdfDocument, reads_objects) {
  const PdfDocument document = open_document(two_pages());

  const PdfObject root = document.trailer().get("Root");
  ASSERT_EQ(root.type(), PdfObjectType::reference);
  EXPECT_EQ(root.as_reference(), PdfObjectReference(1, 0));
  EXPECT_EQ(root.as_reference().to_string(), "1 0 R");

  const PdfObject catalog = document.catalog();
  EXPECT_EQ(catalog.type(), PdfObjectType::dictionary);
  EXPECT_EQ(catalog.keys(), (std::vector<std::string>{"Pages", "Type"}));
  EXPECT_TRUE(catalog.has_key("Pages"));
  EXPECT_TRUE(catalog.get("Missing").is_null());

  const PdfObject pages = catalog.get("Pages").resolve();
  EXPECT_EQ(pages.get("Count").as_integer(), 2);
  EXPECT_EQ(pages.get("Count").as_real(), 2.0);
  EXPECT_EQ(pages.get("Kids").size(), 2);
  EXPECT_EQ(pages.get("Kids").at(1).as_reference(), PdfObjectReference(4, 0));
  EXPECT_THROW(std::ignore = pages.get("Kids").at(2), std::out_of_range);
  EXPECT_EQ(pages.get("MediaBox").at(3).as_integer(), 300);

  const PdfObject font = document.object({5, 0});
  EXPECT_EQ(font.get("BaseFont").as_name(), "Helvetica");
  EXPECT_THROW(std::ignore = font.get("BaseFont").as_string(), ValueNotStated);
  EXPECT_THROW(std::ignore = font.get("BaseFont").as_integer(), ValueNotStated);
  EXPECT_THROW(std::ignore = font.get("BaseFont").get("x"), ValueNotStated);

  EXPECT_TRUE(document.object({99, 0}).is_null());
  EXPECT_EQ(document.object({8, 0}).get("Contents").as_string(), "Note");
}

TEST(PdfDocument, reads_annotations) {
  const std::vector<PdfAnnotation> annotations =
      open_document(two_pages()).page(0).annotations();
  ASSERT_EQ(annotations.size(), 2);

  const PdfAnnotation &highlight = annotations[0];
  EXPECT_TRUE(highlight.has_reference());
  EXPECT_EQ(highlight.reference(), PdfObjectReference(8, 0));
  EXPECT_EQ(highlight.subtype(), "Highlight");
  ASSERT_TRUE(highlight.has_rect());
  EXPECT_EQ(highlight.rect(), (PdfRect{10, 20, 100, 50}));
  ASSERT_TRUE(highlight.has_contents());
  EXPECT_EQ(highlight.contents(), "Note");
  ASSERT_TRUE(highlight.has_color());
  EXPECT_EQ(highlight.color().rgb(), 0xff0000);
  EXPECT_TRUE(highlight.content().empty());
  EXPECT_EQ(highlight.object().get("Subtype").as_name(), "Highlight");

  const PdfAnnotation &link = annotations[1];
  EXPECT_FALSE(link.has_reference());
  EXPECT_THROW(std::ignore = link.reference(), ValueNotStated);
  EXPECT_EQ(link.subtype(), "Link");
  EXPECT_EQ(link.contents(), "\xc3\xa4");
  EXPECT_FALSE(link.has_color());
  EXPECT_THROW(std::ignore = link.color(), ValueNotStated);
}

TEST(PdfDocument, reads_fonts_and_images) {
  const PdfPage page = open_document(two_pages()).page(0);

  const std::vector<PdfFont> fonts = page.fonts();
  ASSERT_EQ(fonts.size(), 1);
  EXPECT_EQ(fonts[0].reference(), PdfObjectReference(5, 0));
  EXPECT_EQ(fonts[0].subtype(), "Type1");
  ASSERT_TRUE(fonts[0].has_name());
  EXPECT_EQ(fonts[0].name(), "Helvetica");
  EXPECT_FALSE(fonts[0].is_embedded());

  const std::vector<PdfImage> images = page.images();
  ASSERT_EQ(images.size(), 1);
  EXPECT_EQ(images[0].reference(), PdfObjectReference(7, 0));
  EXPECT_EQ(images[0].width(), 1);
  EXPECT_EQ(images[0].height(), 1);
  EXPECT_EQ(images[0].mime_type(), "image/png");
  EXPECT_FALSE(images[0].data().empty());
  EXPECT_EQ(images[0].object().get("Subtype").as_name(), "Image");
}

TEST(PdfDocument, reads_page_content) {
  const PdfPage page = open_document(two_pages()).page(0);
  const std::vector<PdfContent> content = page.content();
  ASSERT_EQ(content.size(), 4);

  const std::vector<PdfPath> paths = content_of<PdfPath>(content);
  ASSERT_EQ(paths.size(), 2);
  const PdfPath &line = paths[0];
  EXPECT_TRUE(line.stroke());
  EXPECT_FALSE(line.fill());
  EXPECT_EQ(line.stroke_color().rgb(), 0xff0000);
  EXPECT_EQ(line.line_width(), 2);
  EXPECT_EQ(line.line_cap(), PdfLineCap::round);
  ASSERT_EQ(line.subpaths().size(), 1);
  EXPECT_EQ(line.subpaths()[0].start, (PdfPoint{10, 10}));
  ASSERT_EQ(line.subpaths()[0].segments.size(), 1);
  EXPECT_EQ(line.subpaths()[0].segments[0].type, PdfPathSegmentType::line);
  EXPECT_EQ(line.subpaths()[0].segments[0].end, (PdfPoint{50, 50}));

  const PdfPath &curve = paths[1];
  EXPECT_TRUE(curve.fill());
  EXPECT_FALSE(curve.has_fill_pattern());
  EXPECT_EQ(curve.fill_color().rgb(), 0x0000ff);
  ASSERT_EQ(curve.subpaths()[0].segments.size(), 1);
  const PdfPathSegment &cubic = curve.subpaths()[0].segments[0];
  EXPECT_EQ(cubic.type, PdfPathSegmentType::cubic);
  EXPECT_EQ(cubic.control1, (PdfPoint{20, 30}));
  EXPECT_EQ(cubic.control2, (PdfPoint{30, 30}));
  EXPECT_EQ(cubic.end, (PdfPoint{40, 10}));

  const std::vector<PdfText> texts = content_of<PdfText>(content);
  ASSERT_EQ(texts.size(), 1);
  EXPECT_EQ(texts[0].text(), "Hello");
  EXPECT_EQ(texts[0].size(), 12);
  EXPECT_EQ(texts[0].transform().e, 20);
  EXPECT_EQ(texts[0].transform().f, 30);
  EXPECT_GT(texts[0].width(), 0);
  EXPECT_EQ(texts[0].rendering_mode(), PdfTextRenderingMode::fill);
  ASSERT_TRUE(texts[0].has_font());
  EXPECT_EQ(texts[0].font(), page.fonts()[0]);

  const std::vector<PdfImageDraw> draws = content_of<PdfImageDraw>(content);
  ASSERT_EQ(draws.size(), 1);
  EXPECT_EQ(draws[0].transform(), (PdfMatrix{10, 0, 0, 10, 60, 60}));
  ASSERT_TRUE(draws[0].has_image());
  EXPECT_EQ(draws[0].image(), page.images()[0]);
  EXPECT_EQ(draws[0].data(), page.images()[0].data());
}

TEST(PdfDocument, a_locked_file_parses_once_decrypted) {
  const PdfFile file = open(File::from_memory(locked_page())).as_pdf_file();
  ASSERT_TRUE(file.password_encrypted());
  EXPECT_THROW(std::ignore = file.document(), FileEncryptedError);
  EXPECT_EQ(file.decrypt("secret").document().page_count(), 1);
}

TEST(PdfDocument, only_a_file_that_a_page_names_is_read) {
  const PdfFile file = open(File::from_memory(two_pages())).as_pdf_file();
  const std::map<std::string, PdfFile> sources{
      {"locked", open(File::from_memory(locked_page())).as_pdf_file()}};
  std::ostringstream out;
  EXPECT_NO_THROW(
      file.annotate(R"({"version": 3, "pages": [{"page": 0}]})", sources, out));
  EXPECT_THROW(file.annotate(R"({"version": 3, "pages": [
                   {"page": 0}, {"source": "locked", "page": 0}]})",
                             sources, out),
               FileEncryptedError);
}

TEST(PdfDocument, handles_outlive_the_file_and_document) {
  std::vector<PdfAnnotation> annotations;
  PdfObject kids = [] {
    const PdfDocument document = open_document(two_pages());
    return document.catalog().get("Pages").resolve().get("Kids");
  }();
  {
    const PdfDocument document = open_document(two_pages());
    annotations = document.page(0).annotations();
  }
  EXPECT_EQ(kids.at(0).resolve().get("Rotate").as_integer(), 90);
  ASSERT_EQ(annotations.size(), 2);
  EXPECT_EQ(annotations[0].contents(), "Note");
}

TEST(PdfDocument, every_corpus_pdf_lists_its_pages) {
  const std::vector<TestFile> files =
      TestData::test_files(FileType::portable_document_format);
  if (files.empty()) {
    GTEST_SKIP() << "No pdf corpus available";
  }
  for (const TestFile &test_file : files) {
    SCOPED_TRACE(test_file.short_path);
    PdfFile file =
        open(test_file.absolute_path, DecodeOptions::as(test_file.type))
            .as_pdf_file();
    if (test_file.password.has_value()) {
      file = file.decrypt(*test_file.password);
    }
    const PdfDocument document = file.document();
    if (const std::optional<std::uint32_t> count = file.file_meta().entry_count;
        count.has_value()) {
      EXPECT_EQ(document.page_count(), *count);
    }
    for (const PdfPage &page : document.pages()) {
      std::ignore = page.content();
      std::ignore = page.fonts();
      std::ignore = page.images();
      for (const PdfAnnotation &annotation : page.annotations()) {
        std::ignore = annotation.subtype();
        std::ignore = annotation.content();
      }
    }
  }
}

TEST(PdfDocument, writes_pages_of_several_documents) {
  std::vector<PdfPageEdit> pages;
  {
    const PdfDocument first = open_document(two_pages());
    const PdfDocument second = open_document(two_pages());
    pages = {PdfPageEdit::of(first.page(1)), PdfPageEdit::blank().rotated(90),
             PdfPageEdit::of(second.page(0)).rotated(-90),
             PdfPageEdit::of(second.page(0)),
             PdfPageEdit::of(first.page(0)).rotated(90).rotated(270)};
  }
  std::ostringstream out;
  write_pdf(pages, out);

  const PdfDocument written = open_document(out.str());
  ASSERT_EQ(written.page_count(), 5);
  EXPECT_EQ(written.page(0).media_box(), (PdfRect{0, 0, 100, 100}));
  EXPECT_EQ(written.page(1).media_box(), (PdfRect{0, 0, 100, 100}));
  EXPECT_EQ(written.page(1).rotation(), 90);
  EXPECT_TRUE(written.page(1).content().empty());
  EXPECT_EQ(written.page(2).rotation(), 0);
  EXPECT_EQ(written.page(3).rotation(), 90);
  EXPECT_EQ(written.page(4).rotation(), 90);
  EXPECT_EQ(written.page(2).fonts()[0].reference(),
            written.page(3).fonts()[0].reference());
  for (const std::size_t i : {2, 3, 4}) {
    const std::vector<PdfText> text =
        content_of<PdfText>(written.page(i).content());
    ASSERT_EQ(text.size(), 1);
    EXPECT_EQ(text[0].text(), "Hello");
    EXPECT_EQ(written.page(i).annotations().at(0).contents(), "Note");
  }
}

TEST(PdfDocument, writing_leaves_the_source_as_it_was) {
  const PdfFile locked = open(File::from_memory(locked_page())).as_pdf_file();
  const PdfDocument document = locked.decrypt("secret").document();
  const std::vector pages{PdfPageEdit::of(document.page(0)).rotated(90)};
  std::ostringstream once;
  write_pdf(pages, once);
  std::ostringstream again;
  write_pdf(pages, again);

  EXPECT_EQ(once.str(), again.str());
  EXPECT_EQ(document.page_count(), 1);
  EXPECT_EQ(document.page(0).rotation(), 0);
  EXPECT_EQ(open_document(once.str()).page(0).rotation(), 90);
}

TEST(PdfDocument, refuses_pages_it_cannot_write) {
  const PdfDocument document = open_document(two_pages());
  const PdfPageEdit page = PdfPageEdit::of(document.page(0));
  EXPECT_EQ(page.page(), document.page(0));
  EXPECT_THROW(std::ignore = PdfPageEdit::blank().page(), ValueNotStated);
  std::ostringstream out;
  EXPECT_THROW(write_pdf({}, out), std::invalid_argument);
  EXPECT_THROW(write_pdf(std::vector{PdfPageEdit::blank()}, out),
               std::invalid_argument);
  EXPECT_THROW(write_pdf(std::vector{page.rotated(45)}, out),
               std::invalid_argument);
  EXPECT_TRUE(out.str().empty());
}
