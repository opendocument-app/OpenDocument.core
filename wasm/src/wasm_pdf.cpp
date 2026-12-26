#include <odr_wasm.hpp>

#include <odr/file.hpp>
#include <odr/pdf.hpp>

#include <emscripten/bind.h>

#include <cstdint>
#include <sstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

/// The pdf view as plain values: a page and an annotation are addressed by
/// index into the session's one parse, everything else is copied out.
namespace odr::wasm {

namespace {

using emscripten::val;

PdfDocument &pdf_of(Session &s) {
  if (!s.pdf.has_value()) {
    s.pdf = s.file.as_pdf_file().document(s.logger);
  }
  return *s.pdf;
}

PdfPage page_of(const Handle handle, const double index) {
  return pdf_of(session(handle)).page(checked_integer<std::size_t>(index));
}

PdfAnnotation annotation_of(const Handle handle, const double page,
                            const double index) {
  const std::vector<PdfAnnotation> annotations =
      page_of(handle, page).annotations();
  return annotations.at(checked_integer<std::size_t>(index));
}

template <typename T> val array_of(const std::vector<T> &values, auto &&to) {
  val result = val::array();
  for (const T &value : values) {
    result.call<void>("push", to(value));
  }
  return result;
}

val to_val(const PdfObjectReference &reference) {
  val result = val::object();
  result.set("id", reference.id);
  result.set("generation", reference.generation);
  return result;
}

val to_val(const PdfRect &rect) {
  val result = val::object();
  result.set("x1", rect.x1);
  result.set("y1", rect.y1);
  result.set("x2", rect.x2);
  result.set("y2", rect.y2);
  return result;
}

val to_val(const PdfMatrix &matrix) {
  val result = val::object();
  result.set("a", matrix.a);
  result.set("b", matrix.b);
  result.set("c", matrix.c);
  result.set("d", matrix.d);
  result.set("e", matrix.e);
  result.set("f", matrix.f);
  return result;
}

val to_val(const PdfPoint &point) {
  val result = val::object();
  result.set("x", point.x);
  result.set("y", point.y);
  return result;
}

val to_val(const Color &color) {
  val result = val::object();
  result.set("red", color.red);
  result.set("green", color.green);
  result.set("blue", color.blue);
  result.set("alpha", color.alpha);
  return result;
}

val to_val(const PdfSubpath &subpath) {
  val result = val::object();
  result.set("start", to_val(subpath.start));
  result.set("segments",
             array_of(subpath.segments, [](const PdfPathSegment &segment) {
               val s = val::object();
               s.set("type", static_cast<std::int32_t>(segment.type));
               s.set("control1", to_val(segment.control1));
               s.set("control2", to_val(segment.control2));
               s.set("end", to_val(segment.end));
               return s;
             }));
  result.set("closed", subpath.closed);
  return result;
}

/// `{type, value}`: a dictionary's value has no prototype, so a key such as
/// `__proto__` is an entry like any other.
val to_val(const PdfObject &object) {
  val result = val::object();
  result.set("type", static_cast<std::int32_t>(object.type()));
  switch (object.type()) {
  case PdfObjectType::null:
    result.set("value", val::null());
    break;
  case PdfObjectType::boolean:
    result.set("value", object.as_boolean());
    break;
  case PdfObjectType::integer:
    result.set("value", static_cast<double>(object.as_integer()));
    break;
  case PdfObjectType::real:
    result.set("value", object.as_real());
    break;
  case PdfObjectType::string:
    result.set("value", to_uint8_array(object.as_string()));
    break;
  case PdfObjectType::name:
    result.set("value", object.as_name());
    break;
  case PdfObjectType::array: {
    val entries = val::array();
    for (std::size_t i = 0; i < object.size(); ++i) {
      entries.call<void>("push", to_val(object.at(i)));
    }
    result.set("value", entries);
    break;
  }
  case PdfObjectType::dictionary: {
    val entries = val::global("Object").call<val>("create", val::null());
    for (const std::string &key : object.keys()) {
      entries.set(key, to_val(object.get(key)));
    }
    result.set("value", entries);
    break;
  }
  case PdfObjectType::reference:
    result.set("value", to_val(object.as_reference()));
    break;
  }
  return result;
}

val to_val(const PdfFont &font) {
  val result = val::object();
  result.set("reference",
             font.has_reference() ? to_val(font.reference()) : val::null());
  result.set("subtype", font.subtype());
  result.set("name", font.has_name() ? val(font.name()) : val::null());
  result.set("isEmbedded", font.is_embedded());
  return result;
}

val to_val(const PdfImage &image) {
  val result = val::object();
  result.set("reference", to_val(image.reference()));
  result.set("width", static_cast<double>(image.width()));
  result.set("height", static_cast<double>(image.height()));
  result.set("data", to_uint8_array(image.data()));
  result.set("mimeType", image.mime_type());
  return result;
}

val to_val(const PdfContent &content);

val content_of(const std::vector<PdfContent> &content) {
  return array_of(content, [](const PdfContent &item) { return to_val(item); });
}

struct ContentVisitor {
  val operator()(const PdfText &text) const {
    val result = val::object();
    result.set("kind", std::string("text"));
    result.set("transform", to_val(text.transform()));
    result.set("font", text.has_font() ? to_val(text.font()) : val::null());
    result.set("size", text.size());
    result.set("text", text.text());
    result.set("width", text.width());
    result.set("renderingMode",
               static_cast<std::int32_t>(text.rendering_mode()));
    result.set("fillColor", to_val(text.fill_color()));
    result.set("strokeColor", to_val(text.stroke_color()));
    result.set("fillAlpha", text.fill_alpha());
    result.set("strokeAlpha", text.stroke_alpha());
    return result;
  }

