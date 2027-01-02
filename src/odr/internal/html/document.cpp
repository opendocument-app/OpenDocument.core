#include <odr/internal/html/document.hpp>
#include <odr/internal/html/edit_session.hpp>

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>
#include <odr/odr.hpp>
#include <odr/style.hpp>

#include <odr/internal/abstract/document.hpp>
#include <odr/internal/abstract/html_service.hpp>
#include <odr/internal/common/null_stream.hpp>
#include <odr/internal/common/page_anchor.hpp>
#include <odr/internal/common/sheet_recalculation.hpp>
#include <odr/internal/formula/formula_parser.hpp>
#include <odr/internal/html/common.hpp>
#include <odr/internal/html/document_element.hpp>
#include <odr/internal/html/document_style.hpp>
#include <odr/internal/html/font_faces.hpp>
#include <odr/internal/html/frontend.hpp>
#include <odr/internal/html/html_service.hpp>
#include <odr/internal/html/html_writer.hpp>
#include <odr/internal/html/sheet.hpp>
#include <odr/internal/html/style_registry.hpp>
#include <odr/internal/util/document_util.hpp>
#include <odr/internal/util/lazy.hpp>
#include <odr/internal/util/number_util.hpp>
#include <odr/internal/util/stream_util.hpp>
#include <odr/internal/xml/xml_util.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace odr::internal::html {
namespace {

/// Whether the document renders as fixed-size pages on a backdrop rather than
/// reflowing to the viewport.
bool is_paged_content(const Document &document, const HtmlConfig &config) {
  return (document.document_type() == DocumentType::text &&
          (config.text_document_margin || config.text_document_pagination)) ||
         document.document_type() == DocumentType::presentation ||
         document.document_type() == DocumentType::drawing;
}

std::optional<HtmlPageSize> page_size_of(const PageLayout &page_layout) {
  constexpr double points_per_pixel = 72.0 / 96.0;
  const std::optional<double> width = css_pixels(page_layout.width);
  const std::optional<double> height = css_pixels(page_layout.height);
  if (!width.has_value() || !height.has_value()) {
    return {};
  }
  return HtmlPageSize{*width * points_per_pixel, *height * points_per_pixel};
}

/// A page box plus the gutters the column puts around it, in css pixels.
std::optional<double> page_content_pixels(const PageLayout &page_layout,
                                          const HtmlConfig &config,
                                          const bool borders) {
  const std::optional<double> width = css_pixels(page_layout.width);
  if (!width.has_value()) {
    return {};
  }
  return *width + page_column_gutter_pixels(config, borders);
}

/// Per view, so slides of differing width are each fitted to their own page.
std::optional<double> fragment_content_pixels(const TextRoot &element,
                                              const HtmlConfig &config) {
  return page_content_pixels(element.page_layout(), config, true);
}
std::optional<double> fragment_content_pixels(const Slide &element,
                                              const HtmlConfig &config) {
  return page_content_pixels(element.page_layout(), config,
                             config.page_borders);
}
std::optional<double> fragment_content_pixels(const Page &element,
                                              const HtmlConfig &config) {
  return page_content_pixels(element.page_layout(), config,
                             config.page_borders);
}
/// A sheet reflows; there is no page box to fit.
std::optional<double> fragment_content_pixels(const Sheet &,
                                              const HtmlConfig &) {
  return {};
}

/// Only a sheet has cells a limit can cut.
std::optional<HtmlSheetCut> fragment_sheet_cut(const Sheet &sheet,
                                               const HtmlConfig &config) {
  return sheet_cut(sheet, config);
}
std::optional<HtmlSheetCut> fragment_sheet_cut(const Slide &,
                                               const HtmlConfig &) {
  return {};
}
std::optional<HtmlSheetCut> fragment_sheet_cut(const Page &,
                                               const HtmlConfig &) {
  return {};
}

/// The widest of them, for the view that writes every page into one file.
std::optional<double> document_content_pixels(const Document &document,
                                              const HtmlConfig &config) {
  const Element root = document.root_element();

  const auto widest = [](const std::optional<double> lhs,
                         const std::optional<double> rhs) {
    if (!lhs.has_value()) {
      return rhs;
    }
    return rhs.has_value() ? std::optional(std::max(*lhs, *rhs)) : lhs;
  };

  std::optional<double> result;
  switch (document.document_type()) {
  case DocumentType::text:
    result = fragment_content_pixels(root.as_text_root(), config);
    break;
  case DocumentType::presentation:
    for (const Element child : root.children()) {
      result =
          widest(result, fragment_content_pixels(child.as_slide(), config));
    }
    break;
  case DocumentType::drawing:
    for (const Element child : root.children()) {
      result = widest(result, fragment_content_pixels(child.as_page(), config));
    }
    break;
  default:
    break;
  }

  return result;
}

/// A spreadsheet states its direction per table, which is not read yet.
TextDirection document_direction(const Document &document) {
  const Element root = document.root_element();

  std::optional<TextDirection> result;
  switch (document.document_type()) {
  case DocumentType::text:
    result = root.as_text_root().page_layout().direction;
    break;
  case DocumentType::presentation:
    for (const Element child : root.children()) {
      result = child.as_slide().page_layout().direction;
      if (result.has_value()) {
        break;
      }
    }
    break;
  case DocumentType::drawing:
    for (const Element child : root.children()) {
      result = child.as_page().page_layout().direction;
      if (result.has_value()) {
        break;
      }
    }
    break;
  default:
    break;
  }

  return result.value_or(TextDirection::left_to_right);
}

/// Who fits a paginated text page to the width, as `viewport.js` reads it.
const char *page_fit_name(const WidthFit fit) {
  switch (fit) {
  case WidthFit::browser:
    return "auto";
  case WidthFit::view:
    return "view";
  case WidthFit::none:
    break;
  }
  return "none";
}

/// A spreadsheet answers the viewport question with its own mode.
std::optional<HtmlViewportMode>
viewport_mode_override(const Document &document, const HtmlConfig &config) {
  return document.document_type() == DocumentType::spreadsheet
             ? config.spreadsheet_viewport_mode
             : std::nullopt;
}

/// The `@page` rule for @p page_layout; its margins unless @p fixed.
void write_page_rule(std::ostream &out, const PageLayout &page_layout,
                     const bool fixed) {
  out << "@page{";
  if (page_layout.width.has_value() && page_layout.height.has_value()) {
    out << "size:" << css_length(*page_layout.width) << " "
        << css_length(*page_layout.height) << ";";
  }
  if (fixed) {
    out << "margin:0}";
    return;
  }
  // up to the body, as a header is on the first sheet of a box only
  const auto write_margin = [&](const std::string_view side,
                                const std::optional<Measure> &margin,
                                const std::optional<Measure> &marginal) {
    if (margin.has_value() && marginal.has_value()) {
      out << "margin-" << side << ":calc(" << css_length(*margin) << " + "
          << css_length(*marginal) << ");";
    } else if (margin.has_value()) {
      out << "margin-" << side << ":" << css_length(*margin) << ";";
    }
  };
  write_margin("top", page_layout.margin.top, page_layout.header_min_height);
  write_margin("right", page_layout.margin.right, {});
  write_margin("bottom", page_layout.margin.bottom,
               page_layout.footer_min_height);
  write_margin("left", page_layout.margin.left, {});
  out << "}";
}

/// The sheet a page box prints on, sized by the first page. A text page puts
/// its margins on the sheet instead, so text that runs past a sheet keeps them.
/// A frame placed on the page stands off the page edge, not the margin, so a
/// text page holding one prints whole like a slide.
/// The sheet of a fragment is its host's.
void write_print_page_style(const WritingState &state,
                            const Document &document) {
  HtmlWriter &out = state.out();
  const Element root = document.root_element();
  const bool text = document.document_type() == DocumentType::text;
  const bool fixed =
      !text || std::ranges::any_of(root.children(), [](const Element &child) {
        return child.type() == ElementType::frame &&
               child.as_frame().anchor_type() == AnchorType::at_page;
      });

  PageLayout page_layout;
  if (text) {
    page_layout = root.as_text_root().page_layout();
  } else if (const Element first = root.first_child(); !first) {
    return;
  } else if (document.document_type() == DocumentType::presentation) {
    page_layout = first.as_slide().page_layout();
  } else {
    page_layout = first.as_page().page_layout();
  }

  out.write_header_style_begin();
  if (!state.config().fragment) {
    write_page_rule(out.out(), page_layout, fixed);
  }
  if (!fixed) {
    out.out() << "@media print{.odr-document .odr-page-outer{"
                 "width:auto!important;min-height:0!important}"
                 ".odr-document .odr-page-inner{margin:0!important}";
    if (page_layout.header_min_height.has_value() ||
        page_layout.footer_min_height.has_value()) {
      out.out() << ".odr-document .odr-page-header,.odr-document "
                   ".odr-page-footer{min-height:0!important}";
    }
    out.out() << "}";
  } else if (text) {
    out.out() << "@media print{.odr-document .odr-page-outer{"
                 "min-height:0!important}}";
  }
  out.write_header_style_end();
}

/// @p name titles the view; empty for the file that holds every view.
void write_head(const Document &document, const WritingState &state,
                const std::string &name,
                const std::optional<double> content_pixels) {
  HtmlWriter &out = state.out();

  const bool paged_content = is_paged_content(document, state.config());

  HtmlAttributesVector attributes{
      {"dir", translate_text_direction(state.direction())}};
  if (const std::optional<std::string> locale = document.locale();
      locale.has_value()) {
    attributes.emplace_back("lang", xml::escape_attribute(*locale));
  }
  out.write_begin(HtmlElementOptions().set_attributes(std::move(attributes)));
  out.write_header_begin();
  out.write_header_charset("UTF-8");
  out.write_header_title(
      document.document_type() == DocumentType::spreadsheet && !name.empty()
          ? escape_text(name)
          : "odr");
  const std::optional<HtmlViewportMode> mode_override =
      viewport_mode_override(document, state.config());
  write_viewport_meta(out, state.config(), paged_content, mode_override,
                      content_pixels);
  write_zoom_style(out, state.config(),
                   paged_content
                       ? width_fit(state.config(), paged_content, mode_override)
                       : WidthFit::none,
                   content_pixels);
  write_content_margin_style(out, state.config());

  write_document_style(state);
  write_document_dark_style(state);
  write_font_faces(document, state);
  if (paged_content) {
    write_print_page_style(state, document);
  }
  write_page_layout_style(state);
  // a text document's pages have borders of their own
  if (paged_content && document.document_type() != DocumentType::text) {
    write_borderless_page_style(state, ".odr-pages");
  }
  write_search_style(state);
  write_search_dark_style(state);
  if (document.document_type() == DocumentType::spreadsheet) {
    write_spreadsheet_style(state);
    write_spreadsheet_dark_style(state);
  }
  if (document.document_type() == DocumentType::spreadsheet ||
      document.document_type() == DocumentType::presentation ||
      document.document_type() == DocumentType::drawing) {
    write_chunk_style(state);
  }
  // Last, after the sheets whose rules they stand in for.
  if (StyleRegistry *styles = state.styles();
      styles != nullptr && styles->has_rules()) {
    out.write_header_style_begin();
    styles->write_rules(out.out());
    out.write_header_style_end();
  }

  out.write_header_end();
}

/// What the page shows for a text colour set to automatic, where not the
/// automatic colour itself: `none` where the file then states no colour,
/// `link` where that is so for a text in a link.
const char *automatic_color_rule(const FileType type) {
  switch (type) {
  case FileType::office_open_xml_presentation:
  case FileType::office_open_xml_workbook:
    return "none";
  case FileType::office_open_xml_document:
  case FileType::opendocument_text:
  case FileType::opendocument_presentation:
  case FileType::opendocument_spreadsheet:
  case FileType::opendocument_graphics:
    return "link";
  default:
    return nullptr;
  }
}

void write_body_begin(const Document &document, const WritingState &state) {
  HtmlWriter &out = state.out();

  const bool paged_content = is_paged_content(document, state.config());

  std::string body_clazz = "odr-body";
  if (paged_content) {
    body_clazz += " odr-background";
  }
  if (document.document_type() == DocumentType::spreadsheet) {
    body_clazz += sheet_body_classes(state.config());
  }

  out.write_body_begin(
      body_clazz,
      HtmlElementOptions().set_attributes(
          [&](const HtmlAttributeWriterCallback &clb) {
            // what `enable()` answers, stated only by a render that edits
            if (state.config().editable) {
              clb("data-odr-editable",
                  state.document_editable() ? "true" : "readOnly");
              clb("data-odr-editing-scope", std::string(editing_scope_name(
                                                state.config().editing_scope)));
              if (const std::optional<std::string> &prompt =
                      state.config().editing_frame_prompt;
                  prompt.has_value()) {
                clb("data-odr-frame-prompt", xml::escape_attribute(*prompt));
              }
              if (document.document_type() == DocumentType::spreadsheet) {
                write_sheet_body_attributes(document, state, clb);
              }
              if (const char *automatic =
                      automatic_color_rule(document.file_type());
                  automatic != nullptr) {
                clb("data-odr-automatic-color", automatic);
              }
              if (document.file_type() == FileType::opendocument_text) {
                clb("data-odr-table-layout", "fixed");
              }
              // markdown has no more than these to write them in
              if (document.file_type() == FileType::markdown) {
                clb("data-odr-formats",
                    "bold italic strikethrough list level listStart");
                clb("data-odr-inserts", "");
                clb("data-odr-list-defaults",
                    xml::escape_attribute(
                        R"({"numbers":["decimal"],"bullets":["•"]})"));
              }
            }
            // not an editing fact: a read-only sheet has a pin to clear
            clb("data-odr-keyboard", keyboard_classes(state.config()));
            write_page_layout_attribute(state.config(), clb);
            // beside other fragments, the page has the slide show's script
            if (state.config().fragment &&
                document.document_type() == DocumentType::drawing) {
              clb("data-odr-drawing", "");
            }
          }));

  if (document.document_type() == DocumentType::text) {
    const HtmlConfig &config = state.config();
    const WidthFit page_fit = width_fit(config, true);
    std::optional<HtmlWritable> text_scale;
    if (std::isfinite(config.text_scale) && config.text_scale != 1) {
      text_scale =
          "--odr-text-scale:" + util::number::to_string_significant(
                                    std::clamp(config.text_scale, 0.5, 4.0), 7);
    }
    out.write_element_begin(
        "div",
        HtmlElementOptions()
            .set_class(config.text_document_margin ? "odr-pages" : "")
            .set_style(std::move(text_scale))
            .set_attributes(HtmlAttributesVector{
                {"data-odr-page-fit", page_fit_name(page_fit)},
                {"data-odr-page-fit-width",
                 page_fit == WidthFit::browser &&
                         config.viewport_width.has_value()
                     ? std::to_string(config.viewport_width.value())
                     : ""},
                {"data-odr-pagination",
                 config.text_document_pagination ? "true" : "false"},
                {"data-odr-page-breaks",
                 config.text_document_page_breaks ? "true" : "false"},
                {"data-odr-page-borders",
                 config.text_document_page_borders ? "true" : "false"},
                {"data-odr-page-animation",
                 config.text_document_page_animation ? "true" : "false"}}));
  } else if (paged_content) {
    out.write_element_begin("div", HtmlElementOptions().set_class("odr-pages"));
  }
}

void write_body_end(const Document &document, const WritingState &state) {
  HtmlWriter &out = state.out();

  if (is_paged_content(document, state.config()) ||
      document.document_type() == DocumentType::text) {
    out.write_element_end("div");
  }

  if (!state.text_styles().empty()) {
    out.write_element_begin("template",
                            HtmlElementOptions().set_class("odr-text-styles"));
    for (const std::string &style : state.text_styles()) {
      out.write_element_begin(
          "x-s", HtmlElementOptions().set_inline(true).set_style(style));
      out.write_element_end("x-s");
    }
    out.write_element_end("template");
  }

  write_base_script(state);
  write_search_script(state);
  write_read_aloud_script(state);
  write_fonts_script(state);
  if (document.document_type() == DocumentType::presentation) {
    write_presentation_script(state);
  }
  write_editing_script(state);
  if (document.document_type() == DocumentType::text) {
    write_fragments_script(state);
    write_pagination_script(state);
    write_text_scale_script(state);
  }
  if (document.document_type() == DocumentType::spreadsheet) {
    write_sheet_scripts(state);
  } else if (state.config().editable) {
    write_document_script(state);
    if (state.config().collaborative_editing) {
      write_page_script(state);
    }
  }
  write_viewport_script(state);
  write_host_bridge_script(state);

  out.write_body_end();
}

/// Writes one view. A spreadsheet's body goes into a buffer so `<head>` can
/// name the classes its cells use, which one walk cannot do in order.
template <typename Write>
HtmlResources
render(const Document &document, const HtmlConfig &config, const Logger &logger,
       HtmlWriter &out, const std::string &name,
       const std::optional<double> content_pixels, Write &&write) {
  recalculate_edits(*document.impl());

  HtmlResources resources =
      locate_document_resources(config, document.document_type());

  const auto body = [&](const WritingState &state) {
    write_body_begin(document, state);
    write(state);
    write_body_end(document, state);
  };

  if (document.document_type() != DocumentType::spreadsheet) {
    WritingState state(out, config, resources, logger);
    state.set_document(document.impl().get());
    state.set_direction(document_direction(document));
    state.set_document_editable(document.is_editable());
    state.set_formula_syntax(formula::syntax_of(document.file_type()));
    write_head(document, state, name, content_pixels);
    body(state);
    out.write_end();
    return resources;
  }

  // One prefix, so no name can be read as another's.
  StyleRegistry styles(StyleRegistry::Rank::replaces_inline,
                       StyleRegistry::Digits::base36);
  styles.set_suffix(config.name_suffix);
  WritingState head_state(out, config, resources, logger, &styles);
  head_state.set_direction(document_direction(document));
  head_state.set_document_editable(document.is_editable());
  head_state.set_formula_syntax(formula::syntax_of(document.file_type()));
  head_state.set_file_type(document.file_type());

  util::stream::DeferredBuffer buffer(
      out.out(), static_cast<std::size_t>(config.spreadsheet_style_buffer),
      [&] {
        styles.close();
        write_head(document, head_state, name, content_pixels);
      });
  const abstract::SpreadsheetView *spreadsheet =
      document.impl()->spreadsheet_view();
  const std::vector<formula::Name> names =
      config.editable && spreadsheet != nullptr
          ? spreadsheet->spreadsheet_formula_names()
          : std::vector<formula::Name>();
  {
    std::ostream deferred(&buffer);
    HtmlWriter body_out(deferred, config);
    WritingState state(body_out, config, resources, logger, &styles);
    state.set_direction(head_state.direction());
    state.set_document_editable(head_state.document_editable());
    state.set_formula_syntax(head_state.formula_syntax());
    state.set_file_type(head_state.file_type());
    state.set_formula_names(&names);
    body(state);
  }
  buffer.release();

  out.write_end();
  return resources;
}

std::string identifiers(const std::span<const ElementIdentifier> list) {
  std::string result;
  for (const ElementIdentifier identifier : list) {
    if (!result.empty()) {
      result += ' ';
    }
    result += std::to_string(identifier);
  }
  return result;
}

/// The `<template>` of an inserted sheet, rendered from a new workbook. It also
/// states the sheets that cannot be removed.
void write_sheet_template(const Document &document,
                          const abstract::SpreadsheetView &sheets,
                          const WritingState &state) {
  const std::vector<ElementIdentifier> kept_sheets =
      sheets.spreadsheet_kept_sheets();
  std::string kept;
  std::uint32_t index = 0;
  for (const Element sheet : document.root_element().children()) {
    if (std::ranges::contains(kept_sheets, sheet.identifier())) {
      kept += (kept.empty() ? "" : " ") + std::to_string(index);
    }
    ++index;
  }
  HtmlAttributesVector attributes;
  if (!kept.empty()) {
    attributes.emplace_back("data-odr-kept", kept);
  }

  const Document blank = create_document(document.file_type());
  state.out().write_element_begin("template",
                                  HtmlElementOptions()
                                      .set_class("odr-sheet-template")
                                      .set_attributes(std::move(attributes)));
  translate_sheet(blank.root_element().first_child().as_sheet(), state);
  state.out().write_element_end("template");
}

/// A `<template>` per slide layout and one for a text box, rendered from what
/// an insert copies, so the page draws what replay makes.
void write_edit_templates(const Document &document, const WritingState &state) {
  const abstract::Document &impl = *document.impl();
  if (const abstract::SpreadsheetView *sheets = impl.spreadsheet_view();
      sheets != nullptr) {
    write_sheet_template(document, *sheets, state);
    return;
  }
  ElementIdentifier box_id = null_element_id;
  std::optional<std::uint32_t> usual_layout;
  if (const abstract::PresentationView *slides = impl.presentation_view();
      slides != nullptr) {
    box_id = slides->presentation_text_box_layout();
    usual_layout = slides->presentation_usual_slide_layout();
  } else if (const abstract::DrawingView *pages = impl.drawing_view();
             pages != nullptr) {
    box_id = pages->drawing_text_box_layout();
  }
  const Frame box = document.element_by_id(box_id).as_frame();
  if (!box) {
    return;
  }

  // shares the view's background classes, so no two images get one
  WritingState template_state = state;
  template_state.set_page_chunk_near(true);
  template_state.set_repeat_page_backgrounds(true);
  HtmlWriter &out = state.out();

  const std::vector<Slide> layouts =
      document.document_type() == DocumentType::presentation
          ? document.as_presentation().slide_layouts()
          : std::vector<Slide>{};
  for (std::uint32_t layout = 0; layout < layouts.size(); ++layout) {
    std::vector<ElementIdentifier> frames;
    std::vector<ElementIdentifier> paragraphs;
    for (const Element child : layouts[layout].children()) {
      frames.push_back(child.identifier());
      paragraphs.push_back(
          util::document::first_paragraph_in(child).identifier());
    }
    HtmlAttributesVector attributes{
        {"data-odr-layout", std::to_string(layout)},
        {"data-odr-name", xml::escape_attribute(layouts[layout].name())},
        {"data-odr-frames", identifiers(frames)},
        {"data-odr-paragraphs", identifiers(paragraphs)}};
    if (layout == usual_layout) {
      attributes.emplace_back("data-odr-usual", "");
    }
    out.write_element_begin("template",
                            HtmlElementOptions()
                                .set_class("odr-slide-template")
                                .set_attributes(std::move(attributes)));
    translate_slide(layouts[layout], template_state);
    out.write_element_end("template");
  }

  out.write_element_begin(
      "template",
      HtmlElementOptions()
          .set_class("odr-text-box-template")
          .set_attributes(HtmlAttributesVector{
              {"data-odr-frame", std::to_string(box.identifier())},
              {"data-odr-paragraph",
               std::to_string(
                   util::document::first_paragraph_in(box).identifier())}}));
  translate_element(box, template_state);
  out.write_element_end("template");
}

class HtmlFragmentBase {
public:
  HtmlFragmentBase(std::string name, const std::size_t index, std::string path,
                   Document document)
      : m_name{std::move(name)}, m_index{index}, m_path{std::move(path)},
        m_document{std::move(document)} {}

