#include <odr/document_element.hpp>

#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/style.hpp>
#include <odr/table_dimension.hpp>
#include <odr/table_position.hpp>

#include <odr/internal/abstract/document.hpp>
#include <odr/internal/util/document_util.hpp>
#include <odr/internal/util/string_util.hpp>

#include <cmath>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>

namespace odr {

namespace {

/// The text under @p element, gathered out of its descendants.
std::string element_text(const Element element) {
  if (element.type() == ElementType::text) {
    return element.as_text().content();
  }
  std::string result;
  for (const Element child : element.children()) {
    result += element_text(child);
  }
  return result;
}

} // namespace

CellValue::CellValue(std::string text)
    : m_type{ValueType::string}, m_text{std::move(text)} {}

CellValue::CellValue(const double number, std::string text)
    : m_type{ValueType::float_number}, m_number{number},
      m_text{std::move(text)} {}

CellValue::CellValue(const double number)
    : CellValue(number, fmt::format("{}", number)) {}

CellValue::CellValue(const ValueType type) : m_type{type} {}

CellValue CellValue::with_number(const double number) const {
  CellValue result = *this;
  result.m_number = number;
  return result;
}

CellValue CellValue::with_text(std::string text) const {
  CellValue result = *this;
  result.m_text = std::move(text);
  return result;
}

CellValue CellValue::with_formula(std::string formula) const {
  CellValue result = *this;
  result.m_formula = std::move(formula);
  return result;
}

ValueType CellValue::type() const noexcept { return m_type; }

bool CellValue::has_number() const noexcept { return m_number.has_value(); }

bool CellValue::has_text() const noexcept { return m_text.has_value(); }

bool CellValue::has_formula() const noexcept { return m_formula.has_value(); }

double CellValue::number() const {
  if (!m_number.has_value()) {
    throw ValueNotStated();
  }
  return *m_number;
}

const std::string &CellValue::text() const {
  if (!m_text.has_value()) {
    throw ValueNotStated();
  }
  return *m_text;
}

const std::string &CellValue::formula() const {
  if (!m_formula.has_value()) {
    throw ValueNotStated();
  }
  return *m_formula;
}

namespace {

/// @p editor, which a type of element without one leaves null.
/// @throws UnsupportedOperation where it is null.
template <typename Editor> Editor &required(Editor *const editor) {
  if (editor == nullptr) {
    throw UnsupportedOperation();
  }
  return *editor;
}

} // namespace

Element::Element() = default;

Element::Element(const internal::abstract::ElementView *view,
                 const ElementIdentifier identifier)
    : m_view{view}, m_identifier{identifier} {}

Element::Element(const internal::abstract::ElementView *view,
                 internal::abstract::ElementEditor *editor,
                 const ElementIdentifier identifier)
    : m_view{view}, m_editor{editor}, m_identifier{identifier} {}

internal::abstract::ElementEditor &Element::editor_() const {
  if (m_editor == nullptr) {
    throw UnsupportedOperation();
  }
  return *m_editor;
}

Element::operator bool() const { return exists_(); }

bool Element::exists_() const {
  return m_view != nullptr && m_identifier != null_element_id;
}

ElementType Element::type() const {
  return exists_() ? m_view->element_type(m_identifier) : ElementType::none;
}

ElementIdentifier Element::identifier() const noexcept { return m_identifier; }

Element Element::parent() const {
  return exists_()
             ? Element(m_view, m_editor, m_view->element_parent(m_identifier))
             : Element();
}

Element Element::first_child() const {
  return exists_() ? Element(m_view, m_editor,
                             m_view->element_first_child(m_identifier))
                   : Element();
}

Element Element::previous_sibling() const {
  return exists_() ? Element(m_view, m_editor,
                             m_view->element_previous_sibling(m_identifier))
                   : Element();
}

Element Element::next_sibling() const {
  return exists_() ? Element(m_view, m_editor,
                             m_view->element_next_sibling(m_identifier))
                   : Element();
}

bool Element::is_unique() const {
  return exists_() ? m_view->element_is_unique(m_identifier) : false;
}

bool Element::is_self_locatable() const {
  return exists_() ? m_view->element_is_self_locatable(m_identifier) : false;
}

bool Element::is_editable() const {
  return exists_() ? m_view->element_is_editable(m_identifier) : false;
}

TextRoot Element::as_text_root() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->text_root_view(m_identifier)};
}

Slide Element::as_slide() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->slide_view(m_identifier)};
}

Sheet Element::as_sheet() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->sheet_view(m_identifier)};
}

Page Element::as_page() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->page_view(m_identifier)};
}

SheetCell Element::as_sheet_cell() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier,
          m_view->sheet_cell_view(m_identifier)};
}

