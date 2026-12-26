#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>

#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/odr.hpp>

#include <internal/pdf/pdf_test_file_builder.hpp>
#include <test_util.hpp>

#include <array>
#include <initializer_list>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace odr::internal::pdf;
using PdfFileBuilder = odr::test::pdf::PdfFileBuilder;

namespace {

odr::PdfFile opened(const std::string &pdf) {
  return odr::open(odr::File::from_memory(pdf), odr::DecodeOptions{},
                   odr::Logger::null())
      .as_pdf_file();
}

std::string exported(const odr::PdfFile &file, const std::string &json) {
  std::ostringstream out;
  file.export_pages(json, out);
  return std::move(out).str();
}

std::string exported_pages(const std::string &pdf, const std::string &pages) {
  return exported(opened(pdf), R"({"version": 2, "pages": )" + pages + "}");
}

struct Reopened {
  std::unique_ptr<DocumentParser> parser;
  std::unique_ptr<Document> document;
  std::vector<Page *> pages;

  explicit Reopened(const std::string &pdf)
      : parser{std::make_unique<DocumentParser>(
            std::make_unique<std::istringstream>(pdf))},
        document{parser->parse_document()}, pages{document->collect_pages()} {
    EXPECT_FALSE(parser->is_recovered());
  }

  [[nodiscard]] Dictionary resolved(const Object &object) const {
    return parser->resolve_object_copy(object).as_dictionary();
  }
  [[nodiscard]] Dictionary annotation(const std::size_t page,
                                      const std::size_t index) const {
    return pages.at(page)->annotations.at(index)->object.as_dictionary();
  }
};

/// Two pages that link to each other, by a direct destination and by name.
std::string linked_pdf() {
  PdfFileBuilder builder;
  builder
      .object("<< /Type /Catalog /Pages 2 0 R /Dests << /second [4 0 R /Fit] "
              ">> /Outlines << >> /OpenAction << /S /JavaScript /JS (secret) "
              ">> /Lang (en) >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 "
              "/MediaBox [0 0 100 200] >>")
      .object("<< /Type /Page /Parent 2 0 R /Contents 5 0 R /StructParents 0 "
              "/Annots [<< /Type /Annot /Subtype /Link /Rect [0 0 9 9] "
              "/A << /S /GoTo /D /second >> >> "
              "<< /Type /Annot /Subtype /Link /Rect [0 0 9 9] "
              "/A << /S /URI /URI (https://a.b) /Next << /S /JavaScript /JS "
              "(secret) >> >> >>] >>")
      .object("<< /Type /Page /Parent 2 0 R /Contents 6 0 R "
              "/Annots [<< /Type /Annot /Subtype /Link /Rect [0 0 9 9] "
              "/Dest [3 0 R /Fit] >>] >>")
      .stream_object("", "BT ET")
      .stream_object("", "0 0 9 9 re f % unseen")
      .object("<< /Title (T) >>")
      .trailer("/Root 1 0 R /Info 7 0 R");
  return builder.build_classic();
}

} // namespace

TEST(PdfPageCopier, a_page_brings_only_what_it_uses) {
  const std::string result = exported_pages(linked_pdf(), R"([{"page": 0}])");
  const Reopened reopened(result);
  ASSERT_EQ(reopened.pages.size(), 1);
  EXPECT_EQ(reopened.pages[0]->media_box, (odr::PdfRect{0, 0, 100, 200}));
  EXPECT_EQ(read_page_content(*reopened.parser, *reopened.pages[0]), "BT ET\n");
  EXPECT_EQ(result.find("unseen"), std::string::npos);
  EXPECT_EQ(result.find("secret"), std::string::npos);
  EXPECT_EQ(result.find("StructParents"), std::string::npos);

  const Dictionary &catalog =
      reopened.document->catalog->object.as_dictionary();
  EXPECT_FALSE(catalog.has_key("Outlines"));
  EXPECT_FALSE(catalog.has_key("OpenAction"));
  EXPECT_EQ(catalog["Lang"].as_string(), "en");
  EXPECT_EQ(opened(result).file_meta().title, "T");
}

TEST(PdfPageCopier, a_link_to_a_page_left_out_goes) {
  const Reopened reopened(exported_pages(linked_pdf(), R"([{"page": 0}])"));
  ASSERT_EQ(reopened.pages[0]->annotations.size(), 1);
  EXPECT_EQ(
      reopened.resolved(reopened.annotation(0, 0)["A"])["URI"].as_string(),
      "https://a.b");
}

