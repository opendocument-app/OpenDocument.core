#include <odr_wasm.hpp>

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/quantity.hpp>

#include <odr/internal/common/edit_replay.hpp>
#include <odr/internal/util/document_util.hpp>

#include <emscripten/bind.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace odr::wasm {

namespace {

/// `capabilities()` narrowed to this document, or `TextFile::is_savable`.
emscripten::val is_editable(const Handle handle) {
  return guarded([&] {
    Session &s = session(handle);
    if (s.file.is_text_file()) {
      return ok(emscripten::val(s.file.as_text_file().is_savable()));
    }
    return ok(emscripten::val(document_of(s).is_editable()));
  });
}

/// Null for a plain text file and for a document stating none.
emscripten::val locale(const Handle handle) {
  return guarded([&] {
    Session &s = session(handle);
    if (s.file.is_text_file()) {
      return ok(emscripten::val::null());
    }
    const std::optional<std::string> result = document_of(s).locale();
    return ok(result.has_value() ? emscripten::val(*result)
                                 : emscripten::val::null());
  });
}

emscripten::val is_savable(const Handle handle, const bool encrypted) {
  return guarded([&] {
    Session &s = session(handle);
    if (s.file.is_text_file()) {
      return ok(
          emscripten::val(!encrypted && s.file.as_text_file().is_savable()));
    }
    return ok(emscripten::val(document_of(s).is_savable(encrypted)));
  });
}

/// A plain text file has no password to remove.
emscripten::val remove_password(const Handle handle) {
  return guarded([&] {
    Session &s = session(handle);
    if (!s.file.is_text_file()) {
      document_of(s).remove_password();
    }
    return ok(emscripten::val::undefined());
  });
}

/// Nothing; throws `WrongDocumentType` where @p as fails, so `js/index.js`
/// hands out a handle only for its own type.
template <auto as> emscripten::val check_document_type(const Handle handle) {
  return guarded([&] {
    std::ignore = (document_of(session(handle)).*as)();
    return ok(emscripten::val::null());
  });
}

/// `{changed, circular, unevaluated}`, each a list of `{sheet, column, row}`.
emscripten::val recalculate(const Handle handle) {
  return guarded([&] {
    const Document &document = document_of(session(handle));
    const Recalculation result =
        document.document_type() == DocumentType::spreadsheet
            ? document.as_spreadsheet().recalculate()
            : Recalculation();
    const auto list = [](const std::vector<SheetPosition> &positions) {
      emscripten::val array = emscripten::val::array();
      for (const SheetPosition &position : positions) {
        emscripten::val entry = emscripten::val::object();
        entry.set("sheet", position.sheet);
        entry.set("column", position.cell.column);
        entry.set("row", position.cell.row);
        array.call<void>("push", entry);
      }
      return array;
    };
    emscripten::val object = emscripten::val::object();
    object.set("changed", list(result.changed()));
    object.set("circular", list(result.circular()));
    object.set("unevaluated", list(result.unevaluated()));
    return ok(object);
  });
}

/// Resolves a rendered `data-odr-id`; rejects invalid or absent identifiers.
/// Ids cross the boundary instead of elements because a number needs no handle.
Element element_of(Session &session, const double identifier) {
  const Element element = document_of(session).element_by_id(
      checked_integer<ElementIdentifier>(identifier));
  if (!element) {
    throw std::invalid_argument("element not found");
  }
  return element;
}

double id_of(const Element &element) {
  return static_cast<double>(element.identifier());
}

/// A sheet or slide inserted, removed or moved changes the views, so the next
/// `listViews` translates again.
void drop_views(Session &session) {
  session.service.reset();
  session.views.clear();
}

/// A removed sheet or slide takes its view along.
emscripten::val remove_element(const Handle handle, const double identifier) {
  return guarded([&] {
    Session &s = session(handle);
    const Element element = element_of(s, identifier);
    const ElementType type = element.type();
    document_of(s).remove(element);
    if (type == ElementType::sheet || type == ElementType::slide) {
      drop_views(s);
    }
    return ok();
  });
}

emscripten::val insert_text_before(const Handle handle, const double anchor,
                                   const std::string &text) {
  return guarded([&] {
    Session &s = session(handle);
    return ok(emscripten::val(id_of(document_of(s).insert_text_before(
        element_of(s, anchor).as_text(), text))));
  });
}

emscripten::val insert_text_after(const Handle handle, const double anchor,
                                  const std::string &text) {
  return guarded([&] {
    Session &s = session(handle);
    return ok(emscripten::val(id_of(document_of(s).insert_text_after(
        element_of(s, anchor).as_text(), text))));
  });
}

emscripten::val append_text(const Handle handle, const double parent,
                            const std::string &text) {
  return guarded([&] {
    Session &s = session(handle);
    return ok(emscripten::val(
        id_of(document_of(s).append_text(element_of(s, parent), text))));
  });
}

/// @p style, a JS object, as the style ops of an envelope spell it.
nlohmann::json style_json(const emscripten::val style) {
  if (style.isUndefined() || style.isNull() ||
      style.typeOf().as<std::string>() != "object") {
    throw std::invalid_argument("a style takes an object");
  }
  return nlohmann::json::parse(
      emscripten::val::global("JSON").call<std::string>("stringify", style));
}

std::uint32_t index_of(const double index) {
  return checked_integer<std::uint32_t>(index);
}

/// The @p ordinal -th sheet, as an op names one.
Sheet sheet_at(Session &s, const double ordinal) {
  std::uint32_t seen = 0;
  const std::uint32_t wanted = index_of(ordinal);
  for (const Element child : document_of(s).root_element().children()) {
    if (child.type() == ElementType::sheet && seen++ == wanted) {
      return child.as_sheet();
    }
  }
  throw std::invalid_argument("sheet " + std::to_string(wanted) + " not found");
}

emscripten::val set_text_style(const Handle handle, const double id,
                               const emscripten::val style) {
  return guarded([&] {
    const Text text = element_of(session(handle), id).as_text();
    if (!text) {
      throw std::invalid_argument("not a text element");
    }
    text.set_style(internal::parse_text_style(style_json(style)));
    return ok();
  });
}

emscripten::val set_paragraph_style(const Handle handle, const double id,
                                    const emscripten::val style) {
  return guarded([&] {
    const Paragraph paragraph = element_of(session(handle), id).as_paragraph();
    if (!paragraph) {
      throw std::invalid_argument("not a paragraph");
    }
    internal::set_paragraph_style(paragraph, style_json(style));
    return ok();
  });
}

emscripten::val paragraph_list(const Handle handle, const double id) {
  return guarded([&] {
    const Paragraph paragraph = element_of(session(handle), id).as_paragraph();
    if (!paragraph) {
      throw std::invalid_argument("not a paragraph");
    }
    return ok(emscripten::val(internal::paragraph_list_json(paragraph).dump()));
  });
}

emscripten::val set_paragraph_list(const Handle handle, const double id,
                                   const emscripten::val list) {
  return guarded([&] {
    const Paragraph paragraph = element_of(session(handle), id).as_paragraph();
    if (!paragraph) {
      throw std::invalid_argument("not a paragraph");
    }
    if (const std::optional<ParagraphList> parsed =
            internal::parse_paragraph_list(
                list.isNull() ? nlohmann::json(nullptr) : style_json(list));
        parsed.has_value()) {
      paragraph.set_list(*parsed);
    } else {
      paragraph.remove_list();
    }
    return ok();
  });
}

/// The item the paragraph @p id opens, null where it is in no list.
ListItem item_of(const Handle handle, const double id) {
  const Paragraph paragraph = element_of(session(handle), id).as_paragraph();
  if (!paragraph) {
    throw std::invalid_argument("not a paragraph");
  }
  return paragraph.parent().as_list_item();
}

emscripten::val list_item_count(const Handle handle, const double id) {
  return guarded([&] {
    const std::optional<ListCount> count = item_of(handle, id).count();
    return ok(emscripten::val(
        count.has_value() ? internal::list_count_json(*count).dump() : "null"));
  });
}

emscripten::val list_definition(const Handle handle, const double id) {
  return guarded([&] {
    const ListItem item = item_of(handle, id);
    const std::optional<ListDefinition> definition =
        item ? item.parent().as_list().definition() : std::nullopt;
    return ok(
        emscripten::val(definition.has_value()
                            ? internal::list_definition_json(*definition).dump()
                            : "null"));
  });
}

emscripten::val list_start(const Handle handle, const double id) {
  return guarded([&] {
    const std::optional<std::uint32_t> start =
        element_of(session(handle), id).as_paragraph().list_start();
    return ok(start.has_value() ? emscripten::val(*start)
                                : emscripten::val::null());
  });
}

emscripten::val set_list_start(const Handle handle, const double id,
                               const emscripten::val start) {
  return guarded([&] {
    const Paragraph paragraph = element_of(session(handle), id).as_paragraph();
    if (start.isNull()) {
      paragraph.set_list_start(std::nullopt);
      return ok();
    }
    if (!start.isNumber()) {
      throw std::invalid_argument("a list start is a number or null");
    }
    paragraph.set_list_start(index_of(start.as<double>()));
    return ok();
  });
}

emscripten::val list_label(const Handle handle, const double id) {
  return guarded([&] {
    return ok(emscripten::val(
        internal::list_label_json(
            element_of(session(handle), id).as_paragraph().list_label())
            .dump()));
  });
}

emscripten::val set_list_label(const Handle handle, const double id,
                               const emscripten::val label) {
  return guarded([&] {
    element_of(session(handle), id)
        .as_paragraph()
        .set_list_label(internal::parse_list_label(style_json(label)));
    return ok();
  });
}

emscripten::val set_cell_style(const Handle handle, const double sheet,
                               const double column, const double row,
                               const emscripten::val style) {
  return guarded([&] {
    const auto [cell_style, text_style] =
        internal::parse_cell_style(style_json(style));
    sheet_at(session(handle), sheet)
        .set_cell_style(index_of(column), index_of(row), cell_style,
                        text_style);
    return ok();
  });
}

emscripten::val set_row_style(const Handle handle, const double sheet,
                              const double row, const emscripten::val style) {
  return guarded([&] {
    const auto [cell_style, text_style] =
        internal::parse_cell_style(style_json(style));
    sheet_at(session(handle), sheet)
        .set_row_style(index_of(row), cell_style, text_style);
    return ok();
  });
}

emscripten::val set_column_style(const Handle handle, const double sheet,
                                 const double column,
                                 const emscripten::val style) {
  return guarded([&] {
    const auto [cell_style, text_style] =
        internal::parse_cell_style(style_json(style));
    sheet_at(session(handle), sheet)
        .set_column_style(index_of(column), cell_style, text_style);
    return ok();
  });
}

/// A row or column operation; @p axis names its index.
emscripten::val edit_structure(const Handle handle, const std::string &op,
                               const double sheet, const double index,
                               const double count) {
  return guarded([&] {
    const Sheet target = sheet_at(session(handle), sheet);
    const std::uint32_t at = index_of(index);
    const std::uint32_t n = index_of(count);
    if (op == "insertRows") {
      target.insert_rows(at, n);
    } else if (op == "deleteRows") {
      target.delete_rows(at, n);
    } else if (op == "insertColumns") {
      target.insert_columns(at, n);
    } else {
      target.delete_columns(at, n);
    }
    return ok();
  });
}

emscripten::val insert_rows(const Handle handle, const double sheet,
                            const double row, const double count) {
  return edit_structure(handle, "insertRows", sheet, row, count);
}

emscripten::val delete_rows(const Handle handle, const double sheet,
                            const double row, const double count) {
  return edit_structure(handle, "deleteRows", sheet, row, count);
}

emscripten::val insert_columns(const Handle handle, const double sheet,
                               const double column, const double count) {
  return edit_structure(handle, "insertColumns", sheet, column, count);
}

emscripten::val delete_columns(const Handle handle, const double sheet,
                               const double column, const double count) {
  return edit_structure(handle, "deleteColumns", sheet, column, count);
}

/// @p after of 0 is `null_element_id`: split before every child.
emscripten::val split_paragraph(const Handle handle, const double paragraph,
                                const double after) {
  return guarded([&] {
    Session &s = session(handle);
    return ok(emscripten::val(id_of(document_of(s).split_paragraph(
        element_of(s, paragraph).as_paragraph(),
        after == 0 ? Element() : element_of(s, after)))));
  });
}

emscripten::val merge_paragraph_with_next(const Handle handle,
                                          const double paragraph) {
  return guarded([&] {
    Session &s = session(handle);
    document_of(s).merge_paragraph_with_next(
        element_of(s, paragraph).as_paragraph());
    return ok();
  });
}

emscripten::val insert_paragraph_after(const Handle handle,
                                       const double paragraph) {
  return guarded([&] {
    Session &s = session(handle);
    return ok(emscripten::val(id_of(document_of(s).insert_paragraph_after(
        element_of(s, paragraph).as_paragraph()))));
  });
}

emscripten::val insert_sheet(const Handle handle, const double index,
                             const std::string &name) {
  return guarded([&] {
    Session &s = session(handle);
    std::ignore = document_of(s).as_spreadsheet().insert_sheet(
        checked_integer<std::uint32_t>(index), name);
    drop_views(s);
    return ok();
  });
}

/// Sheets have no ids here, so these name one by its position.
emscripten::val remove_sheet(const Handle handle, const double sheet) {
  return guarded([&] {
    Session &s = session(handle);
    document_of(s).remove(sheet_at(s, sheet));
    drop_views(s);
    return ok();
  });
}

emscripten::val move_sheet(const Handle handle, const double sheet,
                           const double index) {
  return guarded([&] {
    Session &s = session(handle);
    document_of(s).as_spreadsheet().move_sheet(sheet_at(s, sheet),
                                               index_of(index));
    drop_views(s);
    return ok();
  });
}

emscripten::val move_slide(const Handle handle, const double identifier,
                           const double index) {
  return guarded([&] {
    Session &s = session(handle);
    document_of(s).as_presentation().move_slide(
        element_of(s, identifier).as_slide(),
        checked_integer<std::uint32_t>(index));
    drop_views(s);
    return ok();
  });
}

/// `[{name, placeholders: [{x, y, width, height}]}]`: each layout's frames,
/// the lengths as `Measure` spells them.
emscripten::val slide_layouts(const Handle handle) {
  const auto length = [](const std::optional<Measure> &value) {
    return value.has_value() ? value->to_string() : std::string();
  };
  return guarded([&] {
    emscripten::val result = emscripten::val::array();
    for (const Slide &layout :
         document_of(session(handle)).as_presentation().slide_layouts()) {
      emscripten::val placeholders = emscripten::val::array();
      for (const Element child : layout.children()) {
        const Frame frame = child.as_frame();
        emscripten::val entry = emscripten::val::object();
        entry.set("x", length(frame.x()));
        entry.set("y", length(frame.y()));
        entry.set("width", length(frame.width()));
        entry.set("height", length(frame.height()));
        placeholders.call<void>("push", entry);
      }
      emscripten::val entry = emscripten::val::object();
      entry.set("name", layout.name());
      entry.set("placeholders", placeholders);
      result.call<void>("push", entry);
    }
    return ok(result);
  });
}

/// `{id, frames, paragraphs}`, as the `insertSlide` op names them: the slide,
/// then per placeholder its frame and its empty paragraph.
emscripten::val insert_slide(const Handle handle, const double index,
                             const double layout) {
  return guarded([&] {
    Session &s = session(handle);
    const Slide slide = document_of(s).as_presentation().insert_slide(
        checked_integer<std::uint32_t>(index),
        checked_integer<std::uint32_t>(layout));
    emscripten::val frames = emscripten::val::array();
    emscripten::val paragraphs = emscripten::val::array();
    for (const Element child : slide.children()) {
      frames.call<void>("push", id_of(child));
      paragraphs.call<void>(
          "push", id_of(internal::util::document::first_paragraph_in(child)));
    }
    emscripten::val result = emscripten::val::object();
    result.set("id", id_of(slide));
    result.set("frames", frames);
    result.set("paragraphs", paragraphs);
    drop_views(s);
    return ok(result);
  });
}

/// `{id, paragraph}`, as the `insertTextBox` op names them.
emscripten::val insert_text_box(const Handle handle, const double page,
                                const std::string &x, const std::string &y,
                                const std::string &width,
                                const std::string &height) {
  return guarded([&] {
    Session &s = session(handle);
    const Document &document = document_of(s);
    const Frame box = document.document_type() == DocumentType::presentation
                          ? document.as_presentation().insert_text_box(
                                element_of(s, page), Measure(x), Measure(y),
                                Measure(width), Measure(height))
                          : document.as_drawing().insert_text_box(
                                element_of(s, page), Measure(x), Measure(y),
                                Measure(width), Measure(height));
    emscripten::val result = emscripten::val::object();
    result.set("id", id_of(box));
    result.set("paragraph",
               id_of(internal::util::document::first_paragraph_in(box)));
    return ok(result);
  });
}

/// @p target is a sheet's ordinal in a spreadsheet, else the id of the
/// paragraph or the page that takes the stroke.
emscripten::val insert_stroke(const Handle handle, const double target,
                              const emscripten::val points,
                              const std::string &color,
                              const std::string &width) {
  return guarded([&] {
    if (points.isUndefined() || points.isNull()) {
      throw std::invalid_argument("a stroke takes points");
    }
    Session &s = session(handle);
    const Document &document = document_of(s);
    const std::vector<double> coordinates =
        emscripten::convertJSArrayToNumberVector<double>(points);
    const Color ink = internal::parse_color(color);
    const Measure wide(width);
    const auto insert = [&] {
      switch (document.document_type()) {
      case DocumentType::spreadsheet:
        return document.as_spreadsheet().insert_stroke(sheet_at(s, target),
                                                       coordinates, ink, wide);
      case DocumentType::presentation:
        return document.as_presentation().insert_stroke(element_of(s, target),
                                                        coordinates, ink, wide);
      case DocumentType::drawing:
        return document.as_drawing().insert_stroke(element_of(s, target),
                                                   coordinates, ink, wide);
      default:
        return document.insert_stroke(element_of(s, target).as_paragraph(),
                                      coordinates, ink, wide);
      }
    };
    return ok(emscripten::val(id_of(insert())));
  });
}

/// The document's bytes; there is no filesystem to save to.
emscripten::val save(const Handle handle) {
  return guarded([&] {
    Session &s = session(handle);
    std::ostringstream out;
    if (s.file.is_text_file()) {
      s.file.as_text_file().save(out);
    } else {
      document_of(s).save(out);
    }
    return ok(to_uint8_array(out.str()));
  });
}

emscripten::val save_encrypted(const Handle handle,
                               const std::string &password) {
  return guarded([&] {
    Session &s = session(handle);
    if (s.file.is_text_file()) {
      throw UnsupportedOperation();
    }
    std::ostringstream out;
    document_of(s).save(out, password);
    return ok(to_uint8_array(out.str()));
  });
}

} // namespace

} // namespace odr::wasm

