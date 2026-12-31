#include <odr_wasm.hpp>

#include <odr/document.hpp>
#include <odr/file.hpp>
#include <odr/html.hpp>

#include <emscripten/bind.h>

#include <cstdint>
#include <optional>
#include <sstream>
#include <string>

namespace odr::wasm {

namespace {

/// An absent or null key leaves @p target alone, so a caller sends only what it
/// changes.
template <typename T>
void read(const emscripten::val &value, const char *key, T &target) {
  const emscripten::val field = value[key];
  if (field.isUndefined() || field.isNull()) {
    return;
  }
  if constexpr (std::integral<T> && !std::same_as<T, bool>) {
    target = checked_integer<T>(field.as<double>());
  } else {
    target = field.as<T>();
  }
}

/// @ref read for an enum, which JS carries as its ordinal.
template <typename T>
void read_enum(const emscripten::val &value, const char *key, T &target) {
  const emscripten::val field = value[key];
  if (field.isUndefined() || field.isNull()) {
    return;
  }
  target = static_cast<T>(checked_integer<std::int32_t>(field.as<double>()));
}

std::string read_string(const emscripten::val &value, const char *key) {
  const emscripten::val field = value[key];
  return field.isString() ? field.as<std::string>() : std::string();
}

/// `{type: "document" | "system"}`, `{type: "directory", path}` or
/// `{type: "faces", faces: [{family, url | path, weight, style}]}`, with
/// `weight` and `style` as `@font-face` takes them.
std::optional<HtmlFontSource> read_font_source(const emscripten::val &value) {
  const std::string type = read_string(value, "type");
  if (type == "document") {
    return HtmlFontSource::document();
  }
  if (type == "system") {
    return HtmlFontSource::system();
  }
  if (type == "directory") {
    return HtmlFontSource::directory(read_string(value, "path"));
  }
  if (type != "faces") {
    return std::nullopt;
  }
  std::vector<HtmlFontFace> faces;
  const emscripten::val list = value["faces"];
  const auto length =
      list.isArray() ? list["length"].as<std::uint32_t>() : std::uint32_t{0};
  for (std::uint32_t i = 0; i < length; ++i) {
    const emscripten::val face = list[i];
    const FontWeight weight = read_string(face, "weight") == "bold"
                                  ? FontWeight::bold
                                  : FontWeight::normal;
    const FontStyle style = read_string(face, "style") == "italic"
                                ? FontStyle::italic
                                : FontStyle::normal;
    std::string family = read_string(face, "family");
    if (face["url"].isString()) {
      faces.push_back(HtmlFontFace::url(
          std::move(family), read_string(face, "url"), weight, style));
    } else {
      faces.push_back(HtmlFontFace::file(
          std::move(family), read_string(face, "path"), weight, style));
    }
  }
  return HtmlFontSource::faces(std::move(faces));
}

/// A css length a caller states as a string, e.g. `"3mm"`.
void read_measure(const emscripten::val &value, const char *key,
                  std::optional<Measure> &target) {
  const emscripten::val field = value[key];
  if (field.isUndefined() || field.isNull()) {
    return;
  }
  target = Measure(field.as<std::string>());
}

/// Translates on first use, so a caller that only wants metadata does not pay
/// for a render at open.
Session &warm(const Handle handle) {
  Session &s = session(handle);
  if (!s.service.has_value()) {
    // from the session's tree, not the file, which would decode a second one
    HtmlService service =
        has_document(s) ? html::translate(document_of(s), s.config, s.logger)
                        : html::translate(s.file, s.config, s.logger);
    HtmlViews views = service.list_views();
    s.service = std::move(service);
    s.views = std::move(views);
  }
  return s;
}

emscripten::val configure(const Handle handle, const emscripten::val &config) {
  return guarded([&] {
    Session &s = session(handle);
    s.config = to_html_config(config);
    s.service.reset();
    s.views.clear();
    return ok();
  });
}

emscripten::val list_views(const Handle handle) {
  return guarded([&] {
    const Session &s = warm(handle);

    emscripten::val result = emscripten::val::array();
    for (const HtmlView &view : s.views) {
      emscripten::val entry = emscripten::val::object();
      entry.set("name", view.name());
      entry.set("index", static_cast<double>(view.index()));
      entry.set("path", view.path());
      entry.set("kind", static_cast<int>(view.kind()));
      if (const std::optional<HtmlPageSize> size = view.page_size();
          size.has_value()) {
        emscripten::val page_size = emscripten::val::object();
        page_size.set("width", size->width);
        page_size.set("height", size->height);
        entry.set("pageSize", page_size);
      }
      if (const std::optional<HtmlSheetCut> &cut = view.sheet_cut();
          cut.has_value()) {
        emscripten::val sheet_cut = emscripten::val::object();
        sheet_cut.set("contentRows", cut->content.rows);
        sheet_cut.set("contentColumns", cut->content.columns);
        sheet_cut.set("renderedRows", cut->rendered.rows);
        sheet_cut.set("renderedColumns", cut->rendered.columns);
        entry.set("sheetCut", sheet_cut);
      }
      result.call<void>("push", entry);
    }
    return ok(result);
  });
}

/// Returns rendered HTML and the resources it references externally. Under the
/// default `embedImages` and `embedFonts` the HTML is self-contained, so it
/// fits a `blob:` iframe.
emscripten::val render_view(const Handle handle, const double requested_index) {
  return guarded([&] {
    const std::size_t index = checked_integer<std::size_t>(requested_index);
    const Session &s = warm(handle);
    if (index >= s.views.size()) {
      return error(ErrorCode::unknown,
                   "no such view index: " + std::to_string(index));
    }

    std::ostringstream out;
    const HtmlResources resources = s.views[index].write_html(out);

    // A located resource is one the markup links to rather than inlines. The
    // viewer has to serve those itself, so it is told rather than discovering
    // a broken `src`.
    emscripten::val external = emscripten::val::array();
    for (const auto &[resource, location] : resources) {
      if (!location.has_value()) {
        continue;
      }
      emscripten::val entry = emscripten::val::object();
      entry.set("path", *location);
      entry.set("mimeType", resource.mime_type());
      entry.set("type", static_cast<std::int32_t>(resource.type()));
      external.call<void>("push", entry);
    }

    emscripten::val result = emscripten::val::object();
    result.set("html", out.str());
    result.set("externalResources", external);
    return ok(result);
  });
}

/// Reads a view or resource from the translated service, with the contract of
/// `HttpServer::serve_file`.
emscripten::val read_path(const Handle handle, const std::string &path) {
  return guarded([&] {
    const Session &s = warm(handle);
    if (!s.service->exists(path)) {
      return error(ErrorCode::file_not_found,
                   "no such path in the document: " + path);
    }

    std::ostringstream out;
    s.service->write(path, out);

    emscripten::val result = emscripten::val::object();
    result.set("bytes", to_uint8_array(out.str()));
    result.set("mimeType", s.service->mimetype(path));
    return ok(result);
  });
}

/// `[{index, op, message}]`, the operations left out.
emscripten::val edit_fitting(const Handle handle, const std::string &diff) {
  return guarded([&] {
    Session &s = session(handle);
    emscripten::val refused = emscripten::val::array();
    if (s.file.is_text_file()) {
      s.file.as_text_file().edit(diff, s.logger);
    } else {
      for (const RefusedEdit &edit : document_of(s).edit_fitting(diff)) {
        emscripten::val entry = emscripten::val::object();
        entry.set("index", edit.index());
        entry.set("op", edit.op());
        entry.set("message", edit.message());
        refused.call<void>("push", entry);
      }
    }
    // an envelope may add a sheet or a slide, which is a new view
    s.service.reset();
    s.views.clear();
    return ok(refused);
  });
}

/// Applies what the rendered page's `odr.generateDiff()` collected.
emscripten::val edit(const Handle handle, const std::string &diff) {
  return guarded([&] {
    Session &s = session(handle);
    if (s.file.is_text_file()) {
      s.file.as_text_file().edit(diff, s.logger);
    } else {
      document_of(s).edit(diff, s.logger);
    }
    // an envelope may add a sheet or a slide, which is a new view
    s.service.reset();
    s.views.clear();
    return ok();
  });
}

/// The edit session of what @p handle renders; it survives the service being
/// rebuilt.
HtmlEditSession &edit_session_of(const Handle handle) {
  Session &s = warm(handle);
  if (!s.edit_session.has_value()) {
    s.edit_session = s.service->edit_session();
  }
  return *s.edit_session;
}

/// Applies one transaction of a connected page, and answers what the session
/// answers.
emscripten::val apply_transaction(const Handle handle,
                                  const std::string &transaction) {
  return guarded([&] {
    const HtmlEditSession &edit_session = edit_session_of(handle);
    // a transaction may add a sheet or a slide, which is a new view, and one
    // that failed half way changed the document all the same
    const auto render_anew = [&] {
      Session &s = session(handle);
      s.service.reset();
      s.views.clear();
    };
    try {
      const std::string result = edit_session.apply(transaction);
      render_anew();
      return ok(emscripten::val(result));
    } catch (...) {
      render_anew();
      throw;
    }
  });
}

emscripten::val edit_revision(const Handle handle) {
  return guarded([&] {
    return ok(emscripten::val(
        static_cast<double>(edit_session_of(handle).revision())));
  });
}

} // namespace

} // namespace odr::wasm

