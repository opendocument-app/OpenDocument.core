#include <odr/exceptions.hpp>
#include <odr/logger.hpp>

#include <odr/internal/common/file.hpp>
#include <odr/internal/pdf/pdf_color.hpp>
#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_graphics_operator.hpp>

#include <test_util.hpp>

#include <internal/font/sfnt_test_util.hpp>
#include <internal/font/type1_test_util.hpp>
#include <internal/pdf/pdf_test_file_builder.hpp>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

using namespace odr::internal;
using namespace odr::internal::pdf;
using namespace odr::test;
using PdfFileBuilder = odr::test::pdf::PdfFileBuilder;

namespace {

/// Null rather than undefined behaviour when the parse fell short, so the
/// caller's `ASSERT_NE` reports instead of the test crashing.
const Page *first_page(const Document &document) {
  const auto &kids = document.catalog->pages->kids;
  return kids.empty() ? nullptr : dynamic_cast<Page *>(kids.front());
}

const Font *first_page_font(const Document &document, const std::string &name) {
  const auto *page = first_page(document);
  if (page == nullptr || page->resources == nullptr) {
    return nullptr;
  }
  return page->resources->font.at(name);
}

} // namespace

namespace {

std::string two_object_mini_pdf(const bool classic) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << >> /Contents 4 0 R >>")
      .stream_object("", "BT ET")
      .trailer("/Root 1 0 R");
  return classic ? builder.build_classic() : builder.build_xref_stream();
}

void check_mini_pdf(const std::string &pdf) {
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));

  const std::unique_ptr<Document> document = parser.parse_document();

  ASSERT_EQ(document->catalog->pages->kids.size(), 1);
  ASSERT_EQ(document->catalog->pages->kids.size(), 1);
  const auto *page =
      dynamic_cast<Page *>(document->catalog->pages->kids.front());
  ASSERT_NE(page, nullptr);
  ASSERT_EQ(page->contents_reference.size(), 1);
  EXPECT_EQ(parser.read_decoded_stream(page->contents_reference.front()),
            "BT ET");
}

} // namespace

TEST(DocumentParser, mini_pdf_with_classic_xref_table) {
  check_mini_pdf(two_object_mini_pdf(true));
}

TEST(DocumentParser, mini_pdf_with_xref_stream) {
  const std::string pdf = two_object_mini_pdf(false);

  const DocumentParser parser(std::make_unique<std::istringstream>(pdf));

  // 4 objects, the cross-reference stream itself, and the free head
  EXPECT_EQ(parser.xref().table.size(), 6);
  EXPECT_TRUE(parser.xref().table.at(ObjectReference(5, 0)).is_used());

  check_mini_pdf(pdf);
}

namespace {

void check_fixture_parses(const std::string &short_path,
                          const std::string &password = "") {
  SCOPED_TRACE(short_path);

  const auto file =
      std::make_shared<DiskFile>(TestData::test_file_path(short_path));

  DocumentParser parser(file->stream());
  if (parser.authenticator().has_value()) {
    parser.authenticate(password);
  }

  const std::unique_ptr<Document> document = parser.parse_document();

  const std::vector<Page *> pages = document->collect_pages();

  EXPECT_FALSE(pages.empty());

  for (const Page *page : pages) {
    for (const auto &content_reference : page->contents_reference) {
      EXPECT_FALSE(parser.read_decoded_stream(content_reference).empty());
    }
  }
}

} // namespace

TEST(DocumentParser, classic_xref_fixture) {
  check_fixture_parses("odr-public/pdf/style-various-1.pdf");
}

TEST(DocumentParser, encrypted_rc4_fixture) {
  // R 2 / RC4-40, owner-locked: opens with the empty user password.
  check_fixture_parses("odr-public/pdf/Casio_WVA-M650-7AJF.pdf");
}

TEST(DocumentParser, encrypted_aes256_fixture) {
  // R 6 / V 5 / AESV3; password from the private-fixture index.csv. The
  // submodule is not always present, so skip when the file is absent.
  const std::string path = "odr-private/pdf/encrypted_fontfile3_opentype.pdf";
  if (!std::filesystem::exists(TestData::test_file_path(path))) {
    GTEST_SKIP() << "private fixture not available";
  }
  check_fixture_parses(path, "sample-user-password");
}

// An owner-locked AES-128 file whose `/CF` and the filter in it are indirect
// opens with the empty password. `/O` and `/U` from `qpdf --encrypt "" owner`.
TEST(DocumentParser, indirect_crypt_filter) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] "
              "/Resources << >> >>")
      .object("<< /CF 5 0 R /Filter /Standard /Length 128 "
              "/O <566fa873ee33c797cd3b904fdadf814a"
              "fa34df9a38f6ed41b984e2c6da2aa6f5> /P -4 /R 4 "
              "/StmF /StdCF /StrF /StdCF "
              "/U <a4955e25d10df3fc007d49ad3c028be8"
              "0021446990b9e4114071a4d9104984c1> /V 4 >>")
      .object("<< /StdCF 6 0 R >>")
      .object("<< /AuthEvent /DocOpen /CFM /AESV2 /Length 16 >>")
      .trailer("/Root 1 0 R /Encrypt 4 0 R "
               "/ID [<ece863d2cab56b9272148c221f425bbd> "
               "<ece863d2cab56b9272148c221f425bbd>]");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  EXPECT_TRUE(parser.is_encrypted());
  ASSERT_TRUE(parser.authenticator().has_value());
  EXPECT_TRUE(parser.authenticate(""));
  EXPECT_EQ(parser.parse_document()->collect_pages().size(), 1);
}

// The render path re-opens an encrypted file with the authenticated decryptor
// (carried from the initial open) instead of the password. Deriving it once and
// replaying it must decrypt the document just as the password does.
TEST(DocumentParser, reopen_with_decryptor) {
  const std::string short_path = "odr-public/pdf/Casio_WVA-M650-7AJF.pdf";
  const auto file =
      std::make_shared<DiskFile>(TestData::test_file_path(short_path));

  // Authenticate via the empty user password (owner-locked file) and keep the
  // decryptor.
  std::optional<Decryptor> decryptor;
  {
    const DocumentParser parser(file->stream());
    decryptor = parser.authenticator().value().authenticate("").value();
  }

  // Re-open with the decryptor only; content streams must still decrypt.
  {
    DocumentParser parser(file->stream(), decryptor);
    const std::unique_ptr<Document> document = parser.parse_document();
    const std::vector<Page *> pages = document->collect_pages();
    EXPECT_FALSE(pages.empty());
    for (const Page *page : pages) {
      for (const auto &content_reference : page->contents_reference) {
        EXPECT_FALSE(parser.read_decoded_stream(content_reference).empty());
      }
    }
  }
}

// Reading an encrypted file without authenticating must throw rather than serve
// undecrypted bytes. The file reports as encrypted but not authenticated.
TEST(DocumentParser, read_without_authentication_throws) {
  const auto file = std::make_shared<DiskFile>(
      TestData::test_file_path("odr-public/pdf/Casio_WVA-M650-7AJF.pdf"));

  DocumentParser parser(file->stream());
  EXPECT_TRUE(parser.is_encrypted());
  EXPECT_FALSE(parser.is_authenticated());

  EXPECT_THROW((void)parser.parse_document(), odr::UnauthenticatedReadError);
}

// `/Contents` entries that are no stream (iLovePDF writes `null`, an
// incremental update frees one, PDFsam points at a dictionary) are skipped.
TEST(DocumentParser, contents_that_are_not_streams) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 6 0 R] /Count 2 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 10] "
              "/Contents [null 4 0 R 5 0 R 9 0 R] >>")
      .stream_object("", "BT ET")
      .object("<< /Type /Font >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 10] "
              "/Contents 9 0 R >>")
      .trailer("/Root 1 0 R");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  ASSERT_EQ(pages.size(), 2);
  ASSERT_EQ(pages[0]->contents_reference.size(), 1);
  EXPECT_EQ(pages[0]->contents_reference[0], ObjectReference(4, 0));
  EXPECT_TRUE(pages[1]->contents_reference.empty());
}

// A page written directly into `/Kids` has no reference of its own.
TEST(DocumentParser, direct_page_in_kids) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Count 2 /MediaBox [0 0 10 20] /Kids [3 0 R "
              "<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>] >>")
      .object("<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>")
      .stream_object("", "BT ET")
      .trailer("/Root 1 0 R");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  ASSERT_EQ(pages.size(), 2);
  EXPECT_EQ(pages[0]->object_reference, ObjectReference(3, 0));
  EXPECT_EQ(pages[1]->object_reference, ObjectReference());
  EXPECT_EQ(pages[1]->media_box.y2, 20.0);
  EXPECT_EQ(pages[1]->contents_reference.size(), 1);
}

