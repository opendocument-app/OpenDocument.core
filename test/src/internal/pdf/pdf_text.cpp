#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_text.hpp>

#include <odr/logger.hpp>

#include <internal/pdf/pdf_test_file_builder.hpp>

#include <memory>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

using namespace odr::internal::pdf;
using PdfFileBuilder = odr::test::pdf::PdfFileBuilder;

namespace {

std::string text_of_page(const std::string &content) {
  const std::string pdf =
      PdfFileBuilder()
          .object("<< /Type /Catalog /Pages 2 0 R >>")
          .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
          .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
                  "/Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>")
          .stream_object("", content)
          .object("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
          .trailer("/Root 1 0 R")
          .build_classic();
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();
  return page_text(parser, *document->collect_pages().front(),
                   odr::Logger::null());
}

} // namespace

TEST(PdfText, a_run_after_the_last_on_its_baseline_continues_the_line) {
  EXPECT_EQ(text_of_page("BT /F1 12 Tf 72 700 Td (Hello) Tj ( world) Tj ET"),
            "Hello world");
}

TEST(PdfText, a_run_below_or_back_at_the_margin_starts_a_line) {
  EXPECT_EQ(text_of_page("BT /F1 12 Tf 72 700 Td (first) Tj 0 -14 Td (second) "
                         "Tj ET BT /F1 12 Tf 72 600 Td (third) Tj ET"),
            "first\nsecond\nthird");
}

TEST(PdfText, a_rotated_line_breaks_along_its_own_direction) {
  EXPECT_EQ(text_of_page("BT /F1 12 Tf 0 1 -1 0 300 300 Tm (up) Tj ( more) Tj "
                         "0 -14 Td (next) Tj ET"),
            "up more\nnext");
}
