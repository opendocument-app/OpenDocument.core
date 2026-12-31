#include "bindings.hpp"

#include <odr/document.hpp>
#include <odr/document_element.hpp>
#include <odr/file.hpp>
#include <odr/filesystem.hpp>
#include <odr/sheet_position.hpp>
#include <odr/style.hpp>
#include <odr/table_dimension.hpp>
#include <odr/table_position.hpp>

#include <pybind11/operators.h>
#include <pybind11/stl.h>

#include <sstream>
#include <string>
#include <vector>

namespace py = pybind11;

namespace {

// Ties the returned object to `self`: navigation handles keep the originating
// `Document` alive transitively.
constexpr auto keep_self_alive = py::keep_alive<0, 1>();

py::object make_element_iterator(const odr::ElementRange &range) {
  // The elements need the same tie: pybind11 hands them out by value, which
  // drops the keep-alive `reference_internal` would otherwise imply.
  return py::make_iterator(range.begin(), range.end(), keep_self_alive);
}

py::object make_children_iterator(const odr::Element &element) {
  return make_element_iterator(element.children());
}

/// `__bool__` has to come from the derived type: `Element::operator bool`
/// ignores the typed adapter, so a failed `as_*` cast would look valid.
template <typename T, typename... Extra>
py::class_<T, odr::Element> bind_element(py::module_ &m, const char *name,
                                         const Extra &...extra) {
  return py::class_<T, odr::Element>(m, name, extra...)
      .def("__bool__", &T::operator bool);
}

} // namespace