EMSCRIPTEN_BINDINGS(odr_document) {
  emscripten::function(
      "asTextDocument",
      &odr::wasm::check_document_type<&odr::Document::as_text_document>);
  emscripten::function(
      "asSpreadsheet",
      &odr::wasm::check_document_type<&odr::Document::as_spreadsheet>);
  emscripten::function(
      "asPresentation",
      &odr::wasm::check_document_type<&odr::Document::as_presentation>);
  emscripten::function(
      "asDrawing", &odr::wasm::check_document_type<&odr::Document::as_drawing>);
  emscripten::function("isEditable", &odr::wasm::is_editable);
  emscripten::function("isSavable", &odr::wasm::is_savable);
  emscripten::function("removePassword", &odr::wasm::remove_password);
  emscripten::function("locale", &odr::wasm::locale);
  emscripten::function("recalculate", &odr::wasm::recalculate);
  emscripten::function("removeElement", &odr::wasm::remove_element);
  emscripten::function("insertTextBefore", &odr::wasm::insert_text_before);
  emscripten::function("insertTextAfter", &odr::wasm::insert_text_after);
  emscripten::function("appendText", &odr::wasm::append_text);
  emscripten::function("setTextStyle", &odr::wasm::set_text_style);
  emscripten::function("setCellStyle", &odr::wasm::set_cell_style);
  emscripten::function("setRowStyle", &odr::wasm::set_row_style);
  emscripten::function("setColumnStyle", &odr::wasm::set_column_style);
  emscripten::function("insertRows", &odr::wasm::insert_rows);
  emscripten::function("deleteRows", &odr::wasm::delete_rows);
  emscripten::function("insertColumns", &odr::wasm::insert_columns);
  emscripten::function("deleteColumns", &odr::wasm::delete_columns);
  emscripten::function("setParagraphStyle", &odr::wasm::set_paragraph_style);
  emscripten::function("paragraphList", &odr::wasm::paragraph_list);
  emscripten::function("setParagraphList", &odr::wasm::set_paragraph_list);
  emscripten::function("listItemCount", &odr::wasm::list_item_count);
  emscripten::function("listDefinition", &odr::wasm::list_definition);
  emscripten::function("listStart", &odr::wasm::list_start);
  emscripten::function("setListStart", &odr::wasm::set_list_start);
  emscripten::function("listLabel", &odr::wasm::list_label);
  emscripten::function("setListLabel", &odr::wasm::set_list_label);
  emscripten::function("splitParagraph", &odr::wasm::split_paragraph);
  emscripten::function("mergeParagraphWithNext",
                       &odr::wasm::merge_paragraph_with_next);
  emscripten::function("insertParagraphAfter",
                       &odr::wasm::insert_paragraph_after);
  emscripten::function("insertSheet", &odr::wasm::insert_sheet);
  emscripten::function("removeSheet", &odr::wasm::remove_sheet);
  emscripten::function("moveSheet", &odr::wasm::move_sheet);
  emscripten::function("moveSlide", &odr::wasm::move_slide);
  emscripten::function("slideLayouts", &odr::wasm::slide_layouts);
  emscripten::function("insertSlide", &odr::wasm::insert_slide);
  emscripten::function("insertTextBox", &odr::wasm::insert_text_box);
  emscripten::function("insertStroke", &odr::wasm::insert_stroke);
  emscripten::function("save", &odr::wasm::save);
  emscripten::function("saveEncrypted", &odr::wasm::save_encrypted);
}