// A catalog whose `/Pages` is the page itself.
TEST(DocumentParser, pages_is_a_page) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Page /MediaBox [0 0 10 20] /Contents 3 0 R >>")
      .stream_object("", "BT ET")
      .trailer("/Root 1 0 R");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  ASSERT_EQ(pages.size(), 1);
  EXPECT_EQ(pages[0]->object_reference, ObjectReference(2, 0));
  EXPECT_EQ(pages[0]->media_box.y2, 20.0);
}

// Resource entries of the wrong type are dropped, not fatal: a font that is a
// number (Adlib), an XObject without a stream, a table that is no dictionary.
TEST(DocumentParser, resources_of_the_wrong_type) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 7 0 R] /Count 2 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 10] "
              "/Resources << /Font << /F1 4 0 R /F2 9 0 R >> "
              "/XObject << /X1 5 0 R /X2 6 0 R >> /ColorSpace 7 >> >>")
      .object("12")
      .object("<< /Type /XObject /Subtype /Form /BBox [0 0 1 1] >>")
      .object("null")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 10] "
              "/Resources [1 2] >>")
      .trailer("/Root 1 0 R");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  ASSERT_EQ(pages.size(), 2);
  EXPECT_TRUE(pages[0]->resources->font.empty());
  ASSERT_EQ(pages[0]->resources->x_object.size(), 1);
  EXPECT_NE(pages[0]->resources->x_object.at("X1")->subtype,
            XObject::Subtype::form);
  EXPECT_TRUE(pages[0]->resources->color_space.empty());
}

// A node without a known `/Type` is a `/Pages` if it has `/Kids`, else a page.
TEST(DocumentParser, untyped_page_tree_nodes) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>")
      .object("<< /Kids [5 0 R] /Count 1 /Parent 2 0 R >>")
      .object("<< /Type /Template /Parent 2 0 R /MediaBox [0 0 10 20] >>")
      .object("<< /Parent 3 0 R /MediaBox [0 0 30 40] >>")
      .trailer("/Root 1 0 R");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  ASSERT_EQ(pages.size(), 2);
  EXPECT_EQ(pages[0]->object_reference, ObjectReference(5, 0));
  EXPECT_EQ(pages[0]->media_box.y2, 40.0);
  EXPECT_EQ(pages[1]->object_reference, ObjectReference(4, 0));
}

// Once the file has been rebuilt, a page that still does not read is left out:
// a damaged object, a kid that loops back to its own node.
TEST(DocumentParser, unreadable_pages_are_skipped) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R 2 0 R] /Count 3 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [ 0 Resources 26 0 R >>")
      .trailer("/Root 1 0 R");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  EXPECT_TRUE(parser.is_recovered());
  ASSERT_EQ(pages.size(), 1);
  EXPECT_EQ(pages[0]->object_reference, ObjectReference(3, 0));
}

TEST(DocumentParser, inherited_page_attributes) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 7 0 R] /Count 3 "
              "/MediaBox [0 0 400 500] /Resources << >> /Rotate 90 >>")
      .object("<< /Type /Pages /Parent 2 0 R /Kids [4 0 R 5 0 R] /Count 2 "
              "/Rotate 180 >>")
      .object("<< /Type /Page /Parent 3 0 R /MediaBox [0 0 200 300] "
              "/Contents 6 0 R >>")
      .object("<< /Type /Page /Parent 3 0 R /MediaBox null /Resources null "
              "/Rotate null /Contents 6 0 R >>")
      .stream_object("", "BT ET")
      .object("<< /Type /Page /Parent 2 0 R /Contents 6 0 R >>")
      .trailer("/Root 1 0 R");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  ASSERT_EQ(pages.size(), 3);

  // page 4: own MediaBox, Rotate inherited from inner Pages, CropBox ←
  // MediaBox default, Resources inherited from root
  const Page *page4 = pages[0];
  EXPECT_EQ(page4->media_box.x2, 200.0);
  EXPECT_EQ(page4->media_box.y2, 300.0);
  EXPECT_EQ(page4->crop_box.x2,
            200.0); // CropBox ← MediaBox
  EXPECT_EQ(page4->rotate, 180);
  ASSERT_NE(page4->resources, nullptr);

  // page 5: explicit null entries count as absent (7.3.9), so everything
  // still inherits (MediaBox/Resources from root, Rotate from inner Pages)
  const Page *page5 = pages[1];
  EXPECT_EQ(page5->media_box.x2, 400.0);
  EXPECT_EQ(page5->media_box.y2, 500.0);
  EXPECT_EQ(page5->rotate, 180);
  ASSERT_NE(page5->resources, nullptr);

  // page 6: MediaBox/Rotate inherited from root only
  const Page *page6 = pages[2];
  EXPECT_EQ(page6->media_box.x2, 400.0);
  EXPECT_EQ(page6->rotate, 90);
}

namespace {

/// A mini-PDF whose single page references one composite (Type0) font `F0`:
/// `encoding` (a predefined CMap name) over a descendant `CIDFontType2` with an
/// `Adobe`/`Identity` `/CIDSystemInfo`, optionally carrying a 2-byte
/// `/ToUnicode` CMap (mapping the code 0x0041 to `A`) and, as object 8, a width
/// list that `widths` may refer to.
std::string composite_font_mini_pdf(const bool with_to_unicode,
                                    const std::string &encoding = "Identity-H",
                                    const std::string &widths = "0 [500 600]") {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /Font << /F0 5 0 R >> >> /Contents 4 0 R >>")
      .stream_object("", "BT ET")
      .object(std::string("<< /Type /Font /Subtype /Type0 /BaseFont /AAAAAA+X "
                          "/Encoding /") +
              encoding + " /DescendantFonts [6 0 R]" +
              (with_to_unicode ? " /ToUnicode 7 0 R >>" : " >>"))
      .object("<< /Type /Font /Subtype /CIDFontType2 /BaseFont /AAAAAA+X "
              "/CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) "
              "/Supplement 0 >> /CIDToGIDMap /Identity "
              "/DW 1000 /W [" +
              widths + "] >>");
  if (with_to_unicode) {
    builder
        .stream_object("", "1 begincodespacerange\n<0000> <FFFF>\n"
                           "endcodespacerange\n1 beginbfchar\n"
                           "<0041> <0041>\nendbfchar\n")
        .object("[500 600]");
  }
  return builder.trailer("/Root 1 0 R").build_classic();
}

/// A mini-PDF whose single page references one simple TrueType font `F1` with
/// `/FirstChar` 65, `/Widths` for `A`/`B`, and a `/FontDescriptor` carrying
/// `/MissingWidth`.
std::string simple_font_mini_pdf(const std::string &first = "65",
                                 const std::string &difference = "67") {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>")
      .stream_object("", "BT ET")
      // `/Encoding` remaps code 67 to a glyph absent from the AFM table, so its
      // advance can only come from `/MissingWidth` — not the substitute's
      // built-in code->width table, which the explicit encoding overrides.
      .object("<< /Type /Font /Subtype /TrueType /BaseFont /Helvetica "
              "/FirstChar " +
              first +
              " /LastChar 66 /Widths [500 600] "
              "/Encoding << /Differences [" +
              difference +
              " /customglyph] >> "
              "/FontDescriptor 6 0 R >>")
      .object("<< /Type /FontDescriptor /FontName /Helvetica "
              "/MissingWidth 250 >>");
  return builder.trailer("/Root 1 0 R").build_classic();
}

/// A mini-PDF whose page lists a form XObject `Fm0` (with a `/Matrix`). `Fm0`
/// and `Fm1` reference each other through their `/Resources`, forming a cycle
/// (Fm0 -> Fm1 -> Fm0).
std::string form_xobject_cycle_mini_pdf() {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /XObject << /Fm0 5 0 R >> >> /Contents 4 0 R >>")
      .stream_object("", "/Fm0 Do")
      .stream_object("/Type /XObject /Subtype /Form /BBox [0 0 100 100] "
                     "/Matrix [1 0 0 1 10 20] "
                     "/Resources << /XObject << /Fm1 6 0 R >> >>",
                     "/Fm1 Do")
      .stream_object("/Type /XObject /Subtype /Form /BBox [0 0 100 100] "
                     "/Resources << /XObject << /Fm0 5 0 R >> >>",
                     "/Fm0 Do");
  return builder.trailer("/Root 1 0 R").build_classic();
}

/// A mini-PDF with two pages whose resources both reference the same form
/// XObject (object 6).
std::string shared_form_xobject_mini_pdf() {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /XObject << /Fm0 6 0 R >> >> /Contents 5 0 R >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /XObject << /Fm0 6 0 R >> >> /Contents 5 0 R >>")
      .stream_object("", "/Fm0 Do")
      .stream_object("/Type /XObject /Subtype /Form /BBox [0 0 100 100]", "");
  return builder.trailer("/Root 1 0 R").build_classic();
}

/// A mini-PDF whose page defines a named colour space `/CS0` in its
/// `/Resources /ColorSpace` and an image XObject `Im0` referencing it by name.
/// The image is a 2x2 RGB raster carried as ASCIIHex so the source stays text.
std::string named_colorspace_image_mini_pdf(
    const std::string &parameters = "/Width 2 /Height 2 /BitsPerComponent 8") {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /XObject << /Im0 5 0 R >> "
              "/ColorSpace << /CS0 [/CalRGB << /WhitePoint [1 1 1] >>] >> >> "
              "/Contents 4 0 R >>")
      .stream_object("", "/Im0 Do")
      .stream_object("/Type /XObject /Subtype /Image /ColorSpace /CS0 "
                     "/Filter /ASCIIHexDecode " +
                         parameters,
                     "FF000000FF000000FFFFFFFF>");
  return builder.trailer("/Root 1 0 R").build_classic();
}

} // namespace

