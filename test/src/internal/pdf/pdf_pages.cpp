#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_parsed_file.hpp>

#include <odr/internal/abstract/file.hpp>

#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <internal/pdf/pdf_test_file_builder.hpp>

#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <test_util.hpp>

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

odr::PdfFile opened(const std::string &pdf) {
  return odr::open(odr::File::from_memory(pdf), odr::DecodeOptions{},
                   odr::Logger::null())
      .as_pdf_file();
}

std::string saved(const std::string &pdf, const std::string &json,
                  const std::map<std::string, odr::PdfFile> &sources = {}) {
  std::ostringstream out;
  opened(pdf).annotate(json, sources, out);
  return std::move(out).str();
}

/// A page with two layers, the first hidden: by the base state where
/// @p base_state is `/OFF`, else by name.
std::string layered_pdf(const std::string &base_state) {
  PdfFileBuilder builder;
  builder
      .object("<< /Type /Catalog /Pages 2 0 R /OCProperties << "
              "/OCGs [4 0 R 5 0 R] /D << /BaseState " +
              base_state +
              (base_state == "/OFF" ? " /ON [5 0 R]" : " /OFF [4 0 R]") +
              " /Order [4 0 R 5 0 R] >> >> >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 "
              "/MediaBox [0 0 100 200] >>")
      .object("<< /Type /Page /Parent 2 0 R /Resources << /Properties << "
              "/a 4 0 R /b 5 0 R >> >> >>")
      .object("<< /Type /OCG /Name (hidden) >>")
      .object("<< /Type /OCG /Name (shown) >>")
      .trailer("/Root 1 0 R");
  return builder.build_classic();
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
        R"([{"page": 0, "rotate": 45}])", R"([{"page": 0, "source": "a"}])",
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

TEST(PdfPages, a_mark_replaces_annotations_that_do_not_read) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 "
              "/MediaBox [0 0 100 200] >>")
      .object("<< /Type /Page /Parent 2 0 R /Annots 4 0 R >>")
      .object("[5 0 R")
      .trailer("/Root 1 0 R");
  const Reopened result = reopen(saved(builder.build_classic(), R"({
    "version": 2,
    "annotations": [
      {"page": 0, "type": "ink", "strokes": [[10, 10, 20, 20]],
       "color": [0, 0, 0], "width": 1}]})"));
  ASSERT_EQ(result.pages.size(), 1);
  EXPECT_EQ(result.pages[0]->annotations.size(), 1);
}

TEST(PdfPages, a_mark_leaves_what_annots_names_by_mistake) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 "
              "/MediaBox [0 0 100 200] >>")
      .object("<< /Type /Page /Parent 2 0 R /Annots 3 0 R >>")
      .trailer("/Root 1 0 R");
  const Reopened result = reopen(saved(builder.build_classic(), R"({
    "version": 2,
    "annotations": [
      {"page": 0, "type": "ink", "strokes": [[10, 10, 20, 20]],
       "color": [0, 0, 0], "width": 1}]})"));
  ASSERT_EQ(result.pages.size(), 1);
  EXPECT_EQ(result.pages[0]->annotations.size(), 1);
}

TEST(PdfPages, a_mark_on_a_shared_list_that_does_not_read_stays_on_its_page) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 "
              "/MediaBox [0 0 100 200] >>")
      .object("<< /Type /Page /Parent 2 0 R /Annots 5 0 R >>")
      .object("<< /Type /Page /Parent 2 0 R /Annots 5 0 R >>")
      .object("[6 0 R")
      .trailer("/Root 1 0 R");
  const Reopened result = reopen(saved(builder.build_classic(), R"({
    "version": 2,
    "annotations": [
      {"page": 0, "type": "ink", "strokes": [[10, 10, 20, 20]],
       "color": [0, 0, 0], "width": 1}]})"));
  ASSERT_EQ(result.pages.size(), 2);
  EXPECT_EQ(result.pages[0]->annotations.size(), 1);
  EXPECT_TRUE(result.pages[1]->annotations.empty());
}