  virtual ~HtmlFragmentBase() = default;

  [[nodiscard]] const std::string &name() const { return m_name; }
  [[nodiscard]] std::size_t index() const { return m_index; }
  [[nodiscard]] const std::string &path() const { return m_path; }
  [[nodiscard]] const Document &document() const { return m_document; }

  [[nodiscard]] virtual HtmlViewKind kind() const = 0;
  [[nodiscard]] virtual std::optional<HtmlPageSize> page_size() const = 0;

  virtual void write_fragment(HtmlWriter &out,
                              const WritingState &state) const = 0;

  /// The width this one view lays out, which is what it is fitted against.
  [[nodiscard]] virtual std::optional<double>
  content_pixels(const HtmlConfig &config) const = 0;

  /// Measured on demand: a walk over the cells, and most hosts never ask.
  [[nodiscard]] const std::optional<HtmlSheetCut> &
  sheet_cut(const HtmlConfig &config) const {
    return m_cut.get([&] { return measure_sheet_cut(config); });
  }

protected:
  [[nodiscard]] virtual std::optional<HtmlSheetCut>
  measure_sheet_cut(const HtmlConfig &config) const = 0;

  std::string m_name;
  std::size_t m_index = 0;
  std::string m_path;
  Document m_document;

private:
  util::Lazy<std::optional<HtmlSheetCut>> m_cut;
};

class HtmlFragmentView final : public abstract::HtmlView {
public:
  HtmlFragmentView(const abstract::HtmlService &service,
                   std::shared_ptr<HtmlFragmentBase> fragment)
      : m_service{&service}, m_fragment{std::move(fragment)} {}

