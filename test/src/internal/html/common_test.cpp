#include <odr/html.hpp>
#include <odr/style.hpp>

#include <odr/internal/html/common.hpp>
#include <odr/internal/html/html_writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <string>

using namespace odr;
namespace ihtml = odr::internal::html;

namespace {

std::string
emit_viewport(const HtmlConfig &config, const bool fit_width_by_default,
              const std::optional<HtmlViewportMode> mode_override = {}) {
  std::ostringstream out;
  ihtml::HtmlWriter writer(out, false, "");
  ihtml::write_viewport_meta(writer, config, fit_width_by_default,
                             mode_override);
  return out.str();
}

constexpr const char *fit_width =
    R"(<meta name="viewport" content="width=device-width,user-scalable=yes"/>)";
constexpr const char *actual_size =
    R"(<meta name="viewport" content="width=device-width,initial-scale=1.0,user-scalable=yes"/>)";

} // namespace

TEST(html_common, escape_text_of_dropped_characters_is_empty) {
  EXPECT_EQ("", ihtml::escape_text("\x01"));
}

TEST(html_common, viewport_automatic_resolves_per_content) {
  const HtmlConfig config;
  EXPECT_EQ(emit_viewport(config, true), fit_width);
  EXPECT_EQ(emit_viewport(config, false), actual_size);
}

TEST(html_common, viewport_mode_beats_automatic_default) {
  HtmlConfig config;
  config.viewport_mode = HtmlViewportMode::actual_size;
  EXPECT_EQ(emit_viewport(config, true), actual_size);
  config.viewport_mode = HtmlViewportMode::fit_width;
  EXPECT_EQ(emit_viewport(config, false), fit_width);
}

TEST(html_common, fit_width_by_view_pins_the_scale_the_browser_would_fit) {
  HtmlConfig config;
  config.viewport_mode = HtmlViewportMode::fit_width_by_view;
  // the view fits it, so the browser is told not to
  EXPECT_EQ(emit_viewport(config, true), actual_size);
  EXPECT_EQ(emit_viewport(config, false), actual_size);
}

TEST(html_common, viewport_mode_none_writes_nothing) {
  HtmlConfig config;
  config.viewport_mode = HtmlViewportMode::none;
  EXPECT_EQ(emit_viewport(config, true), "");
}

TEST(html_common, viewport_mode_override_beats_mode) {
  HtmlConfig config;
  config.viewport_mode = HtmlViewportMode::fit_width;
  EXPECT_EQ(emit_viewport(config, true, HtmlViewportMode::actual_size),
            actual_size);
  // `automatic` as override resolves per content again
  EXPECT_EQ(emit_viewport(config, false, HtmlViewportMode::automatic),
            actual_size);
}

TEST(html_common, viewport_content_beats_modes_and_is_escaped) {
  HtmlConfig config;
  config.viewport_mode = HtmlViewportMode::none;
  config.viewport_content = R"(width=650,"a"&<b>)";
  EXPECT_EQ(
      emit_viewport(config, true),
      R"(<meta name="viewport" content="width=650,&quot;a&quot;&amp;&lt;b&gt;"/>)");
}

namespace {

std::string emit_zoom(const HtmlConfig &config, const ihtml::WidthFit fits,
                      const std::optional<double> content_pixels) {
  std::ostringstream out;
  ihtml::HtmlWriter writer(out, false, "");
  ihtml::write_zoom_style(writer, config, fits, content_pixels);
  return out.str();
}

/// Written whatever the zoom is, so every case states it.
constexpr const char *print =
    "@media print{.odr-document{--odr-zoom:1!important;"
    "-webkit-text-size-adjust:100%!important;text-size-adjust:100%!important;"
    "zoom:1!important}}";

std::string styled(const std::string &css) {
  return "<style>" + css + print + "</style>";
}

} // namespace