TEST(PdfPages, a_page_again_is_a_copy_that_shares_what_it_uses) {
  const std::string source = nested_pdf();
  const std::string result = saved(source, R"({
    "version": 2,
    "annotations": [{"page": 0, "type": "ink", "strokes": [[10, 10, 20, 20]],
                     "color": [0, 0, 0]}],
    "pages": [{"page": 0}, {"page": 2}, {"page": 0, "rotate": 90}]
  })");
  EXPECT_TRUE(result.starts_with(source));
  const Reopened reopened = reopen(result);
  ASSERT_EQ(reopened.pages.size(), 3);
  const Page &page = *reopened.pages[0];
  const Page &copy = *reopened.pages[2];
  EXPECT_EQ(page.object_reference.id, 4);
  EXPECT_GT(copy.object_reference.id, 7);
  EXPECT_EQ(copy.contents_reference, page.contents_reference);
  EXPECT_EQ(copy.media_box, page.media_box);
  EXPECT_EQ(copy.rotate, 180);
  ASSERT_EQ(page.annotations.size(), 1);
  ASSERT_EQ(copy.annotations.size(), 1);
  EXPECT_NE(copy.annotations[0]->object_reference,
            page.annotations[0]->object_reference);
}

TEST(PdfPages, a_field_and_a_link_on_a_copy) {
  PdfFileBuilder builder;
  builder
      .object("<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [5 0 R] >> "
              ">>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 "
              "/MediaBox [0 0 100 200] >>")
      .object("<< /Type /Page /Parent 2 0 R /Annots [5 0 R << /Type /Annot "
              "/Subtype /Link /Rect [0 0 9 9] /Dest [4 0 R /Fit] >>] >>")
      .object("<< /Type /Page /Parent 2 0 R >>")
      .object("<< /Type /Annot /Subtype /Widget /FT /Tx /T (name) "
              "/Rect [0 0 9 9] /AP << /N 6 0 R >> >>")
      .stream_object("/Type /XObject /Subtype /Form /BBox [0 0 9 9]", "")
      .trailer("/Root 1 0 R");
  const Reopened result = reopen(saved(
      builder.build_classic(),
      R"({"version": 2, "pages": [{"page": 0}, {"page": 0}, {"page": 1}]})"));
  ASSERT_EQ(result.pages.size(), 3);
  EXPECT_EQ(result.pages[0]->annotations.at(0)->object_reference.id, 5);
  const Dictionary &field =
      result.pages[1]->annotations.at(0)->object.as_dictionary();
  EXPECT_EQ(field["Subtype"].as_name(), "Stamp");
  EXPECT_EQ(field["AP"].as_dictionary()["N"].as_reference().id, 6);
  const Dictionary &link =
      result.pages[1]->annotations.at(1)->object.as_dictionary();
  EXPECT_EQ(link["Dest"].as_array()[0].as_reference().id, 4);
}

// Ghostscript draws none of a page whose contents hold a null
TEST(PdfPages, a_page_is_written_without_contents_that_do_not_read) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 "
              "/MediaBox [0 0 100 200] >>")
      .object("<< /Type /Page /Parent 2 0 R /Contents [5 0 R 6 0 R 7 0 R] >>")
      .object("<< /Type /Page /Parent 2 0 R /Contents 5 0 R >>")
      .object("[6 0 R")
      .stream_object("", "BT")
      .stream_object("", "ET")
      .trailer("/Root 1 0 R");
  std::ostringstream out;
  opened(builder.build_classic())
      .export_pages(
          R"({"version": 2, "annotations": [], "pages": [{"page": 0}, {"page": 1}]})",
          out);

  const Reopened result = reopen(std::move(out).str());
  ASSERT_EQ(result.pages.size(), 2);
  const Object &parts = result.pages[0]->object.as_dictionary().get("Contents");
  ASSERT_TRUE(parts.is_array());
  EXPECT_EQ(parts.as_array().size(), 2);
  EXPECT_EQ(result.pages[0]->contents_reference.size(), 2);
  EXPECT_FALSE(result.pages[1]->object.as_dictionary().has_key("Contents"));
}

TEST(PdfPages, a_page_of_another_file_brings_what_it_uses) {
  const std::string source = nested_pdf();
  const std::string json = R"({"version": 3, "annotations": [], "pages": [
    {"source": "b", "page": 0}, {"page": 2}, {"source": "a", "page": 0},
    {"source": "b", "page": 0, "rotate": 90}, {"blank": true}]})";
  const std::string result = saved(
      source, json, {{"b", opened(layered_pdf("/ON"))}, {"a", opened(source)}});
  EXPECT_TRUE(result.starts_with(source));
  const Reopened reopened = reopen(result);
  ASSERT_EQ(reopened.pages.size(), 5);
  EXPECT_EQ(reopened.pages[0]->media_box, (odr::PdfRect{0, 0, 100, 200}));
  EXPECT_EQ(reopened.pages[1]->object_reference.id, 6);
  EXPECT_EQ(reopened.pages[2]->media_box, (odr::PdfRect{0, 0, 300, 400}));
  EXPECT_EQ(reopened.pages[2]->rotate, 90);
  EXPECT_EQ(read_page_content(*reopened.parser, *reopened.pages[2]), "BT ET\n");
  EXPECT_EQ(reopened.pages[3]->rotate, 90);
  EXPECT_EQ(reopened.pages[4]->media_box, reopened.pages[3]->media_box);
}