namespace odr {

HtmlConfig wasm::to_html_config(const emscripten::val &value) {
  HtmlConfig config;
  // a `blob:` frame cannot load what a view links
  config.embed_fonts = true;
  if (value.isUndefined() || value.isNull()) {
    return config;
  }

  read(value, "embedImages", config.embed_images);
  read(value, "embedFonts", config.embed_fonts);
  read(value, "allowExternalContent", config.allow_external_content);
  read(value, "editable", config.editable);
  read_enum(value, "editingScope", config.editing_scope);
  if (const emscripten::val prompt = value["editingFramePrompt"];
      !prompt.isUndefined() && !prompt.isNull()) {
    config.editing_frame_prompt = prompt.as<std::string>();
  }
  read(value, "collaborativeEditing", config.collaborative_editing);
  read(value, "keyboardNavigation", config.keyboard_navigation);
  read(value, "keyboardShortcuts", config.keyboard_shortcuts);
  if (const emscripten::val on_click = value["sheetEditOnClick"];
      !on_click.isUndefined() && !on_click.isNull()) {
    config.sheet_edit_on_click = on_click.as<bool>();
  }
  read(value, "hostMessageHandler", config.host_message_handler);
  read(value, "hostOrigin", config.host_origin);
  read(value, "textDocumentMargin", config.text_document_margin);
  read(value, "textDocumentPagination", config.text_document_pagination);
  read(value, "textDocumentPageBreaks", config.text_document_page_breaks);
  read(value, "textDocumentPageBorders", config.text_document_page_borders);
  read(value, "textDocumentPageAnimation", config.text_document_page_animation);
  read(value, "textScale", config.text_scale);
  read(value, "nameSuffix", config.name_suffix);
  read(value, "fragment", config.fragment);
  read(value, "formatHtml", config.format_html);
  read(value, "lazyLayout", config.lazy_layout);
  read(value, "spreadsheetGrid", config.spreadsheet_grid);

  read(value, "pageRangeBegin", config.page_range_begin);
  if (const emscripten::val end = value["pageRangeEnd"];
      !end.isUndefined() && !end.isNull()) {
    config.page_range_end = checked_integer<std::uint32_t>(end.as<double>());
  }

  read_enum(value, "colorScheme", config.color_scheme);
  read_enum(value, "spreadsheetGridlines", config.spreadsheet_gridlines);
  // `null` drops a limit, which is how a host renders a cut sheet in full;
  // absent leaves the default in place.
  if (const emscripten::val limit = value["spreadsheetLimit"];
      !limit.isUndefined()) {
    config.spreadsheet_limit =
        limit.isNull()
            ? std::optional<TableDimensions>()
            : std::optional(TableDimensions(
                  checked_integer<std::uint32_t>(limit["rows"].as<double>()),
                  checked_integer<std::uint32_t>(
                      limit["columns"].as<double>())));
  }
  if (const emscripten::val buffer = value["spreadsheetStyleBuffer"];
      !buffer.isUndefined() && !buffer.isNull()) {
    config.spreadsheet_style_buffer =
        checked_integer<std::uint64_t>(buffer.as<double>());
  }
  if (const emscripten::val limit = value["spreadsheetCellLimit"];
      !limit.isUndefined()) {
    // as a `number`, not a BigInt - a cell budget is nowhere near 2^53
    config.spreadsheet_cell_limit =
        limit.isNull()
            ? std::optional<std::uint64_t>()
            : std::optional(checked_integer<std::uint64_t>(limit.as<double>()));
  }
  read_enum(value, "viewportMode", config.viewport_mode);
  read_enum(value, "pageLayout", config.page_layout);
  read(value, "pageBorders", config.page_borders);
  if (const emscripten::val width = value["viewportWidth"];
      !width.isUndefined() && !width.isNull()) {
    config.viewport_width = checked_integer<std::uint32_t>(width.as<double>());
  }
  if (const emscripten::val zoom = value["initialZoom"];
      !zoom.isUndefined() && !zoom.isNull()) {
    config.initial_zoom = zoom.as<double>();
  }
  read_enum(value, "pdfTextMode", config.pdf_text_mode);
  read(value, "pdfAnnotationMarkOnSelection",
       config.pdf_annotation_mark_on_selection);
  read(value, "pdfEnforcePermissions", config.pdf_enforce_permissions);

  if (const emscripten::val sources = value["fontSources"]; sources.isArray()) {
    config.font_sources.clear();
    const auto length = sources["length"].as<std::uint32_t>();
    for (std::uint32_t i = 0; i < length; ++i) {
      if (std::optional<HtmlFontSource> source = read_font_source(sources[i]);
          source.has_value()) {
        config.font_sources.push_back(std::move(*source));
      }
    }
  }

  if (const emscripten::val margin = value["minContentMargin"];
      !margin.isUndefined() && !margin.isNull()) {
    read_measure(margin, "top", config.min_content_margin.top);
    read_measure(margin, "right", config.min_content_margin.right);
    read_measure(margin, "bottom", config.min_content_margin.bottom);
    read_measure(margin, "left", config.min_content_margin.left);
  }

  return config;
}

} // namespace odr

EMSCRIPTEN_BINDINGS(odr_html) {
  emscripten::function("configure", &odr::wasm::configure);
  emscripten::function("listViews", &odr::wasm::list_views);
  emscripten::function("renderView", &odr::wasm::render_view);
  emscripten::function("readPath", &odr::wasm::read_path);
  emscripten::function("edit", &odr::wasm::edit);
  emscripten::function("editFitting", &odr::wasm::edit_fitting);
  emscripten::function("applyTransaction", &odr::wasm::apply_transaction);
  emscripten::function("editRevision", &odr::wasm::edit_revision);
}