TEST(html_common, the_rules_of_a_fragment_hold_for_one_document) {
  EXPECT_EQ(
      ihtml::scope_rules(".odr-document.odr-document .p{margin:0 .5em}", "-a"),
      ".odr-document-a.odr-document-a .p{margin:0 .5em}");
  EXPECT_EQ(ihtml::scope_rules(".t{top:0}\n.x0-a{left:1px}"
                               "@media print{.pc,.p>svg.an{color:"
                               "rgba(0,0,0,.5)}.p:last-child{top:0}}",
                               "-a"),
            ".odr-document-a .t{top:0}\n.odr-document-a .x0-a{left:1px}"
            "@media print{.odr-document-a .pc,.odr-document-a .p>svg.an{color:"
            "rgba(0,0,0,.5)}.odr-document-a .p:last-child{top:0}}");
  EXPECT_EQ(ihtml::scope_rules(".t{top:0}", ""), ".odr-document .t{top:0}");
}

TEST(html_common, width_fit_follows_the_resolved_mode) {
  using ihtml::WidthFit;
  HtmlConfig config;

  EXPECT_EQ(ihtml::width_fit(config, true), WidthFit::browser);
  EXPECT_EQ(ihtml::width_fit(config, false), WidthFit::none);

  config.viewport_mode = HtmlViewportMode::fit_width;
  EXPECT_EQ(ihtml::width_fit(config, false), WidthFit::browser);

  config.viewport_mode = HtmlViewportMode::actual_size;
  EXPECT_EQ(ihtml::width_fit(config, true), WidthFit::none);

  config.viewport_mode = HtmlViewportMode::fit_width_by_view;
  EXPECT_EQ(ihtml::width_fit(config, false), WidthFit::view);

  config.viewport_mode = HtmlViewportMode::automatic;
  EXPECT_EQ(ihtml::width_fit(config, true, HtmlViewportMode::fit_width),
            WidthFit::browser);
  EXPECT_EQ(ihtml::width_fit(config, true, HtmlViewportMode::none),
            WidthFit::none);
  EXPECT_EQ(
      ihtml::width_fit(config, false, HtmlViewportMode::fit_width_by_view),
      WidthFit::view);

  // the caller took the question over
  config.viewport_content = "width=420";
  EXPECT_EQ(ihtml::width_fit(config, true), WidthFit::none);
}

TEST(html_common, css_pixels_converts_the_absolute_units) {
  EXPECT_EQ(ihtml::css_pixels(Measure(1, DynamicUnit("in"))), 96.0);
  EXPECT_EQ(ihtml::css_pixels(Measure(72, DynamicUnit("pt"))), 96.0);
  EXPECT_EQ(ihtml::css_pixels(Measure(2.54, DynamicUnit("cm"))), 96.0);
  EXPECT_EQ(ihtml::css_pixels(Measure(25.4, DynamicUnit("mm"))), 96.0);
  EXPECT_EQ(ihtml::css_pixels(Measure(96, DynamicUnit("px"))), 96.0);

  EXPECT_FALSE(ihtml::css_pixels(std::nullopt).has_value());
  EXPECT_FALSE(ihtml::css_pixels(Measure(50, DynamicUnit("%"))).has_value());
  EXPECT_FALSE(ihtml::css_pixels(Measure(0, DynamicUnit("in"))).has_value());
}

TEST(html_common, the_fit_scales_the_body_to_the_configured_viewport) {
  HtmlConfig config;
  config.viewport_width = 400;

  // `--odr-zoom` states a pin, and nothing pinned this one
  EXPECT_EQ(emit_zoom(config, ihtml::WidthFit::browser, 800),
            styled(".odr-document{--odr-fit:0.5}.odr-document{zoom:0.5}"));
}

TEST(html_common, the_fit_never_scales_up) {
  HtmlConfig config;
  config.viewport_width = 1200;

  EXPECT_EQ(emit_zoom(config, ihtml::WidthFit::browser, 800), styled(""));
}

TEST(html_common, the_fit_is_left_to_the_view_where_a_width_is_missing) {
  HtmlConfig config;

  // no viewport width configured — the view measures itself instead
  EXPECT_EQ(emit_zoom(config, ihtml::WidthFit::browser, 800),
            styled(".odr-document{--odr-fit:auto}"));

  config.viewport_width = 400;
  EXPECT_EQ(emit_zoom(config, ihtml::WidthFit::browser, std::nullopt),
            styled(".odr-document{--odr-fit:auto}"));

  // nothing to fit: the view opens at actual size
  EXPECT_EQ(emit_zoom(config, ihtml::WidthFit::none, 800), styled(""));
}