MasterPage Element::as_master_page() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier,
          m_view->master_page_view(m_identifier)};
}

LineBreak Element::as_line_break() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier,
          m_view->line_break_view(m_identifier)};
}

Paragraph Element::as_paragraph() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->paragraph_view(m_identifier)};
}

Span Element::as_span() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->span_view(m_identifier)};
}

Text Element::as_text() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->text_view(m_identifier)};
}

Link Element::as_link() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->link_view(m_identifier)};
}

Bookmark Element::as_bookmark() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->bookmark_view(m_identifier)};
}

Annotation Element::as_annotation() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier,
          m_view->annotation_view(m_identifier)};
}

List Element::as_list() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->list_view(m_identifier)};
}

ListItem Element::as_list_item() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->list_item_view(m_identifier)};
}

Table Element::as_table() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->table_view(m_identifier)};
}

TableColumn Element::as_table_column() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier,
          m_view->table_column_view(m_identifier)};
}

TableRow Element::as_table_row() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->table_row_view(m_identifier)};
}

TableCell Element::as_table_cell() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier,
          m_view->table_cell_view(m_identifier)};
}

Frame Element::as_frame() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->frame_view(m_identifier)};
}

Image Element::as_image() const {
  if (!exists_()) {
    return {};
  }
  return {m_view, m_editor, m_identifier, m_view->image_view(m_identifier)};
}

ElementRange Element::children() const {
  if (!exists_()) {
    return {};
  }
  return ElementRange(ElementIterator(
      m_view, m_editor, m_view->element_first_child(m_identifier)));
}

ElementIterator::ElementIterator() = default;

ElementIterator::ElementIterator(const internal::abstract::ElementView *view,
                                 internal::abstract::ElementEditor *editor,
                                 const ElementIdentifier identifier)
    : m_view{view}, m_editor{editor}, m_identifier{identifier} {}

Element ElementIterator::operator*() const {
  return {m_view, m_editor, m_identifier};
}

ElementIterator &ElementIterator::operator++() {
  if (exists_()) {
    m_identifier = m_view->element_next_sibling(m_identifier);
  }
  return *this;
}

ElementIterator ElementIterator::operator++(int) {
  ElementIterator result = *this;
  ++*this;
  return result;
}

bool ElementIterator::exists_() const {
  return m_view != nullptr && m_identifier != null_element_id;
}

ElementRange::ElementRange() = default;

ElementRange::ElementRange(const ElementIterator &begin) : m_begin{begin} {}

ElementRange::ElementRange(const ElementIterator &begin,
                           const ElementIterator &end)
    : m_begin{begin}, m_end{end} {}

ElementIterator ElementRange::begin() const { return m_begin; }

ElementIterator ElementRange::end() const { return m_end; }

PageLayout TextRoot::page_layout() const {
  return exists_() ? m_typed_view->text_root_page_layout(m_identifier)
                   : PageLayout();
}

MasterPage TextRoot::first_master_page() const {
  if (!exists_()) {
    return {};
  }
  const ElementIdentifier master_page_id =
      m_typed_view->text_root_first_master_page(m_identifier);
  return Element(m_view, m_editor, master_page_id).as_master_page();
}

std::string Slide::name() const {
  return exists_() ? m_typed_view->slide_name(m_identifier) : "";
}

SlideTransition::SlideTransition(const SlideTransitionEffect effect,
                                 const double duration)
    : m_effect{effect}, m_duration{duration} {}

SlideTransition
SlideTransition::with_direction(const MotionDirection direction) const {
  SlideTransition result = *this;
  result.m_direction = direction;
  return result;
}

SlideTransition SlideTransition::with_blades(const std::uint32_t blades) const {
  SlideTransition result = *this;
  result.m_blades = blades;
  return result;
}

SlideTransition SlideTransition::with_reverse() const {
  SlideTransition result = *this;
  result.m_reversed = true;
  return result;
}

SlideTransition
SlideTransition::with_advance_after(const double seconds) const {
  SlideTransition result = *this;
  result.m_advance_after = seconds;
  return result;
}

SlideTransitionEffect SlideTransition::effect() const noexcept {
  return m_effect;
}

double SlideTransition::duration() const noexcept { return m_duration; }

bool SlideTransition::has_direction() const noexcept {
  return m_direction.has_value();
}

MotionDirection SlideTransition::direction() const {
  if (!m_direction.has_value()) {
    throw ValueNotStated();
  }
  return *m_direction;
}

std::uint32_t SlideTransition::blades() const noexcept { return m_blades; }

bool SlideTransition::is_reversed() const noexcept { return m_reversed; }

