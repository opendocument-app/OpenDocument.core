#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>

#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <internal/pdf/pdf_test_file_builder.hpp>

#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace odr::internal::pdf;
using PdfFileBuilder = odr::test::pdf::PdfFileBuilder;

namespace {

/// Three pages: two under a node that gives them a size, resources and a
/// turn, then one straight under the root.
std::string nested_pdf() {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 6 0 R] /Count 3 "
              "/MediaBox [0 0 612 792] >>")
      .object("<< /Type /Pages /Parent 2 0 R /Kids [4 0 R 5 0 R] /Count 2 "
              "/MediaBox [0 0 300 400] /Resources << /Font << >> >> "
              "/Rotate 90 >>")
      .object("<< /Type /Page /Parent 3 0 R /Contents 7 0 R >>")
      .object("<< /Type /Page /Parent 3 0 R /MediaBox [0 0 100 200] >>")
      .object("<< /Type /Page /Parent 2 0 R >>")
      .stream_object("", "BT ET")
      .trailer("/Root 1 0 R /ID [<0102> <0304>]");
  return builder.build_classic();
}

std::string saved(const std::string &pdf, const std::string &json) {
  std::ostringstream out;
  odr::open(odr::File::from_memory(pdf), odr::DecodeOptions{},
            odr::Logger::null())
      .as_pdf_file()
      .annotate(json, out);
  return std::move(out).str();
}

struct Reopened {
  std::unique_ptr<DocumentParser> parser;
  std::unique_ptr<Document> document;
  std::vector<Page *> pages;
};

Reopened reopen(const std::string &pdf) {
  Reopened result;
  result.parser = std::make_unique<DocumentParser>(
      std::make_unique<std::istringstream>(pdf));
  result.document = result.parser->parse_document();
  result.pages = result.document->collect_pages();
  return result;
}

std::string pages_saved(const std::string &pages) {
  return saved(nested_pdf(),
               R"({"version": 2, "annotations": [], "pages": )" + pages + "}");
}

} // namespace

TEST(PdfPages, a_page_leaves_and_another_moves_up) {
  const Reopened result = reopen(pages_saved(R"([{"page": 2}, {"page": 0}])"));
  ASSERT_EQ(result.pages.size(), 2);
  EXPECT_EQ(result.pages[0]->object_reference.id, 6);
  EXPECT_EQ(result.pages[1]->object_reference.id, 4);
  EXPECT_EQ(result.document->catalog->pages->kids.size(), 2);
}

TEST(PdfPages, a_page_from_under_a_node_keeps_what_it_inherited) {
  const Reopened result = reopen(pages_saved(R"([{"page": 0}])"));
  ASSERT_EQ(result.pages.size(), 1);
  const Page &page = *result.pages[0];
  EXPECT_EQ(page.parent, result.document->catalog->pages);
  EXPECT_EQ(page.media_box, (odr::PdfRect{0, 0, 300, 400}));
  EXPECT_EQ(page.rotate, 90);
  ASSERT_NE(page.resources, nullptr);
  EXPECT_TRUE(page.resources->object.as_dictionary().has_key("Font"));
  EXPECT_FALSE(page.contents_reference.empty());
}

TEST(PdfPages, a_page_turns_from_where_it_was) {
  const Reopened result = reopen(pages_saved(
      R"([{"page": 0, "rotate": 90}, {"page": 1, "rotate": -90},
          {"page": 2, "rotate": 450}])"));
  ASSERT_EQ(result.pages.size(), 3);
  EXPECT_EQ(result.pages[0]->rotate, 180);
  EXPECT_EQ(result.pages[1]->rotate, 0);
  EXPECT_EQ(result.pages[2]->rotate, 90);
}

TEST(PdfPages, a_blank_page_takes_the_shape_of_the_one_before) {
  const Reopened result = reopen(pages_saved(
      R"([{"blank": true}, {"page": 1}, {"blank": true, "rotate": 90},
          {"page": 2}])"));
  ASSERT_EQ(result.pages.size(), 4);
  // before any page, the first one's
  EXPECT_EQ(result.pages[0]->media_box, (odr::PdfRect{0, 0, 100, 200}));
  EXPECT_EQ(result.pages[0]->rotate, 90);
  EXPECT_TRUE(result.pages[0]->contents_reference.empty());
  EXPECT_EQ(result.pages[2]->media_box, (odr::PdfRect{0, 0, 100, 200}));
  EXPECT_EQ(result.pages[2]->rotate, 180);
  EXPECT_EQ(result.pages[3]->media_box, (odr::PdfRect{0, 0, 612, 792}));
}