  [[nodiscard]] const std::string &name() const override {
    return m_fragment->name();
  }
  [[nodiscard]] std::size_t index() const override {
    return m_fragment->index();
  }
  [[nodiscard]] const std::string &path() const override {
    return m_fragment->path();
  }
  [[nodiscard]] HtmlViewKind kind() const override {
    return m_fragment->kind();
  }
  [[nodiscard]] std::optional<HtmlPageSize> page_size() const override {
    return m_fragment->page_size();
  }
  [[nodiscard]] const HtmlConfig &config() const override {
    return m_service->config();
  }
  [[nodiscard]] const std::optional<HtmlSheetCut> &sheet_cut() const override {
    return m_fragment->sheet_cut(config());
  }
  [[nodiscard]] const abstract::HtmlService &service() const {
    return *m_service;
  }

  HtmlResources write_html(HtmlWriter &out) const override {
    return render(m_fragment->document(), service().config(),
                  service().logger(), out, m_fragment->name(),
                  m_fragment->content_pixels(service().config()),
                  [this](const WritingState &state) {
                    m_fragment->write_fragment(state.out(), state);
                  });
  }

private:
  const abstract::HtmlService *m_service = nullptr;
  std::shared_ptr<HtmlFragmentBase> m_fragment;
};

/// The view that writes every fragment into one file; for a workbook that is
/// every sheet, so it answers for the first one it cut.
class HtmlDocumentView final : public HtmlView {
public:
  HtmlDocumentView(
      const abstract::HtmlService &service, std::string name,
      const std::size_t index, std::string path,
      const std::vector<std::shared_ptr<HtmlFragmentBase>> &fragments)
      : HtmlView(service, std::move(name), index, std::move(path)),
        m_fragments{&fragments} {}

