#include <odr/internal/pdf/pdf_annotation.hpp>

#include <odr/internal/common/file.hpp>
#include <odr/internal/pdf/pdf_document.hpp>
#include <odr/internal/pdf/pdf_document_element.hpp>
#include <odr/internal/pdf/pdf_document_parser.hpp>
#include <odr/internal/pdf/pdf_encoding.hpp>
#include <odr/internal/pdf/pdf_writer.hpp>

#include <test_util.hpp>

#include <internal/pdf/pdf_test_file_builder.hpp>

#include <algorithm>
#include <array>
#include <iterator>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace odr::internal;
using namespace odr::internal::pdf;
using namespace odr::test;
using PdfFileBuilder = odr::test::pdf::PdfFileBuilder;

namespace {

std::string mini_pdf() {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << >> /Contents 4 0 R >>")
      .stream_object("", "BT ET")
      .trailer("/Root 1 0 R /ID [<0102> <0304>]");
  return builder.build_classic();
}

const Page *first_page(const Document &document) {
  const auto &kids = document.catalog->pages->kids;
  return kids.empty() ? nullptr : dynamic_cast<Page *>(kids.front());
}

/// Writes `annotate`'s annotations onto the first page of `pdf` and returns the
/// resulting file.
template <typename Annotate>
std::string annotated(const std::string &pdf, Annotate &&annotate) {
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();
  const Page *page = first_page(*document);
  EXPECT_NE(page, nullptr);

  IncrementalWriter writer(parser);
  update_page_annotations(writer, *page, annotate(writer));
  std::ostringstream out;
  writer.write(out);
  return std::move(out).str();
}

std::string with_markup(const TextMarkup &markup) {
  return annotated(mini_pdf(), [&markup](IncrementalWriter &w) {
    return std::vector{write_text_markup(w, markup)};
  });
}

/// The dictionary of the one annotation `markup` produces.
Dictionary markup_annotation(const TextMarkup &markup) {
  DocumentParser parser(
      std::make_unique<std::istringstream>(with_markup(markup)));
  const std::unique_ptr<Document> document = parser.parse_document();
  return first_page(*document)->annotations.front()->object.as_dictionary();
}

TextMarkup one_line_highlight() {
  TextMarkup markup;
  markup.kind = TextMarkupKind::highlight;
  markup.quads.push_back({72, 700, 300, 700, 72, 688, 300, 688});
  markup.common.color = {1, 0.9, 0.2};
  return markup;
}

} // namespace

// The annotation and its appearance both land, and the page reaches them.
TEST(PdfAnnotation, highlight_round_trips) {
  DocumentParser parser(
      std::make_unique<std::istringstream>(with_markup(one_line_highlight())));
  const std::unique_ptr<Document> document = parser.parse_document();
  const Page *page = first_page(*document);
  ASSERT_NE(page, nullptr);
  ASSERT_EQ(page->annotations.size(), 1);

  const Annotation &annotation = *page->annotations.front();
  const Dictionary &dictionary = annotation.object.as_dictionary();
  EXPECT_EQ(dictionary.get("Subtype").as_string(), "Highlight");
  EXPECT_EQ(dictionary.get("QuadPoints").as_array().size(), 8);
  EXPECT_EQ(dictionary.get("F").as_integer(), 4);
  EXPECT_EQ(dictionary.get("NM").as_string(), "odr-6");

  // `/Rect` is the union of the quads
  const std::vector<double> rect = dictionary.get("Rect").as_reals();
  EXPECT_DOUBLE_EQ(rect[0], 72);
  EXPECT_DOUBLE_EQ(rect[1], 688);
  EXPECT_DOUBLE_EQ(rect[2], 300);
  EXPECT_DOUBLE_EQ(rect[3], 700);

  // the parser resolved `/AP /N` into a form, which is what makes it paint
  ASSERT_NE(annotation.appearance, nullptr);
}

