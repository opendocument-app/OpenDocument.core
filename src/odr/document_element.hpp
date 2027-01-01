#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <odr/definitions.hpp>
#include <odr/quantity.hpp>
#include <odr/table_dimension.hpp>
#include <odr/table_position.hpp>

namespace odr {
class File;
struct TextStyle;
struct ParagraphStyle;
struct TableStyle;
struct TableColumnStyle;
struct TableRowStyle;
struct TableCellStyle;
struct GraphicStyle;
struct PageLayout;
class ListCount;
class ListDefinition;
enum class ListNumberFormat;
} // namespace odr

namespace odr::internal::abstract {

class ElementView;
class TextRootView;
class SlideView;
class PageView;
class SheetView;
class SheetCellView;
class MasterPageView;
class LineBreakView;
class ParagraphView;
class SpanView;
class TextView;
class LinkView;
class BookmarkView;
class AnnotationView;
class ListView;
class ListItemView;
class TableView;
class TableColumnView;
class TableRowView;
class TableCellView;
class FrameView;
class ImageView;
class ElementEditor;
} // namespace odr::internal::abstract

namespace odr {

class Element;
class ElementIterator;
class ElementRange;
class TextRoot;
class Slide;
class Sheet;
class SheetCell;
class Page;
class MasterPage;
class LineBreak;
class Paragraph;
class Span;
class Text;
class Link;
class Bookmark;
class Annotation;
class List;
class ListItem;
class Table;
class TableColumn;
class TableRow;
class TableCell;
class Frame;
class Image;

/// Collection of element types.
enum class ElementType {
  none,

  root,
  slide,
  sheet,
  page,

  master_page,

  sheet_cell,

  text,
  line_break,
  page_break,
  paragraph,
  span,
  link,
  bookmark,

  list,
  list_item,

  table,
  table_column,
  table_row,
  table_cell,

  frame,
  image,

  group,

  /// A comment on the text, its paragraphs as children, at its reference point.
  annotation,
};

/// Collection of shapes a frame draws.
enum class ShapeType {
  none, ///< a plain box, drawing no outline of its own
  rect,
  ellipse,
  line,
  custom, ///< an outline of its own, read from @ref Frame::path
};

/// What a slide show does as a slide comes in.
enum class SlideTransitionEffect {
  cut,     ///< nothing: the slide is there at once
  fade,    ///< it fades in over the last one
  push,    ///< it comes in and pushes the last one out
  wipe,    ///< an edge moving across uncovers it
  cover,   ///< it slides in over the last one
  uncover, ///< the last one slides out from over it
  split,   ///< it opens from the middle
  zoom,    ///< it grows from the middle
  box,     ///< a rectangle growing from the middle uncovers it
  diamond, ///< a diamond growing from the middle uncovers it
  circle,  ///< a circle growing from the middle uncovers it
  wheel,   ///< blades turning clockwise around the middle uncover it
  wedge,   ///< a wedge opening from the top around the middle uncovers it
};

/// The way something moves across the screen.
enum class MotionDirection {
  left,
  right,
  up,
  down,
};

/// How a slide comes in during a slide show, and when it goes on by itself.
class SlideTransition final {
public:
  /// @p effect over @p duration seconds.
  SlideTransition(SlideTransitionEffect effect, double duration);

  /// This transition, its motion going @p direction.
  [[nodiscard]] SlideTransition with_direction(MotionDirection direction) const;
  /// This `wheel`, with @p blades of them.
  [[nodiscard]] SlideTransition with_blades(std::uint32_t blades) const;
  /// This transition the other way: a `box`, `diamond` or `circle` closes over
  /// the last slide, a `wheel` turns counter-clockwise, a `wedge` opens from
  /// the bottom.
  [[nodiscard]] SlideTransition with_reverse() const;
  /// This transition, the show going on by itself after @p seconds.
  [[nodiscard]] SlideTransition with_advance_after(double seconds) const;