  [[nodiscard]] std::optional<HtmlPageSize> page_size() const override {
    return m_fragments->empty() ? std::nullopt
                                : m_fragments->front()->page_size();
  }

  [[nodiscard]] const std::optional<HtmlSheetCut> &sheet_cut() const override {
    for (const auto &fragment : *m_fragments) {
      if (const std::optional<HtmlSheetCut> &cut =
              fragment->sheet_cut(config());
          cut.has_value()) {
        return cut;
      }
    }
    return HtmlView::sheet_cut();
  }

private:
  const std::vector<std::shared_ptr<HtmlFragmentBase>> *m_fragments{nullptr};
};

class HtmlServiceImpl final : public HtmlService {
public:
  HtmlServiceImpl(Document document,
                  std::vector<std::shared_ptr<HtmlFragmentBase>> fragments,
                  HtmlConfig config, const Logger &logger)
      : HtmlService(std::move(config), logger), m_document{std::move(document)},
        m_fragments{std::move(fragments)} {
    m_views.emplace_back(std::make_shared<HtmlDocumentView>(
        *this, "document", 0, this->config().document_output_file_name,
        m_fragments));
    // the one fragment of a text document is the document view itself
    if (m_document.document_type() != DocumentType::text) {
      for (const auto &fragment : m_fragments) {
        m_views.emplace_back(
            std::make_shared<HtmlFragmentView>(*this, fragment));
      }
    }
  }