TEST(DocumentParser, composite_font_with_to_unicode) {
  const std::string pdf = composite_font_mini_pdf(true);
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();

  const Font *font = first_page_font(*document, "F0");
  ASSERT_NE(font, nullptr);
  EXPECT_TRUE(font->composite);
  EXPECT_EQ(font->cid_registry, "Adobe");
  EXPECT_EQ(font->cid_ordering, "Identity");
  // The 2-byte code 0x0041 maps to `A` via the `/ToUnicode` CMap.
  EXPECT_EQ(font->to_unicode(std::string("\x00\x41", 2)), "A");
}

TEST(DocumentParser, composite_font_without_to_unicode_yields_no_unicode) {
  const std::string pdf = composite_font_mini_pdf(false);
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();

  const Font *font = first_page_font(*document, "F0");
  ASSERT_NE(font, nullptr);
  EXPECT_TRUE(font->composite);
  EXPECT_EQ(font->cid_registry, "Adobe");
  EXPECT_TRUE(font->to_unicode(std::string("\x00\x41", 2)).empty());
}

TEST(DocumentParser, composite_font_predefined_unicode_cmap) {
  const std::string pdf = composite_font_mini_pdf(false, "UniGB-UCS2-H");
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();

  const Font *font = first_page_font(*document, "F0");
  ASSERT_NE(font, nullptr);
  EXPECT_TRUE(font->composite);
  EXPECT_EQ(font->cid_encoding_name, "UniGB-UCS2-H");
  // The 2-byte codes are UTF-16BE: U+0041 'A', U+4E2D '中' (UTF-8 e4 b8 ad).
  EXPECT_EQ(font->to_unicode(std::string("\x00\x41\x4e\x2d", 4)),
            "A\xe4\xb8\xad");
}

TEST(DocumentParser, composite_font_cid_widths) {
  const std::string pdf = composite_font_mini_pdf(
      true, "Identity-H", "0 [500 600] 65534 65535 700");
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();

  const Font *font = first_page_font(*document, "F0");
  ASSERT_NE(font, nullptr);
  EXPECT_DOUBLE_EQ(font->cid_default_width, 1000);
  EXPECT_DOUBLE_EQ(font->advance_width(0), 0.5); // W [0 [500 600]]
  EXPECT_DOUBLE_EQ(font->advance_width(1), 0.6);
  EXPECT_DOUBLE_EQ(font->advance_width(2), 1.0); // /DW default
  EXPECT_DOUBLE_EQ(font->advance_width(65534), 0.7);
  EXPECT_DOUBLE_EQ(font->advance_width(65535), 0.7);
}

TEST(DocumentParser, composite_font_cid_widths_indirect_list) {
  const std::string pdf =
      composite_font_mini_pdf(true, "Identity-H", "0 8 0 R 2 3 700");
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();

  const Font *font = first_page_font(*document, "F0");
  ASSERT_NE(font, nullptr);
  EXPECT_DOUBLE_EQ(font->advance_width(0), 0.5);
  EXPECT_DOUBLE_EQ(font->advance_width(1), 0.6);
  EXPECT_DOUBLE_EQ(font->advance_width(2), 0.7);
}

// Form XObjects are parsed onto the resources with their `/Matrix` and decoded
// content. A cyclic `/Resources` reference (Fm0 -> Fm1 -> Fm0) terminates via
// the parser's XObject cache and is represented faithfully: the back-edge
// points at the very same `Fm0` element (no duplicate, no clipping).
TEST(DocumentParser, form_xobject_cycle_is_represented_via_cache) {
  const std::string pdf = form_xobject_cycle_mini_pdf();
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();

  const Page *page = first_page(*document);
  ASSERT_NE(page, nullptr);
  ASSERT_NE(page->resources, nullptr);

  const XObject *fm0 = page->resources->x_object.at("Fm0");
  ASSERT_NE(fm0, nullptr);
  EXPECT_EQ(fm0->subtype, XObject::Subtype::form);
  EXPECT_EQ(fm0->content, "/Fm1 Do");
  EXPECT_DOUBLE_EQ(fm0->matrix.e, 10); // /Matrix [1 0 0 1 10 20]
  EXPECT_DOUBLE_EQ(fm0->matrix.f, 20);

  ASSERT_NE(fm0->resources, nullptr);
  const XObject *fm1 = fm0->resources->x_object.at("Fm1");
  ASSERT_NE(fm1, nullptr);
  EXPECT_EQ(fm1->subtype, XObject::Subtype::form);

  // Fm1 -> Fm0 closes the cycle: it resolves to the same cached element.
  ASSERT_NE(fm1->resources, nullptr);
  EXPECT_EQ(fm1->resources->x_object.at("Fm0"), fm0);
}

// An image XObject whose `/ColorSpace` is a name defined in the enclosing
// `/Resources /ColorSpace` table resolves — the table is parsed before the
// `/XObject` table and threaded into image parsing — and the raster is encoded
// to PNG, rather than being dropped for an unresolved colour space.
TEST(DocumentParser, image_named_colorspace_resolves_and_encodes) {
  const std::string pdf = named_colorspace_image_mini_pdf();
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();

  const Page *page = first_page(*document);
  ASSERT_NE(page, nullptr);
  ASSERT_NE(page->resources, nullptr);
  const XObject *image = page->resources->x_object.at("Im0");
  ASSERT_NE(image, nullptr);
  EXPECT_EQ(image->subtype, XObject::Subtype::image);
  EXPECT_FALSE(image->image().data.empty());
  EXPECT_EQ(image->image().mime, "image/png");
}

TEST(DocumentParser, shared_form_xobject_is_parsed_once) {
  const std::string pdf = shared_form_xobject_mini_pdf();
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();

  const std::vector<Page *> pages = document->collect_pages();
  ASSERT_EQ(pages.size(), 2);
  ASSERT_NE(pages[0]->resources, nullptr);
  ASSERT_NE(pages[1]->resources, nullptr);

  const XObject *fm_a = pages[0]->resources->x_object.at("Fm0");
  const XObject *fm_b = pages[1]->resources->x_object.at("Fm0");
  ASSERT_NE(fm_a, nullptr);
  EXPECT_EQ(fm_a, fm_b);
}

// Code 67 is outside `/Widths` and its `/Encoding` glyph is absent from the
// substitute's AFM table, so it falls back to `/MissingWidth`.
TEST(DocumentParser, simple_font_widths) {
  const std::string pdf = simple_font_mini_pdf();
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();

  const Font *font = first_page_font(*document, "F1");
  ASSERT_NE(font, nullptr);
  EXPECT_FALSE(font->composite);
  EXPECT_EQ(font->first_char, 65);
  EXPECT_DOUBLE_EQ(font->advance_width(65), 0.5); // 'A'
  EXPECT_DOUBLE_EQ(font->advance_width(66), 0.6); // 'B'
  EXPECT_DOUBLE_EQ(font->advance_width(67),
                   0.25); // /customglyph -> /MissingWidth
}