bool SlideTransition::has_advance_after() const noexcept {
  return m_advance_after.has_value();
}

double SlideTransition::advance_after() const {
  if (!m_advance_after.has_value()) {
    throw ValueNotStated();
  }
  return *m_advance_after;
}

std::optional<SlideTransition> Slide::transition() const {
  return exists_() ? m_typed_view->slide_transition(m_identifier)
                   : std::nullopt;
}

SlideAnimation::SlideAnimation(const Element target, const std::uint32_t step,
                               const AnimationKind kind,
                               const AnimationEffect effect,
                               const double duration)
    : m_target{target}, m_step{step}, m_kind{kind}, m_effect{effect},
      m_duration{duration} {}

SlideAnimation
SlideAnimation::with_direction(const MotionDirection direction) const {
  SlideAnimation result = *this;
  result.m_direction = direction;
  return result;
}

SlideAnimation SlideAnimation::with_delay(const double seconds) const {
  SlideAnimation result = *this;
  result.m_delay = seconds;
  return result;
}

const Element &SlideAnimation::target() const noexcept { return m_target; }

std::uint32_t SlideAnimation::step() const noexcept { return m_step; }

AnimationKind SlideAnimation::kind() const noexcept { return m_kind; }

AnimationEffect SlideAnimation::effect() const noexcept { return m_effect; }

double SlideAnimation::delay() const noexcept { return m_delay; }

double SlideAnimation::duration() const noexcept { return m_duration; }

bool SlideAnimation::has_direction() const noexcept {
  return m_direction.has_value();
}

MotionDirection SlideAnimation::direction() const {
  if (!m_direction.has_value()) {
    throw ValueNotStated();
  }
  return *m_direction;
}

std::vector<SlideAnimation> Slide::animations() const {
  if (!exists_()) {
    return {};
  }
  // the engine reads its builds through a view, which hands out targets that
  // only read; this slide's handle can edit them
  std::vector<SlideAnimation> result;
  for (const SlideAnimation &animation :
       m_typed_view->slide_animations(m_identifier)) {
    SlideAnimation editable(
        Element(m_view, m_editor, animation.target().identifier()),
        animation.step(), animation.kind(), animation.effect(),
        animation.duration());
    editable = editable.with_delay(animation.delay());
    if (animation.has_direction()) {
      editable = editable.with_direction(animation.direction());
    }
    result.push_back(editable);
  }
  return result;
}

bool Slide::hidden() const {
  return exists_() && m_typed_view->slide_hidden(m_identifier);
}

GraphicStyle Slide::background() const {
  return exists_() ? m_typed_view->slide_background(m_identifier)
                   : GraphicStyle();
}

PageLayout Slide::page_layout() const {
  return exists_() ? m_typed_view->slide_page_layout(m_identifier)
                   : PageLayout();
}

MasterPage Slide::master_page() const {
  if (!exists_()) {
    return {};
  }
  const ElementIdentifier master_page_id =
      m_typed_view->slide_master_page(m_identifier);
  return Element(m_view, m_editor, master_page_id).as_master_page();
}

std::string Sheet::name() const {
  return exists_() ? m_typed_view->sheet_name(m_identifier) : "";
}

PageLayout Sheet::page_layout() const {
  return exists_() ? m_typed_view->sheet_page_layout(m_identifier)
                   : PageLayout();
}

TableDimensions Sheet::dimensions() const {
  return exists_() ? m_typed_view->sheet_dimensions(m_identifier)
                   : TableDimensions();
}

TableDimensions
Sheet::content(const std::optional<TableDimensions> range) const {
  return exists_() ? m_typed_view->sheet_content(m_identifier, range)
                   : TableDimensions();
}

SheetCell Sheet::cell(const std::uint32_t column,
                      const std::uint32_t row) const {
  if (!exists_()) {
    return {};
  }
  const ElementIdentifier cell_id =
      m_typed_view->sheet_cell(m_identifier, column, row);
  if (cell_id == null_element_id) {
    return {};
  }
  return {m_view, m_editor, cell_id, m_view->sheet_cell_view(cell_id)};
}

ElementRange Sheet::shapes() const {
  if (!exists_()) {
    return {};
  }
  const ElementIdentifier first_shape_id =
      m_typed_view->sheet_first_shape(m_identifier);
  return ElementRange(ElementIterator(m_view, m_editor, first_shape_id));
}

void Sheet::set_cell(const std::uint32_t column, const std::uint32_t row,
                     const CellValue &value) const {
  if (!exists_()) {
    return;
  }
  // checked before the engine writes anything, so a refusal leaves the cell
  // as it was
  if (value.type() == ValueType::float_number && !value.has_number()) {
    throw ValueNotStated();
  }
  if (value.has_number() && !std::isfinite(value.number())) {
    throw UnsupportedOperation();
  }
  required(editor_().sheet_editor(m_identifier))
      .sheet_set_cell(m_identifier, column, row, value);
}