  const HtmlViews &list_views() const override { return m_views; }

  void warmup() const override { std::ignore = resources(); }

  /// What a render of the whole document links.
  [[nodiscard]] const HtmlResources &resources() const {
    return m_resources.get([this] {
      NullStream null;
      HtmlWriter out(null, config());
      return write_document(out);
    });
  }

  bool exists(const std::string &path) const override {
    if (std::ranges::any_of(m_views, [&path](const auto &view) {
          return view.path() == path;
        })) {
      return true;
    }

    return resource_at(resources(), path) != nullptr;
  }

  std::string mimetype(const std::string &path) const override {
    if (std::ranges::any_of(m_views, [&path](const auto &view) {
          return view.path() == path;
        })) {
      return "text/html";
    }

    if (const odr::HtmlResource *resource = resource_at(resources(), path);
        resource != nullptr) {
      return resource->mime_type();
    }

    throw FileNotFound("Unknown path: " + path);
  }

  void write(const std::string &path, std::ostream &out) const override {
    for (const auto &view : m_views) {
      if (view.path() == path) {
        HtmlWriter writer(out, config());
        write_html(path, writer);
        return;
      }
    }

    if (const odr::HtmlResource *resource = resource_at(resources(), path);
        resource != nullptr) {
      resource->write_resource(out);
      return;
    }

    throw FileNotFound("Unknown path: " + path);
  }

