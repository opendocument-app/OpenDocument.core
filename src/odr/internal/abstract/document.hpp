#pragma once

#include <odr/definitions.hpp>
// for the element model itself: `FrameView` defaults its shape readers, and
// a default needs the complete type.
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/quantity.hpp>
#include <odr/style.hpp>

#include <cstdint>
#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace odr {
class File;
enum class FileType;
enum class DocumentType;
struct PageLayout;
struct TableDimensions;
struct TablePosition;
struct TableStyle;
struct TableColumnStyle;
struct TableRowStyle;
struct TableCellStyle;
struct TextStyle;
struct ParagraphStyle;
struct GraphicStyle;
} // namespace odr

namespace odr::internal {
class AbsPath;
class SheetEdits;
} // namespace odr::internal

namespace odr::internal::formula {
struct Settings;
struct ExternalSheet;
struct Name;
} // namespace odr::internal::formula

namespace odr::internal::abstract {
class File;
class ReadableFilesystem;
class SpreadsheetView;
class PresentationView;
class DrawingView;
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
class SpreadsheetEditor;
class PresentationEditor;
class DrawingEditor;
class SheetEditor;
class ParagraphEditor;
class TextEditor;
class TableEditor;
class FrameEditor;

/// A font file the document carries, and the face of its family it serves.
struct EmbeddedFont {
  std::string family;
  FontWeight weight{FontWeight::normal};
  FontStyle style{FontStyle::normal};
  /// The file's name in the document.
  std::string name;
  /// The font program, unobfuscated and extracted from its container.
  std::shared_ptr<File> file;
};

/// Elements by the `<client>:<n>` an edit envelope created them under.
using CreatedNames = std::unordered_map<std::string, ElementIdentifier>;

class Document {
public:
  virtual ~Document() = default;

  /// Editable in any way.
  [[nodiscard]] virtual bool is_editable() const noexcept = 0;

  /// Savable, @p encrypted to ask for a save with a password, which is the
  /// only one a decrypted package has until @ref remove_password.
  [[nodiscard]] virtual bool is_savable(bool encrypted) const noexcept = 0;
  virtual void remove_password() noexcept = 0;

  virtual void save(std::ostream &out) const = 0;
  virtual void save(std::ostream &out, const char *password) const = 0;
  /// Called before a save replaces the file at @p path: whatever still reads
  /// from that file reads from a private copy from then on.
  virtual void release_source(const AbsPath & /*path*/) const {}

  [[nodiscard]] virtual FileType file_type() const noexcept = 0;
  [[nodiscard]] virtual DocumentType document_type() const noexcept = 0;
  /// A BCP 47 tag such as `de-DE`, or nothing where the file states none.
  [[nodiscard]] virtual std::optional<std::string> locale() const = 0;

  [[nodiscard]] virtual std::shared_ptr<ReadableFilesystem>
  as_filesystem() const noexcept = 0;
  /// The fonts the document embeds; none where it embeds none, or its engine
  /// reads none.
  [[nodiscard]] virtual std::vector<EmbeddedFont> embedded_fonts() const {
    return {};
  }

  [[nodiscard]] virtual ElementIdentifier root_element() const = 0;
  [[nodiscard]] virtual const ElementView *element_view() const = 0;

  /// What `odr::Document::edit` created, kept from one envelope to the next.
  [[nodiscard]] virtual std::shared_ptr<CreatedNames>
  created_names() const noexcept = 0;

  /// What only one document type answers. Null for another type, and for an
  /// engine that models none of it.
  [[nodiscard]] virtual const SpreadsheetView *spreadsheet_view() const = 0;
  [[nodiscard]] virtual const PresentationView *presentation_view() const = 0;
  [[nodiscard]] virtual const DrawingView *drawing_view() const = 0;

  /// What edits the document; null where it is not editable, and for an
  /// engine that edits none of a document type.
  [[nodiscard]] virtual ElementEditor *element_editor() = 0;
  [[nodiscard]] virtual SpreadsheetEditor *spreadsheet_editor() = 0;
  [[nodiscard]] virtual PresentationEditor *presentation_editor() = 0;
  [[nodiscard]] virtual DrawingEditor *drawing_editor() = 0;
};

/// A workbook's formulas and its sheets.
class SpreadsheetView {
public:
  virtual ~SpreadsheetView() = default;

  /// How the formulas compute: what an `.ods` states, and Excel's settings
  /// for every other format.
  [[nodiscard]] virtual formula::Settings
  spreadsheet_formula_settings() const = 0;
  /// The names the document defines for its formulas.
  [[nodiscard]] virtual std::vector<formula::Name>
  spreadsheet_formula_names() const = 0;
  /// The copies of other documents' sheets that the file caches apart from
  /// its own sheets (ECMA-376 18.14). An `.ods` holds them as sheets.
  [[nodiscard]] virtual std::vector<formula::ExternalSheet>
  spreadsheet_external_sheets() const = 0;