void Sheet::clear_cell(const std::uint32_t column,
                       const std::uint32_t row) const {
  set_cell(column, row, CellValue());
}

namespace {

/// Nothing for `General`, which some engines spell out.
std::optional<std::string> without_general(std::optional<std::string> code) {
  if (code.has_value() &&
      (code->empty() ||
       internal::util::string::equals_ignore_case(*code, "General"))) {
    return std::nullopt;
  }
  return code;
}

/// What no engine writes into a cell style.
void refuse_unwritable(const TableCellStyle &cell_style,
                       const TextStyle &text_style) {
  const auto stated = [](const auto &sides) {
    return sides.right.has_value() || sides.top.has_value() ||
           sides.left.has_value() || sides.bottom.has_value();
  };
  if (cell_style.vertical_align.has_value() || stated(cell_style.padding) ||
      stated(cell_style.border) || cell_style.text_rotation.has_value() ||
      cell_style.wrap_text.has_value() || text_style.font_name.has_value() ||
      text_style.font_shadow.has_value() ||
      text_style.background_color.has_value() ||
      text_style.font_position.has_value() || text_style.hidden.has_value()) {
    throw UnsupportedOperation();
  }
}

} // namespace

void Sheet::set_cell_style(const std::uint32_t column, const std::uint32_t row,
                           const TableCellStyle &cell_style,
                           const TextStyle &text_style) const {
  if (!exists_()) {
    return;
  }
  refuse_unwritable(cell_style, text_style);
  required(editor_().sheet_editor(m_identifier))
      .sheet_set_cell_style(m_identifier, column, row, cell_style, text_style);
}

void Sheet::set_row_style(const std::uint32_t row,
                          const TableCellStyle &cell_style,
                          const TextStyle &text_style) const {
  if (!exists_()) {
    return;
  }
  refuse_unwritable(cell_style, text_style);
  required(editor_().sheet_editor(m_identifier))
      .sheet_set_row_style(m_identifier, row, cell_style, text_style);
}

void Sheet::set_column_style(const std::uint32_t column,
                             const TableCellStyle &cell_style,
                             const TextStyle &text_style) const {
  if (!exists_()) {
    return;
  }
  refuse_unwritable(cell_style, text_style);
  required(editor_().sheet_editor(m_identifier))
      .sheet_set_column_style(m_identifier, column, cell_style, text_style);
}

void Sheet::insert_rows(const std::uint32_t row,
                        const std::uint32_t count) const {
  if (!exists_() || count == 0) {
    return;
  }
  required(editor_().sheet_editor(m_identifier))
      .sheet_insert_rows(m_identifier, row, count);
}

void Sheet::delete_rows(const std::uint32_t row,
                        const std::uint32_t count) const {
  if (!exists_() || count == 0) {
    return;
  }
  required(editor_().sheet_editor(m_identifier))
      .sheet_delete_rows(m_identifier, row, count);
}

void Sheet::insert_columns(const std::uint32_t column,
                           const std::uint32_t count) const {
  if (!exists_() || count == 0) {
    return;
  }
  required(editor_().sheet_editor(m_identifier))
      .sheet_insert_columns(m_identifier, column, count);
}

void Sheet::delete_columns(const std::uint32_t column,
                           const std::uint32_t count) const {
  if (!exists_() || count == 0) {
    return;
  }
  required(editor_().sheet_editor(m_identifier))
      .sheet_delete_columns(m_identifier, column, count);
}

TableStyle Sheet::style() const {
  return exists_() ? m_typed_view->sheet_style(m_identifier) : TableStyle();
}

TableColumnStyle Sheet::column_style(const std::uint32_t column) const {
  return exists_() ? m_typed_view->sheet_column_style(m_identifier, column)
                   : TableColumnStyle();
}

TableRowStyle Sheet::row_style(const std::uint32_t row) const {
  return exists_() ? m_typed_view->sheet_row_style(m_identifier, row)
                   : TableRowStyle();
}

TableCellStyle Sheet::cell_style(const std::uint32_t column,
                                 const std::uint32_t row) const {
  return exists_() ? m_typed_view->sheet_cell_style(m_identifier, column, row)
                   : TableCellStyle();
}

std::optional<std::string>
Sheet::cell_number_format(const std::uint32_t column,
                          const std::uint32_t row) const {
  return exists_() ? without_general(m_typed_view->sheet_number_format(
                         m_identifier, column, row))
                   : std::nullopt;
}

