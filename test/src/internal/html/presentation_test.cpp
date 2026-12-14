#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/logger.hpp>

#include <odr/internal/common/file.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/open_strategy.hpp>
#include <odr/internal/zip/zip_archive.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace odr;

namespace {

using Parts = std::vector<std::pair<std::string, std::string>>;

DecodedFile package(const Parts &parts) {
  internal::zip::ZipArchive zip;
  for (const auto &[path, content] : parts) {
    zip.insert_file(std::end(zip), internal::RelPath(path),
                    std::make_shared<internal::MemoryFile>(content));
  }
  std::stringstream out;
  zip.save(out);
  return DecodedFile(internal::open_strategy::open_file(
      std::make_shared<internal::MemoryFile>(out.str()), {}, Logger::null()));
}

/// A slide's attributes and what follows its shape tree.
struct PptxSlide {
  std::string attributes;
  std::string children;
};

/// Two slides, by default the second hidden.
DecodedFile pptx(const PptxSlide &first = {R"(show="1")", ""},
                 const PptxSlide &second = {R"(show="0")", ""}) {
  const std::string relationships =
      R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)";
  const std::string type =
      "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";
  const auto slide = [](const PptxSlide &slide) {
    return R"(<p:sld xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
           R"(xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006" )"
           R"(xmlns:p14="http://schemas.microsoft.com/office/powerpoint/2010/main" )" +
           slide.attributes + R"(><p:cSld><p:spTree/></p:cSld>)" +
           slide.children + "</p:sld>";
  };
  return package({
      {"[Content_Types].xml",
       R"(<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">)"
       R"(<Override PartName="/ppt/presentation.xml" ContentType="application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml"/>)"
       R"(</Types>)"},
      {"_rels/.rels",
       relationships + R"(<Relationship Id="rId1" Type=")" + type +
           R"(officeDocument" Target="ppt/presentation.xml"/></Relationships>)"},
      {"ppt/presentation.xml",
       R"(<p:presentation xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
       R"(xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">)"
       R"(<p:sldIdLst><p:sldId id="256" r:id="rId1"/><p:sldId id="257" r:id="rId2"/>)"
       R"(</p:sldIdLst></p:presentation>)"},
      {"ppt/_rels/presentation.xml.rels",
       relationships + R"(<Relationship Id="rId1" Type=")" + type +
           R"(slide" Target="slides/slide1.xml"/><Relationship Id="rId2" Type=")" +
           type + R"(slide" Target="slides/slide2.xml"/></Relationships>)"},
      {"ppt/slides/slide1.xml", slide(first)},
      {"ppt/slides/slide2.xml", slide(second)},
  });
}

/// Two slides, the second styled `dp2`, which by default hides it.
DecodedFile
odp(const std::string &properties = R"(presentation:visibility="hidden")",
    const std::string &timing = "") {
  return package({
      {"mimetype", "application/vnd.oasis.opendocument.presentation"},
      {"content.xml",
       R"(<office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" )"
       R"(xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" )"
       R"(xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" )"
       R"(xmlns:presentation="urn:oasis:names:tc:opendocument:xmlns:presentation:1.0" )"
       R"(xmlns:smil="urn:oasis:names:tc:opendocument:xmlns:smil-compatible:1.0" )"
       R"(xmlns:anim="urn:oasis:names:tc:opendocument:xmlns:animation:1.0">)"
       R"(<office:automatic-styles><style:style style:name="dp2" style:family="drawing-page">)"
       R"(<style:drawing-page-properties )" +
           properties +
           R"(/></style:style>)"
           R"(</office:automatic-styles><office:body><office:presentation>)"
           R"(<draw:page draw:name="a"/><draw:page draw:name="b" draw:style-name="dp2">)" +
           timing +
           R"(</draw:page></office:presentation></office:body></office:document-content>)"},
  });
}

std::vector<bool> hidden(const DecodedFile &file) {
  std::vector<bool> result;
  for (const Element slide :
       file.as_document_file().document().root_element().children()) {
    result.push_back(slide.as_slide().hidden());
  }
  return result;
}

std::optional<SlideTransition> second_transition(const DecodedFile &file) {
  return file.as_document_file()
      .document()
      .root_element()
      .first_child()
      .next_sibling()
      .as_slide()
      .transition();
}

std::string render(const DecodedFile &file) {
  std::ostringstream html;
  html::translate(file, HtmlConfig()).list_views().at(0).write_html(html);
  return html.str();
}

} // namespace

TEST(HtmlPresentation, a_slide_a_show_skips_says_so) {
  EXPECT_EQ(hidden(pptx()), (std::vector<bool>{false, true}));
  EXPECT_EQ(hidden(odp()), (std::vector<bool>{false, true}));
}

