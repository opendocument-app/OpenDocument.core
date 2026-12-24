#include <odr/internal/html/font_file.hpp>

#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>

#include <odr/internal/abstract/file.hpp>
#include <odr/internal/abstract/font.hpp>
#include <odr/internal/font/sfnt_font.hpp>
#include <odr/internal/font/sfnt_transform.hpp>
#include <odr/internal/html/common.hpp>
#include <odr/internal/html/frontend.hpp>
#include <odr/internal/html/html_service.hpp>
#include <odr/internal/html/html_writer.hpp>
#include <odr/internal/util/stream_util.hpp>

#include <algorithm>
#include <istream>
#include <memory>
#include <string>

namespace odr::internal::html {
namespace {

constexpr std::uint16_t max_grid_glyphs = 4096;

class HtmlServiceImpl final : public HtmlService {
public:
  HtmlServiceImpl(FontFile font_file, HtmlConfig config, const Logger &logger)
      : HtmlService(std::move(config), logger),
        m_font_file{std::move(font_file)} {
    m_views.emplace_back(
        std::make_shared<HtmlView>(*this, "font", 0, "font.html"));
  }

  void warmup() const override {}

  [[nodiscard]] const HtmlViews &list_views() const override { return m_views; }

  [[nodiscard]] bool exists(const std::string &path) const override {
    return path == "font.html";
  }

  [[nodiscard]] std::string mimetype(const std::string &path) const override {
    if (path == "font.html") {
      return "text/html";
    }
    throw FileNotFound("Unknown path: " + path);
  }

  void write(const std::string &path, std::ostream &out) const override {
    if (path == "font.html") {
      HtmlWriter writer(out, config());
      write_font(writer);
      return;
    }
    throw FileNotFound("Unknown path: " + path);
  }

  HtmlResources write_html(const std::string &path,
                           HtmlWriter &out) const override {
    if (path == "font.html") {
      return write_font(out);
    }
    throw FileNotFound("Unknown path: " + path);
  }

  HtmlResources write_font(HtmlWriter &out) const {
    HtmlResources resources;

    const auto font = std::dynamic_pointer_cast<font::sfnt::SfntFont>(
        m_font_file.impl()->font());

    out.write_begin();
    out.write_header_begin();
    out.write_header_charset("UTF-8");
    out.write_header_title("odr");
    write_viewport_meta(out, config(), false);
    write_content_margin_style(out, config());
    out.write_header_end();

    out.write_body_begin();

    if (font == nullptr) {
      out.out() << "<p>unsupported font</p>";
      out.write_body_end();
      out.write_end();
      return resources;
    }

    // Re-encode for the browser and embed it; every glyph is then addressable
    // at its deterministic PUA code point.
    std::string reencoded;
    try {
      // Re-encode a fresh parse: reencode_to_pua mutates the cmap in place, and
      // the grid below still reads each glyph's original Unicode from
      // `font`.
      font::sfnt::SfntFont embed(
          util::stream::read(*m_font_file.impl()->file()->stream()));
      font::reencode_to_pua(embed);
      reencoded = embed.write();
    } catch (...) {
      out.out() << "<p>font has too many glyphs to display</p>";
      out.write_body_end();
      out.write_end();
      return resources;
    }
    const std::string url =
        file_to_url(reencoded, std::string(m_font_file.impl()->mimetype()));

    const std::string family = "'odr-specimen" + config().name_suffix + "'";
    out.write_header_style_begin();
    out.out() << "@font-face{font-family:" << family << ";src:url(" << url
              << ");}";
    // The page's own margin, so it does not depend on the browser's.
    out.out() << ".odr-document{margin:0;padding:max(8px,var(--odr-min-margin-"
                 "top,0px)) "
                 "max(8px,var(--odr-min-margin-right,0px)) "
                 "max(8px,var(--odr-min-margin-bottom,0px)) "
                 "max(8px,var(--odr-min-margin-left,0px));background:#fff;"
                 "font-family:sans-serif;}";
    out.out() << ".odr-document .grid{display:flex;flex-wrap:wrap;}";
    out.out() << ".odr-document .cell{width:4em;height:4em;border:1px solid "
                 "#ddd;margin:2px;"
                 "display:flex;flex-direction:column;align-items:center;"
                 "justify-content:center;}";
    out.out() << ".odr-document .glyph{font-family:" << family
              << ";font-size:2em;line-height:1;}";
    out.out() << ".odr-document .gid{font-size:.6em;color:#888;}";
    out.write_header_style_end();

    if (writes_dark_style(config())) {
      out.write_header_style_begin(dark_style_media(config()));
      out.out() << ".odr-root,.odr-document{color-scheme:dark}";
      out.out() << ".odr-document{background:#0d1117;color:#e6edf3;}";
      out.out() << ".odr-document .cell{border-color:#30363d;}";
      out.out() << ".odr-document .gid{color:#8b949e;}";
      out.write_header_style_end();
    }

    out.out() << "<h1>" << escape_text(font->name()) << "</h1>";
    out.out() << "<p>glyphs: " << font->glyph_count()
              << " &middot; units/em: " << font->units_per_em()
              << " &middot; format: "
              << (font->format() == FontFormat::opentype_cff ? "OpenType/CFF"
                                                             : "TrueType")
              << (font->symbolic() ? " &middot; symbolic" : "") << "</p>";

    const std::uint16_t shown =
        std::min<std::uint16_t>(font->glyph_count(), max_grid_glyphs);
    out.out() << "<div class=\"grid\">";
    for (std::uint16_t gid = 1; gid < shown; ++gid) {
      out.out() << "<div class=\"cell\"><span class=\"glyph\">&#x" << std::hex
                << static_cast<std::uint32_t>(font::pua_code_point(gid))
                << std::dec << ";</span><span class=\"gid\">" << gid;
      if (const auto cp = font->code_point_for_glyph(gid); cp.has_value()) {
        out.out() << " U+" << std::hex << std::uppercase
                  << static_cast<std::uint32_t>(*cp) << std::nouppercase
                  << std::dec;
      }
      out.out() << "</span></div>";
    }
    out.out() << "</div>";

    if (font->glyph_count() > shown) {
      out.out() << "<p>(showing first " << shown << " glyphs)</p>";
    }

    out.write_body_end();
    out.write_end();

    return resources;
  }

private:
  FontFile m_font_file;
  HtmlViews m_views;
};

} // namespace

odr::HtmlService create_font_service(const FontFile &font_file,
                                     HtmlConfig config, const Logger &logger) {
  return odr::HtmlService(
      std::make_unique<HtmlServiceImpl>(font_file, std::move(config), logger));
}

} // namespace odr::internal::html