  HtmlResources write_html(const std::string &path,
                           HtmlWriter &out) const override {
    if (path == config().document_output_file_name) {
      return write_document(out);
    }

    for (const auto &view : m_views) {
      if (view.path() == path) {
        return view.impl()->write_html(out);
      }
    }

    throw FileNotFound("Unknown path: " + path);
  }

  HtmlResources write_document(HtmlWriter &out) const {
    // every page in one file, so the column is as wide as the widest of them
    return render(m_document, config(), logger(), out, "",
                  document_content_pixels(m_document, config()),
                  [this](const WritingState &state) {
                    // the browser lays out only the slides and drawing pages
                    // near the viewport; the first one is near in the markup
                    WritingState fragment_state = state;
                    for (const auto &fragment : m_fragments) {
                      fragment_state.set_page_chunk_near(fragment ==
                                                         m_fragments.front());
                      fragment->write_fragment(state.out(), fragment_state);
                    }
                    if (state.config().editable && state.document_editable()) {
                      write_edit_templates(m_document, state);
                    }
                  });
  }

  std::shared_ptr<abstract::HtmlEditSession> edit_session() const override {
    if (!m_document.is_editable()) {
      return nullptr;
    }
    return m_edit_session.get(
        [this] { return std::make_shared<DocumentEditSession>(m_document); });
  }

protected:
  Document m_document;
  std::vector<std::shared_ptr<HtmlFragmentBase>> m_fragments;

  HtmlViews m_views;

  util::Lazy<std::shared_ptr<abstract::HtmlEditSession>> m_edit_session;
  util::Lazy<HtmlResources> m_resources;
};

/// Only a paragraph carries a break: one inside a table or a frame could not
/// split the page box.
bool breaks_page(const std::optional<BreakType> &break_type) {
  return break_type == BreakType::page;
}

bool breaks_page_before(const Element &element) {
  return element.type() == ElementType::paragraph &&
         breaks_page(element.as_paragraph().style().break_before);
}

bool breaks_page_after(const Element &element) {
  return element.type() == ElementType::paragraph &&
         breaks_page(element.as_paragraph().style().break_after);
}

/// One page box per run of content between the author's manual breaks, or
/// opened by a paragraph naming a master page, with that page's header and
/// footer. Not pagination: nothing computes where a page ends, so the boxes
/// differ in height. `.odr-pages` stacks them.
class PageBoxWriter final {
public:
  PageBoxWriter(HtmlWriter &out, const WritingState &state,
                const TextRoot &root)
      : m_out{&out}, m_state{&state}, m_root{root}, m_marginal_state{state},
        m_master_page{m_root.first_master_page()} {
    // a header or footer repeats per box
    m_marginal_state.set_editable_markup(false);
    m_marginal_state.set_shared_images(&m_shared_images);
  }

  void write() {
    begin_box_();
    // Otherwise a leading or doubled break opens an empty sheet.
    bool empty = true;
    bool pending_break = false;
    // a master page named after only frames anchored to the page keeps them
    bool flows = false;

    for (const Element child : m_root.children()) {
      if (child.type() == ElementType::page_break) {
        // The node is the break, not content.
        pending_break = true;
        continue;
      }
      const MasterPage named = child.type() == ElementType::paragraph
                                   ? child.as_paragraph().master_page()
                                   : MasterPage();
      if (((pending_break || breaks_page_before(child)) && !empty) ||
          (named && flows)) {
        const MasterPage previous = m_master_page;
        end_box_();
        // naming the master page in use again opens a page, not a run
        if (named) {
          m_master_page = named;
          m_opens_run = named != previous;
        }
        begin_box_();
        flows = false;
      }
      pending_break = breaks_page_after(child);
      translate_element(child, *m_state);
      empty = false;
      flows = flows || !is_page_anchored(child);
    }

    end_box_();
  }

private:
  HtmlWriter *m_out;
  const WritingState *m_state;
  TextRoot m_root;
  WritingState m_marginal_state;
  std::unordered_map<std::string, std::string> m_shared_images;

  MasterPage m_master_page;
  /// Whether the box opens a run of its master page.
  bool m_opens_run{true};
  bool m_first_box{true};
  PageLayout m_page_layout;
  Element m_footer;
  bool m_marginals{false};

  /// A later box takes its own layout, the size completed from the first's.
  [[nodiscard]] PageLayout box_layout_() const {
    PageLayout result = m_root.page_layout();
    if (m_first_box || !m_master_page) {
      return result;
    }
    PageLayout own = m_master_page.page_layout();
    if (!own.width.has_value()) {
      own.width = result.width;
    }
    if (!own.height.has_value()) {
      own.height = result.height;
    }
    return own;
  }

