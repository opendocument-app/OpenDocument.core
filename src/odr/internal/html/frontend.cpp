#include <odr/internal/html/frontend.hpp>

#include <odr/error_code.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>

#include <odr/internal/html/common.hpp>
#include <odr/internal/html/frontend_assets.hpp>
#include <odr/internal/html/html_service.hpp>
#include <odr/internal/html/html_writer.hpp>
#include <odr/internal/xml/xml_util.hpp>

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <ostream>
#include <span>
#include <string>
#include <string_view>

namespace odr::internal::html {

namespace {

/// One of the renderer's own stylesheets or scripts — "shipped" in the sense
/// @ref odr::HtmlConfig::embed_shipped_resources means. @ref content is the
/// file of that name under `src/odr/internal/html/frontend/`, embedded by
/// `cmake/frontend_assets.cmake`.
struct Asset {
  HtmlResourceType type;
  std::string_view mime_type;
  std::string_view name;
  std::string_view content;
};

/// A newline ahead of the content, so an embedded asset and the file a service
/// ships are the same bytes.
std::string written(const Asset &asset) {
  return "\n" + std::string(asset.content);
}

/// Every page we write states its own body margin and background, rather than
/// reading whatever the browser's default sheet says.
constexpr Asset document_css_asset{HtmlResourceType::css, "text/css",
                                   "document.css",
                                   frontend_assets::document_css};
/// Dark counterpart of the style above. The `media` attribute of the element
/// carrying it gates it — a rule inside a query cannot beat an inline color.
constexpr Asset document_dark_css_asset{HtmlResourceType::css, "text/css",
                                        "document-dark.css",
                                        frontend_assets::document_dark_css};
/// No `text-overflow`: a `td`'s overflow is visible, so it would take clipping
/// to work.
constexpr Asset spreadsheet_css_asset{HtmlResourceType::css, "text/css",
                                      "spreadsheet.css",
                                      frontend_assets::spreadsheet_css};
constexpr Asset spreadsheet_dark_css_asset{
    HtmlResourceType::css, "text/css", "spreadsheet-dark.css",
    frontend_assets::spreadsheet_dark_css};
/// A whole-pixel line height, because the line numbers are a second column
/// whose cells are sized to the lines by script - a fractional line would round
/// per cell and the two columns would drift apart.
constexpr Asset text_css_asset{HtmlResourceType::css, "text/css", "text.css",
                               frontend_assets::text_css};
/// The gutter steps the other way in dark: lighter than the ground.
constexpr Asset text_dark_css_asset{HtmlResourceType::css, "text/css",
                                    "text-dark.css",
                                    frontend_assets::text_dark_css};
/// No numbered gutter - the numbers would be ours, not the file's. The column
/// carries the fold handles, and every line reserves it.
constexpr Asset xml_css_asset{HtmlResourceType::css, "text/css", "xml.css",
                              frontend_assets::xml_css};
constexpr Asset xml_dark_css_asset{HtmlResourceType::css, "text/css",
                                   "xml-dark.css",
                                   frontend_assets::xml_dark_css};
constexpr Asset filesystem_css_asset{HtmlResourceType::css, "text/css",
                                     "filesystem.css",
                                     frontend_assets::filesystem_css};
/// The washes lighten rather than darken: a black one paints nothing here.
constexpr Asset filesystem_dark_css_asset{HtmlResourceType::css, "text/css",
                                          "filesystem-dark.css",
                                          frontend_assets::filesystem_dark_css};
constexpr Asset media_css_asset{HtmlResourceType::css, "text/css", "media.css",
                                frontend_assets::media_css};
/// What the search script paints.
constexpr Asset search_css_asset{HtmlResourceType::css, "text/css",
                                 "search.css", frontend_assets::search_css};
/// The mark keeps its yellow; only the text on it turns over.
constexpr Asset search_dark_css_asset{HtmlResourceType::css, "text/css",
                                      "search-dark.css",
                                      frontend_assets::search_dark_css};
constexpr Asset document_view_js_asset{HtmlResourceType::js, "text/javascript",
                                       "document-view.js",
                                       frontend_assets::document_view_js};
constexpr Asset pagination_js_asset{HtmlResourceType::js, "text/javascript",
                                    "pagination.js",
                                    frontend_assets::pagination_js};
constexpr Asset presentation_js_asset{HtmlResourceType::js, "text/javascript",
                                      "presentation.js",
                                      frontend_assets::presentation_js};
constexpr Asset fonts_js_asset{HtmlResourceType::js, "text/javascript",
                               "fonts.js", frontend_assets::fonts_js};
constexpr Asset text_scale_js_asset{HtmlResourceType::js, "text/javascript",
                                    "text-scale.js",
                                    frontend_assets::text_scale_js};
/// The parts of the text editor, in the order they load.
constexpr std::array document_js_assets{
    Asset{HtmlResourceType::js, "text/javascript", "document-model.js",
          frontend_assets::document_model_js},
    Asset{HtmlResourceType::js, "text/javascript", "document-caret.js",
          frontend_assets::document_caret_js},
    Asset{HtmlResourceType::js, "text/javascript", "document-lists.js",
          frontend_assets::document_lists_js},
    Asset{HtmlResourceType::js, "text/javascript", "document-steps.js",
          frontend_assets::document_steps_js},
    Asset{HtmlResourceType::js, "text/javascript", "document-tables.js",
          frontend_assets::document_tables_js},
    Asset{HtmlResourceType::js, "text/javascript", "document-session.js",
          frontend_assets::document_session_js},
    Asset{HtmlResourceType::js, "text/javascript", "document-format.js",
          frontend_assets::document_format_js},
    Asset{HtmlResourceType::js, "text/javascript", "document-input.js",
          frontend_assets::document_input_js},
    Asset{HtmlResourceType::js, "text/javascript", "document.js",
          frontend_assets::document_js},
};
/// The mode, the refusals and the log a save reads, generic over the formats.
constexpr Asset editing_js_asset{HtmlResourceType::js, "text/javascript",
                                 "editing.js", frontend_assets::editing_js};
/// What is drawn over the text without touching it: other participants'
/// carets and selections.
constexpr Asset highlight_js_asset{HtmlResourceType::js, "text/javascript",
                                   "highlight.js",
                                   frontend_assets::highlight_js};
/// The text of the page as the boxes it flows in, which search and read-aloud
/// walk.
constexpr Asset blocks_js_asset{HtmlResourceType::js, "text/javascript",
                                "blocks.js", frontend_assets::blocks_js};
/// Text search over the rendered page, format-agnostic: it walks text nodes.
constexpr Asset search_js_asset{HtmlResourceType::js, "text/javascript",
                                "search.js", frontend_assets::search_js};
/// What a host's voice reads next, and the highlight of where it is.
constexpr Asset read_aloud_js_asset{HtmlResourceType::js, "text/javascript",
                                    "read-aloud.js",
                                    frontend_assets::read_aloud_js};
/// Highlights the row and column under the pointer, and pins them on a click.
/// A column has no `:hover` selector, so one generated `:nth-child` rule lights
/// it — free per cell, but only correct while cell and column line up.
constexpr Asset spreadsheet_js_asset{HtmlResourceType::js, "text/javascript",
                                     "spreadsheet.js",
                                     frontend_assets::spreadsheet_js};
/// The cell overlay, and the locks the markup states because the page cannot
/// work them out. A sheet's editing is an overlay, not `contenteditable`.
constexpr std::array sheet_editing_js_assets{
    Asset{HtmlResourceType::js, "text/javascript", "sheet-values.js",
          frontend_assets::sheet_values_js},
    Asset{HtmlResourceType::js, "text/javascript", "sheet-ranges.js",
          frontend_assets::sheet_ranges_js},
    Asset{HtmlResourceType::js, "text/javascript", "sheet-styles.js",
          frontend_assets::sheet_styles_js},
    Asset{HtmlResourceType::js, "text/javascript", "sheet-editor.js",
          frontend_assets::sheet_editor_js},
    Asset{HtmlResourceType::js, "text/javascript", "sheet-editing.js",
          frontend_assets::sheet_editing_js},
};
/// One script with the wasm inside, about 730 KB, so a page carries it only
/// where it edits a format that takes formulas, or takes another
/// participant's edits.
constexpr Asset page_js_asset{HtmlResourceType::js, "text/javascript",
                              "odr-page.js", frontend_assets::odr_page_js};
/// Every input is applied to the line `<div>`s by hand, so the line numbers
/// stay in step and undo/redo replay changes instead of the browser's history.
constexpr Asset text_js_asset{HtmlResourceType::js, "text/javascript",
                              "text.js", frontend_assets::text_js};
/// The zoom api, and the fit where the css could not state it.
constexpr Asset viewport_js_asset{HtmlResourceType::js, "text/javascript",
                                  "viewport.js", frontend_assets::viewport_js};
/// The annotation overlays, and what `setOptions` writes into css.
constexpr Asset pdf_annotation_css_asset{HtmlResourceType::css, "text/css",
                                         "pdf-annotation.css",
                                         frontend_assets::pdf_annotation_css};
/// `odr.annotation`: the pending markup a viewer draws, and the payload
/// `PdfFile::annotate` takes. Geometry is kept in page-box points and mapped
/// to pdf user space only on the way out, through the `data-odr-space` each
/// page carries.
constexpr Asset pdf_annotation_js_asset{HtmlResourceType::js, "text/javascript",
                                        "pdf-annotation.js",
                                        frontend_assets::pdf_annotation_js};
/// Sends the `odr.on*` callbacks to `HtmlConfig::host_message_handler`, and
/// takes calls from `HtmlConfig::host_origin`.
constexpr Asset host_bridge_js_asset{HtmlResourceType::js, "text/javascript",
                                     "host-bridge.js",
                                     frontend_assets::host_bridge_js};

/// Appends @p asset to @p resources; `nullopt` to embed it.
HtmlResourceLocation locate(const Asset &asset, const HtmlConfig &config,
                            HtmlResources &resources) {
  for (const auto &[resource, location] : resources) {
    if (resource.is_shipped() && resource.name() == asset.name) {
      return location;
    }
  }
  const odr::HtmlResource resource = HtmlResource::create(
      asset.type, std::string(asset.mime_type), std::string(asset.name),
      std::string(asset.name), odr::File::from_memory(written(asset)), true,
      false, true);
  HtmlResourceLocation location = config.resource_locator(resource, config);
  resources.emplace_back(resource, location);
  return location;
}

HtmlResources locate_all(const std::span<const Asset> assets,
                         const HtmlConfig &config) {
  HtmlResources resources;
  for (const Asset &asset : assets) {
    locate(asset, config, resources);
  }
  return resources;
}

bool has_host(const HtmlConfig &config) {
  return !config.host_message_handler.empty() || !config.host_origin.empty();
}

/// Every view with `viewport.js` takes the bridge too, for `onZoomChange`.
void locate_host_bridge(const HtmlConfig &config, HtmlResources &resources) {
  if (has_host(config)) {
    locate(host_bridge_js_asset, config, resources);
  }
}

/// Adds the dark sheets where the config asks for them.
HtmlResources locate_all(const std::span<const Asset> assets,
                         const std::span<const Asset> dark,
                         const HtmlConfig &config) {
  HtmlResources resources = locate_all(assets, config);
  if (writes_dark_style(config)) {
    for (const Asset &asset : dark) {
      locate(asset, config, resources);
    }
  }
  return resources;
}

/// @p media, when given, gates the stylesheet on that media query.
void write_style(const Asset &asset, const WritingState &state,
                 const std::string_view media = {}) {
  if (const HtmlResourceLocation location =
          locate(asset, state.config(), state.resources());
      location.has_value()) {
    state.out().write_header_style(xml::escape_attribute(*location), media);
    return;
  }

  state.out().write_header_style_begin(media);
  state.out().out() << written(asset);
  state.out().write_header_style_end();
}

void write_dark_style(const Asset &asset, const WritingState &state) {
  if (writes_dark_style(state.config())) {
    write_style(asset, state, dark_style_media(state.config()));
  }
}

/// The editing band of @ref odr::ErrorCode. Always inline, even where the
/// config links the scripts: it is per-render data, not an asset.
void write_error_codes(const WritingState &state) {
  state.out().write_script_begin();

  std::ostream &out = state.out().out();
  out << "\nwindow.odr = window.odr || {};\nwindow.odr.errorCodes = {";
  bool first = true;
  for (const ErrorCode code : all_error_codes()) {
    // a conflict the page finds itself, before the session refuses it
    if (code < ErrorCode::edit_new_line && code != ErrorCode::edit_conflict) {
      continue;
    }
    out << (first ? "\n" : ",\n") << "  \"" << error_code_name(code)
        << "\": " << static_cast<std::int32_t>(code);
    first = false;
  }
  out << "\n};\n";

  state.out().write_script_end();
}

void write_script(const Asset &asset, const WritingState &state) {
  if (const HtmlResourceLocation location =
          locate(asset, state.config(), state.resources());
      location.has_value()) {
    state.out().write_script(xml::escape_attribute(*location));
    return;
  }

  state.out().write_script_begin();
  state.out().out() << written(asset);
  state.out().write_script_end();
}

} // namespace

} // namespace odr::internal::html