  [[nodiscard]] SlideTransitionEffect effect() const noexcept;
  /// In seconds.
  [[nodiscard]] double duration() const noexcept;
  /// Whether the effect moves one way.
  [[nodiscard]] bool has_direction() const noexcept;
  /// @throws ValueNotStated where it moves no one way.
  [[nodiscard]] MotionDirection direction() const;
  /// The blades of a `wheel`.
  [[nodiscard]] std::uint32_t blades() const noexcept;
  [[nodiscard]] bool is_reversed() const noexcept;
  /// Whether the show goes on by itself; else it waits for a click.
  [[nodiscard]] bool has_advance_after() const noexcept;
  /// In seconds. @throws ValueNotStated where it waits for a click.
  [[nodiscard]] double advance_after() const;

private:
  SlideTransitionEffect m_effect{SlideTransitionEffect::cut};
  double m_duration{0};
  std::optional<MotionDirection> m_direction;
  std::uint32_t m_blades{1};
  bool m_reversed{false};
  std::optional<double> m_advance_after;
};

/// What a build does to what it targets.
enum class AnimationKind {
  entrance, ///< brings it in
  exit,     ///< takes it out
  emphasis, ///< draws attention to it, which a show plays as nothing
};

/// How a build brings something in or takes it out.
enum class AnimationEffect {
  appear, ///< at once; also every effect a browser is not asked to draw
  fade,
  fly,   ///< moving in from beyond the slide's edge, or out past it
  wipe,  ///< an edge moving across uncovers or covers it
  split, ///< it opens from, or closes to, its middle
  zoom,  ///< it grows from, or shrinks to, its middle
};

/// How a Fontwork or WordArt shape fits its text to its path.
enum class TextPathMode {
  normal, ///< the text at its own size
  path,   ///< each line stretched along the path
  shape,  ///< each line stretched to fill the shape
};

/// Collection of anchor types.
enum class AnchorType {
  none, ///< the frame does not exist, so it is anchored nowhere
  as_char,
  at_char,
  at_frame,
  at_page,
  at_paragraph,
};

/// Cell value category. Percentages and currencies are numeric; date and time
/// categories may come from the cell’s number format.
enum class ValueType {
  unknown,
  string,
  float_number,
  boolean, ///< states 1 or 0 as its number
  date,
  time,
  error, ///< an evaluation error the file recorded
};

/// Immutable cell value for SheetCell::value and Sheet::set_cell.
/// Numeric values may carry display text or use the cell’s number format.
class CellValue final {
public:
  /// A cell stating no value.
  CellValue() noexcept = default;
  /// A string cell showing @p text.
  explicit CellValue(std::string text);
  /// A number cell showing @p text for @p number.
  explicit CellValue(double number, std::string text);
  /// A number cell showing @p number in the shortest spelling that reads back
  /// as it.
  explicit CellValue(double number);
  /// A cell typed @p type and stating nothing else — what a decoder builds on,
  /// since a file types a cell whatever it goes on to state.
  explicit CellValue(ValueType type);

  /// Adds a numeric value, also used by boolean, date and time cells.
  [[nodiscard]] CellValue with_number(double number) const;
  /// The same value shown as @p text.
  [[nodiscard]] CellValue with_text(std::string text) const;
  /// The same value behind @p formula, in the format's own syntax —
  /// `of:=SUM([.A1:.B2])` for odf, `SUM(A1:B2)` for ooxml. Empty where an
  /// ooxml cell shares a formula only the group's master spells.
  [[nodiscard]] CellValue with_formula(std::string formula) const;

  [[nodiscard]] ValueType type() const noexcept;

  [[nodiscard]] bool has_number() const noexcept;
  [[nodiscard]] bool has_text() const noexcept;
  [[nodiscard]] bool has_formula() const noexcept;

  /// A date states days since 1899-12-30, the time of day in the fraction,
  /// whatever the file counts from; a time states its length in days.
  /// @throws ValueNotStated where the cell states none.
  [[nodiscard]] double number() const;
  /// @throws ValueNotStated where the cell shows no text.
  [[nodiscard]] const std::string &text() const;
  /// @throws ValueNotStated where the cell holds no formula.
  [[nodiscard]] const std::string &formula() const;

private:
  ValueType m_type{ValueType::unknown};
  std::optional<double> m_number;
  std::optional<std::string> m_text;
  std::optional<std::string> m_formula;
};

/// Collection of list types.
enum class ListType {
  unordered,
  ordered,
};

/// Where a paragraph sits in a list: the kind, the level counted from 0, and
/// the list style that numbers it.
class ParagraphList final {
public:
  ParagraphList(ListType type, std::uint32_t level);

  /// A copy in the list style @p style: an ODF list style's name or a docx
  /// `w:numId`.
  [[nodiscard]] ParagraphList with_style(std::string style) const;
  /// A copy that moves every level in by @p indent, a length in a fixed unit,
  /// where a new list is made for it. Text documents and odp only.
  [[nodiscard]] ParagraphList with_indent(Measure indent) const;