TEST(PdfPages, the_layers_of_another_file_show_as_they_did) {
  for (const std::string own : {"/ON", "/OFF"}) {
    for (const std::string other : {"/ON", "/OFF"}) {
      const std::string json =
          R"({"version": 3, "pages": [{"page": 0}, {"source": "a", "page": 0}]})";
      std::ostringstream exported;
      opened(layered_pdf(own))
          .export_pages(json, {{"a", opened(layered_pdf(other))}}, exported);
      for (const std::string &result :
           {saved(layered_pdf(own), json, {{"a", opened(layered_pdf(other))}}),
            exported.str()}) {
        const Reopened reopened = reopen(result);
        const Dictionary properties =
            reopened.parser
                ->resolve_object_copy(reopened.document->catalog->object
                                          .as_dictionary()["OCProperties"])
                .as_dictionary();
        ASSERT_EQ(properties["OCGs"].as_array().size(), 4);
        const Dictionary &config = properties["D"].as_dictionary();
        EXPECT_EQ(config["Order"].as_array().size(), 4);
        const auto states = [&](const std::string &key, const std::size_t i) {
          const std::string group =
              properties["OCGs"].as_array()[i].to_string();
          return config.get(key).to_string().find(group) != std::string::npos;
        };
        EXPECT_TRUE(states("OFF", 2)) << own << other;
        EXPECT_FALSE(states("ON", 2)) << own << other;
        EXPECT_TRUE(states("ON", 3)) << own << other;
        EXPECT_FALSE(states("OFF", 3)) << own << other;
      }
    }
  }
}

TEST(PdfPages, a_file_without_layers_gets_those_of_another) {
  const Reopened reopened = reopen(saved(
      nested_pdf(),
      R"({"version": 3, "pages": [{"page": 0}, {"source": "a", "page": 0}]})",
      {{"a", opened(layered_pdf("/OFF"))}}));
  const Dictionary &properties =
      reopened.document->catalog->object.as_dictionary()["OCProperties"]
          .as_dictionary();
  EXPECT_EQ(properties["OCGs"].as_array().size(), 2);
  EXPECT_EQ(properties["D"].as_dictionary()["OFF"].as_array().size(), 1);
}

TEST(PdfPages, an_encrypted_file_gives_its_pages) {
  const odr::PdfFile source =
      odr::open(odr::test::TestData::test_file_path(
                    "odr-public/pdf/Casio_WVA-M650-7AJF.pdf"),
                odr::DecodeOptions{}, odr::Logger::null())
          .as_pdf_file();
  ASSERT_FALSE(source.is_annotatable());
  const Reopened reopened = reopen(saved(
      nested_pdf(),
      R"({"version": 3, "pages": [{"page": 0}, {"source": "a", "page": 0}]})",
      {{"a", source}}));
  ASSERT_EQ(reopened.pages.size(), 2);
  const odr::internal::pdf::Page &page = *reopened.pages[1];
  EXPECT_EQ(read_page_content(*reopened.parser, page), [&source] {
    const std::shared_ptr<ParsedFile> parsed =
        source.impl()->parse(odr::Logger::null());
    return read_page_content(*parsed->parser, *parsed->pages.at(0));
  }());
}

TEST(PdfPages, a_page_of_another_file_needs_that_file_and_version_3) {
  EXPECT_THROW(
      saved(
          nested_pdf(),
          R"({"version": 2, "pages": [{"page": 0}, {"source": "a", "page": 0}]})",
          {{"a", opened(nested_pdf())}}),
      std::invalid_argument);
  for (const std::string pages :
       {R"([{"page": 0}, {"source": "b", "page": 0}])",
        R"([{"page": 0}, {"source": "a", "page": 3}])",
        R"([{"page": 0}, {"source": 0, "page": 0}])",
        R"([{"source": "a", "page": 0}])"}) {
    EXPECT_THROW(saved(nested_pdf(),
                       R"({"version": 3, "pages": )" + pages + "}",
                       {{"a", opened(nested_pdf())}}),
                 std::invalid_argument)
        << pages;
  }
}