TEST(PdfPageCopier, links_between_the_pages_follow_them) {
  const Reopened reopened(
      exported_pages(linked_pdf(), R"([{"page": 1}, {"page": 0}])"));
  ASSERT_EQ(reopened.pages.size(), 2);
  EXPECT_EQ(reopened.annotation(0, 0)["Dest"].as_array()[0].as_reference(),
            reopened.pages[1]->object_reference);
  // the name is looked up, as the table of names stays behind
  EXPECT_EQ(reopened.annotation(1, 0)["Dest"].as_array()[0].as_reference(),
            reopened.pages[0]->object_reference);
  EXPECT_EQ(reopened.annotation(1, 0)["P"].as_reference(),
            reopened.pages[1]->object_reference);
}

TEST(PdfPageCopier, a_page_twice_shares_what_it_uses) {
  const std::string result = exported_pages(
      linked_pdf(),
      R"([{"page": 0}, {"blank": true}, {"page": 0, "rotate": 90}])");
  const Reopened reopened(result);
  ASSERT_EQ(reopened.pages.size(), 3);
  EXPECT_NE(reopened.pages[0]->object_reference,
            reopened.pages[2]->object_reference);
  EXPECT_EQ(reopened.pages[0]->contents_reference,
            reopened.pages[2]->contents_reference);
  EXPECT_NE(reopened.pages[0]->annotations[0]->object_reference,
            reopened.pages[2]->annotations[0]->object_reference);
  EXPECT_EQ(reopened.pages[2]->rotate, 90);
  EXPECT_EQ(reopened.pages[1]->media_box, (odr::PdfRect{0, 0, 100, 200}));
}

TEST(PdfPageCopier, without_pages_all_are_written_with_the_marks) {
  const Reopened reopened(exported(opened(linked_pdf()), R"({
    "version": 1,
    "annotations": [{"page": 1, "type": "ink", "strokes": [[10, 10, 20, 20]],
                     "color": [0, 0, 0]}]})"));
  ASSERT_EQ(reopened.pages.size(), 2);
  ASSERT_EQ(reopened.pages[1]->annotations.size(), 2);
  EXPECT_TRUE(reopened.pages[1]->annotations[1]->mark.has_value());
  EXPECT_NE(reopened.pages[1]->annotations[1]->appearance, nullptr);
}

TEST(PdfPageCopier, a_field_stays_visible_but_is_none) {
  PdfFileBuilder builder;
  builder
      .object("<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [5 0 R] >> "
              ">>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 200] "
              "/Annots [4 0 R 7 0 R] >>")
      .object("<< /Type /Annot /Subtype /Widget /Parent 5 0 R /Rect [1 2 3 4] "
              "/F 4 /AS /On /AP << /N << /On 6 0 R >> /D << /On 6 0 R >> >> "
              "/AA << /K << /S /JavaScript /JS (secret) >> >> >>")
      .object("<< /FT /Btn /T (name) /V /On /Kids [4 0 R] >>")
      .stream_object("/Type /XObject /Subtype /Form /BBox [0 0 1 1]",
                     "0 0 1 1 re f")
      .object("<< /Type /Annot /Subtype /Widget /FT /Tx /Rect [1 2 3 4] >>")
      .trailer("/Root 1 0 R");
  const std::string result =
      exported_pages(builder.build_classic(), R"([{"page": 0}])");
  EXPECT_EQ(result.find("secret"), std::string::npos);
  EXPECT_EQ(result.find("(name)"), std::string::npos);
  const Reopened reopened(result);
  EXPECT_FALSE(
      reopened.document->catalog->object.as_dictionary().has_key("AcroForm"));
  // the one without a look has nothing to keep
  ASSERT_EQ(reopened.pages[0]->annotations.size(), 1);
  EXPECT_NE(reopened.pages[0]->annotations[0]->appearance, nullptr);
  const Dictionary field = reopened.annotation(0, 0);
  EXPECT_EQ(field["Subtype"].as_name(), "Stamp");
  EXPECT_EQ(field["F"].as_integer(), 4 | 64 | 128 | 512);
}