TEST(PdfPages, an_annotation_lands_on_the_arranged_page) {
  const Reopened result = reopen(saved(nested_pdf(), R"({
    "version": 2,
    "annotations": [{"page": 0, "type": "ink", "strokes": [[10, 10, 20, 20]],
                     "color": [0, 0, 0]}],
    "pages": [{"page": 0, "rotate": 90}]
  })"));
  ASSERT_EQ(result.pages.size(), 1);
  EXPECT_EQ(result.pages[0]->rotate, 180);
  EXPECT_EQ(result.pages[0]->annotations.size(), 1);
}

TEST(PdfPages, without_pages_the_tree_stays) {
  const std::string source = nested_pdf();
  const std::string result =
      saved(source, R"({"version": 2, "annotations": []})");
  EXPECT_EQ(reopen(result).pages.size(), 3);
  EXPECT_EQ(result.find("/Kids", source.size()), std::string::npos);
}

TEST(PdfPages, a_bad_arrangement_is_refused) {
  for (const std::string pages :
       {R"([])", R"([{"blank": true}])", R"([{"page": 3}])",
        R"([{"page": 0}, {"page": 0}])", R"([{"page": 0, "rotate": 45}])",
        R"([{"page": -1}])", R"([{"page": 0, "rotate": 1.5}])",
        R"({"page": 0})", R"([{}])"}) {
    EXPECT_THROW(pages_saved(pages), std::invalid_argument) << pages;
  }
  // version 1 cannot state them, and an older build refuses version 2
  EXPECT_THROW(saved(nested_pdf(), R"({"version": 1, "pages": [{"page": 0}]})"),
               std::invalid_argument);
}

TEST(PdfPages, pages_without_separate_objects_are_refused) {
  for (const std::string tree : {"<< /Type /Pages /Kids [<< /Type /Page "
                                 "/MediaBox [0 0 100 200] >>] /Count 1 >>",
                                 "<< /Type /Page /MediaBox [0 0 100 200] >>"}) {
    PdfFileBuilder builder;
    builder.object("<< /Type /Catalog /Pages 2 0 R >>")
        .object(tree)
        .trailer("/Root 1 0 R");
    const std::string source = builder.build_classic();
    ASSERT_EQ(reopen(source).pages.size(), 1);
    EXPECT_THROW(
        saved(source, R"({"version":2,"annotations":[],"pages":[{"page":0}]})"),
        std::invalid_argument);
  }
}

TEST(PdfPages, large_rotations_do_not_overflow) {
  const Reopened result =
      reopen(pages_saved(R"([{"page":0,"rotate":9223372036854775800}])"));
  ASSERT_EQ(result.pages.size(), 1);
  EXPECT_EQ(result.pages[0]->rotate, 90 + 9223372036854775800LL % 360);
}

TEST(PdfPages, a_blank_page_is_not_cut_by_the_crop_box_of_the_root) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 /CropBox [0 0 5 5] >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 200] "
              "/CropBox [0 0 100 200] >>")
      .trailer("/Root 1 0 R");
  const Reopened result = reopen(saved(builder.build_classic(),
                                       R"({"version": 2, "annotations": [],
                "pages": [{"page": 0}, {"blank": true}]})"));
  ASSERT_EQ(result.pages.size(), 2);
  EXPECT_EQ(result.pages[1]->crop_box, (odr::PdfRect{0, 0, 100, 200}));
}

TEST(PdfPages, two_pages_that_share_their_annots_keep_both_annotations) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 "
              "/MediaBox [0 0 100 200] >>")
      .object("<< /Type /Page /Parent 2 0 R /Annots 5 0 R >>")
      .object("<< /Type /Page /Parent 2 0 R /Annots 5 0 R >>")
      .object("[]")
      .trailer("/Root 1 0 R");
  const Reopened result = reopen(saved(builder.build_classic(), R"({
    "version": 2,
    "annotations": [
      {"page": 0, "type": "ink", "strokes": [[10, 10, 20, 20]],
       "color": [0, 0, 0], "width": 1},
      {"page": 1, "type": "ink", "strokes": [[30, 30, 40, 40]],
       "color": [0, 0, 0], "width": 1}]})"));
  ASSERT_EQ(result.pages.size(), 2);
  EXPECT_EQ(result.pages[0]->annotations.size(), 2);
}