  val operator()(const PdfPath &path) const {
    val result = val::object();
    result.set("kind", std::string("path"));
    result.set("subpaths",
               array_of(path.subpaths(), [](const PdfSubpath &subpath) {
                 return to_val(subpath);
               }));
    result.set("fill", path.fill());
    result.set("stroke", path.stroke());
    result.set("evenOdd", path.even_odd());
    result.set("hasFillPattern", path.has_fill_pattern());
    result.set("fillColor", to_val(path.fill_color()));
    result.set("strokeColor", to_val(path.stroke_color()));
    result.set("fillAlpha", path.fill_alpha());
    result.set("strokeAlpha", path.stroke_alpha());
    result.set("lineWidth", path.line_width());
    result.set("lineCap", static_cast<std::int32_t>(path.line_cap()));
    result.set("lineJoin", static_cast<std::int32_t>(path.line_join()));
    result.set("miterLimit", path.miter_limit());
    result.set("dashArray", array_of(path.dash_array(), [](const double dash) {
                 return val(dash);
               }));
    result.set("dashPhase", path.dash_phase());
    return result;
  }

  val operator()(const PdfImageDraw &draw) const {
    val result = val::object();
    result.set("kind", std::string("image"));
    result.set("transform", to_val(draw.transform()));
    result.set("alpha", draw.alpha());
    // The draw of an image XObject has its bytes: one copy serves both.
    const val image = draw.has_image() ? to_val(draw.image()) : val::null();
    result.set("data",
               draw.has_image() ? image["data"] : to_uint8_array(draw.data()));
    result.set("mimeType", draw.mime_type());
    result.set("image", image);
    return result;
  }

  val operator()(const PdfShadingFill &shading) const {
    val result = val::object();
    result.set("kind", std::string("shading"));
    result.set("transform", to_val(shading.transform()));
    result.set("alpha", shading.alpha());
    return result;
  }