TEST(HtmlPresentation, the_view_marks_hidden_slides_and_can_present) {
  const std::string html = render(pptx());
  const std::size_t first = html.find("odr-page-outer odr-page");
  const std::size_t second = html.find("odr-page-outer odr-page", first + 1);
  ASSERT_NE(second, std::string::npos);
  EXPECT_EQ(html.substr(first, second - first).find("data-odr-hidden"),
            std::string::npos);
  EXPECT_NE(html.find("data-odr-hidden", second), std::string::npos);
  EXPECT_NE(html.find("odr.presentation"), std::string::npos);
}

TEST(HtmlPresentation, a_pptx_slide_tells_how_it_comes_in) {
  EXPECT_FALSE(second_transition(pptx()).has_value());

  const std::optional<SlideTransition> push = second_transition(pptx(
      {},
      {"",
       R"(<p:transition spd="slow" advTm="2500"><p:push dir="u"/></p:transition>)"}));
  ASSERT_TRUE(push.has_value());
  EXPECT_EQ(push->effect(), SlideTransitionEffect::push);
  EXPECT_EQ(push->direction(), MotionDirection::up);
  EXPECT_EQ(push->duration(), 1);
  EXPECT_EQ(push->advance_after(), 2.5);

  // PowerPoint 2010 states the exact duration where an older reader skips it
  const std::optional<SlideTransition> wrapped = second_transition(pptx(
      {},
      {"",
       R"(<mc:AlternateContent><mc:Choice Requires="p14">)"
       R"(<p:transition spd="slow" p14:dur="1200"><p:pull dir="r"/></p:transition>)"
       R"(</mc:Choice><mc:Fallback><p:transition spd="slow"><p:pull dir="r"/>)"
       R"(</p:transition></mc:Fallback></mc:AlternateContent>)"}));
  ASSERT_TRUE(wrapped.has_value());
  EXPECT_EQ(wrapped->effect(), SlideTransitionEffect::uncover);
  EXPECT_EQ(wrapped->direction(), MotionDirection::right);
  EXPECT_EQ(wrapped->duration(), 1.2);
  EXPECT_FALSE(wrapped->has_advance_after());

  // an effect a browser is not asked to draw fades; no effect is a cut
  EXPECT_EQ(second_transition(
                pptx({}, {"", R"(<p:transition><p:dissolve/></p:transition>)"}))
                ->effect(),
            SlideTransitionEffect::fade);
  EXPECT_EQ(second_transition(pptx({}, {"", R"(<p:transition/>)"}))->effect(),
            SlideTransitionEffect::cut);

  // a fade moves no way, and a show waits for a click where no time is stated
  const SlideTransition fade = *second_transition(
      pptx({}, {"", R"(<p:transition><p:fade/></p:transition>)"}));
  EXPECT_FALSE(fade.has_direction());
  EXPECT_THROW(static_cast<void>(fade.direction()), ValueNotStated);
  EXPECT_FALSE(fade.has_advance_after());
  EXPECT_THROW(static_cast<void>(fade.advance_after()), ValueNotStated);
}

TEST(HtmlPresentation, an_odp_slide_tells_how_it_comes_in) {
  EXPECT_FALSE(second_transition(odp()).has_value());

  // as LibreOffice writes a wipe going on after 3 seconds
  const std::optional<SlideTransition> wipe = second_transition(odp(
      R"(presentation:transition-type="automatic" presentation:transition-speed="fast" )"
      R"(presentation:duration="PT00H00M03S" smil:type="barWipe" smil:subtype="leftToRight")",
      R"(<anim:par presentation:node-type="timing-root"><anim:par smil:begin="id1.begin">)"
      R"(<anim:transitionFilter smil:dur="0.8s" smil:type="barWipe" smil:subtype="leftToRight"/>)"
      R"(</anim:par></anim:par>)"));
  ASSERT_TRUE(wipe.has_value());
  EXPECT_EQ(wipe->effect(), SlideTransitionEffect::wipe);
  EXPECT_EQ(wipe->direction(), MotionDirection::right);
  EXPECT_EQ(wipe->duration(), 0.8);
  EXPECT_EQ(wipe->advance_after(), 3);

  // a reversed slide wipe uncovers, going the other way
  const std::optional<SlideTransition> uncover = second_transition(odp(
      R"(smil:type="slideWipe" smil:subtype="fromLeft" smil:direction="reverse")"));
  ASSERT_TRUE(uncover.has_value());
  EXPECT_EQ(uncover->effect(), SlideTransitionEffect::uncover);
  EXPECT_EQ(uncover->direction(), MotionDirection::left);
  EXPECT_EQ(uncover->duration(), 0.75);
}

TEST(HtmlPresentation, the_view_tells_the_page_each_transition) {
  const std::string html = render(pptx(
      {},
      {"",
       R"(<p:transition spd="fast" advTm="2000"><p:wipe dir="d"/></p:transition>)"}));
  EXPECT_NE(
      html.find(
          R"(data-odr-transition="{&quot;effect&quot;:&quot;wipe&quot;,)"
          R"(&quot;duration&quot;:0.5,&quot;direction&quot;:&quot;down&quot;,)"
          R"(&quot;after&quot;:2}")"),
      std::string::npos);
}