  [[nodiscard]] ListType type() const noexcept;
  [[nodiscard]] std::uint32_t level() const noexcept;
  [[nodiscard]] bool has_style() const noexcept;
  /// @throws ValueNotStated where no style is stated.
  [[nodiscard]] const std::string &style() const;
  /// Never stated by `Paragraph::list`; `ListDefinition::indent` is.
  [[nodiscard]] bool has_indent() const noexcept;
  /// @throws ValueNotStated where no indent is stated.
  [[nodiscard]] Measure indent() const;

  bool operator==(const ParagraphList &) const = default;

private:
  ListType m_type;
  std::uint32_t m_level;
  std::string m_style;
  std::optional<Measure> m_indent;
};

/// How a list level marks its items: a number in a format, or a bullet.
class ListLabel final {
public:
  /// @throws std::invalid_argument for `none` and `bullet`.
  static ListLabel numbered(ListNumberFormat format);
  /// @throws std::invalid_argument for an empty glyph.
  static ListLabel bulleted(std::string glyph);

  [[nodiscard]] bool is_bulleted() const noexcept;
  /// `none` for a level read that shows no number.
  /// @throws ValueNotStated where bulleted.
  [[nodiscard]] ListNumberFormat number_format() const;
  /// @throws ValueNotStated where numbered.
  [[nodiscard]] const std::string &bullet() const;

  bool operator==(const ListLabel &) const = default;

private:
  ListLabel(ListNumberFormat format, std::string bullet);

  ListNumberFormat m_format;
  std::string m_bullet;

  friend class Paragraph;
};

/// Represents an element in a document.
class Element {
public:
  Element();
  /// A handle that only reads: every edit through it is unsupported.
  Element(const internal::abstract::ElementView *view,
          ElementIdentifier identifier);
  /// @p editor edits the document, null where it is not editable.
  Element(const internal::abstract::ElementView *view,
          internal::abstract::ElementEditor *editor,
          ElementIdentifier identifier);

  explicit operator bool() const;

  [[nodiscard]] ElementType type() const;

  /// The address an edit operation names this element by; unique within one
  /// document, and the same for every decode of the same bytes.
  [[nodiscard]] ElementIdentifier identifier() const noexcept;

  [[nodiscard]] Element parent() const;
  [[nodiscard]] Element first_child() const;
  [[nodiscard]] Element previous_sibling() const;
  [[nodiscard]] Element next_sibling() const;

  [[nodiscard]] bool is_unique() const;
  [[nodiscard]] bool is_self_locatable() const;
  [[nodiscard]] bool is_editable() const;

  [[nodiscard]] ElementRange children() const;

  [[nodiscard]] TextRoot as_text_root() const;
  [[nodiscard]] Slide as_slide() const;
  [[nodiscard]] Sheet as_sheet() const;
  [[nodiscard]] Page as_page() const;
  [[nodiscard]] SheetCell as_sheet_cell() const;
  [[nodiscard]] MasterPage as_master_page() const;
  [[nodiscard]] LineBreak as_line_break() const;
  [[nodiscard]] Paragraph as_paragraph() const;
  [[nodiscard]] Span as_span() const;
  [[nodiscard]] Text as_text() const;
  [[nodiscard]] Link as_link() const;
  [[nodiscard]] Bookmark as_bookmark() const;
  [[nodiscard]] Annotation as_annotation() const;
  [[nodiscard]] List as_list() const;
  [[nodiscard]] ListItem as_list_item() const;
  [[nodiscard]] Table as_table() const;
  [[nodiscard]] TableColumn as_table_column() const;
  [[nodiscard]] TableRow as_table_row() const;
  [[nodiscard]] TableCell as_table_cell() const;
  [[nodiscard]] Frame as_frame() const;
  [[nodiscard]] Image as_image() const;

protected:
  const internal::abstract::ElementView *m_view{nullptr};
  internal::abstract::ElementEditor *m_editor{nullptr};
  ElementIdentifier m_identifier{null_element_id};

  /// The editor of the document.
  /// @throws UnsupportedOperation where the handle only reads.
  [[nodiscard]] internal::abstract::ElementEditor &editor_() const;