// 11.6.4.1: the highlight is a wash, so its appearance multiplies; the marks
// drawn on top of the text do not. Opacity stays out of the state — `/CA`
// already applies to the whole appearance, so a second `ca` would square it.
TEST(PdfAnnotation, only_highlight_multiplies) {
  const auto resources = [](const TextMarkupKind kind) {
    TextMarkup markup = one_line_highlight();
    markup.kind = kind;
    markup.common.opacity = 0.5;

    DocumentParser parser(
        std::make_unique<std::istringstream>(with_markup(markup)));
    const std::unique_ptr<Document> document = parser.parse_document();
    const Dictionary &dictionary =
        first_page(*document)->annotations.front()->object.as_dictionary();
    EXPECT_DOUBLE_EQ(dictionary.get("CA").as_real(), 0.5);
    return parser
        .read_object(
            dictionary.get("AP").as_dictionary().get("N").as_reference())
        .object.as_dictionary()
        .get("Resources")
        .as_dictionary();
  };

  const Dictionary state = resources(TextMarkupKind::highlight)
                               .get("ExtGState")
                               .as_dictionary()
                               .get("G0")
                               .as_dictionary();
  EXPECT_EQ(state.get("BM").as_string(), "Multiply");
  EXPECT_FALSE(state.has_key("ca"));
  EXPECT_FALSE(state.has_key("CA"));

  for (const TextMarkupKind kind :
       {TextMarkupKind::underline, TextMarkupKind::strike_out,
        TextMarkupKind::squiggly}) {
    EXPECT_FALSE(resources(kind).has_key("ExtGState"));
  }
}

// The quad is the text, so an underline and a squiggle hang below it and only
// a strike-out crosses it. `pdf-annotation.js` draws the same three shapes for
// the view, and the two have to agree.
TEST(PdfAnnotation, an_underline_and_a_squiggle_stay_under_the_quad) {
  // Every y the appearance stream names, in pdf user space.
  const auto rows = [](const TextMarkupKind kind) {
    TextMarkup markup = one_line_highlight();
    markup.kind = kind;
    const std::string pdf = with_markup(markup);
    DocumentParser parser(std::make_unique<std::istringstream>(pdf));
    const std::unique_ptr<Document> document = parser.parse_document();
    const Dictionary &dictionary =
        first_page(*document)->annotations.front()->object.as_dictionary();
    const std::string stream = parser.read_object_stream(
        dictionary.get("AP").as_dictionary().get("N").as_reference());
    std::vector<double> out;
    std::istringstream in(stream);
    std::vector<std::string> words{std::istream_iterator<std::string>(in),
                                   std::istream_iterator<std::string>()};
    for (std::size_t i = 0; i < words.size(); ++i) {
      if (words[i] == "l" || words[i] == "m") {
        out.push_back(std::stod(words[i - 1]));
      } else if (words[i] == "re") {
        out.push_back(std::stod(words[i - 3]));
        out.push_back(std::stod(words[i - 3]) + std::stod(words[i - 1]));
      }
    }
    return out;
  };

  // `one_line_highlight` states a quad from y=688 to y=700.
  constexpr double bottom = 688;
  constexpr double top = 700;

  for (const TextMarkupKind kind :
       {TextMarkupKind::underline, TextMarkupKind::squiggly}) {
    const std::vector<double> y = rows(kind);
    ASSERT_FALSE(y.empty());
    EXPECT_LE(*std::max_element(y.begin(), y.end()), bottom)
        << "kind " << static_cast<int>(kind);
  }

  const std::vector<double> struck = rows(TextMarkupKind::strike_out);
  ASSERT_FALSE(struck.empty());
  EXPECT_GT(*std::min_element(struck.begin(), struck.end()), bottom);
  EXPECT_LT(*std::max_element(struck.begin(), struck.end()), top);
}

TEST(PdfAnnotation, text_markup_subtypes) {
  const auto subtype = [](const TextMarkupKind kind) {
    TextMarkup markup = one_line_highlight();
    markup.kind = kind;
    return markup_annotation(markup).get("Subtype").as_string();
  };

  EXPECT_EQ(subtype(TextMarkupKind::highlight), "Highlight");
  EXPECT_EQ(subtype(TextMarkupKind::underline), "Underline");
  EXPECT_EQ(subtype(TextMarkupKind::strike_out), "StrikeOut");
  EXPECT_EQ(subtype(TextMarkupKind::squiggly), "Squiggly");
}

TEST(PdfAnnotation, ink_round_trips) {
  Ink ink;
  ink.strokes.push_back({100, 500, 130, 540, 160, 490});
  ink.width = 2;
  ink.common.color = {0.9, 0.1, 0.1};

  const std::string result =
      annotated(mini_pdf(), [&ink](IncrementalWriter &w) {
        return std::vector{write_ink(w, ink)};
      });

  DocumentParser parser(std::make_unique<std::istringstream>(result));
  const std::unique_ptr<Document> document = parser.parse_document();
  const Page *page = first_page(*document);
  ASSERT_NE(page, nullptr);
  ASSERT_EQ(page->annotations.size(), 1);

  const Annotation &annotation = *page->annotations.front();
  const Dictionary &dictionary = annotation.object.as_dictionary();
  EXPECT_EQ(dictionary.get("Subtype").as_string(), "Ink");
  ASSERT_EQ(dictionary.get("InkList").as_array().size(), 1);
  EXPECT_EQ(dictionary.get("InkList").as_array()[0].as_array().size(), 6);
  EXPECT_DOUBLE_EQ(dictionary.get("BS").as_dictionary().get("W").as_real(), 2);
  ASSERT_NE(annotation.appearance, nullptr);

  // the box is grown by the stroke width, which straddles the path
  const std::vector<double> rect = dictionary.get("Rect").as_reals();
  EXPECT_DOUBLE_EQ(rect[0], 98);
  EXPECT_DOUBLE_EQ(rect[1], 488);
  EXPECT_DOUBLE_EQ(rect[2], 162);
  EXPECT_DOUBLE_EQ(rect[3], 542);
}

