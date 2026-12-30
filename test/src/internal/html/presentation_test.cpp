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
  PptxSlide(std::string attributes_ = "", std::string children_ = "",
            std::string shapes_ = "")
      : attributes{std::move(attributes_)}, children{std::move(children_)},
        shapes{std::move(shapes_)} {}

  std::string attributes;
  std::string children;
  std::string shapes;
};

/// Two slides, by default the second hidden.
DecodedFile pptx(const PptxSlide &first = {R"(show="1")"},
                 const PptxSlide &second = {R"(show="0")"}) {
  const std::string relationships =
      R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">)";
  const std::string type =
      "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";
  const auto slide = [](const PptxSlide &slide) {
    return R"(<p:sld xmlns:p="http://schemas.openxmlformats.org/presentationml/2006/main" )"
           R"(xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006" )"
           R"(xmlns:p14="http://schemas.microsoft.com/office/powerpoint/2010/main" )"
           R"(xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" )" +
           slide.attributes + R"(><p:cSld><p:spTree>)" + slide.shapes +
           R"(</p:spTree></p:cSld>)" + slide.children + "</p:sld>";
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
    const std::string &timing = "", const std::string &shapes = "") {
  return package({
      {"mimetype", "application/vnd.oasis.opendocument.presentation"},
      {"content.xml",
       R"(<office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" )"
       R"(xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" )"
       R"(xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" )"
       R"(xmlns:presentation="urn:oasis:names:tc:opendocument:xmlns:presentation:1.0" )"
       R"(xmlns:smil="urn:oasis:names:tc:opendocument:xmlns:smil-compatible:1.0" )"
       R"(xmlns:anim="urn:oasis:names:tc:opendocument:xmlns:animation:1.0" )"
       R"(xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" )"
       R"(xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0">)"
       R"(<office:automatic-styles><style:style style:name="dp2" style:family="drawing-page">)"
       R"(<style:drawing-page-properties )" +
           properties +
           R"(/></style:style>)"
           R"(</office:automatic-styles><office:body><office:presentation>)"
           R"(<draw:page draw:name="a"/><draw:page draw:name="b" draw:style-name="dp2">)" +
           shapes + timing +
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

/// The builds of the second slide, whose targets live as long as @p document.
std::vector<SlideAnimation> second_animations(const Document &document) {
  return document.root_element()
      .first_child()
      .next_sibling()
      .as_slide()
      .animations();
}

/// The text of @p element and what it holds.
std::string text_of(const Element &element) {
  std::string result =
      element.type() == ElementType::text ? element.as_text().content() : "";
  for (const Element child : element.children()) {
    result += text_of(child);
  }
  return result;
}