  /// Identifiers are only unique within one document, so the view has to
  /// take part. Elements that don't exist carry no view to compare and are
  /// all equal to each other.
  friend bool operator==(const Element &lhs, const Element &rhs) {
    if (!lhs.exists_() || !rhs.exists_()) {
      return lhs.exists_() == rhs.exists_();
    }
    return lhs.m_view == rhs.m_view && lhs.m_identifier == rhs.m_identifier;
  }

  [[nodiscard]] bool exists_() const;
};

/// Represents an iterator for elements in a document.
class ElementIterator {
public:
  using value_type = Element;
  using difference_type = std::ptrdiff_t;
  using pointer = Element *;
  using reference = Element;
  using iterator_category = std::forward_iterator_tag;

  ElementIterator();
  ElementIterator(const internal::abstract::ElementView *view,
                  internal::abstract::ElementEditor *editor,
                  ElementIdentifier identifier);

  Element operator*() const;

  ElementIterator &operator++();
  ElementIterator operator++(int);

private:
  const internal::abstract::ElementView *m_view{nullptr};
  internal::abstract::ElementEditor *m_editor{nullptr};
  ElementIdentifier m_identifier{null_element_id};

  /// Same rule as @ref Element. Compare the view too, and treat every
  /// exhausted iterator as the end iterator regardless of which range it came
  /// from.
  friend bool operator==(const ElementIterator &lhs,
                         const ElementIterator &rhs) {
    if (!lhs.exists_() || !rhs.exists_()) {
      return lhs.exists_() == rhs.exists_();
    }
    return lhs.m_view == rhs.m_view && lhs.m_identifier == rhs.m_identifier;
  }

  [[nodiscard]] bool exists_() const;
};

/// Represents a range of elements in a document.
class ElementRange {
public:
  ElementRange();
  explicit ElementRange(const ElementIterator &begin);
  ElementRange(const ElementIterator &begin, const ElementIterator &end);

  [[nodiscard]] ElementIterator begin() const;
  [[nodiscard]] ElementIterator end() const;

private:
  ElementIterator m_begin;
  ElementIterator m_end;
};

/// Represents a typed element in a document.
template <typename T> class ElementBase : public Element {
public:
  ElementBase() = default;
  ElementBase(const internal::abstract::ElementView *view,
              internal::abstract::ElementEditor *editor,
              ElementIdentifier identifier, const T *typed_view)
      : Element(view, editor, identifier), m_typed_view{typed_view} {}

  explicit operator bool() const { return exists_(); }

protected:
  const T *m_typed_view{nullptr};

  [[nodiscard]] bool exists_() const {
    return Element::exists_() && m_typed_view != nullptr;
  }
};

/// Represents a root element in a document.
class TextRoot final : public ElementBase<internal::abstract::TextRootView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] PageLayout page_layout() const;

  [[nodiscard]] MasterPage first_master_page() const;
};

/// One build of a slide: an effect on a frame, or on a paragraph of one.
class SlideAnimation final {
public:
  /// @p kind of build on @p target in step @p step, as @p effect over
  /// @p duration seconds.
  SlideAnimation(Element target, std::uint32_t step, AnimationKind kind,
                 AnimationEffect effect, double duration);

  /// This build, its motion going @p direction.
  [[nodiscard]] SlideAnimation with_direction(MotionDirection direction) const;
  /// This build, starting @p seconds after its step does.
  [[nodiscard]] SlideAnimation with_delay(double seconds) const;

  [[nodiscard]] const Element &target() const noexcept;
  /// 0 plays as the slide comes in, 1 on the first click, and so on.
  [[nodiscard]] std::uint32_t step() const noexcept;
  [[nodiscard]] AnimationKind kind() const noexcept;
  [[nodiscard]] AnimationEffect effect() const noexcept;
  /// The seconds after its step starts, which take in every effect it plays
  /// after.
  [[nodiscard]] double delay() const noexcept;
  /// In seconds.
  [[nodiscard]] double duration() const noexcept;
  /// Whether the effect moves one way.
  [[nodiscard]] bool has_direction() const noexcept;
  /// @throws ValueNotStated where it moves no one way.
  [[nodiscard]] MotionDirection direction() const;

private:
  Element m_target;
  std::uint32_t m_step{0};
  AnimationKind m_kind{AnimationKind::entrance};
  AnimationEffect m_effect{AnimationEffect::appear};
  double m_delay{0};
  double m_duration{0};
  std::optional<MotionDirection> m_direction;
};