TEST(PdfAnnotation, empty_geometry_throws) {
  DocumentParser parser(std::make_unique<std::istringstream>(mini_pdf()));
  IncrementalWriter writer(parser);

  EXPECT_THROW(std::ignore = write_text_markup(writer, TextMarkup{}),
               std::invalid_argument);
  EXPECT_THROW(std::ignore = write_ink(writer, Ink{}), std::invalid_argument);

  Ink odd;
  odd.strokes.push_back({1, 2, 3});
  EXPECT_THROW(std::ignore = write_ink(writer, odd), std::invalid_argument);
}

TEST(PdfAnnotation, optional_fields_are_omitted_when_empty) {
  TextMarkup markup = one_line_highlight();
  {
    const Dictionary dictionary = markup_annotation(markup);
    EXPECT_FALSE(dictionary.has_key("T"));
    EXPECT_FALSE(dictionary.has_key("Contents"));
  }

  // the parentheses survive the escaping the writer applies
  for (const std::string text :
       {"why (this) matters", "André (中文) 😀", "\x18"}) {
    SCOPED_TRACE(text);
    markup.common.author = text;
    markup.common.contents = text;
    const Dictionary dictionary = markup_annotation(markup);
    EXPECT_EQ(decode_text_string(dictionary.get("T").as_string()), text);
    EXPECT_EQ(decode_text_string(dictionary.get("Contents").as_string()), text);
  }
}

// Several annotations on one page share a single page rewrite.
TEST(PdfAnnotation, appends_several_annotations) {
  Ink ink;
  ink.strokes.push_back({10, 10, 20, 20});

  const std::string result =
      annotated(mini_pdf(), [&ink](IncrementalWriter &w) {
        return std::vector{write_text_markup(w, one_line_highlight()),
                           write_ink(w, ink)};
      });

  DocumentParser parser(std::make_unique<std::istringstream>(result));
  const std::unique_ptr<Document> document = parser.parse_document();
  EXPECT_EQ(first_page(*document)->annotations.size(), 2);
}

