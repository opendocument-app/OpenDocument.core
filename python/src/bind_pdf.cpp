#include "bindings.hpp"

#include <odr/pdf.hpp>

#include <pybind11/operators.h>
#include <pybind11/stl.h>

#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace py = pybind11;

namespace {

/// A pdf name is bytes, not always UTF-8, which pybind11's own conversion
/// raises on.
py::str to_str(const std::string &string) {
  return py::reinterpret_steal<py::str>(
      PyUnicode_DecodeUTF8(string.data(), std::ssize(string), "replace"));
}

template <typename Handle> auto string_of(std::string (Handle::*get)() const) {
  return [get](const Handle &handle) { return to_str((handle.*get)()); };
}

/// A `has_x` and `x` pair, as one getter that answers `None`.
template <typename Handle, typename Value>
auto optional_of(bool (Handle::*has)() const, Value (Handle::*get)() const) {
  using Result =
      std::conditional_t<std::is_same_v<Value, std::string>, py::str, Value>;
  return [has, get](const Handle &handle) -> std::optional<Result> {
    if (!(handle.*has)()) {
      return std::nullopt;
    }
    if constexpr (std::is_same_v<Value, std::string>) {
      return to_str((handle.*get)());
    } else {
      return (handle.*get)();
    }
  };
}

std::string rect_repr(const odr::PdfRect &rect) {
  return "PdfRect(" + std::to_string(rect.x1) + ", " + std::to_string(rect.y1) +
         ", " + std::to_string(rect.x2) + ", " + std::to_string(rect.y2) + ")";
}

} // namespace