// Recovery: a valid file with garbage prepended (the real fixture
// `order-EK52VKL0.pdf` is an HTTP response saved as `.pdf`) has every xref
// offset and the `startxref` shifted, so the chain walk fails. A forward scan
// rebuilds the table from the actual object positions.
namespace {

/// The offset the file's own `startxref` names, which is what the parser must
/// report back.
std::uint32_t declared_start_xref(const std::string &pdf) {
  const std::size_t pos = pdf.rfind("startxref\n") + std::strlen("startxref\n");
  return static_cast<std::uint32_t>(
      std::stoul(pdf.substr(pos, pdf.find('\n', pos) - pos)));
}

} // namespace

TEST(DocumentParser, parse_facts_of_classic_xref_table) {
  const std::string pdf = two_object_mini_pdf(true);
  const DocumentParser parser(std::make_unique<std::istringstream>(pdf));

  EXPECT_FALSE(parser.is_recovered());
  EXPECT_EQ(parser.xref_kind(), DocumentParser::XrefKind::table);
  EXPECT_EQ(parser.start_xref_position(), declared_start_xref(pdf));
  // the four objects the builder wrote
  EXPECT_EQ(parser.highest_object_id(), 4u);
}

TEST(DocumentParser, parse_facts_of_xref_stream) {
  const std::string pdf = two_object_mini_pdf(false);
  const DocumentParser parser(std::make_unique<std::istringstream>(pdf));

  EXPECT_FALSE(parser.is_recovered());
  EXPECT_EQ(parser.xref_kind(), DocumentParser::XrefKind::stream);
  EXPECT_EQ(parser.start_xref_position(), declared_start_xref(pdf));
  // the four objects plus the cross-reference stream itself
  EXPECT_EQ(parser.highest_object_id(), 5u);
}

// A `/Root` that names no object is found by scanning, as a missing one is.
TEST(DocumentParser, root_that_names_no_object) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] >>")
      .trailer("/Root 9 0 R");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();

  EXPECT_TRUE(parser.is_recovered());
  EXPECT_EQ(document->collect_pages().size(), 1);
}

// Recovery reads the catalog before the file is authenticated; the catalog
// is read again once it is, so its strings come out decrypted. RC4-40 (R 2),
// empty user password.
TEST(DocumentParser, recovery_reads_the_catalog_decrypted) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R /Lang <3fb59dc1ee> >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] >>")
      .object("<< /Filter /Standard /V 1 /R 2 /Length 40 /P -4 "
              "/O <c92422687facee686e373f10b5c7d047"
              "38053152f7e2ee30e11c69ec442576ab> "
              "/U <4f5c61371be19952d0b185493cdd4888"
              "a6b7932c9ea5c46fbf0d99fb8390637d> >>")
      .trailer("/Root 1 0 R /Encrypt 4 0 R "
               "/ID [<0102030405060708090a0b0c0d0e0f10> "
               "<0102030405060708090a0b0c0d0e0f10>]");

  DocumentParser parser(
      std::make_unique<std::istringstream>("junk\n" + builder.build_classic()));
  ASSERT_TRUE(parser.is_recovered());
  ASSERT_TRUE(parser.authenticate(""));
  const std::unique_ptr<Document> document = parser.parse_document();

  EXPECT_EQ(document->catalog->object.as_dictionary()["Lang"].as_string(),
            "en-US");
}

// A reference whose generation is above the one object of its number names
// that object; a lower one is a stale reference
// (recovery_last_definition_wins).
TEST(DocumentParser, reference_with_the_wrong_generation) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 1 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] "
              "/Resources << /Font << /F0 4 2 R >> >> >>")
      .object("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
      .trailer("/Root 1 0 R");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  EXPECT_FALSE(parser.is_recovered());
  ASSERT_EQ(pages.size(), 1);
  EXPECT_EQ(pages[0]->media_box.y2, 20.0);
  EXPECT_NE(pages[0]->resources->font.at("F0"), nullptr);
}

// A rebuilt table has no section of the file's own to chain onto, so a writer
// has nothing to point `/Prev` at — and must refuse the file.
TEST(DocumentParser, parse_facts_of_a_recovered_file) {
  const std::string pdf =
      "HTTP/1.0 200 OK\r\nContent-Type: application/pdf\r\n\r\n" +
      two_object_mini_pdf(true);
  const DocumentParser parser(std::make_unique<std::istringstream>(pdf));

  EXPECT_TRUE(parser.is_recovered());
  EXPECT_FALSE(parser.start_xref_position().has_value());
  EXPECT_FALSE(parser.xref_kind().has_value());
  EXPECT_EQ(parser.highest_object_id(), 4u);
}

TEST(DocumentParser, recovers_from_prepended_garbage) {
  const std::string pdf =
      "HTTP/1.0 200 OK\r\nContent-Type: application/pdf\r\n\r\n" +
      two_object_mini_pdf(true);
  check_mini_pdf(pdf);
}

TEST(DocumentParser, recovers_from_garbage_startxref) {
  std::string pdf = two_object_mini_pdf(true);
  const std::size_t pos = pdf.find("startxref\n") + std::strlen("startxref\n");
  pdf.replace(pos, pdf.find('\n', pos) - pos, "999999");
  check_mini_pdf(pdf);
}

// Recovery: no `xref`/`trailer`/`startxref` at all — the catalog is found by
// scanning the recovered objects for `/Type /Catalog`.
TEST(DocumentParser, recovers_root_from_catalog_scan) {
  const std::string pdf =
      "%PDF-1.7\n"
      "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
      "2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n"
      "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
      "/Resources << >> /Contents 4 0 R >>\nendobj\n"
      "4 0 obj\n<< /Length 5 >>\nstream\nBT ET\nendstream\nendobj\n"
      "%%EOF\n";
  check_mini_pdf(pdf);
}

// Recovery: a line that starts with a digit but is no object header, such as
// the second row of a multi-line `/Rect` (Acrobat), is skipped.
TEST(DocumentParser, recovery_skips_lines_of_numbers) {
  const std::string pdf =
      "%PDF-1.7\n"
      "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
      "2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n"
      "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0\n"
      "612.5 792] /Resources << >> /Contents 4 0 R >>\nendobj\n"
      "0.3163 0.4920 0.1412\n"
      "12345678901234567890 0 obj\n"
      "4 0 obj\n<< /Length 5 >>\nstream\nBT ET\nendstream\nendobj\n"
      "%%EOF\n";

  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  ASSERT_EQ(pages.size(), 1);
  EXPECT_EQ(pages[0]->media_box.x2, 612.5);
}

// Recovery: an id defined more than once (e.g. a botched incremental update)
// resolves to the last definition in the file.
TEST(DocumentParser, recovery_last_definition_wins) {
  for (const std::string generation : {"0", "1"}) {
    const std::string pdf =
        "%PDF-1.7\n"
        "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
        "2 0 obj\n<< /Type /Pages /Kids [3 " +
        generation +
        " R] /Count 1 >>\nendobj\n"
        "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] "
        "/Resources << >> /Contents 4 0 R >>\nendobj\n"
        "4 0 obj\n<< /Length 5 >>\nstream\nBT ET\nendstream\nendobj\n"
        "3 " +
        generation +
        " obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] "
        "/Resources << >> /Contents 4 0 R >>\nendobj\n"
        "trailer\n<< /Root 1 0 R >>\n%%EOF\n";

    DocumentParser parser(std::make_unique<std::istringstream>(pdf));
    const std::unique_ptr<Document> document = parser.parse_document();
    const std::vector<Page *> pages = document->collect_pages();

    ASSERT_EQ(pages.size(), 1);
    EXPECT_EQ(pages[0]->media_box.x2, 200.0);
    if (generation == "1") {
      EXPECT_TRUE(parser.read_object(ObjectReference{3, 0}).object.is_null());
    }
  }
}

// Recovery: an object that inlines its dictionary and the `stream` token on a
// single line (`N G obj<<...>>stream`) must still have its body skipped, so
// object-shaped bytes inside the stream (here a fake `1 0 obj`) do not
// overwrite the real recovered entry.
TEST(DocumentParser, recovery_skips_same_line_stream_body) {
  const std::string pdf =
      "%PDF-1.7\n"
      "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
      "2 0 obj\n<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n"
      "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
      "/Resources << >> /Contents 4 0 R >>\nendobj\n"
      // dictionary and `stream` keyword share the object's first line; the body
      // contains a decoy `1 0 obj` that must not be recorded
      "4 0 obj<< /Length 20 >>stream\n1 0 obj garbage BT "
      "ET\nendstream\nendobj\n"
      "trailer\n<< /Root 1 0 R >>\n%%EOF\n";

  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  ASSERT_EQ(pages.size(), 1);
  // the real catalog (object 1) survived; the decoy inside the stream did not
  // clobber it
  EXPECT_EQ(pages[0]->media_box.x2, 612.0);
}