TEST(PdfPageCopier, a_popup_and_a_reply_stay_with_their_mark) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 200] "
              "/Annots [5 0 R 4 0 R 6 0 R 7 0 R] >>")
      .object("<< /Type /Annot /Subtype /Text /Rect [1 2 3 4] /Popup 5 0 R "
              "/P 3 0 R >>")
      .object("<< /Type /Annot /Subtype /Popup /Rect [1 2 3 4] /Parent 4 0 R "
              ">>")
      .object("<< /Type /Annot /Subtype /Text /Rect [1 2 3 4] /IRT 4 0 R "
              "/RT /R >>")
      .object("<< /Type /Annot /Subtype /Popup /Rect [1 2 3 4] /Parent 3 0 R "
              ">>")
      .trailer("/Root 1 0 R");
  const Reopened reopened(
      exported_pages(builder.build_classic(), R"([{"page": 0}])"));
  const std::vector<Annotation *> &annotations = reopened.pages[0]->annotations;
  ASSERT_EQ(annotations.size(), 3);
  EXPECT_EQ(reopened.annotation(0, 0)["Popup"].as_reference(),
            annotations[2]->object_reference);
  EXPECT_EQ(reopened.annotation(0, 1)["IRT"].as_reference(),
            annotations[0]->object_reference);
  EXPECT_EQ(reopened.annotation(0, 2)["Parent"].as_reference(),
            annotations[0]->object_reference);
}

TEST(PdfPageCopier, layers_come_along_as_they_are_shown) {
  PdfFileBuilder builder;
  builder
      .object("<< /Type /Catalog /Pages 2 0 R /OCProperties << "
              "/OCGs [5 0 R 6 0 R 7 0 R] /D << /BaseState /ON /OFF [6 0 R 7 0 "
              "R] /Order [(all) [5 0 R [6 0 R] 7 0 R] [7 0 R]] "
              "/AS [<< /Event /Print /Category [/Print] /OCGs [6 0 R 7 0 R] "
              ">>] >> >> >>")
      .object("<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 "
              "/MediaBox [0 0 100 200] >>")
      .object("<< /Type /Page /Parent 2 0 R /Resources << /Properties << "
              "/a 5 0 R /b << /Type /OCMD /OCGs [6 0 R] >> >> >> >>")
      .object("<< /Type /Page /Parent 2 0 R /Resources << /Properties << "
              "/a 7 0 R >> >> >>")
      .object("<< /Type /OCG /Name (one) >>")
      .object("<< /Type /OCG /Name (two) >>")
      .object("<< /Type /OCG /Name (three) >>")
      .trailer("/Root 1 0 R");
  const std::string result =
      exported_pages(builder.build_classic(), R"([{"page": 0}])");
  EXPECT_EQ(result.find("three"), std::string::npos);
  const Reopened reopened(result);
  const Dictionary properties = reopened.resolved(
      reopened.document->catalog->object.as_dictionary()["OCProperties"]);
  const Array &groups = properties["OCGs"].as_array();
  ASSERT_EQ(groups.size(), 2);
  EXPECT_EQ(reopened.resolved(groups[0])["Name"].as_string(), "one");
  const Dictionary &config = properties["D"].as_dictionary();
  const Object &two = groups[1];
  ASSERT_EQ(config["OFF"].as_array().size(), 1);
  EXPECT_EQ(config["OFF"].as_array()[0].as_reference(), two.as_reference());
  EXPECT_EQ(config["Order"].to_string(), "[(all) [" + groups[0].to_string() +
                                             " [" + two.to_string() + "]]]");
  EXPECT_EQ(
      config["AS"].as_array()[0].as_dictionary()["OCGs"].as_array().size(), 1);
}

TEST(PdfPageCopier, a_loop_and_a_missing_object_end) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 200] "
              "/Resources << /XObject << /a 4 0 R /b 99 0 R /c 5 0 R >> >> >>")
      .stream_object("/Type /XObject /Subtype /Form /BBox [0 0 1 1] "
                     "/Resources << /XObject << /a 4 0 R /p 3 0 R >> >>",
                     "/a Do")
      .object("5 0 R")
      .trailer("/Root 1 0 R");
  const Reopened reopened(
      exported_pages(builder.build_classic(), R"([{"page": 0}])"));
  const Dictionary forms = reopened.resolved(reopened.resolved(
      reopened.pages[0]->object.as_dictionary()["Resources"])["XObject"]);
  EXPECT_EQ(forms.size(), 1);
  const Dictionary inner = reopened.resolved(
      reopened.resolved(reopened.resolved(forms["a"])["Resources"])["XObject"]);
  EXPECT_EQ(inner["a"].as_reference(), forms["a"].as_reference());
}

TEST(PdfPageCopier, a_long_chain_of_references_is_left_out) {
  constexpr int last = 100000;
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 200] "
              "/Trans 4 0 R >>");
  for (int id = 5; id <= last; ++id) {
    builder.object(std::to_string(id) + " 0 R");
  }
  builder.object("<< /S /Wipe >>").trailer("/Root 1 0 R");
  const Reopened reopened(
      exported_pages(builder.build_classic(), R"([{"page": 0}])"));
  EXPECT_FALSE(reopened.pages.at(0)->object.as_dictionary().has_value("Trans"));
}