void odr_python::bind_pdf(py::module_ &m) {
  py::enum_<odr::PdfObjectType>(m, "PdfObjectType")
      .value("null", odr::PdfObjectType::null)
      .value("boolean", odr::PdfObjectType::boolean)
      .value("integer", odr::PdfObjectType::integer)
      .value("real", odr::PdfObjectType::real)
      .value("string", odr::PdfObjectType::string)
      .value("name", odr::PdfObjectType::name)
      .value("array", odr::PdfObjectType::array)
      .value("dictionary", odr::PdfObjectType::dictionary)
      .value("reference", odr::PdfObjectType::reference);

  py::enum_<odr::PdfTextRenderingMode>(m, "PdfTextRenderingMode")
      .value("fill", odr::PdfTextRenderingMode::fill)
      .value("stroke", odr::PdfTextRenderingMode::stroke)
      .value("fill_stroke", odr::PdfTextRenderingMode::fill_stroke)
      .value("invisible", odr::PdfTextRenderingMode::invisible)
      .value("fill_clip", odr::PdfTextRenderingMode::fill_clip)
      .value("stroke_clip", odr::PdfTextRenderingMode::stroke_clip)
      .value("fill_stroke_clip", odr::PdfTextRenderingMode::fill_stroke_clip)
      .value("clip", odr::PdfTextRenderingMode::clip);

  py::enum_<odr::PdfLineCap>(m, "PdfLineCap")
      .value("butt", odr::PdfLineCap::butt)
      .value("round", odr::PdfLineCap::round)
      .value("projecting_square", odr::PdfLineCap::projecting_square);

  py::enum_<odr::PdfLineJoin>(m, "PdfLineJoin")
      .value("miter", odr::PdfLineJoin::miter)
      .value("round", odr::PdfLineJoin::round)
      .value("bevel", odr::PdfLineJoin::bevel);

  py::enum_<odr::PdfPathSegmentType>(m, "PdfPathSegmentType")
      .value("line", odr::PdfPathSegmentType::line)
      .value("cubic", odr::PdfPathSegmentType::cubic);

  py::class_<odr::PdfObjectReference>(m, "PdfObjectReference")
      .def(py::init<std::uint32_t, std::uint16_t>(), py::arg("id"),
           py::arg("generation") = 0)
      .def_readonly("id", &odr::PdfObjectReference::id)
      .def_readonly("generation", &odr::PdfObjectReference::generation)
      .def("to_string", &odr::PdfObjectReference::to_string)
      .def(py::self == py::self)
      .def(py::self < py::self)
      .def("__hash__", &odr::PdfObjectReference::hash)
      .def("__str__", &odr::PdfObjectReference::to_string)
      .def("__repr__", [](const odr::PdfObjectReference &reference) {
        return "PdfObjectReference(" + std::to_string(reference.id) + ", " +
               std::to_string(reference.generation) + ")";
      });

  py::class_<odr::PdfRect>(m, "PdfRect")
      .def_readonly("x1", &odr::PdfRect::x1)
      .def_readonly("y1", &odr::PdfRect::y1)
      .def_readonly("x2", &odr::PdfRect::x2)
      .def_readonly("y2", &odr::PdfRect::y2)
      .def("width", &odr::PdfRect::width)
      .def("height", &odr::PdfRect::height)
      .def(py::self == py::self)
      .def("__repr__", &rect_repr);

  py::class_<odr::PdfMatrix>(m, "PdfMatrix")
      .def_readonly("a", &odr::PdfMatrix::a)
      .def_readonly("b", &odr::PdfMatrix::b)
      .def_readonly("c", &odr::PdfMatrix::c)
      .def_readonly("d", &odr::PdfMatrix::d)
      .def_readonly("e", &odr::PdfMatrix::e)
      .def_readonly("f", &odr::PdfMatrix::f)
      .def(py::self == py::self);

  py::class_<odr::PdfPoint>(m, "PdfPoint")
      .def_readonly("x", &odr::PdfPoint::x)
      .def_readonly("y", &odr::PdfPoint::y)
      .def(py::self == py::self);

  py::class_<odr::PdfPathSegment>(m, "PdfPathSegment")
      .def_readonly("type", &odr::PdfPathSegment::type)
      .def_readonly("control1", &odr::PdfPathSegment::control1)
      .def_readonly("control2", &odr::PdfPathSegment::control2)
      .def_readonly("end", &odr::PdfPathSegment::end)
      .def(py::self == py::self);

  py::class_<odr::PdfSubpath>(m, "PdfSubpath")
      .def_readonly("start", &odr::PdfSubpath::start)
      .def_readonly("segments", &odr::PdfSubpath::segments)
      .def_readonly("closed", &odr::PdfSubpath::closed)
      .def(py::self == py::self);

  py::class_<odr::PdfObject>(m, "PdfObject")
      .def("type", &odr::PdfObject::type)
      .def("is_null", &odr::PdfObject::is_null)
      .def("as_boolean", &odr::PdfObject::as_boolean)
      .def("as_integer", &odr::PdfObject::as_integer)
      .def("as_real", &odr::PdfObject::as_real)
      .def(
          "as_string",
          [](const odr::PdfObject &object) {
            return py::bytes(object.as_string());
          },
          "The bytes, decrypted.")
      .def("as_name", string_of(&odr::PdfObject::as_name))
      .def("as_reference", &odr::PdfObject::as_reference)
      .def("size", &odr::PdfObject::size)
      .def("at", &odr::PdfObject::at, py::arg("index"))
      .def("keys",
           [](const odr::PdfObject &object) {
             std::vector<py::str> result;
             for (const std::string &key : object.keys()) {
               result.push_back(to_str(key));
             }
             return result;
           })
      .def("has_key", &odr::PdfObject::has_key, py::arg("key"))
      .def("get", &odr::PdfObject::get, py::arg("key"),
           "A null object where the dictionary has no `key`.")
      .def("resolve", &odr::PdfObject::resolve);

  py::class_<odr::PdfFont>(m, "PdfFont")
      .def(py::self == py::self)
      .def("reference",
           optional_of(&odr::PdfFont::has_reference, &odr::PdfFont::reference),
           "`None` for a font written directly into its resources.")
      .def("subtype", string_of(&odr::PdfFont::subtype))
      .def("name", optional_of(&odr::PdfFont::has_name, &odr::PdfFont::name),
           "`/BaseFont`, or `None` where the font states none.")
      .def("is_embedded", &odr::PdfFont::is_embedded)
      .def("object", &odr::PdfFont::object);

  py::class_<odr::PdfImage>(m, "PdfImage")
      .def(py::self == py::self)
      .def("reference", &odr::PdfImage::reference)
      .def("width", &odr::PdfImage::width)
      .def("height", &odr::PdfImage::height)
      .def("data",
           [](const odr::PdfImage &image) { return py::bytes(image.data()); })
      .def("mime_type", &odr::PdfImage::mime_type)
      .def("object", &odr::PdfImage::object);

  py::class_<odr::PdfText>(m, "PdfText")
      .def("transform", &odr::PdfText::transform)
      .def("font", optional_of(&odr::PdfText::has_font, &odr::PdfText::font))
      .def("size", &odr::PdfText::size)
      .def("text", &odr::PdfText::text)
      .def("width", &odr::PdfText::width)
      .def("rendering_mode", &odr::PdfText::rendering_mode)
      .def("fill_color", &odr::PdfText::fill_color)
      .def("stroke_color", &odr::PdfText::stroke_color)
      .def("fill_alpha", &odr::PdfText::fill_alpha)
      .def("stroke_alpha", &odr::PdfText::stroke_alpha);

  py::class_<odr::PdfPath>(m, "PdfPath")
      .def("subpaths", &odr::PdfPath::subpaths)
      .def("fill", &odr::PdfPath::fill)
      .def("stroke", &odr::PdfPath::stroke)
      .def("even_odd", &odr::PdfPath::even_odd)
      .def("has_fill_pattern", &odr::PdfPath::has_fill_pattern)
      .def("fill_color", &odr::PdfPath::fill_color)
      .def("stroke_color", &odr::PdfPath::stroke_color)
      .def("fill_alpha", &odr::PdfPath::fill_alpha)
      .def("stroke_alpha", &odr::PdfPath::stroke_alpha)
      .def("line_width", &odr::PdfPath::line_width)
      .def("line_cap", &odr::PdfPath::line_cap)
      .def("line_join", &odr::PdfPath::line_join)
      .def("miter_limit", &odr::PdfPath::miter_limit)
      .def("dash_array", &odr::PdfPath::dash_array)
      .def("dash_phase", &odr::PdfPath::dash_phase);

  py::class_<odr::PdfImageDraw>(m, "PdfImageDraw")
      .def("transform", &odr::PdfImageDraw::transform)
      .def("alpha", &odr::PdfImageDraw::alpha)
      .def("data",
           [](const odr::PdfImageDraw &draw) { return py::bytes(draw.data()); })
      .def("mime_type", &odr::PdfImageDraw::mime_type)
      .def(
          "image",
          optional_of(&odr::PdfImageDraw::has_image, &odr::PdfImageDraw::image),
          "`None` for an inline image and a stencil mask.");

  py::class_<odr::PdfShadingFill>(m, "PdfShadingFill")
      .def("transform", &odr::PdfShadingFill::transform)
      .def("alpha", &odr::PdfShadingFill::alpha);

  py::class_<odr::PdfGroup>(m, "PdfGroup")
      .def("content", &odr::PdfGroup::content)
      .def("alpha", &odr::PdfGroup::alpha);

  py::class_<odr::PdfAnnotation>(m, "PdfAnnotation")
      .def(py::self == py::self)
      .def("reference",
           optional_of(&odr::PdfAnnotation::has_reference,
                       &odr::PdfAnnotation::reference),
           "`None` for an annotation written directly into `/Annots`.")
      .def("subtype", string_of(&odr::PdfAnnotation::subtype))
      .def("rect", optional_of(&odr::PdfAnnotation::has_rect,
                               &odr::PdfAnnotation::rect))
      .def("contents", optional_of(&odr::PdfAnnotation::has_contents,
                                   &odr::PdfAnnotation::contents))
      .def("color",
           optional_of(&odr::PdfAnnotation::has_color,
                       &odr::PdfAnnotation::color),
           "`None` where `/C` is absent or empty, which means transparent.")
      .def("content", &odr::PdfAnnotation::content)
      .def("object", &odr::PdfAnnotation::object);

  py::class_<odr::PdfPage>(m, "PdfPage")
      .def(py::self == py::self)
      .def("index", &odr::PdfPage::index)
      .def("reference", &odr::PdfPage::reference)
      .def("media_box", &odr::PdfPage::media_box)
      .def("crop_box", &odr::PdfPage::crop_box)
      .def("rotation", &odr::PdfPage::rotation)
      .def("annotations", &odr::PdfPage::annotations)
      .def("fonts", &odr::PdfPage::fonts)
      .def("images", &odr::PdfPage::images)
      .def("content", &odr::PdfPage::content,
           "What its content stream paints, in paint order. Extracted on each "
           "call.")
      .def("object", &odr::PdfPage::object);

  py::class_<odr::PdfDocument>(m, "PdfDocument")
      .def("page_count", &odr::PdfDocument::page_count)
      .def("page", &odr::PdfDocument::page, py::arg("index"))
      .def("pages", &odr::PdfDocument::pages)
      .def("trailer", &odr::PdfDocument::trailer)
      .def("catalog", &odr::PdfDocument::catalog)
      .def("object", &odr::PdfDocument::object, py::arg("reference"),
           "A null object for a free or absent reference.");

  py::class_<odr::PdfPageEdit>(m, "PdfPageEdit", "A page for `write_pdf`.")
      .def_static("of", &odr::PdfPageEdit::of, py::arg("page"))
      .def_static("blank", &odr::PdfPageEdit::blank,
                  "In the size and rotation of the page before it, or of the "
                  "first that is not blank.")
      .def("rotated", &odr::PdfPageEdit::rotated, py::arg("degrees"),
           "Turned clockwise by `degrees` more, a multiple of 90.")
      .def(
          "page",
          [](const odr::PdfPageEdit &edit) -> std::optional<odr::PdfPage> {
            return edit.is_blank() ? std::nullopt : std::optional(edit.page());
          },
          "`None` for a blank page.")
      .def("rotation", &odr::PdfPageEdit::rotation);

  m.def(
      "write_pdf",
      [](const std::vector<odr::PdfPageEdit> &pages) {
        std::ostringstream out;
        {
          // scoped rather than a `call_guard`: the `py::bytes` below needs the
          // GIL back
          const py::gil_scoped_release release;
          odr::write_pdf(pages, out);
        }
        return py::bytes(std::move(out).str());
      },
      py::arg("pages"),
      "Return a new pdf, without encryption, of `pages` in order. They may be "
      "of several documents. The document information is that of the first "
      "page's document.");
}