// A real file whose pages already carry link annotations: ours are appended,
// the existing ones stay.
TEST(PdfAnnotation, appends_to_an_existing_annots_array) {
  const auto file = std::make_shared<DiskFile>(
      TestData::test_file_path("odr-public/pdf/style-various-1.pdf"));

  std::size_t before = 0;
  std::ostringstream out;
  {
    DocumentParser parser(file->stream());
    const std::unique_ptr<Document> document = parser.parse_document();
    const Page *page = first_page(*document);
    ASSERT_NE(page, nullptr);
    before = page->annotations.size();
    ASSERT_GT(before, 0);

    IncrementalWriter writer(parser);
    update_page_annotations(
        writer, *page,
        std::array{write_text_markup(writer, one_line_highlight())});
    writer.write(out);
  }

  DocumentParser parser(
      std::make_unique<std::istringstream>(std::move(out).str()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const Page *page = first_page(*document);
  ASSERT_NE(page, nullptr);
  EXPECT_EQ(page->annotations.size(), before + 1);
  EXPECT_NE(page->annotations.back()->appearance, nullptr);
}

TEST(PdfAnnotation, refuses_invalid_geometry_and_color) {
  DocumentParser parser(std::make_unique<std::istringstream>(mini_pdf()));
  IncrementalWriter writer(parser);
  for (const double value : {std::numeric_limits<double>::quiet_NaN(),
                             std::numeric_limits<double>::infinity()}) {
    TextMarkup markup = one_line_highlight();
    markup.quads[0][0] = value;
    EXPECT_THROW(std::ignore = write_text_markup(writer, markup),
                 std::invalid_argument);
    Ink ink;
    ink.strokes = {{0, value}};
    EXPECT_THROW(std::ignore = write_ink(writer, ink), std::invalid_argument);
  }
  for (const double value :
       {-1.0, 2.0, std::numeric_limits<double>::quiet_NaN()}) {
    TextMarkup markup = one_line_highlight();
    markup.common.color[0] = value;
    EXPECT_THROW(std::ignore = write_text_markup(writer, markup),
                 std::invalid_argument);
    markup.common.color[0] = 0;
    markup.common.opacity = value;
    EXPECT_THROW(std::ignore = write_text_markup(writer, markup),
                 std::invalid_argument);
  }
  Ink ink;
  ink.strokes = {{0, 0}};
  for (const double width : {-1.0, std::numeric_limits<double>::infinity(),
                             std::numeric_limits<double>::quiet_NaN()}) {
    ink.width = width;
    EXPECT_THROW(std::ignore = write_ink(writer, ink), std::invalid_argument);
  }
  TextMarkup huge = one_line_highlight();
  huge.kind = TextMarkupKind::squiggly;
  huge.quads[0][2] = std::numeric_limits<double>::max();
  EXPECT_THROW(std::ignore = write_text_markup(writer, huge),
               std::invalid_argument);
}

// A page written into `/Kids` has no object to rewrite.
TEST(PdfAnnotation, a_direct_page_is_refused) {
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Count 1 /Kids [<< /Type /Page "
              "/MediaBox [0 0 612 792] /Resources << >> >>] >>")
      .trailer("/Root 1 0 R /ID [<0102> <0304>]");
  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const Page *page = first_page(*document);
  ASSERT_NE(page, nullptr);

  IncrementalWriter writer(parser);
  EXPECT_THROW(update_page_annotations(
                   writer, *page,
                   std::array{write_text_markup(writer, one_line_highlight())}),
               std::invalid_argument);
}

// The popup and the replies go with the mark they belong to, a reply to a reply
// too; a link stays.
TEST(PdfAnnotation, erases_a_mark_with_its_popup_and_replies) {
  const auto markup = [](const std::string &rest) {
    return "<< /Type /Annot /Rect [0 0 10 10] " + rest + " >>";
  };
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << >> /Annots [8 0 R 4 0 R 5 0 R 6 0 R 7 0 R 9 0 R] "
              ">>")
      .object(markup("/Subtype /Highlight /QuadPoints [0 10 10 10 0 0 10 0] "
                     "/Popup 9 0 R"))
      .object(markup("/Subtype /Popup /Parent 4 0 R"))
      .object(markup("/Subtype /Text /IRT 4 0 R"))
      .object(markup("/Subtype /Link"))
      .object(markup("/Subtype /Text /IRT 6 0 R"))
      .object(markup("/Subtype /Popup")) // its /Parent is optional
      .trailer("/Root 1 0 R /ID [<0102> <0304>]");

  std::ostringstream out;
  {
    DocumentParser parser(
        std::make_unique<std::istringstream>(builder.build_classic()));
    const std::unique_ptr<Document> document = parser.parse_document();
    const Page *page = first_page(*document);
    ASSERT_EQ(page->annotations.size(), 6);
    IncrementalWriter writer(parser);
    update_page_annotations(writer, *page, {},
                            std::array{ObjectReference{4, 0}});
    writer.write(out);
  }

  DocumentParser parser(
      std::make_unique<std::istringstream>(std::move(out).str()));
  const std::unique_ptr<Document> document = parser.parse_document();
  const Page *page = first_page(*document);
  ASSERT_EQ(page->annotations.size(), 1);
  EXPECT_EQ(page->annotations[0]->object_reference, (ObjectReference{7, 0}));
}

TEST(PdfAnnotation, reads_only_a_mark_it_may_erase) {
  DocumentParser parser(std::make_unique<std::istringstream>(mini_pdf()));
  const auto mark = [&parser](const std::string &subtype, const Integer flags,
                              const std::vector<double> &quads) {
    Dictionary dictionary;
    dictionary["Subtype"] = Object(Name{subtype});
    dictionary["F"] = Object(flags);
    Array points;
    for (const double v : quads) {
      points.holder().emplace_back(Real{v});
    }
    dictionary["QuadPoints"] = Object(std::move(points));
    return MarkReader(parser).read(dictionary);
  };
  const std::vector<double> quad{0, 10, 10, 10, 0, 0, 10, 0};

  EXPECT_TRUE(mark("Highlight", 4, quad).has_value());
  EXPECT_FALSE(mark("Highlight", 0x80, quad).has_value()) << "locked";
  EXPECT_FALSE(mark("Highlight", 0x40, quad).has_value()) << "read-only";
  EXPECT_FALSE(mark("Highlight", 4, {0, 1, 2}).has_value());
  EXPECT_FALSE(mark("Link", 4, quad).has_value());
  EXPECT_FALSE(mark("Ink", 4, quad).has_value()) << "no /InkList";
}

namespace {

/// Two annotations of `first`, which may name `shared` as object 5, and a plain
/// stroke.
std::string pdf_with_marks(const std::string &shared,
                           const std::string &first) {
  const auto annotation = [](const std::string &rest) {
    return "<< /Type /Annot /Rect [0 0 10 10] /AP << /N 4 0 R >> " + rest +
           " >>";
  };
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << >> /Annots [6 0 R 7 0 R 8 0 R] >>")
      .stream_object("/Type /XObject /Subtype /Form /BBox [0 0 10 10]",
                     "0 0 10 10 re f")
      .object(shared)
      .object(annotation(first))
      .object(annotation(first))
      .object(annotation("/Subtype /Ink /InkList [[1 2 3 4]]"))
      .trailer("/Root 1 0 R /ID [<0102> <0304>]");
  return builder.build_classic();
}

/// Whether each annotation of the first page has a mark, all being drawn.
std::vector<bool> marks_of(const std::string &pdf) {
  DocumentParser parser(std::make_unique<std::istringstream>(pdf));
  const std::unique_ptr<Document> document = parser.parse_document();
  std::vector<bool> result;
  for (const Annotation *annotation : first_page(*document)->annotations) {
    EXPECT_NE(annotation->appearance, nullptr);
    result.push_back(annotation->mark.has_value());
  }
  return result;
}

std::string repeated(const std::string &text, const std::size_t count) {
  std::string result;
  for (std::size_t i = 0; i < count; ++i) {
    result += text;
  }
  return result;
}

} // namespace

TEST(PdfAnnotation, strokes_that_share_an_array_are_bounded) {
  const std::string pdf = pdf_with_marks("[" + repeated("1 ", 10'000) + "]",
                                         "/Subtype /Ink /InkList [" +
                                             repeated("5 0 R ", 200) + "]");

  EXPECT_EQ(marks_of(pdf), (std::vector{false, false, true}));
}

TEST(PdfAnnotation, annotations_that_share_an_array_are_bounded) {
  // one is within the bound, the second no longer
  const std::string pdf =
      pdf_with_marks("[" + repeated("1 ", 10'000) + "]",
                     "/Subtype /Ink /InkList [" + repeated("5 0 R ", 80) + "]");

  EXPECT_EQ(marks_of(pdf), (std::vector{true, false, true}));
}

TEST(PdfAnnotation, a_damaged_mark_costs_only_the_mark) {
  const std::string damaged = "[[1 2 3 4 <<";

  EXPECT_EQ(marks_of(pdf_with_marks(damaged, "/Subtype /Ink /InkList 5 0 R")),
            (std::vector{false, false, true}));
  EXPECT_EQ(marks_of(pdf_with_marks(
                damaged,
                "/Subtype /Highlight /QuadPoints [0 1 1 1 0 0 1 0] /C 5 0 R")),
            (std::vector{false, false, true}));
}

// Each reply comes before what it replies to.
TEST(PdfAnnotation, erases_a_long_chain_of_replies) {
  constexpr std::size_t count = 5000;
  std::string annotations;
  for (std::size_t i = count; i > 0; --i) {
    annotations += std::to_string(3 + i) + " 0 R ";
  }
  PdfFileBuilder builder;
  builder.object("<< /Type /Catalog /Pages 2 0 R >>")
      .object("<< /Type /Pages /Kids [3 0 R] /Count 1 >>")
      .object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
              "/Resources << >> /Annots [" +
              annotations + "] >>");
  for (std::size_t i = 1; i <= count; ++i) {
    builder.object("<< /Type /Annot /Subtype /Text /Rect [0 0 1 1] /IRT " +
                   std::to_string(2 + i) + " 0 R >>");
  }
  builder.trailer("/Root 1 0 R /ID [<0102> <0304>]");

  DocumentParser parser(
      std::make_unique<std::istringstream>(builder.build_classic()));
  const std::unique_ptr<Document> document = parser.parse_document();
  IncrementalWriter writer(parser);
  update_page_annotations(writer, *first_page(*document), {},
                          std::array{ObjectReference{4, 0}});

  const Object *page = writer.written(ObjectReference{3, 0});
  ASSERT_NE(page, nullptr);
  EXPECT_EQ(page->as_dictionary().get("Annots").as_array().size(), 0);
}