TablePosition SheetCell::position() const {
  return exists_() ? m_typed_view->sheet_cell_position(m_identifier)
                   : TablePosition(0, 0);
}

bool SheetCell::is_covered() const {
  return exists_() && m_typed_view->sheet_cell_is_covered(m_identifier);
}

TableDimensions SheetCell::span() const {
  return exists_() ? m_typed_view->sheet_cell_span(m_identifier)
                   : TableDimensions(1, 1);
}

ValueType SheetCell::value_type() const {
  return exists_() ? m_typed_view->sheet_cell_value_type(m_identifier)
                   : ValueType::unknown;
}

std::optional<std::string> SheetCell::number_format() const {
  return exists_() ? without_general(
                         m_typed_view->sheet_cell_number_format(m_identifier))
                   : std::nullopt;
}

std::optional<TableDimensions> SheetCell::array_span() const {
  return exists_() ? m_typed_view->sheet_cell_array_span(m_identifier)
                   : std::nullopt;
}

CellValue SheetCell::value() const {
  if (!exists_()) {
    return {};
  }
  // no engine states the text: it is spread over the cell's children
  const CellValue value = m_typed_view->sheet_cell_value(m_identifier);
  return value.has_text() ? value : value.with_text(element_text(*this));
}

std::string Page::name() const {
  return exists_() ? m_typed_view->page_name(m_identifier) : "";
}

GraphicStyle Page::background() const {
  return exists_() ? m_typed_view->page_background(m_identifier)
                   : GraphicStyle();
}

PageLayout Page::page_layout() const {
  return exists_() ? m_typed_view->page_layout(m_identifier) : PageLayout();
}

MasterPage Page::master_page() const {
  if (!exists_()) {
    return {};
  }
  const ElementIdentifier master_page_id =
      m_typed_view->page_master_page(m_identifier);
  return Element(m_view, m_editor, master_page_id).as_master_page();
}

PageLayout MasterPage::page_layout() const {
  return exists_() ? m_typed_view->master_page_page_layout(m_identifier)
                   : PageLayout();
}

Element MasterPage::header() const {
  return exists_() ? Element(m_view, m_editor,
                             m_typed_view->master_page_header(m_identifier))
                   : Element();
}

Element MasterPage::footer() const {
  return exists_() ? Element(m_view, m_editor,
                             m_typed_view->master_page_footer(m_identifier))
                   : Element();
}

Element MasterPage::first_header() const {
  return exists_()
             ? Element(m_view, m_editor,
                       m_typed_view->master_page_first_header(m_identifier))
             : Element();
}

Element MasterPage::first_footer() const {
  return exists_()
             ? Element(m_view, m_editor,
                       m_typed_view->master_page_first_footer(m_identifier))
             : Element();
}

MasterPage MasterPage::next_master_page() const {
  if (!exists_()) {
    return {};
  }
  const ElementIdentifier next = m_typed_view->master_page_next(m_identifier);
  return next == null_element_id
             ? *this
             : Element(m_view, m_editor, next).as_master_page();
}

TextStyle LineBreak::style() const {
  return exists_() ? m_typed_view->line_break_style(m_identifier) : TextStyle();
}

ParagraphStyle Paragraph::style() const {
  return exists_() ? m_typed_view->paragraph_style(m_identifier)
                   : ParagraphStyle();
}

MasterPage Paragraph::master_page() const {
  if (!exists_()) {
    return {};
  }
  const ElementIdentifier master_page_id =
      m_typed_view->paragraph_master_page(m_identifier);
  return Element(m_view, m_editor, master_page_id).as_master_page();
}

void Paragraph::set_style(const ParagraphStyle &style) const {
  if (!exists_()) {
    return;
  }
  if (style.direction.has_value() || style.margin.right.has_value() ||
      style.margin.top.has_value() || style.margin.bottom.has_value() ||
      style.line_height.has_value() || style.break_before.has_value() ||
      style.break_after.has_value()) {
    throw UnsupportedOperation();
  }
  if (!style.text_align.has_value() && !style.margin.left.has_value() &&
      !style.text_indent.has_value()) {
    return;
  }
  for (const std::optional<Measure> &length :
       {style.margin.left, style.text_indent}) {
    if (length.has_value()) {
      internal::util::document::check_fixed_lengths({*length});
    }
  }
  required(editor_().paragraph_editor(m_identifier))
      .paragraph_set_style(m_identifier, style);
}

TextStyle Paragraph::text_style() const {
  return exists_() ? m_typed_view->paragraph_text_style(m_identifier)
                   : TextStyle();
}

TextStyle Span::style() const {
  return exists_() ? m_typed_view->span_style(m_identifier) : TextStyle();
}