TEST(PdfPageCopier, a_part_that_does_not_read_is_left_out) {
  for (const auto &[catalog, page, trailer] :
       std::initializer_list<std::array<std::string, 3>>{
           {"/OCProperties 4 0 R", "", ""},
           {"/OCProperties << /OCGs 4 0 R >>", "", ""},
           {"/Names 4 0 R", "", ""},
           {"/Dests 4 0 R", "", ""},
           {"/Names << /Dests << /Kids [4 0 R] >> >>", "", ""},
           {"/OutputIntents 4 0 R", "", ""},
           {"", "/Annots [4 0 R]", ""},
           {"", "/Trans 4 0 R", ""},
           {"", "", "/Info 4 0 R"}}) {
    PdfFileBuilder builder;
    builder.object("<< /Type /Catalog /Pages 2 0 R " + catalog + " >>")
        .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
        .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 200] " + page +
                " >>")
        .object("<< /A ]")
        .trailer("/Root 1 0 R " + trailer);
    SCOPED_TRACE(catalog + page + trailer);
    EXPECT_EQ(
        Reopened(exported_pages(builder.build_classic(), R"([{"page": 0}])"))
            .pages.size(),
        1);
  }
}

TEST(PdfPageCopier, lists_that_share_their_entries_are_walked_once) {
  constexpr int last = 34;
  PdfFileBuilder builder;
  builder
      .object("<< /Type /Catalog /Pages 2 0 R /Names << /Dests 35 0 R >> "
              "/OCProperties << /OCGs [4 0 R] /D << /Order 5 0 R >> >> >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 100 200] "
              "/Resources << /Properties << /a 4 0 R >> >> >>")
      .object("<< /Type /OCG /Name (one) >>");
  for (int id = 5; id < last; ++id) {
    const std::string next = std::to_string(id + 1) + " 0 R";
    builder.object("[" + next + " " + next + "]");
  }
  builder.object("[4 0 R]");
  for (int id = last + 1; id < last + 30; ++id) {
    const std::string next = std::to_string(id + 1) + " 0 R";
    builder.object("<< /Kids [" + next + " " + next + "] >>");
  }
  builder.object("<< /Names [(a) [3 0 R /Fit]] >>").trailer("/Root 1 0 R");
  const Reopened reopened(
      exported_pages(builder.build_classic(), R"([{"page": 0}])"));
  EXPECT_TRUE(reopened.document->catalog->object.as_dictionary().has_key(
      "OCProperties"));
}

TEST(PdfPageCopier, a_bad_arrangement_is_refused_before_anything_is_written) {
  for (const std::string pages :
       {R"([])", R"([{"blank": true}])", R"([{"page": 2}])",
        R"([{"page": 0, "rotate": 45}])", R"([{"page": -1}])"}) {
    std::ostringstream out;
    EXPECT_THROW(
        opened(linked_pdf())
            .export_pages(R"({"version": 2, "pages": )" + pages + "}", out),
        std::invalid_argument)
        << pages;
    EXPECT_TRUE(out.str().empty());
  }
}

TEST(PdfPageCopier, a_repaired_file_is_written_whole) {
  std::string source = linked_pdf();
  const std::size_t position = source.rfind("startxref\n") + 10;
  source.replace(position, source.find('\n', position) - position, "999999");
  const odr::PdfFile file = opened(source);
  ASSERT_FALSE(file.is_annotatable());
  const std::string result = exported(file, R"({"version": 1})");
  EXPECT_TRUE(opened(result).is_annotatable());
  EXPECT_EQ(Reopened(result).pages.size(), 2);
}

TEST(PdfPageCopier, an_encrypted_file_is_written_without_encryption) {
  const odr::PdfFile locked =
      odr::open(odr::File(odr::test::TestData::test_file_path(
                    "odr-public/pdf/Casio_WVA-M650-7AJF.pdf")),
                odr::DecodeOptions{}, odr::Logger::null())
          .as_pdf_file();
  ASSERT_FALSE(locked.is_annotatable());
  const std::string result =
      exported(locked, R"({"version": 2, "pages": [{"page": 0}]})");
  EXPECT_EQ(result.find("/Encrypt"), std::string::npos);
  const odr::PdfFile file = opened(result);
  EXPECT_TRUE(file.is_annotatable());
  const Reopened reopened(result);
  ASSERT_EQ(reopened.pages.size(), 1);
  EXPECT_EQ(read_page_content(*reopened.parser, *reopened.pages[0]).empty(),
            false);
}
