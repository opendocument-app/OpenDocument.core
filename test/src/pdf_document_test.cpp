#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>
#include <odr/pdf.hpp>

#include <odr/internal/crypto/crypto_util.hpp>
#include <odr/internal/pdf/pdf_encryption.hpp>

#include <internal/pdf/pdf_test_file_builder.hpp>
#include <test_util.hpp>

#include <algorithm>
#include <string>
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

TEST(PdfDocument, a_locked_file_parses_once_decrypted) {
  const PdfFile file = open(File::from_memory(locked_page())).as_pdf_file();
  ASSERT_TRUE(file.password_encrypted());
  EXPECT_THROW(std::ignore = file.document(), FileEncryptedError);
  EXPECT_EQ(file.decrypt("secret").document().page_count(), 1);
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