  void write_marginal_(const Element &marginal, const char *clazz,
                       std::string style) {
    HtmlElementOptions options;
    options.set_class(clazz).set_style(std::move(style));
    if (m_state->config().editable) {
      options.set_attributes(
          HtmlAttributesVector{{"contenteditable", "false"}});
    }
    m_out->write_element_begin("div", options);
    translate_children(marginal.children(), m_marginal_state);
    m_out->write_element_end("div");
  }

  void begin_box_() {
    m_page_layout = box_layout_();
    m_first_box = false;
    Element header = m_master_page.header();
    m_footer = m_master_page.footer();
    // a first page's header or footer only where the page has one at all
    if (m_opens_run) {
      if (const Element first = m_master_page.first_header(); first && header) {
        header = first;
      }
      if (const Element first = m_master_page.first_footer();
          first && m_footer) {
        m_footer = first;
      }
    }
    m_marginals = header || m_footer;
    m_out->write_element_begin(
        "div",
        HtmlElementOptions()
            .set_class("odr-page-outer")
            .set_style(translate_outer_flowing_page_style(m_page_layout)));
    std::string inner_style = translate_inner_page_style(m_page_layout);
    if (m_marginals) {
      // a column, so the footer sits at the foot of the box
      inner_style += "display:flex;flex-direction:column;";
    }
    m_out->write_element_begin("div", HtmlElementOptions()
                                          .set_class("odr-page-inner")
                                          .set_style(std::move(inner_style)));
    if (!m_marginals) {
      return;
    }
    if (header) {
      write_marginal_(header, "odr-page-header",
                      translate_page_header_style(m_page_layout));
    }
    m_out->write_element_begin("div", HtmlElementOptions()
                                          .set_class("odr-page-body")
                                          .set_style("flex:1 0 auto;"));
  }

  void end_box_() {
    if (m_marginals) {
      m_out->write_element_end("div");
      if (m_footer) {
        write_marginal_(m_footer, "odr-page-footer",
                        translate_page_footer_style(m_page_layout));
      }
    }
    m_out->write_element_end("div");
    m_out->write_element_end("div");
    const MasterPage next = m_master_page.next_master_page();
    m_opens_run = next != m_master_page;
    m_master_page = next;
  }
};

/// The browser chooses physical pages; core supplies the reachable master-page
/// graph, including first-page marginals and changes of paper size.
class PaginationTemplates final {
public:
  PaginationTemplates(HtmlWriter &out, const WritingState &state,
                      const TextRoot &root)
      : m_out{&out}, m_state{state}, m_root{root} {
    m_state.set_editable_markup(false);
    m_state.set_shared_images(nullptr);
  }

  void write() {
    const MasterPage first = m_root.first_master_page();
    write_template_("root", first, m_root.page_layout(), true);
    add_(first);
    for (const Element child : m_root.children()) {
      if (child.type() == ElementType::paragraph) {
        add_(child.as_paragraph().master_page());
      }
    }
    for (std::size_t i = 0; i < m_masters.size(); ++i) {
      const MasterPage master = m_masters[i];
      add_(master.next_master_page());
      PageLayout layout = master.page_layout();
      const PageLayout base = m_root.page_layout();
      if (!layout.width.has_value()) {
        layout.width = base.width;
      }
      if (!layout.height.has_value()) {
        layout.height = base.height;
      }
      const std::string key = std::to_string(master.identifier());
      write_template_(key, master, layout, false);
      write_template_(key + "-first", master, layout, true);
    }
    for (const Element marginal : m_marginals) {
      m_out->write_element_begin(
          "template", HtmlElementOptions().set_attributes(HtmlAttributesVector{
                          {"data-odr-marginal-template",
                           std::to_string(marginal.identifier())}}));
      translate_children(marginal.children(), m_state);
      m_out->write_element_end("template");
    }
  }

private:
  HtmlWriter *const m_out;
  WritingState m_state;
  TextRoot m_root;
  std::vector<MasterPage> m_masters;
  std::unordered_set<ElementIdentifier> m_seen;
  std::vector<Element> m_marginals;

  void add_(const MasterPage &master) {
    if (master && m_seen.insert(master.identifier()).second) {
      m_masters.push_back(master);
    }
  }

  void marginal_(const Element &element, const char *clazz,
                 const std::string &style) {
    if (!element) {
      return;
    }
    m_out->write_element_begin(
        "div",
        HtmlElementOptions().set_class(clazz).set_style(style).set_attributes(
            HtmlAttributesVector{{"contenteditable", "false"}}));
    m_out->write_element_begin(
        "span",
        HtmlElementOptions().set_attributes(HtmlAttributesVector{
            {"data-odr-marginal", std::to_string(element.identifier())}}));
    m_out->write_element_end("span");
    if (!std::ranges::contains(m_marginals, element)) {
      m_marginals.push_back(element);
    }
    m_out->write_element_end("div");
  }