TEST(html_common, the_view_measures_the_fit_where_it_was_asked_to) {
  HtmlConfig config;

  EXPECT_EQ(emit_zoom(config, ihtml::WidthFit::view, 800),
            styled(".odr-document{--odr-fit:view}"));

  // a stated width does not turn it back into a factor the css writes
  config.viewport_width = 400;
  EXPECT_EQ(emit_zoom(config, ihtml::WidthFit::view, 800),
            styled(".odr-document{--odr-fit:view}"));
}

TEST(html_common, a_pinned_zoom_replaces_the_fit_it_opens_at) {
  HtmlConfig config;
  config.initial_zoom = 2;

  // nothing is fitted, so the pinned zoom stands alone
  EXPECT_EQ(emit_zoom(config, ihtml::WidthFit::none, 800),
            styled(".odr-document{--odr-zoom:2}.odr-document{zoom:2}"));

  // the fit is still stated, so `resetZoom()` has one to go back to
  config.viewport_width = 400;
  EXPECT_EQ(
      emit_zoom(config, ihtml::WidthFit::browser, 800),
      styled(".odr-document{--odr-fit:0.5;--odr-zoom:2}.odr-document{zoom:2}"));
  EXPECT_EQ(
      emit_zoom(config, ihtml::WidthFit::browser, std::nullopt),
      styled(
          ".odr-document{--odr-fit:auto;--odr-zoom:2}.odr-document{zoom:2}"));
}

TEST(html_common, a_zoom_pinned_to_actual_size_is_still_a_pin) {
  HtmlConfig config;
  config.initial_zoom = 1;

  // nothing to apply, but the view has to know the fit was turned down
  EXPECT_EQ(emit_zoom(config, ihtml::WidthFit::browser, std::nullopt),
            styled(".odr-document{--odr-fit:auto;--odr-zoom:1}"));

  config.viewport_width = 400;
  EXPECT_EQ(emit_zoom(config, ihtml::WidthFit::browser, 800),
            styled(".odr-document{--odr-fit:0.5;--odr-zoom:1}"));

  // and a pin that lands on the fit is a pin too: a resize leaves it alone
  config.initial_zoom = 0.5;
  EXPECT_EQ(emit_zoom(config, ihtml::WidthFit::browser, 800),
            styled(".odr-document{--odr-fit:0.5;--odr-zoom:0.5}.odr-document{"
                   "zoom:0.5}"));
}

namespace {

std::string emit_margin(const HtmlConfig &config) {
  std::ostringstream out;
  ihtml::HtmlWriter writer(out, false, "");
  ihtml::write_content_margin_style(writer, config);
  return out.str();
}

} // namespace

TEST(html_common, the_content_margin_states_the_sides_that_are_set) {
  HtmlConfig config;

  // unset it declares nothing, which leaves the shipped insets as they are
  EXPECT_EQ(emit_margin(config), "");

  config.min_content_margin.top = Measure("12px");
  config.min_content_margin.left = Measure("1cm");
  EXPECT_EQ(emit_margin(config),
            "<style>.odr-document{--odr-min-margin-top:12px;"
            "--odr-min-margin-left:1cm;}</style>");
}