namespace odr::internal {

bool html::writes_dark_style(const HtmlConfig &config) {
  return config.color_scheme != HtmlColorScheme::light;
}

std::string_view html::dark_style_media(const HtmlConfig &config) {
  return config.color_scheme == HtmlColorScheme::system
             ? "screen and (prefers-color-scheme: dark)"
             : "screen";
}

void html::write_document_style(const WritingState &state) {
  write_style(document_css_asset, state);
}

void html::write_spreadsheet_style(const WritingState &state) {
  write_style(spreadsheet_css_asset, state);
}

void html::write_document_dark_style(const WritingState &state) {
  write_dark_style(document_dark_css_asset, state);
}

void html::write_spreadsheet_dark_style(const WritingState &state) {
  write_dark_style(spreadsheet_dark_css_asset, state);
}

void html::write_text_style(const WritingState &state) {
  write_style(text_css_asset, state);
}

void html::write_text_dark_style(const WritingState &state) {
  write_dark_style(text_dark_css_asset, state);
}

void html::write_xml_style(const WritingState &state) {
  write_style(xml_css_asset, state);
}

void html::write_xml_dark_style(const WritingState &state) {
  write_dark_style(xml_dark_css_asset, state);
}

void html::write_filesystem_style(const WritingState &state) {
  write_style(filesystem_css_asset, state);
}

void html::write_filesystem_dark_style(const WritingState &state) {
  write_dark_style(filesystem_dark_css_asset, state);
}

void html::write_media_style(const WritingState &state) {
  write_style(media_css_asset, state);
}

void html::write_search_style(const WritingState &state) {
  write_style(search_css_asset, state);
}

std::string html::script_string(const std::string &value) {
  std::string result;
  // a byte that is no UTF-8 shows as U+FFFD, as the browser shows it in a page
  for (const char c : nlohmann::json(value).dump(
           -1, ' ', false, nlohmann::json::error_handler_t::replace)) {
    if (c == '<') {
      result += "\\u003c";
    } else {
      result += c;
    }
  }
  return result;
}

std::string html::chunk_classes(const HtmlConfig &config, const bool near) {
  if (!config.lazy_layout) {
    return {};
  }
  return near ? " odr-chunk odr-chunk-near" : " odr-chunk";
}

void html::write_search_dark_style(const WritingState &state) {
  write_dark_style(search_dark_css_asset, state);
}

void html::write_chunk_style(const WritingState &state) {
  if (!state.config().lazy_layout) {
    return;
  }
  HtmlWriter &out = state.out();
  out.write_header_style_begin();
  // WebKit prints a chunk that it skips blank
  out.out() << ".odr-chunk{content-visibility:hidden}"
               ".odr-chunk-near{content-visibility:visible}"
               "@media print{.odr-chunk{content-visibility:visible}}";
  out.write_header_style_end();
  // without the script, the browser decides what is near, at the cost of
  // one layout of each chunk on the first frame
  out.write_raw("<noscript><style>@media screen{.odr-chunk{content-visibility:"
                "auto}}</style></noscript>");
}

void html::write_page_layout_style(const WritingState &state) {
  if (state.config().page_layout != HtmlPageLayout::single) {
    return;
  }
  HtmlWriter &out = state.out();
  out.write_header_style_begin();
  out.out() << "@media screen{[data-odr-page-current] "
               ".odr-page:not(.odr-page-current){display:none}}";
  out.write_header_style_end();
}

void html::write_borderless_page_style(const WritingState &state,
                                       const std::string_view column) {
  if (state.config().page_borders) {
    return;
  }
  HtmlWriter &out = state.out();
  out.write_header_style_begin();
  // `body` outranks the view's own rules and the dark stylesheet's shadow
  out.out() << "@media screen{body " << column
            << "{gap:0;padding:var(--odr-min-margin-top,0px) 0 "
               "var(--odr-min-margin-bottom,0px)}"
               "body .odr-page{margin:0 var(--odr-min-margin-right,0px) 0 "
               "var(--odr-min-margin-left,0px);box-shadow:none}}";
  out.write_header_style_end();
}

void html::write_page_layout_attribute(const HtmlConfig &config,
                                       const HtmlAttributeWriterCallback &clb) {
  if (config.page_layout == HtmlPageLayout::single) {
    clb("data-odr-page-layout", "single");
  }
}

void html::write_editing_script(const WritingState &state) {
  write_error_codes(state);
  write_script(editing_js_asset, state);
  write_script(highlight_js_asset, state);
}

void html::write_document_view_script(const WritingState &state) {
  write_script(document_view_js_asset, state);
}

void html::write_pagination_script(const WritingState &state) {
  write_script(pagination_js_asset, state);
}

void html::write_presentation_script(const WritingState &state) {
  write_script(presentation_js_asset, state);
}

void html::write_fonts_script(const WritingState &state) {
  write_script(fonts_js_asset, state);
}

void html::write_text_scale_script(const WritingState &state) {
  write_script(text_scale_js_asset, state);
}

void html::write_document_script(const WritingState &state) {
  for (const Asset &asset : document_js_assets) {
    write_script(asset, state);
  }
}

void html::write_search_script(const WritingState &state) {
  write_script(blocks_js_asset, state);
  write_script(search_js_asset, state);
}

void html::write_read_aloud_script(const WritingState &state) {
  write_script(read_aloud_js_asset, state);
}

void html::write_spreadsheet_script(const WritingState &state) {
  write_script(spreadsheet_js_asset, state);
}

void html::write_sheet_editing_script(const WritingState &state) {
  for (const Asset &asset : sheet_editing_js_assets) {
    write_script(asset, state);
  }
}

bool html::carries_page_module() { return !page_js_asset.content.empty(); }

void html::write_page_script(const WritingState &state) {
  if (carries_page_module()) {
    write_script(page_js_asset, state);
  }
}

void html::write_text_script(const WritingState &state) {
  write_script(text_js_asset, state);
}

void html::write_pdf_annotation_style(const WritingState &state) {
  write_style(pdf_annotation_css_asset, state);
}

void html::write_pdf_annotation_script(const WritingState &state) {
  write_script(pdf_annotation_js_asset, state);
}

void html::write_viewport_script(const WritingState &state) {
  write_script(viewport_js_asset, state);
}

void html::write_host_bridge_script(const WritingState &state) {
  const HtmlConfig &config = state.config();
  if (!has_host(config)) {
    return;
  }

  // per-render data, so inline even where the config links the scripts
  state.out().write_script_begin();
  state.out().out() << "\nwindow.odr = window.odr || {};\n";
  if (!config.host_message_handler.empty()) {
    state.out().out() << "window.odr.hostMessageHandler = "
                      << script_string(config.host_message_handler) << ";\n";
  }
  if (!config.host_origin.empty()) {
    state.out().out() << "window.odr.hostOrigin = "
                      << script_string(config.host_origin) << ";\n";
  }
  state.out().write_script_end();

  write_script(host_bridge_js_asset, state);
}

HtmlResources html::locate_document_resources(const HtmlConfig &config,
                                              const DocumentType type) {
  const bool spreadsheet = type == DocumentType::spreadsheet;
  static constexpr std::array assets{
      document_css_asset, search_css_asset,    blocks_js_asset,
      search_js_asset,    read_aloud_js_asset, editing_js_asset,
      highlight_js_asset, viewport_js_asset,   fonts_js_asset};
  static constexpr std::array dark{document_dark_css_asset,
                                   search_dark_css_asset};
  HtmlResources resources = locate_all(assets, dark, config);
  if (type == DocumentType::presentation) {
    locate(presentation_js_asset, config, resources);
  }
  if (type == DocumentType::text) {
    locate(document_view_js_asset, config, resources);
    locate(pagination_js_asset, config, resources);
    locate(text_scale_js_asset, config, resources);
  }
  if (config.editable) {
    for (const Asset &asset : document_js_assets) {
      locate(asset, config, resources);
    }
  }
  if (config.editable && config.collaborative_editing && !spreadsheet &&
      carries_page_module()) {
    locate(page_js_asset, config, resources);
  }
  if (spreadsheet) {
    locate(spreadsheet_css_asset, config, resources);
    if (writes_dark_style(config)) {
      locate(spreadsheet_dark_css_asset, config, resources);
    }
    locate(spreadsheet_js_asset, config, resources);
    if (config.editable) {
      if (!page_js_asset.content.empty()) {
        locate(page_js_asset, config, resources);
      }
      for (const Asset &asset : sheet_editing_js_assets) {
        locate(asset, config, resources);
      }
    }
  }
  locate_host_bridge(config, resources);
  return resources;
}

HtmlResources html::locate_filesystem_resources(const HtmlConfig &config) {
  static constexpr std::array assets{filesystem_css_asset, search_css_asset,
                                     blocks_js_asset, search_js_asset,
                                     viewport_js_asset};
  static constexpr std::array dark{filesystem_dark_css_asset,
                                   search_dark_css_asset};
  HtmlResources resources = locate_all(assets, dark, config);
  locate_host_bridge(config, resources);
  return resources;
}

HtmlResources html::locate_text_resources(const HtmlConfig &config) {
  static constexpr std::array assets{
      text_css_asset,     search_css_asset,    blocks_js_asset,
      search_js_asset,    read_aloud_js_asset, editing_js_asset,
      highlight_js_asset, text_js_asset,       viewport_js_asset};
  static constexpr std::array dark{text_dark_css_asset, search_dark_css_asset};
  HtmlResources resources = locate_all(assets, dark, config);
  if (config.editable && config.collaborative_editing &&
      carries_page_module()) {
    locate(page_js_asset, config, resources);
  }
  locate_host_bridge(config, resources);
  return resources;
}

HtmlResources html::locate_xml_resources(const HtmlConfig &config) {
  static constexpr std::array assets{xml_css_asset, search_css_asset,
                                     blocks_js_asset, search_js_asset,
                                     viewport_js_asset};
  static constexpr std::array dark{xml_dark_css_asset, search_dark_css_asset};
  HtmlResources resources = locate_all(assets, dark, config);
  locate_host_bridge(config, resources);
  return resources;
}

HtmlResources html::locate_search_resources(const HtmlConfig &config) {
  static constexpr std::array assets{search_css_asset, blocks_js_asset,
                                     search_js_asset};
  return locate_all(assets, config);
}

HtmlResources html::locate_read_aloud_resources(const HtmlConfig &config) {
  static constexpr std::array assets{read_aloud_js_asset};
  return locate_all(assets, config);
}

HtmlResources html::locate_viewport_resources(const HtmlConfig &config) {
  static constexpr std::array assets{viewport_js_asset};
  HtmlResources resources = locate_all(assets, config);
  locate_host_bridge(config, resources);
  return resources;
}

HtmlResources html::locate_pdf_annotation_resources(const HtmlConfig &config) {
  static constexpr std::array assets{pdf_annotation_css_asset,
                                     pdf_annotation_js_asset};
  return locate_all(assets, config);
}

HtmlResources html::locate_media_resources(const HtmlConfig &config) {
  static constexpr std::array assets{media_css_asset};
  return locate_all(assets, config);
}

} // namespace odr::internal