std::string render(const DecodedFile &file) {
  HtmlConfig config;
  config.embed_shipped_resources = false;
  std::ostringstream html;
  html::translate(file, config).list_views().at(0).write_html(html);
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
  EXPECT_NE(html.find("presentation.js\""), std::string::npos);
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

TEST(HtmlPresentation, a_slide_comes_in_through_a_shape) {
  const auto of = [](const std::string &type, const std::string &subtype,
                     const bool reverse = false) {
    return *second_transition(
        odp("smil:type=\"" + type + "\" smil:subtype=\"" + subtype + "\"" +
            (reverse ? R"( smil:direction="reverse")" : "")));
  };
  EXPECT_EQ(of("irisWipe", "rectangle").effect(), SlideTransitionEffect::box);
  EXPECT_EQ(of("irisWipe", "diamond").effect(), SlideTransitionEffect::diamond);
  EXPECT_EQ(of("ellipseWipe", "circle").effect(),
            SlideTransitionEffect::circle);
  EXPECT_EQ(of("fanWipe", "centerTop").effect(), SlideTransitionEffect::wedge);
  // SMIL's default subtype stands in for one that is not stated or not played
  EXPECT_EQ(of("fanWipe", "left").effect(), SlideTransitionEffect::wedge);
  EXPECT_EQ(second_transition(odp(R"(smil:type="pinWheelWipe")"))->blades(),
            2U);
  EXPECT_EQ(of("pinWheelWipe", "oneBlade").effect(),
            SlideTransitionEffect::wheel);
  EXPECT_EQ(of("pinWheelWipe", "oneBlade").blades(), 1U);
  EXPECT_EQ(of("pinWheelWipe", "twoBladeVertical").blades(), 2U);
  EXPECT_EQ(of("pinWheelWipe", "eightBlade").blades(), 8U);
  EXPECT_FALSE(of("irisWipe", "diamond").is_reversed());
  EXPECT_TRUE(of("irisWipe", "diamond", true).is_reversed());

  const SlideTransition wheel = *second_transition(
      pptx({}, {"", R"(<p:transition><p:wheel/></p:transition>)"}));
  EXPECT_EQ(wheel.effect(), SlideTransitionEffect::wheel);
  EXPECT_EQ(wheel.blades(), 4U);
  EXPECT_EQ(second_transition(
                pptx({}, {"", R"(<p:transition><p:wheel spokes="4000000000"/>)"
                              R"(</p:transition>)"}))
                ->blades(),
            8U);

  EXPECT_NE(render(odp(R"(smil:type="pinWheelWipe" smil:subtype="threeBlade" )"
                       R"(smil:direction="reverse")"))
                .find(R"(&quot;effect&quot;:&quot;wheel&quot;,)"
                      R"(&quot;duration&quot;:0.75,&quot;blades&quot;:3,)"
                      R"(&quot;reverse&quot;:true})"),
            std::string::npos);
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

namespace {

/// A shape `2` of two paragraphs, `one` and `two`.
constexpr const char *pptx_shape =
    R"(<p:sp><p:nvSpPr><p:cNvPr id="2" name="t"/><p:cNvSpPr/><p:nvPr/></p:nvSpPr>)"
    R"(<p:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="914400" cy="914400"/></a:xfrm></p:spPr>)"
    R"(<p:txBody><a:bodyPr/><a:p><a:r><a:t>one</a:t></a:r></a:p>)"
    R"(<a:p><a:r><a:t>two</a:t></a:r></a:p></p:txBody></p:sp>)";

/// The shape zooms in with the slide; on the first click its second
/// paragraph flies in from the left, and half a second later the shape
/// fades out.
constexpr const char *pptx_timing =
    R"(<p:timing><p:tnLst><p:par><p:cTn id="1" nodeType="tmRoot"><p:childTnLst>)"
    R"(<p:seq><p:cTn id="2" nodeType="mainSeq"><p:childTnLst>)"
    R"(<p:par><p:cTn id="3"><p:stCondLst><p:cond delay="indefinite"/>)"
    R"(<p:cond evt="onBegin" delay="0"/></p:stCondLst><p:childTnLst>)"
    R"(<p:par><p:cTn id="4"><p:stCondLst><p:cond delay="0"/></p:stCondLst><p:childTnLst>)"
    R"(<p:par><p:cTn id="5" presetID="53" presetClass="entr" nodeType="afterEffect">)"
    R"(<p:stCondLst><p:cond delay="0"/></p:stCondLst><p:childTnLst>)"
    R"(<p:animEffect><p:cBhvr><p:cTn id="6" dur="700"/><p:tgtEl><p:spTgt spid="2"/></p:tgtEl>)"
    R"(</p:cBhvr></p:animEffect></p:childTnLst></p:cTn></p:par>)"
    R"(</p:childTnLst></p:cTn></p:par></p:childTnLst></p:cTn></p:par>)"
    R"(<p:par><p:cTn id="7"><p:stCondLst><p:cond delay="indefinite"/></p:stCondLst><p:childTnLst>)"
    R"(<p:par><p:cTn id="8"><p:stCondLst><p:cond delay="0"/></p:stCondLst><p:childTnLst>)"
    R"(<p:par><p:cTn id="9" presetID="2" presetClass="entr" presetSubtype="8" nodeType="clickEffect">)"
    R"(<p:stCondLst><p:cond delay="0"/></p:stCondLst><p:childTnLst>)"
    R"(<p:anim><p:cBhvr><p:cTn id="10" dur="500"/><p:tgtEl><p:spTgt spid="2"><p:txEl>)"
    R"(<p:pRg st="1" end="1"/></p:txEl></p:spTgt></p:tgtEl></p:cBhvr></p:anim>)"
    R"(</p:childTnLst></p:cTn></p:par></p:childTnLst></p:cTn></p:par>)"
    R"(<p:par><p:cTn id="11"><p:stCondLst><p:cond delay="500"/></p:stCondLst><p:childTnLst>)"
    R"(<p:par><p:cTn id="12" presetID="10" presetClass="exit" nodeType="afterEffect">)"
    R"(<p:stCondLst><p:cond delay="0"/></p:stCondLst><p:childTnLst>)"
    R"(<p:animEffect><p:cBhvr><p:cTn id="13" dur="250"/><p:tgtEl><p:spTgt spid="2"/></p:tgtEl>)"
    R"(</p:cBhvr></p:animEffect><p:set><p:cBhvr><p:cTn id="14" dur="1">)"
    R"(<p:stCondLst><p:cond delay="249"/></p:stCondLst></p:cTn><p:tgtEl><p:spTgt spid="2"/>)"
    R"(</p:tgtEl></p:cBhvr></p:set></p:childTnLst></p:cTn></p:par>)"
    R"(</p:childTnLst></p:cTn></p:par></p:childTnLst></p:cTn></p:par>)"
    R"(</p:childTnLst></p:cTn></p:seq></p:childTnLst></p:cTn></p:par></p:tnLst></p:timing>)";

/// The same, as LibreOffice writes it.
constexpr const char *odp_shape =
    R"(<draw:frame xml:id="s" draw:id="s" svg:x="0cm" svg:y="0cm" svg:width="2cm" svg:height="2cm">)"
    R"(<draw:text-box><text:p>one</text:p><text:p xml:id="p">two</text:p></draw:text-box></draw:frame>)";
constexpr const char *odp_timing =
    R"(<anim:par presentation:node-type="timing-root">)"
    R"(<anim:seq presentation:node-type="main-sequence">)"
    R"(<anim:par smil:begin="0s"><anim:par smil:begin="0s">)"
    R"(<anim:par smil:begin="0s" presentation:node-type="after-previous" presentation:preset-class="entrance" )"
    R"(presentation:preset-id="ooo-entrance-fade-in-and-zoom">)"
    R"(<anim:transitionFilter smil:dur="0.7s" smil:targetElement="s"/></anim:par></anim:par></anim:par>)"
    R"(<anim:par smil:begin="next"><anim:par smil:begin="0s">)"
    R"(<anim:par smil:begin="0s" presentation:node-type="on-click" presentation:preset-class="entrance" )"
    R"(presentation:preset-id="ooo-entrance-fly-in" presentation:preset-sub-type="from-left">)"
    R"(<anim:animate smil:dur="0.5s" smil:targetElement="p"/></anim:par></anim:par>)"
    R"(<anim:par smil:begin="0.5s">)"
    R"(<anim:par smil:begin="0s" presentation:node-type="after-previous" presentation:preset-class="exit" )"
    R"(presentation:preset-id="ooo-exit-fade-out">)"
    R"(<anim:set smil:begin="0.249s" smil:dur="0.001s" smil:targetElement="s"/>)"
    R"(<anim:transitionFilter smil:dur="0.25s" smil:targetElement="s"/></anim:par></anim:par></anim:par>)"
    R"(</anim:seq></anim:par>)";

void expect_builds(const std::vector<SlideAnimation> &animations) {
  ASSERT_EQ(animations.size(), 3);

  EXPECT_EQ(animations[0].target().type(), ElementType::frame);
  EXPECT_EQ(animations[0].step(), 0);
  EXPECT_EQ(animations[0].kind(), AnimationKind::entrance);
  EXPECT_EQ(animations[0].effect(), AnimationEffect::zoom);
  EXPECT_DOUBLE_EQ(animations[0].duration(), 0.7);
  EXPECT_FALSE(animations[0].has_direction());
  EXPECT_THROW(static_cast<void>(animations[0].direction()), ValueNotStated);

  EXPECT_EQ(animations[1].target().type(), ElementType::paragraph);
  EXPECT_EQ(text_of(animations[1].target()), "two");
  EXPECT_EQ(animations[1].step(), 1);
  EXPECT_EQ(animations[1].effect(), AnimationEffect::fly);
  EXPECT_EQ(animations[1].direction(), MotionDirection::right);
  EXPECT_DOUBLE_EQ(animations[1].delay(), 0);
  EXPECT_DOUBLE_EQ(animations[1].duration(), 0.5);

  EXPECT_EQ(animations[2].target().identifier(),
            animations[0].target().identifier());
  EXPECT_EQ(animations[2].step(), 1);
  EXPECT_EQ(animations[2].kind(), AnimationKind::exit);
  EXPECT_EQ(animations[2].effect(), AnimationEffect::fade);
  EXPECT_DOUBLE_EQ(animations[2].delay(), 0.5);
  EXPECT_DOUBLE_EQ(animations[2].duration(), 0.25);
}

} // namespace

TEST(HtmlPresentation, a_pptx_slide_tells_its_builds) {
  EXPECT_TRUE(second_animations(pptx().as_document_file().document()).empty());
  const Document document =
      pptx({}, {"", pptx_timing, pptx_shape}).as_document_file().document();
  expect_builds(second_animations(document));
}

TEST(HtmlPresentation, an_odp_slide_tells_its_builds) {
  EXPECT_TRUE(second_animations(odp().as_document_file().document()).empty());
  const Document document =
      odp("", odp_timing, odp_shape).as_document_file().document();
  expect_builds(second_animations(document));
}

TEST(HtmlPresentation, a_build_target_takes_edits) {
  for (const DecodedFile &file : {pptx({}, {"", pptx_timing, pptx_shape}),
                                  odp("", odp_timing, odp_shape)}) {
    const Document document = file.as_document_file().document();
    const std::vector<SlideAnimation> animations = second_animations(document);
    ASSERT_FALSE(animations.empty());
    Element target = animations.front().target();
    while (target && target.type() != ElementType::frame) {
      target = target.parent();
    }
    ASSERT_TRUE(target);
    EXPECT_NO_THROW(target.as_frame().move_to(Measure("3cm"), Measure("4cm")));
  }
}

TEST(HtmlPresentation, the_view_tells_the_page_each_build) {
  const std::string html = render(pptx({}, {"", pptx_timing, pptx_shape}));
  EXPECT_NE(html.find(R"(data-odr-steps="1")"), std::string::npos);
  EXPECT_NE(html.find(R"(data-odr-animation="[{&quot;step&quot;:1,)"
                      R"(&quot;kind&quot;:&quot;entrance&quot;,)"
                      R"(&quot;effect&quot;:&quot;fly&quot;,)"
                      R"(&quot;direction&quot;:&quot;right&quot;,)"
                      R"(&quot;delay&quot;:0,&quot;duration&quot;:0.5}]")"),
            std::string::npos);
  EXPECT_NE(
      html.find(R"(&quot;effect&quot;:&quot;zoom&quot;,&quot;delay&quot;:0,)"
                R"(&quot;duration&quot;:0.7},{&quot;step&quot;:1,)"
                R"(&quot;kind&quot;:&quot;exit&quot;)"),
      std::string::npos);
}