// The stylesheets floor their insets with `max(16px,var(--odr-min-margin-*))`,
// so a value css cannot resolve voids the whole shorthand rather than one side
// — it has to be dropped here instead.
TEST(html_common, the_content_margin_drops_what_css_cannot_read_as_a_length) {
  HtmlConfig config;

  const auto emit = [&](const Measure &measure) {
    config.min_content_margin = {};
    config.min_content_margin.top = measure;
    return emit_margin(config);
  };

  // a unit that is neither a css length nor closes the style element
  EXPECT_EQ(emit(Measure("1foo")), "");
  EXPECT_EQ(emit(Measure("1px;}</style><script>alert(1)</script>")), "");
  EXPECT_EQ(emit(Measure(1, DynamicUnit())), "");

  // a magnitude that renders no length
  EXPECT_EQ(emit(Measure(-1, DynamicUnit("px"))), "");
  EXPECT_EQ(emit(Measure(0, DynamicUnit("px"))), "");
  EXPECT_EQ(
      emit(Measure(std::numeric_limits<double>::infinity(), DynamicUnit("px"))),
      "");
  EXPECT_EQ(emit(Measure(std::numeric_limits<double>::quiet_NaN(),
                         DynamicUnit("px"))),
            "");

  // what css does read is written verbatim, unit case and all
  EXPECT_NE(emit(Measure("2EM")).find("--odr-min-margin-top:2EM;"),
            std::string::npos);
  EXPECT_NE(emit(Measure("50%")).find("--odr-min-margin-top:50%;"),
            std::string::npos);
}

TEST(html_common, the_page_column_gutter_is_raised_but_never_lowered) {
  HtmlConfig config;

  // the 16px per side the stylesheets state
  EXPECT_EQ(ihtml::page_column_gutter_pixels(config, true), 32);

  config.min_content_margin.left = Measure("100px");
  EXPECT_EQ(ihtml::page_column_gutter_pixels(config, true), 116);

  config.min_content_margin.right = Measure("100PX");
  EXPECT_EQ(ihtml::page_column_gutter_pixels(config, true), 200);

  // a smaller floor changes nothing, and the top and bottom are no gutter
  config.min_content_margin.left = Measure("1px");
  config.min_content_margin.right = Measure("1px");
  config.min_content_margin.top = Measure("100px");
  EXPECT_EQ(ihtml::page_column_gutter_pixels(config, true), 32);

  // css applies these, the fit cannot count them
  config.min_content_margin.left = Measure("100em");
  config.min_content_margin.right = Measure("50%");
  EXPECT_EQ(ihtml::page_column_gutter_pixels(config, true), 32);
}

TEST(html_common, pages_without_borders_have_only_the_margin_as_gutter) {
  HtmlConfig config;
  EXPECT_EQ(ihtml::page_column_gutter_pixels(config, false), 0);

  config.min_content_margin.left = Measure("10px");
  EXPECT_EQ(ihtml::page_column_gutter_pixels(config, false), 10);
}

TEST(html_common, an_opaque_color_is_a_hex_triplet) {
  EXPECT_EQ(ihtml::color(Color(1, 2, 3)), "#010203");
  EXPECT_EQ(ihtml::color(Color(1, 2, 3, 255)), "#010203");
  EXPECT_EQ(ihtml::color(Color(0xff, 0xff, 0xff)), "#ffffff");
}

TEST(html_common, a_color_that_does_not_fully_cover_states_its_alpha) {
  EXPECT_EQ(ihtml::color(Color(1, 2, 3, 0)), "rgba(1,2,3,0)");
  EXPECT_EQ(ihtml::color(Color(1, 2, 3, 128)), "rgba(1,2,3,0.501961)");
  EXPECT_EQ(ihtml::color(Color(1, 2, 3, 1)), "rgba(1,2,3,0.00392157)");
}