std::string Text::content() const {
  return exists_() ? m_typed_view->text_content(m_identifier) : "";
}

void Text::set_content(const std::string &text) const {
  if (!exists_()) {
    return;
  }
  required(editor_().text_editor(m_identifier))
      .text_set_content(m_identifier, text);
}

TextStyle Text::style() const {
  return exists_() ? m_typed_view->text_style(m_identifier) : TextStyle();
}

void Text::set_style(const TextStyle &style) const {
  if (!exists_()) {
    return;
  }
  if (style.font_shadow.has_value() || style.hidden.has_value()) {
    throw UnsupportedOperation();
  }
  required(editor_().text_editor(m_identifier))
      .text_set_style(m_identifier, style);
}

std::string Link::href() const {
  return exists_() ? m_typed_view->link_href(m_identifier) : "";
}

std::string Bookmark::name() const {
  return exists_() ? m_typed_view->bookmark_name(m_identifier) : "";
}

std::optional<std::string> Annotation::author() const {
  return exists_() ? m_typed_view->annotation_author(m_identifier)
                   : std::nullopt;
}

std::optional<std::string> Annotation::date() const {
  return exists_() ? m_typed_view->annotation_date(m_identifier) : std::nullopt;
}

ListType List::type() const {
  return exists_() ? m_typed_view->list_type(m_identifier)
                   : ListType::unordered;
}

std::optional<ListDefinition> List::definition() const {
  return exists_() ? m_typed_view->list_definition(m_identifier) : std::nullopt;
}

TextStyle ListItem::style() const {
  return exists_() ? m_typed_view->list_item_style(m_identifier) : TextStyle();
}

std::string Paragraph::marker() const {
  return exists_() ? m_typed_view->paragraph_marker(m_identifier) : "";
}

std::optional<ParagraphList> Paragraph::list() const {
  return exists_() ? m_typed_view->paragraph_list(m_identifier) : std::nullopt;
}

void Paragraph::remove_indent() const {
  if (exists_()) {
    required(editor_().paragraph_editor(m_identifier))
        .paragraph_remove_indents(m_identifier, true, false);
  }
}

void Paragraph::remove_text_indent() const {
  if (exists_()) {
    required(editor_().paragraph_editor(m_identifier))
        .paragraph_remove_indents(m_identifier, false, true);
  }
}

void Paragraph::set_list(const ParagraphList &list) const {
  if (exists_()) {
    if (list.has_indent()) {
      internal::util::document::check_fixed_lengths({list.indent()});
    }
    required(editor_().paragraph_editor(m_identifier))
        .paragraph_set_list(m_identifier, list);
  }
}

void Paragraph::remove_list() const {
  if (exists_()) {
    required(editor_().paragraph_editor(m_identifier))
        .paragraph_set_list(m_identifier, std::nullopt);
  }
}

std::optional<std::uint32_t> Paragraph::list_start() const {
  if (!list().has_value()) {
    throw ValueNotStated();
  }
  return m_typed_view->paragraph_list_start(m_identifier);
}

void Paragraph::set_list_start(const std::optional<std::uint32_t> start) const {
  if (start == 0) {
    throw std::invalid_argument("a list counts from 1");
  }
  if (!list().has_value()) {
    throw UnsupportedOperation();
  }
  required(editor_().paragraph_editor(m_identifier))
      .paragraph_set_list_start(m_identifier, start);
}

ListLabel Paragraph::list_label() const {
  const std::optional<ListCount> count =
      list().has_value() ? parent().as_list_item().count() : std::nullopt;
  if (!count.has_value()) {
    throw ValueNotStated();
  }
  const ListLevel &level = count->definition();
  return {level.format(),
          level.format() == ListNumberFormat::bullet ? level.label() : ""};
}

void Paragraph::set_list_label(const ListLabel &label) const {
  if (!list().has_value()) {
    throw UnsupportedOperation();
  }
  // a level that shows no number has no label to change, nor one to go back
  // to
  if (const ListLabel current = list_label();
      current.is_bulleted() != label.is_bulleted() ||
      (!current.is_bulleted() &&
       current.number_format() == ListNumberFormat::none)) {
    throw UnsupportedOperation();
  }
  required(editor_().paragraph_editor(m_identifier))
      .paragraph_set_list_label(m_identifier, label);
}

ParagraphList::ParagraphList(const ListType type, const std::uint32_t level)
    : m_type{type}, m_level{level} {}

ParagraphList ParagraphList::with_style(std::string style) const {
  ParagraphList result = *this;
  result.m_style = std::move(style);
  return result;
}