/// Represents a slide element in a document.
class Slide final : public ElementBase<internal::abstract::SlideView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] std::string name() const;

  [[nodiscard]] PageLayout page_layout() const;

  [[nodiscard]] MasterPage master_page() const;

  /// The fill the page shows: its own, else its master page's unless the page
  /// hides that.
  [[nodiscard]] GraphicStyle background() const;

  /// Whether a slide show skips the slide.
  [[nodiscard]] bool hidden() const;
  /// How a slide show brings the slide in; none where the file states
  /// nothing.
  [[nodiscard]] std::optional<SlideTransition> transition() const;
  /// The slide's builds in the order they play.
  [[nodiscard]] std::vector<SlideAnimation> animations() const;
};

/// Represents a sheet element in a document.
class Sheet final : public ElementBase<internal::abstract::SheetView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] std::string name() const;

  /// The paper the sheet is meant to be printed on, where the file states one.
  [[nodiscard]] PageLayout page_layout() const;

  [[nodiscard]] TableDimensions dimensions() const;
  [[nodiscard]] TableDimensions
  content(std::optional<TableDimensions> range) const;

  [[nodiscard]] SheetCell cell(std::uint32_t column, std::uint32_t row) const;
  [[nodiscard]] ElementRange shapes() const;

  /// Sets a cell value. ODF clears dependent formula caches; OOXML keeps them
  /// and requests recalculation on load. A formula is in the syntax
  /// @ref CellValue::with_formula states, and has no result until
  /// @ref Spreadsheet::recalculate or a save computes one.
  /// @throws UnsupportedOperation for unwritable cells, a formula that does
  /// not parse, the anchor of an array or a shared formula, a formula in a
  /// csv, or nonfinite numbers.
  /// @throws ValueNotStated for a numeric value without a number.
  void set_cell(std::uint32_t column, std::uint32_t row,
                const CellValue &value) const;
  /// Takes the cell's value away, keeping the style it carries. Not the same
  /// as writing an empty string.
  void clear_cell(std::uint32_t column, std::uint32_t row) const;
  /// States the set fields of both styles on the cell and leaves the rest; a
  /// fill of alpha 0 takes the fill away, a `font_color` of alpha 0 is
  /// automatic.
  /// @throws UnsupportedOperation where the cell cannot be styled, or a style
  ///         sets a field no engine writes.
  void set_cell_style(std::uint32_t column, std::uint32_t row,
                      const TableCellStyle &cell_style,
                      const TextStyle &text_style) const;
  /// @ref set_cell_style on every cell of the row, also the ones a later
  /// write makes.
  void set_row_style(std::uint32_t row, const TableCellStyle &cell_style,
                     const TextStyle &text_style) const;
  /// @ref set_cell_style on every cell of the column, also the ones a later
  /// write makes.
  void set_column_style(std::uint32_t column, const TableCellStyle &cell_style,
                        const TextStyle &text_style) const;

  /// Inserts @p count empty rows at @p row, shifting cells and all
  /// references.
  /// A merged cell the edit goes through grows.
  /// @throws UnsupportedOperation if the edit pushes a cell off the grid.
  void insert_rows(std::uint32_t row, std::uint32_t count) const;
  /// Removes @p count rows from @p row on, and moves the rows below up. A
  /// reference into the removed rows becomes `#REF!`.
  /// A merged cell that loses a part shrinks.
  /// @throws UnsupportedOperation where the edit would take the start of a
  /// merged cell and not all of it.
  void delete_rows(std::uint32_t row, std::uint32_t count) const;

  /// Inserts @p count empty columns at @p column, shifting cells and all
  /// references.
  /// A merged cell the edit goes through grows.
  /// @throws UnsupportedOperation if the edit pushes a cell off the grid.
  void insert_columns(std::uint32_t column, std::uint32_t count) const;
  /// Removes @p count columns from @p column on, and moves the columns right
  /// of them left. A reference into the removed columns becomes `#REF!`.
  /// A merged cell that loses a part shrinks.
  /// @throws UnsupportedOperation where the edit would take the start of a
  /// merged cell and not all of it.
  void delete_columns(std::uint32_t column, std::uint32_t count) const;

  [[nodiscard]] TableStyle style() const;
  [[nodiscard]] TableColumnStyle column_style(std::uint32_t column) const;
  [[nodiscard]] TableRowStyle row_style(std::uint32_t row) const;
  [[nodiscard]] TableCellStyle cell_style(std::uint32_t column,
                                          std::uint32_t row) const;
  /// @ref SheetCell::number_format by position, so an empty cell has one too:
  /// the format of its row or its column.
  [[nodiscard]] std::optional<std::string>
  cell_number_format(std::uint32_t column, std::uint32_t row) const;
};