  /// The sheets whose removal is always refused, whatever reads them.
  [[nodiscard]] virtual std::vector<ElementIdentifier>
  spreadsheet_kept_sheets() const = 0;
};

/// A picture an edit inserts: @p data, an image in @p media_type, @p width
/// by @p height. The public API checked the type, the lengths and the size.
struct NewImage final {
  std::string data;
  std::string media_type;
  Measure width;
  Measure height;
};

/// A freehand stroke an edit draws, its ends round: @p points in points,
/// `x0, y0, x1, y1, ...`, y down. The public API checked them, the opaque
/// color and the width.
struct NewStroke final {
  std::vector<double> points;
  Color color;
  Measure width;
};

/// A comment as an edit writes one: one paragraph of plain text.
struct NewAnnotation final {
  std::string author;
  /// ISO 8601, as both formats write it.
  std::string date;
  std::string text;
};

/// A presentation's slides.
class PresentationView {
public:
  virtual ~PresentationView() = default;

  /// The slides outside the root that @ref presentation_insert_slide copies,
  /// one per layout; none where the engine cannot insert a slide.
  [[nodiscard]] virtual std::vector<ElementIdentifier>
  presentation_slide_layouts() const = 0;
  /// The index of the layout of a title over a content, by what the file says
  /// of its kind and not by its name; none where no layout is of that kind.
  [[nodiscard]] virtual std::optional<std::uint32_t>
  presentation_usual_slide_layout() const = 0;

  /// A frame outside the root as @ref presentation_insert_text_box makes it;
  /// null where it makes none.
  [[nodiscard]] virtual ElementIdentifier
  presentation_text_box_layout() const = 0;
};

/// A drawing's pages.
class DrawingView {
public:
  virtual ~DrawingView() = default;

  /// A frame outside the root as @ref drawing_insert_text_box makes it; null
  /// where it makes none.
  [[nodiscard]] virtual ElementIdentifier drawing_text_box_layout() const = 0;
};

class ElementView {
public:
  virtual ~ElementView() = default;