namespace {

double relative_luminance(const Color &color) {
  const auto linear = [](const std::uint8_t channel) {
    const double c = channel / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * linear(color.red) + 0.7152 * linear(color.green) +
         0.0722 * linear(color.blue);
}

double contrast(const Color &a, const Color &b) {
  const double la = relative_luminance(a);
  const double lb = relative_luminance(b);
  return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

} // namespace

// A white cell looks like the page, in either scheme.
TEST(html_common, a_white_fill_turns_into_the_dark_page) {
  EXPECT_EQ(ihtml::color(ihtml::dark_fill(Color(0xff, 0xff, 0xff))), "#161b22");
}

// `document-dark.css` sets every cell's text to `#e6edf3`.
TEST(html_common, the_text_of_the_dark_scheme_reads_on_every_dark_fill) {
  const Color text(0xe6, 0xed, 0xf3);
  for (int r = 0; r <= 255; r += 17) {
    for (int g = 0; g <= 255; g += 17) {
      for (int b = 0; b <= 255; b += 17) {
        const Color fill(static_cast<std::uint8_t>(r),
                         static_cast<std::uint8_t>(g),
                         static_cast<std::uint8_t>(b));
        EXPECT_GE(contrast(ihtml::dark_fill(fill), text), 4.5)
            << ihtml::color(fill);
      }
    }
  }
}

TEST(html_common, a_dark_fill_keeps_the_hue_and_the_order) {
  const Color yellow = ihtml::dark_fill(Color(0xff, 0xff, 0x00));
  EXPECT_GT(yellow.red, yellow.blue);
  EXPECT_GT(yellow.green, yellow.blue);

  const Color red = ihtml::dark_fill(Color(0xff, 0xcc, 0xcc));
  EXPECT_GT(red.red, red.green);
  EXPECT_GT(red.red, red.blue);

  // the lighter a fill, the darker it turns
  EXPECT_LT(relative_luminance(ihtml::dark_fill(Color(0xdd, 0xdd, 0xdd))),
            relative_luminance(ihtml::dark_fill(Color(0x80, 0x80, 0x80))));

  EXPECT_EQ(ihtml::dark_fill(Color(0xff, 0xff, 0x00, 0x80)).alpha, 0x80);
}

TEST(html_common, the_navigable_schemes_are_safe) {
  EXPECT_TRUE(ihtml::is_safe_uri("http://example.com/a?b#c"));
  EXPECT_TRUE(ihtml::is_safe_uri("https://example.com"));
  EXPECT_TRUE(ihtml::is_safe_uri("mailto:someone@example.com"));
  EXPECT_TRUE(ihtml::is_safe_uri("ftp://example.com"));
  EXPECT_TRUE(ihtml::is_safe_uri("ftps://example.com"));
  EXPECT_TRUE(ihtml::is_safe_uri("tel:+123456789"));
  EXPECT_TRUE(ihtml::is_safe_uri("HTTPS://example.com"));
}

TEST(html_common, a_reference_without_a_scheme_is_safe) {
  EXPECT_TRUE(ihtml::is_safe_uri(""));
  EXPECT_TRUE(ihtml::is_safe_uri("#bookmark"));
  EXPECT_TRUE(ihtml::is_safe_uri("page1.html"));
  EXPECT_TRUE(ihtml::is_safe_uri("../other/page1.html#top"));
  EXPECT_TRUE(ihtml::is_safe_uri("/absolute/path"));
  EXPECT_TRUE(ihtml::is_safe_uri("?query=1"));
  // the colon is past a path separator, so it never named a scheme
  EXPECT_TRUE(ihtml::is_safe_uri("path/to:file"));
  // `_` is no scheme character, so what precedes the colon is no scheme
  EXPECT_TRUE(ihtml::is_safe_uri("a_b:c"));
}

TEST(html_common, a_scheme_that_is_not_navigable_is_refused) {
  EXPECT_FALSE(ihtml::is_safe_uri("javascript:alert(1)"));
  EXPECT_FALSE(ihtml::is_safe_uri("JavaScript:alert(1)"));
  EXPECT_FALSE(ihtml::is_safe_uri("data:text/html,<script>alert(1)</script>"));
  EXPECT_FALSE(ihtml::is_safe_uri("vbscript:msgbox(1)"));
  EXPECT_FALSE(ihtml::is_safe_uri("file:///etc/passwd"));
  EXPECT_FALSE(ihtml::is_safe_uri("blob:https://example.com/uuid"));
}

TEST(html_common, whitespace_inside_a_scheme_does_not_hide_it) {
  EXPECT_FALSE(ihtml::is_safe_uri("java\tscript:alert(1)"));
  EXPECT_FALSE(ihtml::is_safe_uri("java\nscript:alert(1)"));
  EXPECT_FALSE(ihtml::is_safe_uri("java\rscript:alert(1)"));
  EXPECT_FALSE(ihtml::is_safe_uri(" javascript:alert(1)"));
  EXPECT_FALSE(
      ihtml::is_safe_uri(std::string("javascript") + '\0' + ":alert(1)"));
  EXPECT_FALSE(ihtml::is_safe_uri("\x01javascript:alert(1)"));
}

namespace {

class LocaleGuard final {
public:
  ~LocaleGuard() { std::locale::global(m_previous); }

private:
  std::locale m_previous{std::locale()};
};

} // namespace

/// The alpha is the only number `color` prints, so it is the only way the
/// host's locale could reach the css. `rgba(0,0,0,0,501961)` is not a colour.
TEST(html_common, a_global_locale_does_not_reach_the_css) {
  const Color translucent{0, 0, 0, 128};
  ASSERT_EQ(ihtml::color(translucent), "rgba(0,0,0,0.501961)");

  const LocaleGuard guard;
  try {
    std::locale::global(std::locale("de_DE.UTF-8"));
  } catch (const std::runtime_error &) {
    GTEST_SKIP() << "de_DE.UTF-8 is not installed";
  }

  EXPECT_EQ(ihtml::color(translucent), "rgba(0,0,0,0.501961)");
}

// `sheet-editor/styles.js` computes the same colours; its check page pins
// these.
TEST(html_common, a_dark_fill_is_what_the_sheet_editor_computes) {
  const auto dark = [](const std::uint32_t rgb) {
    return ihtml::color(ihtml::dark_fill(Color::from_rgb(rgb)));
  };
  EXPECT_EQ(dark(0xffff00), "#1d1f00");
  EXPECT_EQ(dark(0x0000ff), "#0027ae");
  EXPECT_EQ(dark(0x000000), "#636363");
  EXPECT_EQ(dark(0xff0000), "#680004");
  EXPECT_EQ(dark(0xdce6f2), "#142130");
}

TEST(html_common, a_protected_link_leaves_only_through_a_navigable_scheme) {
  const HtmlConfig config;
  EXPECT_EQ(ihtml::link_target("https://x.example", config).href,
            "https://x.example");
  EXPECT_FALSE(
      ihtml::link_target("https://x.example", config).attributes.empty());
  EXPECT_EQ(ihtml::link_target("#top", config).href, "#top");
  EXPECT_TRUE(ihtml::link_target("#top", config).attributes.empty());
  EXPECT_FALSE(ihtml::link_target("other.html", config).href.has_value());
  EXPECT_FALSE(ihtml::link_target("javascript:x", config).href.has_value());
}

TEST(html_common, external_content_keeps_a_relative_link) {
  HtmlConfig config;
  config.allow_external_content = true;
  EXPECT_EQ(ihtml::link_target("other.html", config).href, "other.html");
  EXPECT_TRUE(ihtml::link_target("other.html", config).attributes.empty());
  EXPECT_FALSE(ihtml::link_target("javascript:x", config).href.has_value());
}

TEST(html_common, an_external_source_loads_only_with_external_content) {
  HtmlConfig config;
  EXPECT_FALSE(ihtml::loads_external_source("https://x.example/a.png", config));
  EXPECT_FALSE(ihtml::loads_external_source("a.png", config));
  EXPECT_TRUE(ihtml::loads_external_source(" DATA:image/png;base64,", config));
  EXPECT_FALSE(ihtml::loads_external_source("data:text/html,x", config));

  config.allow_external_content = true;
  EXPECT_TRUE(ihtml::loads_external_source("https://x.example/a.png", config));
  EXPECT_TRUE(ihtml::loads_external_source("a.png", config));
  EXPECT_FALSE(ihtml::loads_external_source("javascript:x", config));
  EXPECT_FALSE(ihtml::loads_external_source("file:///etc/passwd", config));
}

TEST(html_common, css_url_cannot_end_the_url_or_its_style) {
  EXPECT_EQ(ihtml::css_url("Pictures/a b.png"), R"(url("Pictures/a b.png"))");
  EXPECT_EQ(ihtml::css_url("a\"b\\c"), "url(\"a\\\"b\\\\c\")");
  EXPECT_EQ(ihtml::css_url("a\nb</style>"), R"(url("a\a b\3c /style>"))");
}