// Recovery: the page tree lives in an (uncompressed) object stream. After the
// forward scan finds the stream, its members are indexed as compressed entries
// so the catalog and pages resolve.
TEST(DocumentParser, recovers_object_stream_members) {
  const std::vector<std::pair<std::uint32_t, std::string>> members = {
      {2, "<< /Type /Catalog /Pages 3 0 R >>"},
      {3, "<< /Type /Pages /Kids [4 0 R] /Count 1 >>"},
      {4, "<< /Type /Page /Parent 3 0 R /MediaBox [0 0 612 792] "
          "/Resources << >> /Contents 6 0 R >>"}};

  std::string header;
  std::string payload;
  for (const auto &[id, body] : members) {
    header += std::to_string(id) + " " + std::to_string(payload.size()) + " ";
    payload += body + " ";
  }
  const std::string objstm = header + payload;

  std::string pdf = "%PDF-1.7\n";
  pdf += "5 0 obj\n<< /Type /ObjStm /N " + std::to_string(members.size()) +
         " /First " + std::to_string(header.size()) + " /Length " +
         std::to_string(objstm.size()) + " >>\nstream\n" + objstm +
         "\nendstream\nendobj\n";
  pdf += "6 0 obj\n<< /Length 5 >>\nstream\nBT ET\nendstream\nendobj\n";
  pdf += "%%EOF\n";

  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  ASSERT_EQ(pages.size(), 1);
  EXPECT_EQ(pages[0]->media_box.x2, 612.0);
  EXPECT_EQ(parser.read_decoded_stream(pages[0]->contents_reference.front()),
            "BT ET");
}

// Real-world recovery: an HTTP response accidentally saved as `.pdf` — the body
// is a valid PDF but the leading `HTTP/1.0 200 OK …` header shifts every
// offset. Skipped when the private submodule is absent.
TEST(DocumentParser, recovers_http_response_fixture) {
  const std::string path = "odr-private/pdf/order-EK52VKL0.pdf";
  if (!std::filesystem::exists(TestData::test_file_path(path))) {
    GTEST_SKIP() << "private fixture not available";
  }
  check_fixture_parses(path);
}

TEST(DocumentParser, missing_media_box_defaults_to_us_letter) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /Contents 4 0 R >>")
      .stream_object("", "BT ET")
      .trailer("/Root 1 0 R");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const std::vector<Page *> pages = document->collect_pages();

  ASSERT_EQ(pages.size(), 1);
  const Page *page = pages[0];
  // no MediaBox anywhere → US Letter, and CropBox follows it
  EXPECT_EQ(page->media_box.x2, 612.0);
  EXPECT_EQ(page->media_box.y2, 792.0);
  EXPECT_EQ(page->crop_box.x2, 612.0);
  EXPECT_EQ(page->rotate, 0);
  ASSERT_NE(page->resources, nullptr); // missing /Resources → empty dict
}

// An index outside its range drops only the entry it states, as in pdf.js.
TEST(DocumentParser, an_invalid_cid_width_index_drops_its_entry) {
  const std::vector<std::tuple<std::string, std::uint32_t, double>> cases{
      {"4294967295 4294967295 500", 0, 1.0},
      {"-1 [500]", 0, 1.0},
      {"65536 [500]", 0, 1.0},
      {"65535 [500 600]", 65535, 0.5},
      {"0 65536 500", 65535, 0.5},
      {"2 1 500", 2, 1.0},
  };
  for (const auto &[widths, cid, advance] : cases) {
    SCOPED_TRACE(widths);
    DocumentParser parser(std::make_unique<std::istringstream>(
        composite_font_mini_pdf(false, "Identity-H", widths)));
    const std::unique_ptr<Document> document = parser.parse_document();
    const Font *font = first_page_font(*document, "F0");
    ASSERT_NE(font, nullptr);
    EXPECT_DOUBLE_EQ(font->advance_width(cid), advance);
  }
}

TEST(DocumentParser, an_invalid_simple_font_index_drops_its_entry) {
  for (const std::string index : {"-1", "256", "4294967361"}) {
    SCOPED_TRACE(index);
    {
      DocumentParser parser(
          std::make_unique<std::istringstream>(simple_font_mini_pdf(index)));
      const std::unique_ptr<Document> document = parser.parse_document();
      const Font *font = first_page_font(*document, "F1");
      ASSERT_NE(font, nullptr);
      EXPECT_TRUE(font->widths.empty());
    }
    DocumentParser parser(std::make_unique<std::istringstream>(
        simple_font_mini_pdf("65", index)));
    const std::unique_ptr<Document> document = parser.parse_document();
    const Font *font = first_page_font(*document, "F1");
    ASSERT_NE(font, nullptr);
    EXPECT_DOUBLE_EQ(font->advance_width(65), 0.5);
  }
}

TEST(DocumentParser, shading_reads_function_stream) {
  for (const bool sampled : {true, false}) {
    SCOPED_TRACE(sampled);
    PdfFileBuilder builder;
    builder.object("<< /Type /Catalog /Pages 2 0 R >>")
        .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
        .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] "
                "/Resources << /Shading << /S0 4 0 R >> >> >>")
        .object("<< /ShadingType 2 /ColorSpace /DeviceGray "
                "/Coords [0 0 100 0] /Function 5 0 R >>")
        .stream_object(sampled ? "/FunctionType 0 /Domain [0 1] /Range [0 1] "
                                 "/Size [2] /BitsPerSample 8"
                               : "/FunctionType 4 /Domain [0 1] /Range [0 1]",
                       sampled ? std::string("\x00\xff", 2) : "{ 1 exch sub }")
        .trailer("/Root 1 0 R");
    DocumentParser parser(
        std::make_unique<std::istringstream>(builder.build_classic()));
    const auto document = parser.parse_document();
    const Page *page = first_page(*document);
    ASSERT_NE(page, nullptr);
    const auto &shading = page->resources->shading.at("S0");
    ASSERT_NE(shading, nullptr);
    ASSERT_GE(shading->stops.size(), 2);
    EXPECT_DOUBLE_EQ(shading->stops.front().rgb[0], sampled ? 0.0 : 1.0);
    EXPECT_DOUBLE_EQ(shading->stops.back().rgb[0], sampled ? 1.0 : 0.0);
  }
}

TEST(DocumentParser, shading_reads_indirect_function_entries) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 100] "
              "/Resources << /Shading << /S0 4 0 R >> >> >>")
      .object("<< /ShadingType 2 /ColorSpace /DeviceGray "
              "/Coords [0 0 100 0] /Function 5 0 R >>")
      .object("<< /FunctionType 3 /Domain [0 1] /Functions 6 0 R "
              "/Bounds [] /Encode [0 7 0 R] >>")
      .object("[8 0 R]")
      .object("1")
      .object("<< /FunctionType 2 /Domain [0 1] /C0 9 0 R /C1 [7 0 R] "
              "/N 7 0 R >>")
      .object("[0.5]")
      .trailer("/Root 1 0 R");
  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const auto document = parser.parse_document();
  EXPECT_FALSE(parser.is_recovered());
  const Page *page = first_page(*document);
  ASSERT_NE(page, nullptr);
  const auto &shading = page->resources->shading.at("S0");
  ASSERT_NE(shading, nullptr);
  EXPECT_DOUBLE_EQ(shading->stops.front().rgb[0], 0.5);
  EXPECT_DOUBLE_EQ(shading->stops.back().rgb[0], 1.0);
}

TEST(DocumentParser, cyclic_color_space_names_are_rejected) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object(
          "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 10] "
          "/Resources << /ColorSpace << /A /B /B /A /Good /DeviceRGB >> >> >>")
      .trailer("/Root 1 0 R");
  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const auto document = parser.parse_document();
  const Page *page = first_page(*document);
  ASSERT_NE(page, nullptr);
  ASSERT_NE(page->resources, nullptr);
  const auto &spaces = page->resources->color_space;
  EXPECT_EQ(spaces.at("A"), nullptr);
  EXPECT_EQ(spaces.at("B"), nullptr);
  ASSERT_NE(spaces.at("Good"), nullptr);
  EXPECT_EQ(spaces.at("Good")->components, 3);
}