/// Represents a sheet cell element in a document.
class SheetCell final : public ElementBase<internal::abstract::SheetCellView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] TablePosition position() const;
  [[nodiscard]] bool is_covered() const;
  [[nodiscard]] TableDimensions span() const;
  [[nodiscard]] ValueType value_type() const;
  /// @ref value_type is the narrower and cheaper question the renderer asks.
  [[nodiscard]] CellValue value() const;
  /// The format code the cell shows a number in, as MS-XLS 2.4.126 spells
  /// it: `0.00%`. Nothing for `General`.
  [[nodiscard]] std::optional<std::string> number_format() const;
  /// The columns and rows the cell's array formula fills, from the cell on.
  /// Nothing for a cell that states no array formula.
  [[nodiscard]] std::optional<TableDimensions> array_span() const;
};

/// Represents a page element in a document.
class Page final : public ElementBase<internal::abstract::PageView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] std::string name() const;

  [[nodiscard]] PageLayout page_layout() const;

  [[nodiscard]] MasterPage master_page() const;

  /// The fill the page shows: its own, else its master page's unless the page
  /// hides that.
  [[nodiscard]] GraphicStyle background() const;
};

/// Represents a master page element in a document.
class MasterPage final
    : public ElementBase<internal::abstract::MasterPageView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] PageLayout page_layout() const;
  /// The header of a text document's page; an absent element where none.
  [[nodiscard]] Element header() const;
  /// The footer of a text document's page; an absent element where none.
  [[nodiscard]] Element footer() const;
  /// The first page's header, where it differs; else an absent element.
  [[nodiscard]] Element first_header() const;
  /// The first page's footer, where it differs; else an absent element.
  [[nodiscard]] Element first_footer() const;
  /// The master page the following page takes; this one where none is named.
  [[nodiscard]] MasterPage next_master_page() const;
};

/// Represents a line break element in a document.
class LineBreak final : public ElementBase<internal::abstract::LineBreakView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] TextStyle style() const;
};

/// Represents a paragraph element in a document.
class Paragraph final : public ElementBase<internal::abstract::ParagraphView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] ParagraphStyle style() const;
  /// The master page whose page this paragraph opens; an absent one where it
  /// names none.
  [[nodiscard]] MasterPage master_page() const;
  /// States the set fields of @p style on the paragraph and leaves the rest.
  /// Only `text_align`, `margin.left` and `text_indent`, lengths in a fixed
  /// unit, are written; any other field refuses with `UnsupportedOperation`.
  void set_style(const ParagraphStyle &style) const;
  /// Takes away the left indent the paragraph states itself, for that of its
  /// style or list level to show.
  void remove_indent() const;
  /// As `remove_indent`, for the first line's.
  void remove_text_indent() const;
  [[nodiscard]] TextStyle text_style() const;
  /// A heading's number in a numbered outline, "1.2"; empty for any other
  /// paragraph, also one in a list (see `ListItem::marker`).
  [[nodiscard]] std::string marker() const;

  /// The list the paragraph is an item of; absent where it is in none.
  [[nodiscard]] std::optional<ParagraphList> list() const;
  /// Makes the paragraph an item of a list at @p list's level: of the list
  /// before it where that has @p list's style, else of the one after, else of
  /// a new one. Without a style, its own or a neighbour's of the same kind
  /// serves, the latter only where it shows a marker and is no docx list of
  /// headings, else the document's default for the kind. A level more than one
  /// deeper than the item before refuses with `UnsupportedOperation`.
  ///
  /// Indents the paragraph states itself stay and win over the level's in a
  /// text document; `remove_indent` and `remove_text_indent` take them away.
  void set_list(const ParagraphList &list) const;
  /// Takes the paragraph out of its list; the items after it count on.
  void remove_list() const;
  /// The number the paragraph's item starts its list's numbering at: the
  /// first item of a list that continues no other, and one given a start;
  /// none where it counts on from the item before.
  /// @throws ValueNotStated where it is in no list.
  [[nodiscard]] std::optional<std::uint32_t> list_start() const;
  /// Starts the numbering again at @p start, from 1, at the paragraph's item,
  /// or lets it count on where none; on the first item of a list, none
  /// continues the nearest numbered list before it. A nested item, a bulleted
  /// level and a paragraph in no list refuse with `UnsupportedOperation`.
  void set_list_start(std::optional<std::uint32_t> start) const;
  /// How the paragraph's level of its list marks its items.
  /// @throws ValueNotStated where it is in no list.
  [[nodiscard]] ListLabel list_label() const;
  /// Marks the items at the paragraph's level, in every list of its list's
  /// style, with @p label: another number format for a numbered level,
  /// another glyph for a bulleted one. Switching between the two is
  /// `set_list`'s and refuses with `UnsupportedOperation`, as a paragraph in
  /// no list does.
  void set_list_label(const ListLabel &label) const;
};