ParagraphList ParagraphList::with_indent(const Measure indent) const {
  ParagraphList result = *this;
  result.m_indent = indent;
  return result;
}

ListType ParagraphList::type() const noexcept { return m_type; }

std::uint32_t ParagraphList::level() const noexcept { return m_level; }

bool ParagraphList::has_style() const noexcept { return !m_style.empty(); }

const std::string &ParagraphList::style() const {
  if (m_style.empty()) {
    throw ValueNotStated();
  }
  return m_style;
}

bool ParagraphList::has_indent() const noexcept { return m_indent.has_value(); }

Measure ParagraphList::indent() const {
  if (!m_indent.has_value()) {
    throw ValueNotStated();
  }
  return *m_indent;
}

ListLabel::ListLabel(const ListNumberFormat format, std::string bullet)
    : m_format{format}, m_bullet{std::move(bullet)} {}

ListLabel ListLabel::numbered(const ListNumberFormat format) {
  if (format == ListNumberFormat::none || format == ListNumberFormat::bullet) {
    throw std::invalid_argument("a numbered label takes a number format");
  }
  return {format, ""};
}

ListLabel ListLabel::bulleted(std::string glyph) {
  if (glyph.empty()) {
    throw std::invalid_argument("a bullet takes a glyph");
  }
  return {ListNumberFormat::bullet, std::move(glyph)};
}

bool ListLabel::is_bulleted() const noexcept {
  return m_format == ListNumberFormat::bullet;
}

ListNumberFormat ListLabel::number_format() const {
  if (is_bulleted()) {
    throw ValueNotStated();
  }
  return m_format;
}

const std::string &ListLabel::bullet() const {
  if (!is_bulleted()) {
    throw ValueNotStated();
  }
  return m_bullet;
}

std::string ListItem::marker() const {
  return exists_() ? m_typed_view->list_item_marker(m_identifier) : "";
}

std::optional<std::uint32_t> ListItem::number() const {
  return exists_() ? m_typed_view->list_item_number(m_identifier)
                   : std::nullopt;
}

std::optional<ListCount> ListItem::count() const {
  return exists_() ? m_typed_view->list_item_count(m_identifier) : std::nullopt;
}

TableRow Table::first_row() const {
  if (!exists_()) {
    return {};
  }
  const ElementIdentifier row_id = m_typed_view->table_first_row(m_identifier);
  return Element(m_view, m_editor, row_id).as_table_row();
}

TableColumn Table::first_column() const {
  if (!exists_()) {
    return {};
  }
  const ElementIdentifier column_id =
      m_typed_view->table_first_column(m_identifier);
  return Element(m_view, m_editor, column_id).as_table_column();
}

ElementRange Table::columns() const {
  return exists_() ? ElementRange(ElementIterator(
                         m_view, m_editor,
                         m_typed_view->table_first_column(m_identifier)))
                   : ElementRange();
}

ElementRange Table::rows() const {
  return exists_() ? ElementRange(ElementIterator(
                         m_view, m_editor,
                         m_typed_view->table_first_row(m_identifier)))
                   : ElementRange();
}

TableDimensions Table::dimensions() const {
  return exists_() ? m_typed_view->table_dimensions(m_identifier)
                   : TableDimensions();
}

namespace {

/// @throws as `Table::insert_rows` and the rest describe.
void check_table_edit(const std::uint32_t at, const std::uint32_t count,
                      const std::uint32_t size, const bool insert,
                      const std::uint32_t limit) {
  if (count == 0) {
    throw std::invalid_argument("a table edit takes at least one row or "
                                "column");
  }
  if (insert ? at > size : at >= size || count > size - at) {
    throw std::out_of_range("past the table's last row or column");
  }
  if (insert ? count > limit - std::min(size, limit) : count == size) {
    throw std::invalid_argument(insert ? "a table takes at most 1000 rows "
                                         "and 63 columns"
                                       : "a table keeps a row and a column");
  }
}

} // namespace

void Table::insert_rows(const std::uint32_t row,
                        const std::uint32_t count) const {
  if (exists_()) {
    check_table_edit(row, count, dimensions().rows, true, 1000);
    required(editor_().table_editor(m_identifier))
        .table_insert_rows(m_identifier, row, count);
  }
}

void Table::delete_rows(const std::uint32_t row,
                        const std::uint32_t count) const {
  if (exists_()) {
    check_table_edit(row, count, dimensions().rows, false, 0);
    required(editor_().table_editor(m_identifier))
        .table_delete_rows(m_identifier, row, count);
  }
}

void Table::insert_columns(const std::uint32_t column,
                           const std::uint32_t count) const {
  if (exists_()) {
    check_table_edit(column, count, dimensions().columns, true, 63);
    required(editor_().table_editor(m_identifier))
        .table_insert_columns(m_identifier, column, count);
  }
}