TEST(DocumentParser, deleted_objects_do_not_resolve_to_an_older_generation) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [] /Count 0 >>")
      .object("(obsolete)")
      .trailer("/Root 1 0 R");
  const std::string source = builder.build_classic();
  const DocumentParser original(std::make_unique<std::istringstream>(source));
  ASSERT_TRUE(original.start_xref_position().has_value());
  const std::string updated =
      source +
      "xref\n3 1\n0000000000 00001 f \ntrailer\n<< /Size 4 /Root 1 0 R /Prev " +
      std::to_string(*original.start_xref_position()) + " >>\nstartxref\n" +
      std::to_string(source.size()) + "\n%%EOF\n";
  DocumentParser parser(std::make_unique<std::istringstream>(updated));
  EXPECT_FALSE(parser.is_recovered());
  EXPECT_TRUE(parser.read_object(ObjectReference{3, 0}).object.is_null());
  EXPECT_TRUE(parser.read_object(ObjectReference{3, 1}).object.is_null());
}

TEST(DocumentParser, rejects_mismatched_indirect_object_references) {
  for (const std::string header : {"9 0 obj", "1 1 obj"}) {
    std::string source = two_object_mini_pdf(true);
    source.replace(source.find("1 0 obj"), header.size(), header);
    DocumentParser parser(std::make_unique<std::istringstream>(source));
    ASSERT_FALSE(parser.is_recovered());
    EXPECT_THROW((void)parser.read_object(ObjectReference{1, 0}),
                 std::runtime_error);
  }
}

TEST(DocumentParser, object_reads_reset_stream_errors) {
  DocumentParser parser(
      std::make_unique<std::istringstream>(two_object_mini_pdf(true)));
  parser.in().setstate(std::ios::eofbit | std::ios::failbit);
  EXPECT_EQ(parser.read_object(ObjectReference{1, 0})
                .object.as_dictionary()
                .get("Type")
                .as_name(),
            "Catalog");
  for (std::uint32_t attempt = 0; attempt < 2; ++attempt) {
    parser.in().setstate(std::ios::eofbit | std::ios::failbit);
    EXPECT_EQ(parser.read_decoded_stream(ObjectReference{4, 0}), "BT ET");
  }
}

TEST(DocumentParser, rejects_mismatched_object_stream_members) {
  PdfFileBuilder builder;
  builder.stream_object("/Type /ObjStm /N 1 /First 4", "9 0 (wrong)")
      .object("null")
      .trailer("/Root 2 0 R");
  std::string source = builder.build_xref_stream();
  const std::size_t start = source.find("stream\n", source.find("/Type /XRef"));
  ASSERT_NE(start, std::string::npos);
  // Entry 2: compressed in object stream 1, member 0 (builder uses W [1 4 2]).
  source.replace(start + 7 + 2 * 7, 7, std::string("\x02\0\0\0\x01\0\0", 7));
  DocumentParser parser(std::make_unique<std::istringstream>(source));
  ASSERT_FALSE(parser.is_recovered());
  EXPECT_THROW((void)parser.read_object(ObjectReference{2, 0}),
               std::runtime_error);
}

TEST(DocumentParser, malformed_xref_index_requires_recovery) {
  std::string source = two_object_mini_pdf(false);
  source.insert(source.find("/W ["), "/Index [0 6 99] ");
  DocumentParser parser(std::make_unique<std::istringstream>(source));
  EXPECT_TRUE(parser.is_recovered());
  EXPECT_EQ(parser.read_object(ObjectReference{1, 0})
                .object.as_dictionary()
                .get("Type")
                .as_name(),
            "Catalog");
}

TEST(DocumentParser, recovery_keeps_the_latest_compressed_copy) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [] /Count 0 >>")
      .stream_object("/Type /ObjStm /N 1 /First 4", "6 0 (older)")
      .stream_object("/Type /ObjStm /N 1 /First 4", "6 0 (newer)")
      .trailer("/Root 1 0 R");
  for (const bool direct : {false, true}) {
    std::string source = "broken\n" + builder.build_classic();
    if (direct) {
      source += "6 1 obj\n(direct)\nendobj\n";
    }
    DocumentParser parser(std::make_unique<std::istringstream>(source));
    ASSERT_TRUE(parser.is_recovered());
    if (direct) {
      EXPECT_TRUE(parser.read_object(ObjectReference{6, 0}).object.is_null());
      EXPECT_EQ(parser.read_object(ObjectReference{6, 1}).object.as_string(),
                "direct");
    } else {
      EXPECT_EQ(parser.read_object(ObjectReference{6, 0}).object.as_string(),
                "newer");
    }
  }
}

TEST(DocumentParser, skips_images_with_invalid_parameters) {
  for (const std::string parameters :
       {"/Width 4294967298 /Height 2 /BitsPerComponent 8",
        "/Width 2 /Height -4294967294 /BitsPerComponent 8",
        "/Width 2 /Height 2 /BitsPerComponent 4294967304",
        "/Width 2 /Height 2 /BitsPerComponent 8 /ImageMask true"}) {
    SCOPED_TRACE(parameters);
    DocumentParser parser(std::make_unique<std::istringstream>(
        named_colorspace_image_mini_pdf(parameters)));
    const std::unique_ptr<Document> document = parser.parse_document();
    const XObject *image = first_page(*document)->resources->x_object.at("Im0");
    ASSERT_NE(image, nullptr);
    EXPECT_TRUE(image->image().data.empty());
    EXPECT_FALSE(image->image().stencil_mask);
  }
}

// An image whose data does not decode is left out; the page still parses.
TEST(DocumentParser, an_undecodable_image_is_left_out) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /XObject << /Im0 5 0 R >> >> "
              "/Contents 4 0 R >>")
      .stream_object("", "/Im0 Do")
      .stream_object("/Type /XObject /Subtype /Image /Width 2 /Height 2 "
                     "/BitsPerComponent 8 /ColorSpace /DeviceRGB "
                     "/Filter /FlateDecode",
                     "not zlib");
  auto output = std::make_unique<std::ostringstream>();
  const std::ostringstream &log = *output;
  DocumentParser parser(
      std::make_unique<std::istringstream>(
          builder.trailer("/Root 1 0 R").build_classic()),
      std::nullopt,
      odr::Logger::create_stdio("test", odr::LogLevel::warning,
                                odr::LogFormat(), std::move(output)));
  const std::unique_ptr<Document> document = parser.parse_document();
  const XObject *image = first_page(*document)->resources->x_object.at("Im0");
  ASSERT_NE(image, nullptr);
  EXPECT_EQ(image->subtype, XObject::Subtype::image);
  // read when it is asked for, not with the page
  EXPECT_EQ(log.str(), "");
  EXPECT_TRUE(image->image().data.empty());
  EXPECT_NE(log.str().find("does not decode"), std::string::npos);
}