/// Represents a span element in a document.
class Span final : public ElementBase<internal::abstract::SpanView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] TextStyle style() const;
};

/// Represents a text element in a document.
class Text final : public ElementBase<internal::abstract::TextView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] std::string content() const;
  void set_content(const std::string &text) const;

  [[nodiscard]] TextStyle style() const;
  /// States the set fields of @p style on the run and leaves the rest. A
  /// `background_color` with alpha 0 removes a highlight, a `font_color` with
  /// alpha 0 is automatic, and in an ODF or docx link the link's. `font_shadow`
  /// and `hidden` refuse with `UnsupportedOperation`.
  void set_style(const TextStyle &style) const;
};

/// Represents a link element in a document.
class Link final : public ElementBase<internal::abstract::LinkView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] std::string href() const;
};

/// Represents a bookmark element in a document.
class Bookmark final : public ElementBase<internal::abstract::BookmarkView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] std::string name() const;
};

/// A comment on the text.
class Annotation final
    : public ElementBase<internal::abstract::AnnotationView> {
public:
  using ElementBase::ElementBase;

  /// Who wrote it, where the file says.
  [[nodiscard]] std::optional<std::string> author() const;
  /// When, as the file writes it (ISO 8601 in both formats), where it says.
  [[nodiscard]] std::optional<std::string> date() const;
};

/// Represents a list element in a document.
class List final : public ElementBase<internal::abstract::ListView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] ListType type() const;
  /// The style the list numbers with and its levels; absent where the
  /// engine's edits write no lists.
  [[nodiscard]] std::optional<ListDefinition> definition() const;
};

/// Represents a list item element in a document.
class ListItem final : public ElementBase<internal::abstract::ListItemView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] TextStyle style() const;

  /// The label this item is marked with, already resolved against the list
  /// style and the running counters — a bullet, "1.", "I.a)", or empty where
  /// the list style asks for no label.
  [[nodiscard]] std::string marker() const;
  /// The counter behind `marker`, absent for an unordered item.
  [[nodiscard]] std::optional<std::uint32_t> number() const;
  /// How `marker` was counted, for counting again after an edit; absent
  /// where the engine's edits leave every marker as it is.
  [[nodiscard]] std::optional<ListCount> count() const;
};

/// Represents a table element in a document.
class Table final : public ElementBase<internal::abstract::TableView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] TableRow first_row() const;
  [[nodiscard]] TableColumn first_column() const;

  [[nodiscard]] ElementRange columns() const;
  [[nodiscard]] ElementRange rows() const;

  [[nodiscard]] TableDimensions dimensions() const;

  [[nodiscard]] TableStyle style() const;

  /// Inserts @p count rows at @p row, each a copy of the row there (or of
  /// the last, for @p row past it) with an empty paragraph per cell. A merge
  /// the new rows fall into grows over them.
  /// @throws std::out_of_range for @p row past the last row.
  /// @throws std::invalid_argument for no rows, or more than 1000 in all.
  /// @throws UnsupportedOperation for a table the engine cannot edit, as one
  /// with repeated rows or cells.
  void insert_rows(std::uint32_t row, std::uint32_t count) const;
  /// Removes @p count rows from @p row on. A merge that starts above them
  /// shrinks.
  /// @throws std::out_of_range for rows past the last.
  /// @throws std::invalid_argument for none, or every row.
  /// @throws UnsupportedOperation where a merge starts in them and reaches
  /// past them.
  void delete_rows(std::uint32_t row, std::uint32_t count) const;
  /// Inserts @p count columns at @p column, as wide as the column there (or
  /// the last), an empty paragraph in each new cell. A merge the new columns
  /// fall into grows over them.
  /// @throws as @ref insert_rows does, for more than 63 columns in all.
  void insert_columns(std::uint32_t column, std::uint32_t count) const;
  /// Removes @p count columns from @p column on, as @ref delete_rows removes
  /// rows.
  void delete_columns(std::uint32_t column, std::uint32_t count) const;
};