void Table::delete_columns(const std::uint32_t column,
                           const std::uint32_t count) const {
  if (exists_()) {
    check_table_edit(column, count, dimensions().columns, false, 0);
    required(editor_().table_editor(m_identifier))
        .table_delete_columns(m_identifier, column, count);
  }
}

TableStyle Table::style() const {
  return exists_() ? m_typed_view->table_style(m_identifier) : TableStyle();
}

TableColumnStyle TableColumn::style() const {
  return exists_() ? m_typed_view->table_column_style(m_identifier)
                   : TableColumnStyle();
}

TableRowStyle TableRow::style() const {
  return exists_() ? m_typed_view->table_row_style(m_identifier)
                   : TableRowStyle();
}

bool TableCell::is_covered() const {
  return exists_() && m_typed_view->table_cell_is_covered(m_identifier);
}

TableDimensions TableCell::span() const {
  return exists_() ? m_typed_view->table_cell_span(m_identifier)
                   : TableDimensions();
}

ValueType TableCell::value_type() const {
  return exists_() ? m_typed_view->table_cell_value_type(m_identifier)
                   : ValueType::string;
}

TableCellStyle TableCell::style() const {
  return exists_() ? m_typed_view->table_cell_style(m_identifier)
                   : TableCellStyle();
}

ShapeType Frame::shape_type() const {
  return exists_() ? m_typed_view->frame_shape_type(m_identifier)
                   : ShapeType::none;
}

AnchorType Frame::anchor_type() const {
  return exists_() ? m_typed_view->frame_anchor_type(m_identifier)
                   : AnchorType::none;
}

std::optional<TablePosition> Frame::anchor_cell() const {
  return exists_() ? m_typed_view->frame_anchor_cell(m_identifier)
                   : std::nullopt;
}

std::optional<Measure> Frame::x() const {
  return exists_() ? m_typed_view->frame_x(m_identifier)
                   : std::optional<Measure>();
}

std::optional<Measure> Frame::y() const {
  return exists_() ? m_typed_view->frame_y(m_identifier)
                   : std::optional<Measure>();
}

std::optional<Measure> Frame::width() const {
  return exists_() ? m_typed_view->frame_width(m_identifier)
                   : std::optional<Measure>();
}

std::optional<Measure> Frame::height() const {
  return exists_() ? m_typed_view->frame_height(m_identifier)
                   : std::optional<Measure>();
}

std::optional<std::int32_t> Frame::z_index() const {
  return exists_() ? m_typed_view->frame_z_index(m_identifier)
                   : std::optional<std::int32_t>();
}

std::optional<DrawingTransform> Frame::transform() const {
  return exists_() ? m_typed_view->frame_transform(m_identifier)
                   : std::optional<DrawingTransform>();
}

std::optional<TextPathMode> Frame::text_path() const {
  return exists_() ? m_typed_view->frame_text_path(m_identifier) : std::nullopt;
}

std::optional<DrawingPath> Frame::path() const {
  return exists_() ? m_typed_view->frame_path(m_identifier)
                   : std::optional<DrawingPath>();
}

std::optional<DrawingLine> Frame::line() const {
  return exists_() ? m_typed_view->frame_line(m_identifier)
                   : std::optional<DrawingLine>();
}

GraphicStyle Frame::style() const {
  return exists_() ? m_typed_view->frame_style(m_identifier) : GraphicStyle();
}

void Frame::move_to(const Measure &x, const Measure &y) const {
  internal::util::document::check_fixed_lengths({x, y});
  if (exists_()) {
    required(editor_().frame_editor(m_identifier))
        .frame_move_to(m_identifier, x, y);
  }
}

void Frame::resize(const Measure &width, const Measure &height) const {
  internal::util::document::check_fixed_lengths({width, height});
  if (width.magnitude() <= 0 || height.magnitude() <= 0) {
    throw std::invalid_argument("a frame needs a positive size");
  }
  if (exists_()) {
    required(editor_().frame_editor(m_identifier))
        .frame_resize(m_identifier, width, height);
  }
}

bool Image::is_internal() const {
  return exists_() && m_typed_view->image_is_internal(m_identifier);
}

std::optional<File> Image::file() const {
  return exists_() ? m_typed_view->image_file(m_identifier)
                   : std::optional<File>();
}

std::string Image::href() const {
  return exists_() ? m_typed_view->image_href(m_identifier) : "";
}

std::optional<std::string> Image::description() const {
  return exists_() ? m_typed_view->image_description(m_identifier)
                   : std::optional<std::string>();
}

} // namespace odr