// A content stream that does not decode is left out of the page's content.
TEST(DocumentParser, an_undecodable_content_stream_is_left_out) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Contents [4 0 R 5 0 R 6 0 R] >>")
      .stream_object("", "q")
      .stream_object("/Filter /PlateDecode", "garbage")
      .stream_object("", "Q");
  DocumentParser parser(std::make_unique<std::istringstream>(
      builder.trailer("/Root 1 0 R").build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  EXPECT_EQ(read_page_content(parser, *first_page(*document)), "q\n\nQ\n");
}

// A form whose content does not decode stays a form with no content.
TEST(DocumentParser, an_undecodable_form_is_left_empty) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /XObject << /Fm0 5 0 R >> >> "
              "/Contents 4 0 R >>")
      .stream_object("", "/Fm0 Do")
      .stream_object("/Type /XObject /Subtype /Form /BBox [0 0 1 1] "
                     "/Filter /PlateDecode",
                     "garbage");
  DocumentParser parser(std::make_unique<std::istringstream>(
      builder.trailer("/Root 1 0 R").build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const XObject *form = first_page(*document)->resources->x_object.at("Fm0");
  ASSERT_NE(form, nullptr);
  EXPECT_EQ(form->subtype, XObject::Subtype::form);
  EXPECT_TRUE(form->content.empty());
}

// An invalid optional entry reads as its default, so the image stays.
TEST(DocumentParser, ignores_an_invalid_smask_in_data) {
  DocumentParser parser(
      std::make_unique<std::istringstream>(named_colorspace_image_mini_pdf(
          "/Width 2 /Height 2 /BitsPerComponent 8 /SMaskInData 4294967296")));
  const std::unique_ptr<Document> document = parser.parse_document();
  const XObject *image = first_page(*document)->resources->x_object.at("Im0");
  ASSERT_NE(image, nullptr);
  EXPECT_FALSE(image->image().data.empty());
}

// Equal programs under the same `/FontFile` key are read once; equal bytes
// under another key are another program.
TEST(DocumentParser, identical_font_programs_are_read_once) {
  const auto program = [](const std::uint16_t glyphs) {
    return font::sfnt_bytes(
        {{"head", font::head_table()},
         {"hhea", font::hhea_table(glyphs)},
         {"hmtx", font::hmtx_table(std::vector<std::uint16_t>(glyphs, 500))},
         {"maxp", font::maxp_table(glyphs)}});
  };
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /Font << /F1 5 0 R /F2 6 0 R /F3 7 0 R /F4 14 0 R "
              ">> >> "
              "/Contents 4 0 R >>")
      .stream_object("", "BT ET")
      .object("<< /Type /Font /Subtype /TrueType /FontDescriptor 8 0 R >>")
      .object("<< /Type /Font /Subtype /TrueType /FontDescriptor 9 0 R >>")
      .object("<< /Type /Font /Subtype /TrueType /FontDescriptor 10 0 R >>")
      .object("<< /Type /FontDescriptor /FontFile2 11 0 R >>")
      .object("<< /Type /FontDescriptor /FontFile2 12 0 R >>")
      .object("<< /Type /FontDescriptor /FontFile2 13 0 R >>")
      .stream_object("", program(3))
      .stream_object("", program(3))
      .stream_object("", program(4))
      .object("<< /Type /Font /Subtype /TrueType /FontDescriptor 15 0 R >>")
      .object("<< /Type /FontDescriptor /FontFile3 16 0 R >>")
      .stream_object("/Subtype /OpenType", program(3));
  DocumentParser parser(std::make_unique<std::istringstream>(
      builder.trailer("/Root 1 0 R").build_classic()));

  const std::unique_ptr<Document> document = parser.parse_document();
  const Font *f1 = first_page_font(*document, "F1");
  const Font *f2 = first_page_font(*document, "F2");
  const Font *f3 = first_page_font(*document, "F3");
  const Font *f4 = first_page_font(*document, "F4");
  ASSERT_NE(f1, nullptr);
  ASSERT_NE(f2, nullptr);
  ASSERT_NE(f3, nullptr);
  ASSERT_NE(f4, nullptr);
  ASSERT_NE(f1->embedded_font, nullptr);
  ASSERT_NE(f4->embedded_font, nullptr);
  EXPECT_EQ(f1->embedded_font, f2->embedded_font);
  EXPECT_NE(f1->embedded_font, f3->embedded_font);
  EXPECT_NE(f1->embedded_font, f4->embedded_font);
}

// Without a `/BaseEncoding`, `/Differences` change the program's own encoding.
TEST(DocumentParser, differences_extend_the_built_in_encoding) {
  std::string program = font::build_type1();
  const std::string original = "dup 66 /B put";
  program.replace(program.find(original), original.size(), "dup 12 /B put");
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /Font << /F1 4 0 R >> >> >>")
      .object("<< /Type /Font /Subtype /Type1 /FontDescriptor 5 0 R "
              "/Encoding << /Differences [1 /A] >> >>")
      .object("<< /Type /FontDescriptor /FontFile 6 0 R >>")
      .stream_object("", program)
      .trailer("/Root 1 0 R");
  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const Font *font = first_page_font(*document, "F1");
  ASSERT_NE(font, nullptr);
  ASSERT_NE(font->embedded_font, nullptr);
  EXPECT_EQ(font->glyph_for_code(1), 1);
  EXPECT_EQ(font->glyph_for_code(12), 2);
  EXPECT_EQ(font->glyph_for_code(65), 1);
  EXPECT_EQ(font->to_unicode("\x01\x0c\x41"), "ABA");
}

// The segments of a mask may live in its `/JBIG2Globals`, here the page header.
TEST(DocumentParser, a_jbig2_mask_reads_its_globals) {
  const auto segment = [](const char type, const std::string &data) {
    return std::string("\0\0\0\0", 4) + type + std::string("\0\1\0\0\0", 5) +
           static_cast<char>(data.size()) + data;
  };
  // 2 x 2 pixels, resolution, black by default, no stripes
  const std::string page("\0\0\0\2\0\0\0\2\0\0\0\0\0\0\0\0\4\0\0", 19);
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << /XObject << /Im0 4 0 R /Im1 7 0 R >> >> >>")
      .stream_object("/Subtype /Image /Width 2 /Height 2 /BitsPerComponent 8 "
                     "/ColorSpace /DeviceGray /SMask 5 0 R",
                     "abcd")
      .stream_object("/Subtype /Image /Width 2 /Height 2 /BitsPerComponent 1 "
                     "/ColorSpace /DeviceGray /Filter /JBIG2Decode "
                     "/DecodeParms << /JBIG2Globals 6 0 R >>",
                     segment(49, "")) // end of page
      .stream_object("", segment(48, page))
      .stream_object("/Subtype /Image /Width 2 /Height 2 /BitsPerComponent 8 "
                     "/ColorSpace /DeviceGray",
                     "abcd")
      .trailer("/Root 1 0 R");
  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const auto &images = first_page(*document)->resources->x_object;
  EXPECT_FALSE(images.at("Im1")->image().data.empty());
  // colour type 6 (RGBA) in the PNG header, against 2 or 3 without a mask
  ASSERT_GT(images.at("Im0")->image().data.size(), 25);
  EXPECT_EQ(images.at("Im0")->image().data[25], 6);
  EXPECT_NE(images.at("Im1")->image().data[25], 6);
}

TEST(DocumentParser, a_page_tree_node_named_again_is_skipped) {
  // each node names the next twice, which makes 2^40 pages
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>");
  for (int id = 2; id < 42; ++id) {
    const std::string next = std::to_string(id + 1) + " 0 R";
    builder.object("<< /Type /Pages /Count 2 /Kids [" + next + " " + next +
                   "] >>");
  }
  builder.object("<< /Type /Page /MediaBox [0 0 10 20] >>")
      .trailer("/Root 1 0 R");
  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));

  // the page itself may be named twice
  EXPECT_EQ(parser.parse_document()->collect_pages().size(), 2);
  EXPECT_FALSE(parser.is_recovered());
}

TEST(DocumentParser, kids_may_be_indirect_and_count_missing) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids 3 0 R >>")
      .object("[4 0 R]")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] >>")
      .trailer("/Root 1 0 R");
  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));

  EXPECT_EQ(parser.parse_document()->collect_pages().size(), 1);
  EXPECT_FALSE(parser.is_recovered());
}

TEST(DocumentParser, an_undecodable_to_unicode_is_left_out) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] "
              "/Resources << /Font << /F 4 0 R >> >> >>")
      .object("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica "
              "/ToUnicode 5 0 R >>")
      .stream_object("/Filter /FlateDecode", "no deflate")
      .trailer("/Root 1 0 R");
  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));

  const std::unique_ptr<Document> document = parser.parse_document();
  ASSERT_EQ(document->collect_pages().size(), 1);
  EXPECT_EQ(document->collect_pages()[0]->resources->font.size(), 1);
  EXPECT_FALSE(parser.is_recovered());
}

TEST(DocumentParser, a_damaged_annotation_costs_only_itself) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] "
              "/Annots [4 0 R 5 0 R] >>")
      .object("(no annotation)")
      .object("<< /Type /Annot /Subtype /Link /Rect [0 0 1 1] >>")
      .trailer("/Root 1 0 R");
  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));

  const std::unique_ptr<Document> document = parser.parse_document();
  ASSERT_EQ(document->collect_pages().size(), 1);
  EXPECT_EQ(document->collect_pages()[0]->annotations.size(), 1);
  EXPECT_FALSE(parser.is_recovered());
}

TEST(DocumentParser, a_page_stays_where_its_annotations_do_not_read) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] "
              "/Annots 4 0 R >>")
      .object("[5 0 R")
      .trailer("/Root 1 0 R");
  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));

  const std::unique_ptr<Document> document = parser.parse_document();
  ASSERT_EQ(document->collect_pages().size(), 1);
  EXPECT_TRUE(document->collect_pages()[0]->annotations.empty());
  EXPECT_FALSE(parser.is_recovered());
}

namespace {

/// @p pdf with the cross-reference entry of object @p id a byte too far.
std::string with_wrong_offset(std::string pdf, const std::uint32_t id) {
  const auto stated = [](const std::size_t offset) {
    const std::string digits = std::to_string(offset);
    return std::string(10 - digits.size(), '0') + digits;
  };
  const std::size_t offset = pdf.find("\n" + std::to_string(id) + " 0 obj") + 1;
  return pdf.replace(pdf.find(stated(offset) + " 00000 n"), 10,
                     stated(offset + 1));
}

} // namespace