  [[nodiscard]] virtual ElementType
  element_type(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual ElementIdentifier
  element_parent(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual ElementIdentifier
  element_first_child(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual ElementIdentifier
  element_last_child(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual ElementIdentifier
  element_previous_sibling(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual ElementIdentifier
  element_next_sibling(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual bool
  element_is_unique(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual bool
  element_is_self_locatable(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual bool
  element_is_editable(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual const TextRootView *
  text_root_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const SlideView *
  slide_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const PageView *
  page_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const SheetView *
  sheet_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const SheetCellView *
  sheet_cell_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const MasterPageView *
  master_page_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const LineBreakView *
  line_break_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const ParagraphView *
  paragraph_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const SpanView *
  span_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const TextView *
  text_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const LinkView *
  link_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const BookmarkView *
  bookmark_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const AnnotationView *
  annotation_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const ListView *
  list_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const ListItemView *
  list_item_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const TableView *
  table_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const TableColumnView *
  table_column_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const TableRowView *
  table_row_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const TableCellView *
  table_cell_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const FrameView *
  frame_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
  [[nodiscard]] virtual const ImageView *
  image_view([[maybe_unused]] const ElementIdentifier element_id) const {
    return nullptr;
  }
};

class TextRootView {
public:
  virtual ~TextRootView() = default;

  [[nodiscard]] virtual PageLayout
  text_root_page_layout(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual ElementIdentifier
  text_root_first_master_page(ElementIdentifier element_id) const = 0;
};

class SlideView {
public:
  virtual ~SlideView() = default;

  [[nodiscard]] virtual PageLayout
  slide_page_layout(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual ElementIdentifier
  slide_master_page(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual std::string
  slide_name(ElementIdentifier element_id) const = 0;
  /// The fill the slide shows: its own, else its master page's.
  [[nodiscard]] virtual GraphicStyle
  slide_background(ElementIdentifier /*element_id*/) const {
    return {};
  }
  /// Whether a slide show skips the slide.
  [[nodiscard]] virtual bool
  slide_hidden(ElementIdentifier /*element_id*/) const {
    return false;
  }
  [[nodiscard]] virtual std::optional<SlideTransition>
  slide_transition(ElementIdentifier /*element_id*/) const {
    return std::nullopt;
  }
  [[nodiscard]] virtual std::vector<SlideAnimation>
  slide_animations(ElementIdentifier /*element_id*/) const {
    return {};
  }
};

class PageView {
public:
  virtual ~PageView() = default;

  [[nodiscard]] virtual PageLayout
  page_layout(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual ElementIdentifier
  page_master_page(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual std::string
  page_name(ElementIdentifier element_id) const = 0;
  /// The fill the page shows: its own, else its master page's.
  [[nodiscard]] virtual GraphicStyle
  page_background(ElementIdentifier /*element_id*/) const {
    return {};
  }
};

/// A formula's position, repeated or array extent, array flag and expression
/// in the engine's syntax.
using SheetFormulaVisitor = std::function<void(
    std::uint32_t column, std::uint32_t row, const TableDimensions &span,
    bool array, const std::string &formula)>;

/// A cell the file states, as the parser indexed it: its position, the
/// columns and rows a repeat of it stands for, and its element.
using SheetCellVisitor = std::function<void(
    std::uint32_t column, std::uint32_t row, const TableDimensions &repeated,
    ElementIdentifier cell)>;

class SheetView {
public:
  virtual ~SheetView() = default;

  [[nodiscard]] virtual std::string
  sheet_name(ElementIdentifier element_id) const = 0;

  /// Empty where the file states no paper.
  [[nodiscard]] virtual PageLayout
  sheet_page_layout(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual TableDimensions
  sheet_dimensions(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual TableDimensions
  sheet_content(ElementIdentifier element_id,
                std::optional<TableDimensions> range) const = 0;

  [[nodiscard]] virtual ElementIdentifier
  sheet_cell(ElementIdentifier element_id, std::uint32_t column,
             std::uint32_t row) const = 0;
  [[nodiscard]] virtual ElementIdentifier
  sheet_first_shape(ElementIdentifier element_id) const = 0;

  /// Calls @p visitor for every cell of the sheet stating a formula, once per
  /// cell the file spells — a repeated run at its first position, so the grid
  /// a repeat stands for is never walked. Visits none by default.
  virtual void sheet_visit_formulas(
      [[maybe_unused]] const ElementIdentifier element_id,
      [[maybe_unused]] const SheetFormulaVisitor &visitor) const {}

  /// Calls @p visitor for every cell the file states, a repeat once, in no
  /// set order. False where the engine visits none.
  virtual bool
  sheet_visit_cells([[maybe_unused]] const ElementIdentifier element_id,
                    [[maybe_unused]] const SheetCellVisitor &visitor) const {
    return false;
  }

  [[nodiscard]] virtual TableStyle
  sheet_style(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual TableColumnStyle
  sheet_column_style(ElementIdentifier element_id,
                     std::uint32_t column) const = 0;
  [[nodiscard]] virtual TableRowStyle
  sheet_row_style(ElementIdentifier element_id, std::uint32_t row) const = 0;
  [[nodiscard]] virtual TableCellStyle
  sheet_cell_style(ElementIdentifier element_id, std::uint32_t column,
                   std::uint32_t row) const = 0;
  /// The format code the cell at the position shows a number in, an empty
  /// one too. Nothing for an engine that states none.
  [[nodiscard]] virtual std::optional<std::string>
  sheet_number_format([[maybe_unused]] ElementIdentifier element_id,
                      [[maybe_unused]] std::uint32_t column,
                      [[maybe_unused]] std::uint32_t row) const {
    return std::nullopt;
  }
};

class SheetCellView {
public:
  virtual ~SheetCellView() = default;

  [[nodiscard]] virtual TablePosition
  sheet_cell_position(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual bool
  sheet_cell_is_covered(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual TableDimensions
  sheet_cell_span(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual ValueType
  sheet_cell_value_type(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual CellValue
  sheet_cell_value(ElementIdentifier element_id) const = 0;
  /// The format code the cell shows a number in, nothing for an engine that
  /// states none.
  [[nodiscard]] virtual std::optional<std::string> sheet_cell_number_format(
      [[maybe_unused]] ElementIdentifier element_id) const {
    return std::nullopt;
  }
  /// The columns and rows an array formula fills, where the cell states one.
  [[nodiscard]] virtual std::optional<TableDimensions>
  sheet_cell_array_span([[maybe_unused]] ElementIdentifier element_id) const {
    return std::nullopt;
  }
};

class MasterPageView {
public:
  virtual ~MasterPageView() = default;

  [[nodiscard]] virtual PageLayout
  master_page_page_layout(ElementIdentifier element_id) const = 0;
  /// The header group of a text master page; null where it has none.
  [[nodiscard]] virtual ElementIdentifier
  master_page_header(ElementIdentifier element_id) const = 0;
  /// The footer group of a text master page; null where it has none.
  [[nodiscard]] virtual ElementIdentifier
  master_page_footer(ElementIdentifier element_id) const = 0;
  /// The first page's header, where it differs; null where it does not.
  [[nodiscard]] virtual ElementIdentifier
  master_page_first_header(ElementIdentifier element_id) const = 0;
  /// The first page's footer, where it differs; null where it does not.
  [[nodiscard]] virtual ElementIdentifier
  master_page_first_footer(ElementIdentifier element_id) const = 0;
  /// The master page the page after this one takes; null where it names
  /// none, which keeps this one.
  [[nodiscard]] virtual ElementIdentifier
  master_page_next(ElementIdentifier element_id) const = 0;
};

class LineBreakView {
public:
  virtual ~LineBreakView() = default;

  [[nodiscard]] virtual TextStyle
  line_break_style(ElementIdentifier element_id) const = 0;
};

class ParagraphView {
public:
  virtual ~ParagraphView() = default;

  [[nodiscard]] virtual ParagraphStyle
  paragraph_style(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual TextStyle
  paragraph_text_style(ElementIdentifier element_id) const = 0;
  /// What of `paragraph_text_style` another paragraph's text takes on when it
  /// joins this one.
  [[nodiscard]] virtual TextStyle
  paragraph_shared_text_style(const ElementIdentifier element_id) const {
    return paragraph_text_style(element_id);
  }
  /// The first-line indent the paragraph states itself where
  /// `paragraph_style` leaves it out; none where it states none.
  [[nodiscard]] virtual std::optional<Measure> paragraph_unshown_first_line(
      [[maybe_unused]] const ElementIdentifier element_id) const {
    return std::nullopt;
  }
  /// A heading's number in a numbered outline, "1.2"; else empty.
  [[nodiscard]] virtual std::string
  paragraph_marker([[maybe_unused]] const ElementIdentifier element_id) const {
    return {};
  }
  /// The master page whose page this paragraph opens; null where it names
  /// none.
  [[nodiscard]] virtual ElementIdentifier paragraph_master_page(
      [[maybe_unused]] const ElementIdentifier element_id) const {
    return null_element_id;
  }

  /// The list the paragraph is an item of, none where it is in none.
  [[nodiscard]] virtual std::optional<ParagraphList>
  paragraph_list([[maybe_unused]] const ElementIdentifier element_id) const {
    return std::nullopt;
  }
  /// The number the paragraph's item starts its numbering at, none where it
  /// counts on (`Paragraph::list_start`).
  [[nodiscard]] virtual std::optional<std::uint32_t> paragraph_list_start(
      [[maybe_unused]] const ElementIdentifier element_id) const {
    return std::nullopt;
  }
};

class SpanView {
public:
  virtual ~SpanView() = default;

  [[nodiscard]] virtual TextStyle
  span_style(ElementIdentifier element_id) const = 0;
};

class TextView {
public:
  virtual ~TextView() = default;

  [[nodiscard]] virtual std::string
  text_content(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual TextStyle
  text_style(ElementIdentifier element_id) const = 0;
};

class LinkView {
public:
  virtual ~LinkView() = default;

  [[nodiscard]] virtual std::string
  link_href(ElementIdentifier element_id) const = 0;
};

class BookmarkView {
public:
  virtual ~BookmarkView() = default;

  [[nodiscard]] virtual std::string
  bookmark_name(ElementIdentifier element_id) const = 0;
};

class AnnotationView {
public:
  virtual ~AnnotationView() = default;

  [[nodiscard]] virtual std::optional<std::string>
  annotation_author(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual std::optional<std::string>
  annotation_date(ElementIdentifier element_id) const = 0;
};

class ListView {
public:
  virtual ~ListView() = default;

  [[nodiscard]] virtual ListType
  list_type(ElementIdentifier element_id) const = 0;
  /// The style the list numbers with and its levels; none where the format
  /// writes no lists.
  [[nodiscard]] virtual std::optional<ListDefinition>
  list_definition([[maybe_unused]] const ElementIdentifier element_id) const {
    return std::nullopt;
  }
};

class ListItemView {
public:
  virtual ~ListItemView() = default;

  [[nodiscard]] virtual TextStyle
  list_item_style(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual std::string
  list_item_marker(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual std::optional<std::uint32_t>
  list_item_number(ElementIdentifier element_id) const = 0;

  /// How the item's marker was counted; none where an edit keeps it as it is.
  [[nodiscard]] virtual std::optional<ListCount>
  list_item_count([[maybe_unused]] ElementIdentifier element_id) const {
    return std::nullopt;
  }
};

class TableView {
public:
  virtual ~TableView() = default;

  [[nodiscard]] virtual TableDimensions
  table_dimensions(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual ElementIdentifier
  table_first_column(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual ElementIdentifier
  table_first_row(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual TableStyle
  table_style(ElementIdentifier element_id) const = 0;
};

class TableColumnView {
public:
  virtual ~TableColumnView() = default;

  [[nodiscard]] virtual TableColumnStyle
  table_column_style(ElementIdentifier element_id) const = 0;
};

class TableRowView {
public:
  virtual ~TableRowView() = default;

  [[nodiscard]] virtual TableRowStyle
  table_row_style(ElementIdentifier element_id) const = 0;
};

class TableCellView {
public:
  virtual ~TableCellView() = default;

  [[nodiscard]] virtual bool
  table_cell_is_covered(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual TableDimensions
  table_cell_span(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual ValueType
  table_cell_value_type(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual TableCellStyle
  table_cell_style(ElementIdentifier element_id) const = 0;
};

class FrameView {
public:
  virtual ~FrameView() = default;

  /// The three shape readers default: an engine that only makes plain frames
  /// says nothing.
  [[nodiscard]] virtual ShapeType
  frame_shape_type([[maybe_unused]] const ElementIdentifier element_id) const {
    return ShapeType::none;
  }
  [[nodiscard]] virtual std::optional<DrawingPath>
  frame_path([[maybe_unused]] const ElementIdentifier element_id) const {
    return {};
  }
  [[nodiscard]] virtual std::optional<DrawingLine>
  frame_line([[maybe_unused]] const ElementIdentifier element_id) const {
    return {};
  }
  [[nodiscard]] virtual std::optional<TextPathMode>
  frame_text_path([[maybe_unused]] const ElementIdentifier element_id) const {
    return {};
  }

  [[nodiscard]] virtual AnchorType
  frame_anchor_type(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual std::optional<TablePosition>
  frame_anchor_cell([[maybe_unused]] const ElementIdentifier element_id) const {
    return {};
  }
  [[nodiscard]] virtual std::optional<Measure>
  frame_x(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual std::optional<Measure>
  frame_y(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual std::optional<Measure>
  frame_width(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual std::optional<Measure>
  frame_height(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual std::optional<std::int32_t>
  frame_z_index(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual std::optional<DrawingTransform>
  frame_transform(ElementIdentifier element_id) const = 0;

  [[nodiscard]] virtual GraphicStyle
  frame_style(ElementIdentifier element_id) const = 0;
};

class ImageView {
public:
  virtual ~ImageView() = default;

  [[nodiscard]] virtual bool
  image_is_internal(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual std::optional<odr::File>
  image_file(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual std::string
  image_href(ElementIdentifier element_id) const = 0;
  [[nodiscard]] virtual std::optional<std::string>
  image_description(ElementIdentifier element_id) const = 0;
};

/// Edits the element tree; what an editable engine adds to its
/// `ElementView`.
class ElementEditor {
public:
  virtual ~ElementEditor() = default;

  /// Removes @p element_id and its subtree; it keeps its id and stops being
  /// reachable, so an id already handed out never names something else. A
  /// sheet or a slide goes with what the format keeps for it, and a reference
  /// to a removed sheet becomes `#REF!`.
  virtual void
  element_remove([[maybe_unused]] const ElementIdentifier element_id) {
    throw UnsupportedOperation();
  }
  /// Undoes @ref element_remove: puts the removed element that is or holds
  /// @p element_id back where it was, with the same ids, and returns its id.
  /// @throws std::invalid_argument if nothing removed holds @p element_id,
  /// or if the place it was removed from is gone.
  virtual ElementIdentifier
  element_restore([[maybe_unused]] const ElementIdentifier element_id) {
    throw UnsupportedOperation();
  }
  /// A run holding @p text as the last child of @p element_id. What a
  /// paragraph holding no run at all is typed into.
  /// @throws UnsupportedOperation where the engine cannot write.
  virtual ElementIdentifier
  element_append_text([[maybe_unused]] const ElementIdentifier element_id,
                      [[maybe_unused]] const std::string &text) {
    throw UnsupportedOperation();
  }
  /// A line break as the last child of the paragraph @p element_id.
  virtual ElementIdentifier element_append_line_break(
      [[maybe_unused]] const ElementIdentifier element_id) {
    throw UnsupportedOperation();
  }
  /// A picture as the last child of the paragraph @p element_id, as a
  /// character.
  virtual ElementIdentifier
  element_append_image([[maybe_unused]] const ElementIdentifier element_id,
                       [[maybe_unused]] const NewImage &image) {
    throw UnsupportedOperation();
  }
  /// A comment as the last child of the paragraph @p element_id.
  virtual ElementIdentifier
  element_append_annotation([[maybe_unused]] const ElementIdentifier element_id,
                            [[maybe_unused]] const NewAnnotation &annotation) {
    throw UnsupportedOperation();
  }

  [[nodiscard]] virtual SheetEditor *
  sheet_editor([[maybe_unused]] const ElementIdentifier element_id) {
    return nullptr;
  }
  [[nodiscard]] virtual ParagraphEditor *
  paragraph_editor([[maybe_unused]] const ElementIdentifier element_id) {
    return nullptr;
  }
  [[nodiscard]] virtual TextEditor *
  text_editor([[maybe_unused]] const ElementIdentifier element_id) {
    return nullptr;
  }
  [[nodiscard]] virtual TableEditor *
  table_editor([[maybe_unused]] const ElementIdentifier element_id) {
    return nullptr;
  }
  [[nodiscard]] virtual FrameEditor *
  frame_editor([[maybe_unused]] const ElementIdentifier element_id) {
    return nullptr;
  }
};

/// Edits a workbook's sheets.
class SpreadsheetEditor {
public:
  virtual ~SpreadsheetEditor() = default;

  /// The dependency graph and the cell writes a recalculation reads.
  [[nodiscard]] virtual SheetEdits &spreadsheet_edits() = 0;
  /// An empty sheet named @p name at @p index among the sheets. The caller
  /// checked both.
  /// @throws UnsupportedOperation where the engine cannot write.
  virtual ElementIdentifier
  spreadsheet_insert_sheet(std::uint32_t index, const std::string &name) = 0;
  /// Puts @p sheet at @p index among the sheets, counted after the move. The
  /// caller checked @p index.
  /// @throws UnsupportedOperation where the engine cannot write.
  virtual void spreadsheet_move_sheet(ElementIdentifier sheet,
                                      std::uint32_t index) = 0;
  /// @p stroke on the sheet @p sheet, above what is there.
  /// @throws UnsupportedOperation where the engine cannot write.
  virtual ElementIdentifier
  spreadsheet_insert_stroke(ElementIdentifier sheet,
                            const NewStroke &stroke) = 0;
};

/// Edits a presentation's slides.
class PresentationEditor {
public:
  virtual ~PresentationEditor() = default;

  /// An empty slide at @p index among the slides, from the @p layout -th of
  /// @ref presentation_slide_layouts. The caller checked both.
  /// @throws UnsupportedOperation where the engine cannot write.
  virtual ElementIdentifier presentation_insert_slide(std::uint32_t index,
                                                      std::uint32_t layout) = 0;
  /// Puts @p slide at @p index among the slides, counted after the move. The
  /// caller checked @p index.
  /// @throws UnsupportedOperation where the engine cannot write.
  virtual void presentation_move_slide(ElementIdentifier slide,
                                       std::uint32_t index) = 0;
  /// A text box holding one empty paragraph on the slide @p slide. The
  /// caller checked that every length has a fixed size.
  /// @throws UnsupportedOperation where the engine cannot write.
  virtual ElementIdentifier
  presentation_insert_text_box(ElementIdentifier slide, const Measure &x,
                               const Measure &y, const Measure &width,
                               const Measure &height) = 0;
  /// A picture on the slide @p slide at @p x and @p y.
  virtual ElementIdentifier
  presentation_insert_image([[maybe_unused]] ElementIdentifier slide,
                            [[maybe_unused]] const Measure &x,
                            [[maybe_unused]] const Measure &y,
                            [[maybe_unused]] const NewImage &image) {
    throw UnsupportedOperation();
  }
  /// @p stroke on the slide @p slide, above what is there.
  virtual ElementIdentifier
  presentation_insert_stroke([[maybe_unused]] ElementIdentifier slide,
                             [[maybe_unused]] const NewStroke &stroke) {
    throw UnsupportedOperation();
  }
};

/// Edits a drawing's pages.
class DrawingEditor {
public:
  virtual ~DrawingEditor() = default;

  /// A text box holding one empty paragraph on the page @p page. The caller
  /// checked that every length has a fixed size.
  /// @throws UnsupportedOperation where the engine cannot write.
  virtual ElementIdentifier drawing_insert_text_box(ElementIdentifier page,
                                                    const Measure &x,
                                                    const Measure &y,
                                                    const Measure &width,
                                                    const Measure &height) = 0;
  /// A picture on the page @p page at @p x and @p y.
  virtual ElementIdentifier
  drawing_insert_image([[maybe_unused]] ElementIdentifier page,
                       [[maybe_unused]] const Measure &x,
                       [[maybe_unused]] const Measure &y,
                       [[maybe_unused]] const NewImage &image) {
    throw UnsupportedOperation();
  }
  /// @p stroke on the page @p page, above what is there.
  virtual ElementIdentifier
  drawing_insert_stroke([[maybe_unused]] ElementIdentifier page,
                        [[maybe_unused]] const NewStroke &stroke) {
    throw UnsupportedOperation();
  }
};

/// Edits a sheet.
class SheetEditor {
public:
  virtual ~SheetEditor() = default;

  /// Writes @p value into the cell at (@p column, @p row). A value stating
  /// nothing clears it.
  /// @throws UnsupportedOperation where the engine cannot write, the cell is
  ///         absent, repeated, covered, holding a formula or richer markup, or
  ///         @p value holds a formula.
  virtual void sheet_set_cell(ElementIdentifier element_id,
                              std::uint32_t column, std::uint32_t row,
                              const CellValue &value) = 0;
  /// Writes a formatted result without replacing the formula. An unknown
  /// result invalidates the cache or requests recalculation on load.
  /// @throws UnsupportedOperation if writing is unsupported or the cell has
  /// no formula or is repeated.
  virtual void sheet_set_result([[maybe_unused]] ElementIdentifier element_id,
                                [[maybe_unused]] std::uint32_t column,
                                [[maybe_unused]] std::uint32_t row,
                                [[maybe_unused]] const CellValue &result) {
    throw UnsupportedOperation();
  }
  /// @ref sheet_set_result for a cell an array formula fills, other than the
  /// one that states the formula. The caller knows the range it fills.
  /// @throws UnsupportedOperation if writing is unsupported, or the file
  /// states no such cell or a formula in it.
  virtual void
  sheet_set_array_result([[maybe_unused]] ElementIdentifier element_id,
                         [[maybe_unused]] std::uint32_t column,
                         [[maybe_unused]] std::uint32_t row,
                         [[maybe_unused]] const CellValue &result) {
    throw UnsupportedOperation();
  }
  /// States the set fields of @p cell_style and @p text_style on the cell at
  /// (@p column, @p row) and leaves the rest. The cell's content is untouched.
  virtual void
  sheet_set_cell_style([[maybe_unused]] ElementIdentifier element_id,
                       [[maybe_unused]] std::uint32_t column,
                       [[maybe_unused]] std::uint32_t row,
                       [[maybe_unused]] const TableCellStyle &cell_style,
                       [[maybe_unused]] const TextStyle &text_style) {
    throw UnsupportedOperation();
  }
  /// States the set fields on every cell of @p row, also the ones past what
  /// the file states, and on the cells of it that state their own style.
  virtual void
  sheet_set_row_style([[maybe_unused]] ElementIdentifier element_id,
                      [[maybe_unused]] std::uint32_t row,
                      [[maybe_unused]] const TableCellStyle &cell_style,
                      [[maybe_unused]] const TextStyle &text_style) {
    throw UnsupportedOperation();
  }
  /// The same for every cell of @p column.
  virtual void
  sheet_set_column_style([[maybe_unused]] ElementIdentifier element_id,
                         [[maybe_unused]] std::uint32_t column,
                         [[maybe_unused]] const TableCellStyle &cell_style,
                         [[maybe_unused]] const TextStyle &text_style) {
    throw UnsupportedOperation();
  }
  /// Inserts @p count empty rows at @p row, shifting cells and references.
  /// @throws UnsupportedOperation if unsupported or pushing
  /// a cell off the grid.
  virtual void sheet_insert_rows([[maybe_unused]] ElementIdentifier element_id,
                                 [[maybe_unused]] std::uint32_t row,
                                 [[maybe_unused]] std::uint32_t count) {
    throw UnsupportedOperation();
  }
  /// Deletes @p count rows at @p row, shifting cells and references up.
  /// References to deleted cells become `#REF!`.
  /// @throws UnsupportedOperation if unsupported or taking only the start of
  /// a merge.
  virtual void sheet_delete_rows([[maybe_unused]] ElementIdentifier element_id,
                                 [[maybe_unused]] std::uint32_t row,
                                 [[maybe_unused]] std::uint32_t count) {
    throw UnsupportedOperation();
  }
  /// Inserts @p count empty columns at @p column, shifting cells and
  /// references.
  /// @throws UnsupportedOperation if unsupported or pushing
  /// a cell off the grid.
  virtual void
  sheet_insert_columns([[maybe_unused]] ElementIdentifier element_id,
                       [[maybe_unused]] std::uint32_t column,
                       [[maybe_unused]] std::uint32_t count) {
    throw UnsupportedOperation();
  }
  /// Deletes @p count columns at @p column, shifting cells and references
  /// left. References to deleted cells become `#REF!`.
  /// @throws UnsupportedOperation if unsupported or taking only the start of
  /// a merge.
  virtual void
  sheet_delete_columns([[maybe_unused]] ElementIdentifier element_id,
                       [[maybe_unused]] std::uint32_t column,
                       [[maybe_unused]] std::uint32_t count) {
    throw UnsupportedOperation();
  }
};

/// Edits a paragraph.
class ParagraphEditor {
public:
  virtual ~ParagraphEditor() = default;

  /// Writes `text_align`, `margin.left` and `text_indent` of @p style, of which
  /// one is set, on the paragraph.
  virtual void
  paragraph_set_style([[maybe_unused]] const ElementIdentifier element_id,
                      [[maybe_unused]] const ParagraphStyle &style) {
    throw UnsupportedOperation();
  }
  /// Takes away the left and the first-line indent the paragraph states itself,
  /// as @p left and @p first_line ask.
  virtual void
  paragraph_remove_indents([[maybe_unused]] const ElementIdentifier element_id,
                           [[maybe_unused]] const bool left,
                           [[maybe_unused]] const bool first_line) {
    throw UnsupportedOperation();
  }
  /// Puts the paragraph into @p list, or takes it out of its list where
  /// @p list is none (`Paragraph::set_list`).
  virtual void paragraph_set_list(
      [[maybe_unused]] const ElementIdentifier element_id,
      [[maybe_unused]] const std::optional<ParagraphList> &list) {
    throw UnsupportedOperation();
  }
  /// `Paragraph::set_list_start`.
  virtual void paragraph_set_list_start(
      [[maybe_unused]] const ElementIdentifier element_id,
      [[maybe_unused]] const std::optional<std::uint32_t> start) {
    throw UnsupportedOperation();
  }
  /// `Paragraph::set_list_label`.
  virtual void
  paragraph_set_list_label([[maybe_unused]] const ElementIdentifier element_id,
                           [[maybe_unused]] const ListLabel &label) {
    throw UnsupportedOperation();
  }
  /// Splits @p element_id after @p after_id - one of its descendants, or null
  /// to move every child - into a new paragraph of the same style.
  virtual ElementIdentifier
  paragraph_split([[maybe_unused]] const ElementIdentifier element_id,
                  [[maybe_unused]] const ElementIdentifier after_id) {
    throw UnsupportedOperation();
  }
  /// Takes the children of the paragraph after @p element_id and removes it.
  virtual void
  paragraph_merge_next([[maybe_unused]] const ElementIdentifier element_id) {
    throw UnsupportedOperation();
  }
  /// Undoes @ref paragraph_merge_next: puts back @p next_id, the paragraph
  /// the merge removed, after @p element_id, and moves everything after
  /// @p after_id into it, splitting as @ref paragraph_split does.
  virtual void
  paragraph_unmerge([[maybe_unused]] const ElementIdentifier element_id,
                    [[maybe_unused]] const ElementIdentifier after_id,
                    [[maybe_unused]] const ElementIdentifier next_id) {
    throw UnsupportedOperation();
  }
  /// An empty paragraph after @p element_id, carrying the same style.
  virtual ElementIdentifier
  paragraph_insert_after([[maybe_unused]] const ElementIdentifier element_id) {
    throw UnsupportedOperation();
  }
  /// A table of @p rows by @p columns before @p element_id, a paragraph of
  /// the body, as `Document::insert_table_before` describes it.
  virtual ElementIdentifier paragraph_insert_table_before(
      [[maybe_unused]] const ElementIdentifier element_id,
      [[maybe_unused]] const std::uint32_t rows,
      [[maybe_unused]] const std::uint32_t columns) {
    throw UnsupportedOperation();
  }
  /// @p stroke ahead of the text of @p element_id, where a split leaves it,
  /// over the ones there, placed from the text area of the paragraph.
  virtual ElementIdentifier
  paragraph_insert_stroke([[maybe_unused]] const ElementIdentifier element_id,
                          [[maybe_unused]] const NewStroke &stroke) {
    throw UnsupportedOperation();
  }
};

/// Edits a run of text.
class TextEditor {
public:
  virtual ~TextEditor() = default;

  virtual void
  text_set_content([[maybe_unused]] const ElementIdentifier element_id,
                   [[maybe_unused]] const std::string &text) {
    throw UnsupportedOperation();
  }
  /// A run beside @p element_id, in the same parent, so it takes the same
  /// style.
  virtual ElementIdentifier
  text_insert([[maybe_unused]] const ElementIdentifier element_id,
              [[maybe_unused]] const Placement where,
              [[maybe_unused]] const std::string &text) {
    throw UnsupportedOperation();
  }
  /// A line break beside @p element_id, styled as the run.
  virtual ElementIdentifier
  text_insert_line_break([[maybe_unused]] const ElementIdentifier element_id,
                         [[maybe_unused]] const Placement where) {
    throw UnsupportedOperation();
  }
  /// A picture beside @p element_id in the text, as a character.
  virtual ElementIdentifier
  text_insert_image([[maybe_unused]] const ElementIdentifier element_id,
                    [[maybe_unused]] const Placement where,
                    [[maybe_unused]] const NewImage &image) {
    throw UnsupportedOperation();
  }
  /// A comment beside the text @p element_id, in its paragraph.
  virtual ElementIdentifier
  text_insert_annotation([[maybe_unused]] const ElementIdentifier element_id,
                         [[maybe_unused]] const Placement where,
                         [[maybe_unused]] const NewAnnotation &annotation) {
    throw UnsupportedOperation();
  }
  /// States the set fields of @p style on the run and leaves the rest. A run
  /// sharing its style container with a sibling gets one of its own first.
  virtual void
  text_set_style([[maybe_unused]] const ElementIdentifier element_id,
                 [[maybe_unused]] const TextStyle &style) {
    throw UnsupportedOperation();
  }
};

/// Edits a table.
class TableEditor {
public:
  virtual ~TableEditor() = default;

  /// As `Table::insert_rows` and the rest describe them; the caller checked
  /// the indices against the grid.
  virtual void
  table_insert_rows([[maybe_unused]] const ElementIdentifier element_id,
                    [[maybe_unused]] const std::uint32_t row,
                    [[maybe_unused]] const std::uint32_t count) {
    throw UnsupportedOperation();
  }
  virtual void
  table_delete_rows([[maybe_unused]] const ElementIdentifier element_id,
                    [[maybe_unused]] const std::uint32_t row,
                    [[maybe_unused]] const std::uint32_t count) {
    throw UnsupportedOperation();
  }
  virtual void
  table_insert_columns([[maybe_unused]] const ElementIdentifier element_id,
                       [[maybe_unused]] const std::uint32_t column,
                       [[maybe_unused]] const std::uint32_t count) {
    throw UnsupportedOperation();
  }
  virtual void
  table_delete_columns([[maybe_unused]] const ElementIdentifier element_id,
                       [[maybe_unused]] const std::uint32_t column,
                       [[maybe_unused]] const std::uint32_t count) {
    throw UnsupportedOperation();
  }
};

/// Edits a frame.
class FrameEditor {
public:
  virtual ~FrameEditor() = default;

  /// The lengths are fixed and the size positive; the public API checks.
  virtual void frame_move_to([[maybe_unused]] ElementIdentifier element_id,
                             [[maybe_unused]] const Measure &x,
                             [[maybe_unused]] const Measure &y) {
    throw UnsupportedOperation();
  }
  virtual void frame_resize([[maybe_unused]] ElementIdentifier element_id,
                            [[maybe_unused]] const Measure &width,
                            [[maybe_unused]] const Measure &height) {
    throw UnsupportedOperation();
  }
};

} // namespace odr::internal::abstract