  void write_template_(const std::string &key, const MasterPage &master,
                       const PageLayout &layout, const bool first) {
    const MasterPage next = master.next_master_page();
    const std::string next_key = next ? std::to_string(next.identifier()) +
                                            (next != master ? "-first" : "")
                                      : "root";
    m_out->write_element_begin(
        "template", HtmlElementOptions().set_attributes(HtmlAttributesVector{
                        {"data-odr-page-template", key},
                        {"data-odr-next-layout", next_key},
                        {"data-odr-master-page",
                         master ? std::to_string(master.identifier()) : ""}}));
    m_out->write_element_begin(
        "div", HtmlElementOptions()
                   .set_class("odr-page-outer odr-pagination-page odr-page")
                   .set_style(translate_outer_page_style(layout)));
    m_out->write_element_begin(
        "div", HtmlElementOptions()
                   .set_class("odr-pagination-inner")
                   .set_style(translate_inner_page_style(layout)));
    Element header = master.header();
    Element footer = master.footer();
    if (first && header && master.first_header()) {
      header = master.first_header();
    }
    if (first && footer && master.first_footer()) {
      footer = master.first_footer();
    }
    marginal_(header, "odr-pagination-header",
              translate_page_header_style(layout));
    m_out->write_element_begin(
        "div", HtmlElementOptions().set_class("odr-pagination-body"));
    m_out->write_element_end("div");
    marginal_(footer, "odr-pagination-footer",
              translate_page_footer_style(layout));
    m_out->write_element_end("div");
    m_out->write_element_end("div");
    m_out->write_element_end("template");
  }
};

class TextHtmlFragment final : public HtmlFragmentBase {
public:
  explicit TextHtmlFragment(std::string name, const std::size_t index,
                            std::string path, Document document)
      : HtmlFragmentBase(std::move(name), index, std::move(path),
                         std::move(document)) {}

  [[nodiscard]] HtmlViewKind kind() const override {
    return HtmlViewKind::document;
  }
  [[nodiscard]] std::optional<HtmlPageSize> page_size() const override {
    return page_size_of(m_document.root_element().as_text_root().page_layout());
  }

  [[nodiscard]] std::optional<double>
  content_pixels(const HtmlConfig &config) const override {
    return fragment_content_pixels(m_document.root_element().as_text_root(),
                                   config);
  }

  void write_fragment(HtmlWriter &out,
                      const WritingState &state) const override {
    const Element root = m_document.root_element();
    const TextRoot element = root.as_text_root();

    out.write_element_begin(
        "div", HtmlElementOptions().set_class("odr-pagination-original"));
    if (state.config().text_document_margin) {
      PageBoxWriter(out, state, element).write();
    } else {
      out.write_element_begin("div",
                              HtmlElementOptions().set_class("odr-text-flow"));
      translate_children(element.children(), state);
      out.write_element_end("div");
    }
    out.write_element_end("div");
    PaginationTemplates(out, state, element).write();
  }

protected:
  /// A text document has no sheet to cut.
  [[nodiscard]] std::optional<HtmlSheetCut>
  measure_sheet_cut(const HtmlConfig &) const override {
    return {};
  }
};

/// A fragment rendering one top-level element handle (slide, sheet, page)
/// through its `translate_*` function.
template <typename Handle, HtmlViewKind Kind,
          void (*Translate)(const Handle &, const WritingState &)>
class ElementHtmlFragment final : public HtmlFragmentBase {
public:
  explicit ElementHtmlFragment(std::string name, const std::size_t index,
                               std::string path, Document document,
                               const Handle &element)
      : HtmlFragmentBase(std::move(name), index, std::move(path),
                         std::move(document)),
        m_element{element} {}

  [[nodiscard]] HtmlViewKind kind() const override { return Kind; }
  [[nodiscard]] std::optional<HtmlPageSize> page_size() const override {
    if constexpr (Kind == HtmlViewKind::sheet) {
      return {};
    } else {
      return page_size_of(m_element.page_layout());
    }
  }

  [[nodiscard]] std::optional<double>
  content_pixels(const HtmlConfig &config) const override {
    return fragment_content_pixels(m_element, config);
  }

  void write_fragment(HtmlWriter &, const WritingState &state) const override {
    Translate(m_element, state);
  }

protected:
  [[nodiscard]] std::optional<HtmlSheetCut>
  measure_sheet_cut(const HtmlConfig &config) const override {
    return fragment_sheet_cut(m_element, config);
  }

private:
  Handle m_element;
};

using SlideHtmlFragment =
    ElementHtmlFragment<Slide, HtmlViewKind::slide, translate_slide>;
using SheetHtmlFragment =
    ElementHtmlFragment<Sheet, HtmlViewKind::sheet, translate_sheet>;
using PageHtmlFragment =
    ElementHtmlFragment<Page, HtmlViewKind::page, translate_page>;

} // namespace
} // namespace odr::internal::html

namespace odr::internal {

HtmlService html::create_document_service(const Document &document,
                                          HtmlConfig config,
                                          const Logger &logger) {
  std::vector<std::shared_ptr<HtmlFragmentBase>> fragments;

  if (document.document_type() == DocumentType::text) {
    fragments.push_back(std::make_unique<TextHtmlFragment>(
        "document", 0, config.document_output_file_name, document));
  } else if (document.document_type() == DocumentType::presentation) {
    std::size_t i = 0;
    for (Element child : document.root_element().children()) {
      Slide slide = child.as_slide();
      fragments.push_back(std::make_unique<SlideHtmlFragment>(
          slide.name(), i + 1,
          fill_path_variables(config.slide_output_file_name, i), document,
          slide));
      ++i;
    }
  } else if (document.document_type() == DocumentType::spreadsheet) {
    std::size_t i = 0;
    for (Element child : document.root_element().children()) {
      Sheet sheet = child.as_sheet();
      fragments.push_back(std::make_unique<SheetHtmlFragment>(
          sheet.name(), i + 1,
          fill_path_variables(config.sheet_output_file_name, i), document,
          sheet));
      ++i;
    }
  } else if (document.document_type() == DocumentType::drawing) {
    std::size_t i = 0;
    for (Element child : document.root_element().children()) {
      Page page = child.as_page();
      fragments.push_back(std::make_unique<PageHtmlFragment>(
          page.name(), i + 1,
          fill_path_variables(config.page_output_file_name, i), document,
          page));
      ++i;
    }
  } else {
    throw UnknownDocumentType();
  }

  return odr::HtmlService(std::make_unique<HtmlServiceImpl>(
      document, fragments, std::move(config), logger));
}

} // namespace odr::internal