TEST(DocumentParser, a_page_stays_where_its_contents_do_not_read) {
  for (const auto &[contents, count] :
       {std::pair<std::string, std::size_t>{"4 0 R", 0},
        {"[4 0 R 5 0 R]", 1}}) {
    PdfFileBuilder builder;
    builder.object("<< /Type /Catalog /Pages 2 0 R >>")
        .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
        .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] "
                "/Contents " +
                contents + " >>")
        .object("[5 0 R")
        .stream_object("", "BT ET")
        .trailer("/Root 1 0 R");
    DocumentParser parser(
        std::make_unique<std::istringstream>(builder.build_classic()));

    const std::unique_ptr<Document> document = parser.parse_document();
    const std::vector<Page *> pages = document->collect_pages();
    ASSERT_EQ(pages.size(), 1) << contents;
    EXPECT_EQ(pages[0]->contents_reference.size(), count) << contents;
  }
}

// a page that shows nothing would hide that the table is wrong
TEST(DocumentParser, contents_at_a_wrong_offset_have_the_file_rebuilt) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] "
              "/Contents 4 0 R >>")
      .stream_object("", "BT ET")
      .trailer("/Root 1 0 R");
  DocumentParser parser(std::make_unique<std::istringstream>(
      with_wrong_offset(builder.build_classic(), 4)));

  const std::unique_ptr<Document> document = parser.parse_document();
  EXPECT_TRUE(parser.is_recovered());
  const std::vector<Page *> pages = document->collect_pages();
  ASSERT_EQ(pages.size(), 1);
  ASSERT_EQ(pages[0]->contents_reference.size(), 1);
  EXPECT_EQ(parser.read_decoded_stream(pages[0]->contents_reference[0]),
            "BT ET");
}

TEST(DocumentParser, annotations_at_a_wrong_offset_have_the_file_rebuilt) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] "
              "/Annots 4 0 R >>")
      .object("[<< /Type /Annot /Subtype /Link /Rect [0 0 1 1] >>]")
      .trailer("/Root 1 0 R");
  DocumentParser parser(std::make_unique<std::istringstream>(
      with_wrong_offset(builder.build_classic(), 4)));

  const std::unique_ptr<Document> document = parser.parse_document();
  EXPECT_TRUE(parser.is_recovered());
  ASSERT_EQ(document->collect_pages().size(), 1);
  EXPECT_EQ(document->collect_pages()[0]->annotations.size(), 1);
}

TEST(DocumentParser, an_annotation_at_a_wrong_offset_has_the_file_rebuilt) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] "
              "/Annots [4 0 R 5 0 R] >>")
      .object("<< /Type /Annot /Subtype /Link /Rect [0 0 1 1] >>")
      .object("<< /Type /Annot /Subtype /Link /Rect [0 0 2 2] >>")
      .trailer("/Root 1 0 R");
  DocumentParser parser(std::make_unique<std::istringstream>(
      with_wrong_offset(builder.build_classic(), 4)));

  const std::unique_ptr<Document> document = parser.parse_document();
  EXPECT_TRUE(parser.is_recovered());
  ASSERT_EQ(document->collect_pages().size(), 1);
  EXPECT_EQ(document->collect_pages()[0]->annotations.size(), 2);
}

// a file whose table was rebuilt takes no mark
TEST(DocumentParser, a_rebuild_that_brings_no_annotation_is_dropped) {
  // damaged, at a wrong offset but no annotation, and an empty list
  for (const auto &[annots, four, wrong] :
       {std::tuple<std::string, std::string, bool>{
            "[4 0 R 5 0 R]", "<< /Type /Annot /Subtype", false},
        {"[4 0 R 5 0 R]", "7", true},
        {"4 0 R", "[]", true}}) {
    PdfFileBuilder builder;
    builder.object("<< /Type /Catalog /Pages 2 0 R >>")
        .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
        .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] "
                "/Annots " +
                annots + " >>")
        .object(four)
        .object("<< /Type /Annot /Subtype /Link /Rect [0 0 2 2] >>")
        .trailer("/Root 1 0 R");
    std::string pdf = builder.build_classic();
    if (wrong) {
      pdf = with_wrong_offset(pdf, 4);
    }
    DocumentParser parser(std::make_unique<std::istringstream>(pdf));

    const std::unique_ptr<Document> document = parser.parse_document();
    EXPECT_FALSE(parser.is_recovered()) << four;
    ASSERT_EQ(document->collect_pages().size(), 1) << four;
    EXPECT_EQ(document->collect_pages()[0]->annotations.size(),
              annots == "4 0 R" ? 0 : 1)
        << four;
  }
}

// what looks like an object in the string takes the place of the page
TEST(DocumentParser, a_rebuild_for_annotations_that_loses_a_page_is_dropped) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 10 20] "
              "/Annots 4 0 R >>")
      .object("[<< /Type /Annot /Subtype /Link /Rect [0 0 1 1] >>]")
      .object("(\n3 0 obj\nnull\nendobj\n)")
      .trailer("/Root 1 0 R");
  const std::string pdf = with_wrong_offset(builder.build_classic(), 4);
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));

  const std::unique_ptr<Document> document = parser.parse_document();
  EXPECT_FALSE(parser.is_recovered());
  EXPECT_EQ(parser.start_xref_position(), declared_start_xref(pdf));
  EXPECT_EQ(parser.xref_kind(), DocumentParser::XrefKind::table);
  ASSERT_EQ(document->collect_pages().size(), 1);
  EXPECT_TRUE(document->collect_pages()[0]->annotations.empty());
  EXPECT_TRUE(parser.read_object(ObjectReference(3, 0)).object.is_dictionary());
}

// as above, in place of what a page shows
TEST(DocumentParser, a_rebuild_for_annotations_that_empties_a_page_is_dropped) {
  for (const std::string lost : {"5", "7"}) {
    PdfFileBuilder builder;
    builder.object("<< /Type /Catalog /Pages 2 0 R >>")
        .object("<< /Type /Pages /Kids [3 0 R 6 0 R] /Count 2 "
                "/MediaBox [0 0 10 20] >>")
        .object("<< /Type /Page /Parent 2 0 R /Annots 4 0 R >>")
        .object("[<< /Type /Annot /Subtype /Link /Rect [0 0 1 1] >>]")
        .stream_object("", "BT ET")
        .object("<< /Type /Page /Parent 2 0 R /Contents 5 0 R "
                "/Annots 7 0 R >>")
        .object("[<< /Type /Annot /Subtype /Link /Rect [0 0 1 1] >>]")
        .object("(\n" + lost + " 0 obj\nnull\nendobj\n)")
        .trailer("/Root 1 0 R");
    DocumentParser parser(std::make_unique<std::istringstream>(
        with_wrong_offset(builder.build_classic(), 4)));

    const std::unique_ptr<Document> document = parser.parse_document();
    EXPECT_FALSE(parser.is_recovered()) << lost;
    const std::vector<Page *> pages = document->collect_pages();
    ASSERT_EQ(pages.size(), 2) << lost;
    EXPECT_EQ(pages[1]->contents_reference.size(), 1) << lost;
    EXPECT_EQ(pages[1]->annotations.size(), 1) << lost;
  }
}

TEST(DocumentParser, a_stream_reads_without_endobj_or_a_length) {
  for (const std::string length : {"/Length 5", "/Length 99 0 R", ""}) {
    const std::string pdf = "%PDF-1.4\n"
                            "1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                            "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 >> "
                            "endobj\n"
                            "3 0 obj << /Type /Page /Parent 2 0 R "
                            "/MediaBox [0 0 10 20] /Contents 4 0 R >> endobj\n"
                            "4 0 obj << " +
                            length +
                            " >> stream\nBT ET\nendstream\n"
                            "5 0 obj << >> endobj\n"
                            "trailer << /Root 1 0 R >>\n";
    DocumentParser parser(std::make_unique<std::istringstream>(pdf));
    const std::unique_ptr<Document> document = parser.parse_document();
    const std::vector<Page *> pages = document->collect_pages();
    ASSERT_EQ(pages.size(), 1) << length;
    ASSERT_EQ(pages[0]->contents_reference.size(), 1) << length;
    EXPECT_EQ(parser.read_decoded_stream(pages[0]->contents_reference[0])
                  .substr(0, 5),
              "BT ET")
        << length;
  }
}