void odr_python::bind_document(py::module_ &m) {
  py::enum_<odr::ElementType>(m, "ElementType")
      .value("none", odr::ElementType::none)
      .value("root", odr::ElementType::root)
      .value("slide", odr::ElementType::slide)
      .value("sheet", odr::ElementType::sheet)
      .value("page", odr::ElementType::page)
      .value("master_page", odr::ElementType::master_page)
      .value("sheet_cell", odr::ElementType::sheet_cell)
      .value("text", odr::ElementType::text)
      .value("line_break", odr::ElementType::line_break)
      .value("page_break", odr::ElementType::page_break)
      .value("paragraph", odr::ElementType::paragraph)
      .value("span", odr::ElementType::span)
      .value("link", odr::ElementType::link)
      .value("bookmark", odr::ElementType::bookmark)
      .value("list", odr::ElementType::list)
      .value("list_item", odr::ElementType::list_item)
      .value("table", odr::ElementType::table)
      .value("table_column", odr::ElementType::table_column)
      .value("table_row", odr::ElementType::table_row)
      .value("table_cell", odr::ElementType::table_cell)
      .value("frame", odr::ElementType::frame)
      .value("image", odr::ElementType::image)
      .value("group", odr::ElementType::group)
      .value("annotation", odr::ElementType::annotation);

  py::enum_<odr::ShapeType>(m, "ShapeType")
      .value("none", odr::ShapeType::none)
      .value("rect", odr::ShapeType::rect)
      .value("ellipse", odr::ShapeType::ellipse)
      .value("line", odr::ShapeType::line)
      .value("custom", odr::ShapeType::custom);

  py::enum_<odr::TextPathMode>(m, "TextPathMode")
      .value("normal", odr::TextPathMode::normal)
      .value("path", odr::TextPathMode::path)
      .value("shape", odr::TextPathMode::shape);

  py::enum_<odr::AnchorType>(m, "AnchorType")
      .value("none", odr::AnchorType::none)
      .value("as_char", odr::AnchorType::as_char)
      .value("at_char", odr::AnchorType::at_char)
      .value("at_frame", odr::AnchorType::at_frame)
      .value("at_page", odr::AnchorType::at_page)
      .value("at_paragraph", odr::AnchorType::at_paragraph);

  py::enum_<odr::ListType>(m, "ListType")
      .value("unordered", odr::ListType::unordered)
      .value("ordered", odr::ListType::ordered);

  py::class_<odr::ParagraphList>(m, "ParagraphList")
      .def(py::init<odr::ListType, std::uint32_t>(), py::arg("type"),
           py::arg("level"))
      .def("with_style", &odr::ParagraphList::with_style, py::arg("style"))
      .def("with_indent", &odr::ParagraphList::with_indent, py::arg("indent"))
      .def("type", &odr::ParagraphList::type)
      .def("level", &odr::ParagraphList::level)
      .def("has_style", &odr::ParagraphList::has_style)
      .def("style", &odr::ParagraphList::style)
      .def("has_indent", &odr::ParagraphList::has_indent)
      .def("indent", &odr::ParagraphList::indent)
      .def(py::self == py::self);

  py::enum_<odr::ListNumberFormat>(m, "ListNumberFormat")
      .value("none", odr::ListNumberFormat::none)
      .value("bullet", odr::ListNumberFormat::bullet)
      .value("decimal", odr::ListNumberFormat::decimal)
      .value("decimal_zero", odr::ListNumberFormat::decimal_zero)
      .value("letter_lower", odr::ListNumberFormat::letter_lower)
      .value("letter_upper", odr::ListNumberFormat::letter_upper)
      .value("roman_lower", odr::ListNumberFormat::roman_lower)
      .value("roman_upper", odr::ListNumberFormat::roman_upper);

  py::class_<odr::ListLevel>(m, "ListLevel")
      .def("format", &odr::ListLevel::format)
      .def("label", &odr::ListLevel::label)
      .def("start", &odr::ListLevel::start);

  py::class_<odr::ListCount>(m, "ListCount")
      .def("counter", &odr::ListCount::counter)
      .def("level", &odr::ListCount::level)
      .def("definition", &odr::ListCount::definition)
      .def("restarts", &odr::ListCount::restarts)
      .def("above", &odr::ListCount::above);

  py::class_<odr::ListDefinition>(m, "ListDefinition")
      .def("style", &odr::ListDefinition::style)
      .def("family",
           [](const odr::ListDefinition &definition)
               -> std::optional<std::string> {
             if (!definition.has_family()) {
               return std::nullopt;
             }
             return definition.family();
           })
      .def("levels", &odr::ListDefinition::levels)
      .def("can_restart", &odr::ListDefinition::can_restart)
      .def("numbers_headings", &odr::ListDefinition::numbers_headings)
      .def("indent",
           [](const odr::ListDefinition &definition)
               -> std::optional<odr::Measure> {
             if (!definition.has_indent()) {
               return std::nullopt;
             }
             return definition.indent();
           });

  py::class_<odr::ListLabel>(m, "ListLabel")
      .def_static("numbered", &odr::ListLabel::numbered, py::arg("format"))
      .def_static("bulleted", &odr::ListLabel::bulleted, py::arg("glyph"))
      .def("is_bulleted", &odr::ListLabel::is_bulleted)
      .def("number_format", &odr::ListLabel::number_format)
      .def("bullet", &odr::ListLabel::bullet)
      .def(py::self == py::self);

  py::enum_<odr::ValueType>(m, "ValueType")
      .value("unknown", odr::ValueType::unknown)
      .value("string", odr::ValueType::string)
      .value("float_number", odr::ValueType::float_number)
      .value("boolean", odr::ValueType::boolean)
      .value("date", odr::ValueType::date)
      .value("time", odr::ValueType::time)
      .value("error", odr::ValueType::error);

  py::class_<odr::TableDimensions>(m, "TableDimensions")
      .def(py::init<>())
      .def(py::init<std::uint32_t, std::uint32_t>(), py::arg("rows"),
           py::arg("columns"))
      .def_readwrite("rows", &odr::TableDimensions::rows)
      .def_readwrite("columns", &odr::TableDimensions::columns)
      .def("__repr__", [](const odr::TableDimensions &dimensions) {
        return "TableDimensions(rows=" + std::to_string(dimensions.rows) +
               ", columns=" + std::to_string(dimensions.columns) + ")";
      });

  py::class_<odr::TablePosition>(m, "TablePosition")
      .def(py::init<>())
      .def(py::init<std::uint32_t, std::uint32_t>(), py::arg("column"),
           py::arg("row"))
      .def_readwrite("column", &odr::TablePosition::column)
      .def_readwrite("row", &odr::TablePosition::row)
      .def_static("to_column_num", &odr::TablePosition::to_column_num,
                  py::arg("string"))
      .def_static("to_row_num", &odr::TablePosition::to_row_num,
                  py::arg("string"))
      .def_static("to_column_string", &odr::TablePosition::to_column_string,
                  py::arg("column"))
      .def_static("to_row_string", &odr::TablePosition::to_row_string,
                  py::arg("row"));

  py::class_<odr::SheetPosition>(m, "SheetPosition")
      .def(py::init<std::uint32_t, std::uint32_t, std::uint32_t>(),
           py::arg("sheet"), py::arg("column"), py::arg("row"))
      .def_readonly("sheet", &odr::SheetPosition::sheet)
      .def_property_readonly("column",
                             [](const odr::SheetPosition &position) {
                               return position.cell.column;
                             })
      .def_property_readonly(
          "row",
          [](const odr::SheetPosition &position) { return position.cell.row; })
      .def(py::self == py::self)
      .def("__repr__", [](const odr::SheetPosition &position) {
        return "SheetPosition(" + position.to_string() + ")";
      });

  py::class_<odr::RefusedEdit>(m, "RefusedEdit")
      .def("index", &odr::RefusedEdit::index)
      .def("op", &odr::RefusedEdit::op)
      .def("message", &odr::RefusedEdit::message);

  py::class_<odr::Recalculation>(m, "Recalculation")
      .def("changed", &odr::Recalculation::changed,
           "The formula cells whose result changed, or that had none before.")
      .def("circular", &odr::Recalculation::circular,
           "The cells of a cycle, which have no result.")
      .def("unevaluated", &odr::Recalculation::unevaluated,
           "The stale formula cells nothing here computes.");

  py::class_<odr::Element>(m, "Element")
      .def(py::init<>())
      .def("__bool__", &odr::Element::operator bool)
      .def(
          "__eq__",
          [](const odr::Element &lhs, const odr::Element &rhs) {
            return lhs == rhs;
          },
          py::is_operator())
      .def("type", &odr::Element::type)
      .def("identifier", &odr::Element::identifier)
      .def("parent", &odr::Element::parent, keep_self_alive)
      .def("first_child", &odr::Element::first_child, keep_self_alive)
      .def("previous_sibling", &odr::Element::previous_sibling, keep_self_alive)
      .def("next_sibling", &odr::Element::next_sibling, keep_self_alive)
      .def("is_unique", &odr::Element::is_unique)
      .def("is_self_locatable", &odr::Element::is_self_locatable)
      .def("is_editable", &odr::Element::is_editable)
      .def("children", &make_children_iterator, keep_self_alive)
      .def("__iter__", &make_children_iterator, keep_self_alive)
      .def("as_text_root", &odr::Element::as_text_root, keep_self_alive)
      .def("as_slide", &odr::Element::as_slide, keep_self_alive)
      .def("as_sheet", &odr::Element::as_sheet, keep_self_alive)
      .def("as_page", &odr::Element::as_page, keep_self_alive)
      .def("as_sheet_cell", &odr::Element::as_sheet_cell, keep_self_alive)
      .def("as_master_page", &odr::Element::as_master_page, keep_self_alive)
      .def("as_line_break", &odr::Element::as_line_break, keep_self_alive)
      .def("as_paragraph", &odr::Element::as_paragraph, keep_self_alive)
      .def("as_span", &odr::Element::as_span, keep_self_alive)
      .def("as_text", &odr::Element::as_text, keep_self_alive)
      .def("as_link", &odr::Element::as_link, keep_self_alive)
      .def("as_list", &odr::Element::as_list, keep_self_alive)
      .def("as_bookmark", &odr::Element::as_bookmark, keep_self_alive)
      .def("as_annotation", &odr::Element::as_annotation, keep_self_alive)
      .def("as_list_item", &odr::Element::as_list_item, keep_self_alive)
      .def("as_table", &odr::Element::as_table, keep_self_alive)
      .def("as_table_column", &odr::Element::as_table_column, keep_self_alive)
      .def("as_table_row", &odr::Element::as_table_row, keep_self_alive)
      .def("as_table_cell", &odr::Element::as_table_cell, keep_self_alive)
      .def("as_frame", &odr::Element::as_frame, keep_self_alive)
      .def("as_image", &odr::Element::as_image, keep_self_alive);

  bind_element<odr::TextRoot>(m, "TextRoot")
      .def("page_layout", &odr::TextRoot::page_layout)
      .def("first_master_page", &odr::TextRoot::first_master_page,
           keep_self_alive);

  bind_element<odr::Slide>(m, "Slide")
      .def("name", &odr::Slide::name)
      .def("page_layout", &odr::Slide::page_layout)
      .def("master_page", &odr::Slide::master_page, keep_self_alive)
      .def("background", &odr::Slide::background);

  bind_element<odr::Sheet>(m, "Sheet")
      .def("name", &odr::Sheet::name)
      .def("page_layout", &odr::Sheet::page_layout)
      .def("dimensions", &odr::Sheet::dimensions)
      .def("content", &odr::Sheet::content, py::arg("range"))
      .def("cell", &odr::Sheet::cell, py::arg("column"), py::arg("row"),
           keep_self_alive)
      .def(
          "shapes",
          [](const odr::Sheet &sheet) {
            return make_element_iterator(sheet.shapes());
          },
          keep_self_alive)
      .def("style", &odr::Sheet::style)
      .def("column_style", &odr::Sheet::column_style, py::arg("column"))
      .def("row_style", &odr::Sheet::row_style, py::arg("row"))
      .def("cell_style", &odr::Sheet::cell_style, py::arg("column"),
           py::arg("row"))
      .def("set_cell_style", &odr::Sheet::set_cell_style, py::arg("column"),
           py::arg("row"), py::arg("cell_style"), py::arg("text_style"))
      .def("set_row_style", &odr::Sheet::set_row_style, py::arg("row"),
           py::arg("cell_style"), py::arg("text_style"))
      .def("set_column_style", &odr::Sheet::set_column_style, py::arg("column"),
           py::arg("cell_style"), py::arg("text_style"))
      .def("insert_rows", &odr::Sheet::insert_rows, py::arg("row"),
           py::arg("count"))
      .def("delete_rows", &odr::Sheet::delete_rows, py::arg("row"),
           py::arg("count"))
      .def("insert_columns", &odr::Sheet::insert_columns, py::arg("column"),
           py::arg("count"))
      .def("delete_columns", &odr::Sheet::delete_columns, py::arg("column"),
           py::arg("count"));

  bind_element<odr::SheetCell>(m, "SheetCell")
      .def("position", &odr::SheetCell::position)
      .def("is_covered", &odr::SheetCell::is_covered)
      .def("span", &odr::SheetCell::span)
      .def("value_type", &odr::SheetCell::value_type)
      .def("number_format", &odr::SheetCell::number_format);

  bind_element<odr::Page>(m, "Page")
      .def("name", &odr::Page::name)
      .def("page_layout", &odr::Page::page_layout)
      .def("master_page", &odr::Page::master_page, keep_self_alive)
      .def("background", &odr::Page::background);

  bind_element<odr::MasterPage>(m, "MasterPage")
      .def("page_layout", &odr::MasterPage::page_layout);

  bind_element<odr::LineBreak>(m, "LineBreak")
      .def("style", &odr::LineBreak::style);

  bind_element<odr::Paragraph>(m, "Paragraph")
      .def("style", &odr::Paragraph::style)
      .def("set_style", &odr::Paragraph::set_style, py::arg("style"))
      .def("remove_indent", &odr::Paragraph::remove_indent)
      .def("remove_text_indent", &odr::Paragraph::remove_text_indent)
      .def("text_style", &odr::Paragraph::text_style)
      .def("marker", &odr::Paragraph::marker)
      .def("list", &odr::Paragraph::list)
      .def("set_list", &odr::Paragraph::set_list, py::arg("list"))
      .def("remove_list", &odr::Paragraph::remove_list)
      .def("list_start", &odr::Paragraph::list_start)
      .def("set_list_start", &odr::Paragraph::set_list_start, py::arg("start"))
      .def("list_label", &odr::Paragraph::list_label)
      .def("set_list_label", &odr::Paragraph::set_list_label, py::arg("label"));

  bind_element<odr::Span>(m, "Span").def("style", &odr::Span::style);

  bind_element<odr::Text>(m, "Text")
      .def("content", &odr::Text::content)
      .def("set_content", &odr::Text::set_content, py::arg("text"))
      .def("set_style", &odr::Text::set_style, py::arg("style"))
      .def("style", &odr::Text::style);

  bind_element<odr::Link>(m, "Link").def("href", &odr::Link::href);

  bind_element<odr::Bookmark>(m, "Bookmark").def("name", &odr::Bookmark::name);
  bind_element<odr::Annotation>(m, "Annotation")
      .def("author", &odr::Annotation::author)
      .def("date", &odr::Annotation::date);

  bind_element<odr::List>(m, "List")
      .def("list_type", &odr::List::type)
      .def("definition", &odr::List::definition);

  bind_element<odr::ListItem>(m, "ListItem")
      .def("style", &odr::ListItem::style)
      .def("marker", &odr::ListItem::marker)
      .def("number", &odr::ListItem::number)
      .def("count", &odr::ListItem::count);

  bind_element<odr::Table>(m, "Table")
      .def("first_row", &odr::Table::first_row, keep_self_alive)
      .def("first_column", &odr::Table::first_column, keep_self_alive)
      .def(
          "columns",
          [](const odr::Table &table) {
            return make_element_iterator(table.columns());
          },
          keep_self_alive)
      .def(
          "rows",
          [](const odr::Table &table) {
            return make_element_iterator(table.rows());
          },
          keep_self_alive)
      .def("dimensions", &odr::Table::dimensions)
      .def("style", &odr::Table::style)
      .def("insert_rows", &odr::Table::insert_rows, py::arg("row"),
           py::arg("count"))
      .def("delete_rows", &odr::Table::delete_rows, py::arg("row"),
           py::arg("count"))
      .def("insert_columns", &odr::Table::insert_columns, py::arg("column"),
           py::arg("count"))
      .def("delete_columns", &odr::Table::delete_columns, py::arg("column"),
           py::arg("count"));

  bind_element<odr::TableColumn>(m, "TableColumn")
      .def("style", &odr::TableColumn::style);

  bind_element<odr::TableRow>(m, "TableRow")
      .def("style", &odr::TableRow::style);

  bind_element<odr::TableCell>(m, "TableCell")
      .def("is_covered", &odr::TableCell::is_covered)
      .def("span", &odr::TableCell::span)
      .def("value_type", &odr::TableCell::value_type)
      .def("style", &odr::TableCell::style);

  py::class_<odr::DrawingPath>(m, "DrawingPath")
      .def(py::init<>())
      .def_readwrite("data", &odr::DrawingPath::data)
      .def_readwrite("x", &odr::DrawingPath::x)
      .def_readwrite("y", &odr::DrawingPath::y)
      .def_readwrite("width", &odr::DrawingPath::width)
      .def_readwrite("height", &odr::DrawingPath::height);

  py::class_<odr::DrawingLine>(m, "DrawingLine")
      .def(py::init<>())
      .def_readwrite("x1", &odr::DrawingLine::x1)
      .def_readwrite("y1", &odr::DrawingLine::y1)
      .def_readwrite("x2", &odr::DrawingLine::x2)
      .def_readwrite("y2", &odr::DrawingLine::y2);

  py::class_<odr::DrawingTransform>(m, "DrawingTransform")
      .def(py::init<>())
      .def_readwrite("a", &odr::DrawingTransform::a)
      .def_readwrite("b", &odr::DrawingTransform::b)
      .def_readwrite("c", &odr::DrawingTransform::c)
      .def_readwrite("d", &odr::DrawingTransform::d)
      .def_readwrite("e", &odr::DrawingTransform::e)
      .def_readwrite("f", &odr::DrawingTransform::f);

  bind_element<odr::Frame>(m, "Frame")
      .def("shape_type", &odr::Frame::shape_type)
      .def("anchor_type", &odr::Frame::anchor_type)
      .def("x", &odr::Frame::x)
      .def("y", &odr::Frame::y)
      .def("width", &odr::Frame::width)
      .def("height", &odr::Frame::height)
      .def("z_index", &odr::Frame::z_index)
      .def("transform", &odr::Frame::transform)
      .def("path", &odr::Frame::path)
      .def("line", &odr::Frame::line)
      .def("text_path", &odr::Frame::text_path)
      .def("style", &odr::Frame::style)
      .def("move_to", &odr::Frame::move_to, py::arg("x"), py::arg("y"))
      .def("resize", &odr::Frame::resize, py::arg("width"), py::arg("height"));

  bind_element<odr::Image>(m, "Image")
      .def("is_internal", &odr::Image::is_internal)
      .def("file", &odr::Image::file)
      .def("href", &odr::Image::href)
      .def("description", &odr::Image::description);

  py::class_<odr::Document>(m, "Document")
      .def("is_editable", &odr::Document::is_editable)
      .def(
          "edit",
          [](const odr::Document &document, const std::string &operations) {
            document.edit(operations);
          },
          py::arg("operations"),
          "Apply the operations our browser-side editor produces.")
      .def("edit_fitting", &odr::Document::edit_fitting, py::arg("operations"),
           "Apply what can be applied of operations that `edit` refuses, and "
           "return the ones left out.")
      .def("element_by_id", &odr::Document::element_by_id,
           py::arg("identifier"), keep_self_alive)
      // Structural edits. Each raises for an engine that cannot write, and for
      // an element of another document.
      .def("remove", &odr::Document::remove, py::arg("element"),
           "Remove an element and its subtree. A sheet or a slide goes with "
           "what the format keeps for it; a reference to a removed sheet "
           "becomes `#REF!`, and the last sheet of a workbook raises.")
      .def("insert_text_before", &odr::Document::insert_text_before,
           py::arg("anchor"), py::arg("text"), keep_self_alive,
           "A run before another, in the same parent, so it takes the same "
           "style.")
      .def("insert_text_after", &odr::Document::insert_text_after,
           py::arg("anchor"), py::arg("text"), keep_self_alive,
           "A run after another, in the same parent.")
      .def("append_text", &odr::Document::append_text, py::arg("parent"),
           py::arg("text"), keep_self_alive,
           "A run as the last child of an element.")
      .def("insert_image_before", &odr::Document::insert_image_before,
           py::arg("anchor"), py::arg("data"), py::arg("media_type"),
           py::arg("width"), py::arg("height"), keep_self_alive,
           "A picture frame before a run, as a character: the bytes of a "
           "PNG, JPEG or GIF image and a size in a fixed unit.")
      .def("insert_image_after", &odr::Document::insert_image_after,
           py::arg("anchor"), py::arg("data"), py::arg("media_type"),
           py::arg("width"), py::arg("height"), keep_self_alive,
           "A picture frame after a run, as `insert_image_before`.")
      .def("append_image", &odr::Document::append_image, py::arg("paragraph"),
           py::arg("data"), py::arg("media_type"), py::arg("width"),
           py::arg("height"), keep_self_alive,
           "A picture frame as the last child of a paragraph, as "
           "`insert_image_before`.")
      .def(
          "insert_stroke",
          [](const odr::Document &self, const odr::Paragraph &paragraph,
             const std::vector<double> &points, const odr::Color &color,
             const odr::Measure &width) {
            return self.insert_stroke(paragraph, points, color, width);
          },
          py::arg("paragraph"), py::arg("points"), py::arg("color"),
          py::arg("width"), keep_self_alive,
          "A freehand stroke over the text, anchored to a paragraph: x0, y0, "
          "x1, y1, ... in points from the top left of its text area, y down.")
      .def("insert_annotation_before", &odr::Document::insert_annotation_before,
           py::arg("anchor"), py::arg("author"), py::arg("date"),
           py::arg("text"), keep_self_alive,
           "A comment before a run: an author, an ISO 8601 date and one "
           "paragraph of text.")
      .def("insert_annotation_after", &odr::Document::insert_annotation_after,
           py::arg("anchor"), py::arg("author"), py::arg("date"),
           py::arg("text"), keep_self_alive,
           "A comment after a run, as `insert_annotation_before`.")
      .def("append_annotation", &odr::Document::append_annotation,
           py::arg("paragraph"), py::arg("author"), py::arg("date"),
           py::arg("text"), keep_self_alive,
           "A comment as the last child of a paragraph, as "
           "`insert_annotation_before`.")
      .def("split_paragraph", &odr::Document::split_paragraph,
           py::arg("paragraph"), py::arg("after") = odr::Element(),
           keep_self_alive,
           "Split a paragraph after one of its descendants into a new "
           "paragraph of the same style. The default splits before every "
           "child.")
      .def("merge_paragraph_with_next",
           &odr::Document::merge_paragraph_with_next, py::arg("paragraph"),
           "Take the children of the paragraph after this one, which then "
           "goes.")
      .def("insert_paragraph_after", &odr::Document::insert_paragraph_after,
           py::arg("paragraph"), keep_self_alive,
           "An empty paragraph after this one, of the same style.")
      .def("insert_table_before", &odr::Document::insert_table_before,
           py::arg("paragraph"), py::arg("rows"), py::arg("columns"),
           keep_self_alive,
           "A table before a paragraph of the body, as wide as the text, "
           "with plain borders and an empty paragraph in each cell.")
      .def(
          "recalculate",
          [](const odr::Document &self) {
            return self.document_type() == odr::DocumentType::spreadsheet
                       ? self.as_spreadsheet().recalculate()
                       : odr::Recalculation();
          },
          py::call_guard<py::gil_scoped_release>(),
          "Compute the stale formula cells and write each result into the "
          "document. A save does so first where an edit left one stale. Empty "
          "for a document that is no spreadsheet.")
      .def("is_savable", &odr::Document::is_savable,
           py::arg("encrypted") = false)
      .def("remove_password", &odr::Document::remove_password,
           "Let a document that was decrypted be saved without a password, "
           "which writes its content in the clear.")
      // saving serialises the whole document; holding the GIL for it blocks
      // every other Python thread
      .def("save",
           py::overload_cast<const std::string &>(&odr::Document::save,
                                                  py::const_),
           py::arg("path"), py::call_guard<py::gil_scoped_release>())
      .def("save",
           py::overload_cast<const std::string &, const std::string &>(
               &odr::Document::save, py::const_),
           py::arg("path"), py::arg("password"),
           py::call_guard<py::gil_scoped_release>())
      .def(
          "save_to_memory",
          [](const odr::Document &document) {
            std::ostringstream out;
            {
              py::gil_scoped_release release;
              document.save(out);
            }
            return py::bytes(out.str());
          },
          "Save the document and return its bytes.")
      .def(
          "save_to_memory",
          [](const odr::Document &document, const std::string &password) {
            std::ostringstream out;
            {
              py::gil_scoped_release release;
              document.save(out, password);
            }
            return py::bytes(out.str());
          },
          py::arg("password"),
          "Save the document encrypted and return its bytes.")
      .def("file_type", &odr::Document::file_type)
      .def("document_type", &odr::Document::document_type)
      .def("locale", &odr::Document::locale)
      .def("root_element", &odr::Document::root_element, keep_self_alive)
      .def("as_filesystem", &odr::Document::as_filesystem)
      .def("as_text_document", &odr::Document::as_text_document)
      .def("as_spreadsheet", &odr::Document::as_spreadsheet)
      .def("as_presentation", &odr::Document::as_presentation)
      .def("as_drawing", &odr::Document::as_drawing);

  py::class_<odr::TextDocument, odr::Document>(m, "TextDocument");

  py::class_<odr::Spreadsheet, odr::Document>(m, "Spreadsheet")
      .def("insert_sheet", &odr::Spreadsheet::insert_sheet, py::arg("index"),
           py::arg("name") = std::string(), keep_self_alive,
           "An empty sheet at an index among the sheets; an empty name takes "
           "the first free `SheetN`.")
      .def("move_sheet", &odr::Spreadsheet::move_sheet, py::arg("sheet"),
           py::arg("index"),
           "Put a sheet at an index among the sheets, counted after the "
           "move.")
      .def(
          "insert_stroke",
          [](const odr::Spreadsheet &self, const odr::Sheet &sheet,
             const std::vector<double> &points, const odr::Color &color,
             const odr::Measure &width) {
            return self.insert_stroke(sheet, points, color, width);
          },
          py::arg("sheet"), py::arg("points"), py::arg("color"),
          py::arg("width"), keep_self_alive,
          "A freehand stroke on a sheet, its points from the top left of A1, "
          "as `Presentation.insert_stroke`.");

  py::class_<odr::Presentation, odr::Document>(m, "Presentation")
      .def(
          "slide_layouts",
          [](const py::object &self) {
            py::list result;
            for (const odr::Slide &layout :
                 self.cast<const odr::Presentation &>().slide_layouts()) {
              py::object item = py::cast(layout);
              // what `keep_self_alive` does for one returned element
              py::detail::keep_alive_impl(item, self);
              result.append(std::move(item));
            }
            return result;
          },
          "The layouts `insert_slide` starts a slide from, each the empty "
          "slide it makes, outside the document and refusing edits; empty "
          "where the engine cannot insert a slide.")
      .def("insert_slide", &odr::Presentation::insert_slide, py::arg("index"),
           py::arg("layout"), keep_self_alive,
           "An empty slide at an index among the slides, as the layout-th of "
           "`slide_layouts`.")
      .def("move_slide", &odr::Presentation::move_slide, py::arg("slide"),
           py::arg("index"),
           "Put a slide at an index among the slides, counted after the "
           "move.")
      .def("insert_text_box", &odr::Presentation::insert_text_box,
           py::arg("page"), py::arg("x"), py::arg("y"), py::arg("width"),
           py::arg("height"), keep_self_alive,
           "A text box with one empty paragraph on a slide, drawing no fill "
           "and no outline. Lengths need a fixed unit.")
      .def("insert_image", &odr::Presentation::insert_image, py::arg("page"),
           py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"),
           py::arg("data"), py::arg("media_type"), keep_self_alive,
           "A picture frame on a slide: the bytes of a PNG, JPEG or GIF "
           "image. Lengths need a fixed unit.")
      .def(
          "insert_stroke",
          [](const odr::Presentation &self, const odr::Element &page,
             const std::vector<double> &points, const odr::Color &color,
             const odr::Measure &width) {
            return self.insert_stroke(page, points, color, width);
          },
          py::arg("page"), py::arg("points"), py::arg("color"),
          py::arg("width"), keep_self_alive,
          "A freehand stroke on a slide: x0, y0, x1, y1, ... in points from "
          "its top left, y down.");

  py::class_<odr::Drawing, odr::Document>(m, "Drawing")
      .def("insert_text_box", &odr::Drawing::insert_text_box, py::arg("page"),
           py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"),
           keep_self_alive,
           "A text box with one empty paragraph on a drawing page, drawing no "
           "fill and no outline. Lengths need a fixed unit.")
      .def("insert_image", &odr::Drawing::insert_image, py::arg("page"),
           py::arg("x"), py::arg("y"), py::arg("width"), py::arg("height"),
           py::arg("data"), py::arg("media_type"), keep_self_alive,
           "A picture frame on a drawing page, as "
           "`Presentation.insert_image`.")
      .def(
          "insert_stroke",
          [](const odr::Drawing &self, const odr::Element &page,
             const std::vector<double> &points, const odr::Color &color,
             const odr::Measure &width) {
            return self.insert_stroke(page, points, color, width);
          },
          py::arg("page"), py::arg("points"), py::arg("color"),
          py::arg("width"), keep_self_alive,
          "A freehand stroke on a drawing page, as "
          "`Presentation.insert_stroke`.");
}