  val operator()(const PdfGroup &group) const {
    val result = val::object();
    result.set("kind", std::string("group"));
    result.set("content", content_of(group.content()));
    result.set("alpha", group.alpha());
    return result;
  }
};

val to_val(const PdfContent &content) {
  return std::visit(ContentVisitor{}, content);
}

val page_info(const PdfPage &page) {
  val result = val::object();
  result.set("index", static_cast<double>(page.index()));
  result.set("reference", to_val(page.reference()));
  result.set("mediaBox", to_val(page.media_box()));
  result.set("cropBox", to_val(page.crop_box()));
  result.set("rotation", page.rotation());
  return result;
}

val annotation_info(const PdfAnnotation &annotation) {
  val result = val::object();
  result.set("reference", annotation.has_reference()
                              ? to_val(annotation.reference())
                              : val::null());
  result.set("subtype", annotation.subtype());
  result.set("rect",
             annotation.has_rect() ? to_val(annotation.rect()) : val::null());
  result.set("contents", annotation.has_contents() ? val(annotation.contents())
                                                   : val::null());
  result.set("color",
             annotation.has_color() ? to_val(annotation.color()) : val::null());
  return result;
}

val pdf_page_count(const Handle handle) {
  return guarded([&] {
    return ok(val(static_cast<double>(pdf_of(session(handle)).page_count())));
  });
}

val pdf_page(const Handle handle, const double index) {
  return guarded([&] { return ok(page_info(page_of(handle, index))); });
}

val pdf_trailer(const Handle handle) {
  return guarded([&] { return ok(to_val(pdf_of(session(handle)).trailer())); });
}

val pdf_catalog(const Handle handle) {
  return guarded([&] { return ok(to_val(pdf_of(session(handle)).catalog())); });
}

val pdf_object(const Handle handle, const double id, const double generation) {
  return guarded([&] {
    return ok(to_val(pdf_of(session(handle))
                         .object(PdfObjectReference(
                             checked_integer<std::uint32_t>(id),
                             checked_integer<std::uint16_t>(generation)))));
  });
}

val pdf_page_object(const Handle handle, const double index) {
  return guarded([&] { return ok(to_val(page_of(handle, index).object())); });
}

val pdf_page_annotations(const Handle handle, const double index) {
  return guarded([&] {
    return ok(array_of(page_of(handle, index).annotations(),
                       [](const PdfAnnotation &annotation) {
                         return annotation_info(annotation);
                       }));
  });
}

val pdf_page_fonts(const Handle handle, const double index) {
  return guarded([&] {
    return ok(array_of(page_of(handle, index).fonts(),
                       [](const PdfFont &font) { return to_val(font); }));
  });
}

val pdf_page_images(const Handle handle, const double index) {
  return guarded([&] {
    return ok(array_of(page_of(handle, index).images(),
                       [](const PdfImage &image) { return to_val(image); }));
  });
}

val pdf_page_content(const Handle handle, const double index) {
  return guarded(
      [&] { return ok(content_of(page_of(handle, index).content())); });
}

val pdf_annotation_content(const Handle handle, const double page,
                           const double index) {
  return guarded([&] {
    return ok(content_of(annotation_of(handle, page, index).content()));
  });
}

val pdf_annotation_object(const Handle handle, const double page,
                          const double index) {
  return guarded(
      [&] { return ok(to_val(annotation_of(handle, page, index).object())); });
}

/// Each of @p pages is `{handle, index, rotation}`, a blank one without the
/// first two.
val write_pdf(const val &pages) {
  return guarded([&] {
    std::vector<PdfPageEdit> edits;
    for (const val &page : emscripten::vecFromJSArray<val>(pages)) {
      const PdfPageEdit edit =
          page["handle"].isUndefined()
              ? PdfPageEdit::blank()
              : PdfPageEdit::of(page_of(page["handle"].as<Handle>(),
                                        page["index"].as<double>()));
      edits.push_back(edit.rotated(
          checked_integer<std::int32_t>(page["rotation"].as<double>())));
    }
    std::ostringstream out;
    odr::write_pdf(edits, out);
    return ok(to_uint8_array(std::move(out).str()));
  });
}

} // namespace

} // namespace odr::wasm

EMSCRIPTEN_BINDINGS(odr_pdf) {
  emscripten::function("pdfPageCount", &odr::wasm::pdf_page_count);
  emscripten::function("pdfPage", &odr::wasm::pdf_page);
  emscripten::function("pdfTrailer", &odr::wasm::pdf_trailer);
  emscripten::function("pdfCatalog", &odr::wasm::pdf_catalog);
  emscripten::function("pdfObject", &odr::wasm::pdf_object);
  emscripten::function("pdfPageObject", &odr::wasm::pdf_page_object);
  emscripten::function("pdfPageAnnotations", &odr::wasm::pdf_page_annotations);
  emscripten::function("pdfPageFonts", &odr::wasm::pdf_page_fonts);
  emscripten::function("pdfPageImages", &odr::wasm::pdf_page_images);
  emscripten::function("pdfPageContent", &odr::wasm::pdf_page_content);
  emscripten::function("pdfAnnotationContent",
                       &odr::wasm::pdf_annotation_content);
  emscripten::function("pdfAnnotationObject",
                       &odr::wasm::pdf_annotation_object);
  emscripten::function("writePdf", &odr::wasm::write_pdf);
}
