#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/odr.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <filesystem>
#include <sstream>
#include <string>
#include <tuple>

using namespace odr;

namespace {

std::string render(const std::string &source) {
  const HtmlConfig config(
      (std::filesystem::current_path() / "odf_presentation").string());
  std::ostringstream out;
  html::translate(open(File::from_memory(source)), config)
      .list_views()
      .at(0)
      .write_html(out);
  return out.str();
}

std::string save(const Document &document) {
  std::ostringstream out;
  out << document.save_to_memory().stream()->rdbuf();
  return out.str();
}

std::size_t count(const std::string &haystack, const std::string &needle) {
  std::size_t result = 0;
  for (std::size_t at = haystack.find(needle); at != std::string::npos;
       at = haystack.find(needle, at + needle.size())) {
    ++result;
  }
  return result;
}

/// A presentation whose master page holds a title and an outline placeholder,
/// as PowerPoint's and Impress's layouts do, beside a logo that is no
/// placeholder.
std::string presentation_with_placeholders() {
  return R"(<?xml version="1.0" encoding="UTF-8"?>)"
         R"(<office:document office:mimetype=")"
         R"(application/vnd.oasis.opendocument.presentation">)"
         R"(<office:master-styles><style:master-page style:name="Master">)"
         R"(<draw:frame presentation:class="title" svg:x="1cm" svg:y="1cm")"
         R"( svg:width="20cm" svg:height="2cm"><draw:text-box>)"
         R"(<text:p>Click to edit Master title style</text:p>)"
         R"(</draw:text-box></draw:frame>)"
         R"(<draw:frame presentation:class="outline" svg:x="1cm" svg:y="4cm")"
         R"( svg:width="20cm" svg:height="10cm"><draw:text-box>)"
         R"(<text:p>Second level</text:p></draw:text-box></draw:frame>)"
         R"(<draw:frame svg:x="22cm" svg:y="1cm" svg:width="3cm")"
         R"( svg:height="1cm"><draw:text-box><text:p>Logo</text:p>)"
         R"(</draw:text-box></draw:frame>)"
         R"(</style:master-page></office:master-styles>)"
         R"(<office:body><office:presentation><draw:page draw:name="one")"
         R"( draw:master-page-name="Master">)"
         R"(<draw:frame presentation:class="title" svg:x="1cm" svg:y="1cm")"
         R"( svg:width="20cm" svg:height="2cm"><draw:text-box>)"
         R"(<text:p>Quarterly report</text:p></draw:text-box></draw:frame>)"
         R"(</draw:page></office:presentation></office:body>)"
         R"(</office:document>)";
}

/// A slide with a title and an outline nobody typed into, as OpenOffice
/// saves them.
std::string untouched_placeholders() {
  return R"(<?xml version="1.0" encoding="UTF-8"?>)"
         R"(<office:document office:mimetype=")"
         R"(application/vnd.oasis.opendocument.presentation"><office:body>)"
         R"(<office:presentation><draw:page draw:name="page1">)"
         R"(<draw:frame presentation:class="title" svg:x="1cm" svg:y="1cm")"
         R"( svg:width="20cm" svg:height="2cm" presentation:placeholder="true">)"
         R"(<draw:text-box/></draw:frame>)"
         R"(<draw:frame presentation:class="outline" svg:x="1cm" svg:y="4cm")"
         R"( svg:width="20cm" svg:height="9cm" presentation:placeholder="true">)"
         R"(<draw:text-box/></draw:frame>)"
         R"(</draw:page></office:presentation></office:body>)"
         R"(</office:document>)";
}

} // namespace

TEST(OdfPresentation, an_untouched_placeholder_takes_text) {
  const Document document = open(File::from_memory(untouched_placeholders()))
                                .as_document_file()
                                .document();
  HtmlConfig config;
  config.editable = true;
  std::ostringstream html;
  html::translate(document, config).list_views().at(0).write_html(html);
  EXPECT_EQ(count(html.str(), R"(class="odr-text-frame")"), 2U);

  const Element frame =
      document.root_element().first_child().as_slide().first_child();
  const Element paragraph = frame.first_child().first_child();
  ASSERT_EQ(paragraph.type(), ElementType::paragraph);
  std::ignore = document.append_text(paragraph, "Agenda");

  const std::string saved = save(document);
  // text ends the placeholder; the other one stays as the file had it
  EXPECT_EQ(count(saved, "presentation:placeholder"), 1U);
  EXPECT_EQ(count(saved, "Agenda"), 1U);
  EXPECT_EQ(count(saved, "<text:p"), 1U);

  // the document goes on taking edits after the save
  const Element second = frame.next_sibling().first_child().first_child();
  std::ignore = document.append_text(second, "First point");
  EXPECT_EQ(count(save(document), "presentation:placeholder"), 0U);
}