/// Represents a table column element in a document.
class TableColumn final
    : public ElementBase<internal::abstract::TableColumnView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] TableColumnStyle style() const;
};

/// Represents a table row element in a document.
class TableRow final : public ElementBase<internal::abstract::TableRowView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] TableRowStyle style() const;
};

/// Represents a table cell element in a document.
class TableCell final : public ElementBase<internal::abstract::TableCellView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] bool is_covered() const;
  [[nodiscard]] TableDimensions span() const;
  [[nodiscard]] ValueType value_type() const;

  [[nodiscard]] TableCellStyle style() const;
};

/// @brief Represents a drawing shape's outline, as an svg path.
///
/// `data` is written in the user-space box `x`, `y`, `width`, `height`, which
/// the shape's own box stretches to, aspect ratio not preserved.
struct DrawingPath final {
  std::string data;
  double x{0};
  double y{0};
  double width{0};
  double height{0};
};

/// Represents the two ends of a line shape, in the parent's space.
struct DrawingLine final {
  Measure x1{0, DynamicUnit()};
  Measure y1{0, DynamicUnit()};
  Measure x2{0, DynamicUnit()};
  Measure y2{0, DynamicUnit()};
};

/// @brief Represents the affine transform a drawing shape carries.
///
/// `(x, y)` maps to `(a*x + c*y + e, b*x + d*y + f)`, the lettering of
/// `matrix(a b c d e f)`. `e` and `f` are lengths in the unit the document
/// wrote, and unitless only where they are zero.
struct DrawingTransform final {
  double a{1};
  double b{0};
  double c{0};
  double d{1};
  Measure e{0, DynamicUnit()};
  Measure f{0, DynamicUnit()};
};

/// Represents a frame element in a document.
class Frame final : public ElementBase<internal::abstract::FrameView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] ShapeType shape_type() const;
  [[nodiscard]] AnchorType anchor_type() const;
  /// The cell of its sheet whose corner @ref x and @ref y count from; none
  /// where they count from the corner of the sheet, or outside of one.
  [[nodiscard]] std::optional<TablePosition> anchor_cell() const;
  [[nodiscard]] std::optional<Measure> x() const;
  [[nodiscard]] std::optional<Measure> y() const;
  [[nodiscard]] std::optional<Measure> width() const;
  [[nodiscard]] std::optional<Measure> height() const;
  [[nodiscard]] std::optional<std::int32_t> z_index() const;
  [[nodiscard]] std::optional<DrawingTransform> transform() const;
  /// Nothing for a shape whose geometry we cannot read, leaving its box.
  [[nodiscard]] std::optional<DrawingPath> path() const;
  /// The ends of a @ref ShapeType::line, which states them instead of a box.
  [[nodiscard]] std::optional<DrawingLine> line() const;
  /// How a Fontwork shape or a WordArt box fits its text; none for any other
  /// frame. The path guides the text and is not drawn. A Fontwork shape
  /// paints its text with its fill and outline; a WordArt box, of
  /// @ref ShapeType::none, keeps its fill and its text paints itself.
  [[nodiscard]] std::optional<TextPathMode> text_path() const;

  [[nodiscard]] GraphicStyle style() const;

  /// Puts the box at @p x and @p y, measured as @ref x and @ref y are.
  /// @throws std::invalid_argument for a length of no fixed size.
  /// @throws UnsupportedOperation for a frame that sits in the text as a
  /// character, a line or a connector, or one that states no box.
  void move_to(const Measure &x, const Measure &y) const;
  /// Makes the box @p width by @p height.
  /// @throws std::invalid_argument for a length of no fixed size, or a size
  /// that is not positive.
  /// @throws UnsupportedOperation for a line or a connector, or a frame
  /// that states no box.
  void resize(const Measure &width, const Measure &height) const;
};

/// Represents an image element in a document.
class Image final : public ElementBase<internal::abstract::ImageView> {
public:
  using ElementBase::ElementBase;

  [[nodiscard]] bool is_internal() const;
  [[nodiscard]] std::optional<File> file() const;
  [[nodiscard]] std::string href() const;
  /// The text alternative its author gave the picture, for `alt`.
  [[nodiscard]] std::optional<std::string> description() const;
};

} // namespace odr