TEST(OdfPresentation, a_placeholder_emptied_again_stays_one) {
  const Document document = open(File::from_memory(untouched_placeholders()))
                                .as_document_file()
                                .document();
  const Element paragraph = document.root_element()
                                .first_child()
                                .as_slide()
                                .first_child()
                                .first_child()
                                .first_child();
  const Text text = document.append_text(paragraph, "Agenda");
  text.set_content("");

  const std::string saved = save(document);
  EXPECT_EQ(count(saved, "presentation:placeholder"), 2U);
  EXPECT_EQ(count(saved, "<text:p"), 0U);
}

TEST(OdfPresentation, a_percent_line_height_is_of_the_fonts_own) {
  const auto deck = [](const std::string &line_height,
                       const std::string &text = "Agenda") {
    return R"(<?xml version="1.0" encoding="UTF-8"?>)"
           R"(<office:document office:mimetype=")"
           R"(application/vnd.oasis.opendocument.presentation">)"
           R"(<office:automatic-styles><style:style style:name="P1")"
           R"( style:family="paragraph"><style:paragraph-properties)"
           R"( fo:line-height=")" +
           line_height +
           R"("/></style:style></office:automatic-styles><office:body>)"
           R"(<office:presentation><draw:page draw:name="page1">)"
           R"(<draw:frame svg:x="1cm" svg:y="1cm" svg:width="20cm")"
           R"( svg:height="2cm"><draw:text-box><text:p text:style-name="P1">)"
           R"(<text:span>)" +
           text +
           R"(</text:span></text:p></draw:text-box></draw:frame></draw:page>)"
           R"(</office:presentation></office:body></office:document>)";
  };
  EXPECT_EQ(count(render(deck("100%")), "line-height:normal;"), 1U);
  EXPECT_EQ(count(render(deck("150%")), "line-height:1.725;"), 1U);
  EXPECT_EQ(count(render(deck("18pt")), "line-height:18pt;"), 1U);

  // Devanagari fonts are taller, the Latin run beside it keeps its own
  const std::string mixed =
      render(deck("120%", "Agenda</text:span><text:span>हिन्दी"));
  EXPECT_EQ(count(mixed, "line-height:1.38;"), 1U);
  EXPECT_EQ(count(mixed, "line-height:1.68;"), 1U);
  EXPECT_EQ(count(render(deck("120%", "한국어")), "line-height:1.56;"), 1U);
  EXPECT_EQ(count(render(deck("120%", "தமிழ்")), "line-height:1.5;"), 1U);
  // the run inherits it
  EXPECT_EQ(count(render(deck("100%", "हिन्दी")), "line-height:normal;"), 1U);
  // a word in a long Latin run does not open up all its lines
  EXPECT_EQ(count(render(deck("120%", std::string(100, 'a') + " 中文")),
                  "line-height:"),
            count(render(deck("120%")), "line-height:"));
  EXPECT_EQ(count(render(deck("18pt", "हिन्दी")), "line-height:"),
            count(render(deck("18pt")), "line-height:"));
}

TEST(OdfPresentation, a_master_page_keeps_no_placeholder) {
  const Document document =
      open(File::from_memory(presentation_with_placeholders()))
          .as_document_file()
          .document();
  const Slide slide = document.root_element().first_child().as_slide();
  ASSERT_TRUE(slide);

  std::size_t children = 0;
  for (const Element child : slide.master_page().children()) {
    EXPECT_EQ(child.type(), ElementType::frame);
    ++children;
  }
  EXPECT_EQ(children, 1U);
}

TEST(OdfPresentation, a_slide_draws_its_text_not_the_master_prompts) {
  const std::string html = render(presentation_with_placeholders());

  EXPECT_EQ(count(html, "Quarterly report"), 1U);
  EXPECT_EQ(count(html, "Logo"), 1U);
  EXPECT_EQ(count(html, "Click to edit"), 0U);
  EXPECT_EQ(count(html, "Second level"), 0U);
}
