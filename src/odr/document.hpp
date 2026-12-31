#pragma once

#include <odr/definitions.hpp>
#include <odr/logger.hpp>
#include <odr/quantity.hpp>

#include <odr/sheet_position.hpp>

#include <cstdint>
#include <iosfwd>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace odr::internal::abstract {
class Document;
class ParagraphView;
struct NewAnnotation;
} // namespace odr::internal::abstract

namespace odr {
enum class FileType;
enum class DocumentType;
class Annotation;
class DocumentFile;
struct Color;
class Drawing;
class Element;
class Frame;
class LineBreak;
class File;
class Filesystem;
class Paragraph;
class Presentation;
class Sheet;
class Slide;
class Spreadsheet;
class Table;
class Text;
class TextDocument;

/// An operation that @ref Document::edit_fitting left out.
class RefusedEdit final {
public:
  RefusedEdit() noexcept = default;
  RefusedEdit(std::uint32_t index, std::string op,
              std::string message) noexcept;

  /// Its place among the operations.
  [[nodiscard]] std::uint32_t index() const noexcept;
  /// Its name, such as `setCell`; empty where it states none.
  [[nodiscard]] const std::string &op() const noexcept;
  /// Why, in English, for a log.
  [[nodiscard]] const std::string &message() const noexcept;

private:
  std::uint32_t m_index{0};
  std::string m_op;
  std::string m_message;
};

/// What @ref Spreadsheet::recalculate did. Each list is sorted by sheet, then
/// in reading order.
class Recalculation final {
public:
  Recalculation() noexcept = default;
  Recalculation(std::vector<SheetPosition> changed,
                std::vector<SheetPosition> circular,
                std::vector<SheetPosition> unevaluated) noexcept;

  /// The formula cells whose result changed, or that had none before.
  [[nodiscard]] const std::vector<SheetPosition> &changed() const noexcept;
  /// The cells of a cycle: each reads itself, and none has a result.
  [[nodiscard]] const std::vector<SheetPosition> &circular() const noexcept;
  /// Stale formulas the evaluator cannot resolve. ODS drops their cached
  /// results; XLSX keeps them and requests recalculation on load.
  [[nodiscard]] const std::vector<SheetPosition> &unevaluated() const noexcept;

private:
  std::vector<SheetPosition> m_changed;
  std::vector<SheetPosition> m_circular;
  std::vector<SheetPosition> m_unevaluated;
};

/// Represents a document. What only one @ref DocumentType answers is on its
/// handle: @ref as_spreadsheet, @ref as_presentation, @ref as_drawing and
/// @ref as_text_document.
class Document {
public:
  explicit Document(std::shared_ptr<internal::abstract::Document>);

  /// @throws WrongDocumentType unless @ref document_type matches.
  [[nodiscard]] TextDocument as_text_document() const;
  /// @throws WrongDocumentType unless @ref document_type matches.
  [[nodiscard]] Spreadsheet as_spreadsheet() const;
  /// @throws WrongDocumentType unless @ref document_type matches.
  [[nodiscard]] Presentation as_presentation() const;
  /// @throws WrongDocumentType unless @ref document_type matches.
  [[nodiscard]] Drawing as_drawing() const;

  [[nodiscard]] bool is_editable() const noexcept;
  /// Savable, @p encrypted to ask for a save with a password. A document
  /// decrypted from a password-protected package is only savable with one until
  /// @ref remove_password, so that it is never written in the clear unnoticed.
  [[nodiscard]] bool is_savable(bool encrypted = false) const noexcept;
  /// Lets a document that was decrypted be saved without a password, which
  /// writes its content in the clear. Nothing changes for any other document.
  void remove_password() const noexcept;

  /// Replaces the destination only after writing and closing successfully.
  void save(const std::string &path) const;
  /// Encrypts the file, as every overload that takes a password does.
  /// @throws std::invalid_argument for a password that is empty or holds a NUL.
  void save(const std::string &path, const std::string &password) const;

  void save(std::ostream &out) const;
  void save(std::ostream &out, const std::string &password) const;

  /// The saved document as a file in memory.
  [[nodiscard]] File save_to_memory() const;
  [[nodiscard]] File save_to_memory(const std::string &password) const;

  [[nodiscard]] FileType file_type() const noexcept;
  [[nodiscard]] DocumentType document_type() const noexcept;
  /// The language the document states for its content, as a BCP 47 tag such
  /// as `de-DE`. Nothing where it states none; only odf states one.
  [[nodiscard]] std::optional<std::string> locale() const;

  /// Applies the version-3 edit envelope, rolling back reversible operations
  /// on failure; see `docs/design/editing.md` and
  /// `docs/design/spreadsheet-editing.md`.
  /// @throws std::invalid_argument for an envelope or an operation it
  /// refuses, which leaves the document as it was; EditRollbackFailed where
  /// the edits before the refusal could not be taken back.
  void edit(std::string_view operations,
            const Logger &logger = Logger::null()) const;
  /// Applies what it can of an envelope that @ref edit refuses, so that one
  /// bad operation does not cost all of them. It skips a refused operation
  /// that only sets a property or a cell, as `setCell` does. After any other,
  /// what follows could land in the wrong place, so it leaves out the rest.
  /// Answers what it left out; empty where all of it applied.
  /// @throws std::invalid_argument for what is no version-3 envelope.
  [[nodiscard]] std::vector<RefusedEdit>
  edit_fitting(std::string_view operations) const;

  [[nodiscard]] Element root_element() const;

  /// The element @ref Element::identifier handed out, or one that does not
  /// exist where this document holds no such id.
  [[nodiscard]] Element element_by_id(ElementIdentifier identifier) const;

  /// @name Structural edits
  /// Each throws `UnsupportedOperation` where the engine cannot write, and
  /// `std::invalid_argument` for an element of another document.
  /// @{

  /// Removes @p element and its subtree; its identifier stays taken. A sheet
  /// or a slide goes with what the format keeps for it; a reference to a
  /// removed sheet becomes `#REF!`. A picture or a table that is all its
  /// frame holds goes with the frame.
  /// @throws std::invalid_argument for the last sheet of a workbook.
  /// @throws UnsupportedOperation for a table's row, column or cell.
  void remove(const Element &element) const;

  /// Undoes @ref remove. Puts the removed element back where it was, with the
  /// same identifiers, and returns it. @p identifier may also name an element
  /// inside the removed one.
  /// @throws std::invalid_argument if nothing removed holds @p identifier, or
  /// if the place it was removed from is gone.
  Element restore(ElementIdentifier identifier) const;

  /// A run beside @p anchor with the same style; may create a format wrapper.
  [[nodiscard]] Text insert_text_before(const Text &anchor,
                                        const std::string &text) const;
  [[nodiscard]] Text insert_text_after(const Text &anchor,
                                       const std::string &text) const;

  /// Appends text to a supported container, creating format wrappers as needed.
  [[nodiscard]] Text append_text(const Element &parent,
                                 const std::string &text) const;

  /// A line break beside @p anchor, in its style.
  [[nodiscard]] LineBreak insert_line_break_before(const Text &anchor) const;
  [[nodiscard]] LineBreak insert_line_break_after(const Text &anchor) const;

  /// A line break as the last child of @p paragraph.
  [[nodiscard]] LineBreak append_line_break(const Paragraph &paragraph) const;

  /// A picture in the text beside @p anchor, as a character: @p data, an
  /// image in @p media_type (`image/png`, `image/jpeg` or `image/gif`),
  /// @p width by @p height. The package gets a part of its own for it.
  /// @throws std::invalid_argument for another media type, no data, a length
  /// in a unit of no fixed size or a size that is not positive.
  [[nodiscard]] Frame insert_image_before(const Text &anchor,
                                          const std::string &data,
                                          const std::string &media_type,
                                          const Measure &width,
                                          const Measure &height) const;
  [[nodiscard]] Frame insert_image_after(const Text &anchor,
                                         const std::string &data,
                                         const std::string &media_type,
                                         const Measure &width,
                                         const Measure &height) const;
  /// A picture as the last child of @p paragraph; as @ref insert_image_after.
  [[nodiscard]] Frame append_image(const Paragraph &paragraph,
                                   const std::string &data,
                                   const std::string &media_type,
                                   const Measure &width,
                                   const Measure &height) const;

  /// A freehand stroke anchored to @p paragraph of a text document, above the
  /// text and moving with it. @p points `x0, y0, x1, y1, ...` are in points
  /// from the top left of the paragraph's text area, y down, and may leave it;
  /// @p color is opaque and @p width wide. One pair is a dot.
  /// @throws std::invalid_argument for no or half a pair, a coordinate that is
  /// not finite or beyond 100000, a color that is not opaque, or a width that
  /// has no fixed size or is not from 1/12700pt to 1584pt.
  [[nodiscard]] Frame insert_stroke(const Paragraph &paragraph,
                                    std::span<const double> points,
                                    const Color &color,
                                    const Measure &width) const;

  /// A comment by @p author at @p date (ISO 8601) in the text beside
  /// @p anchor, holding one paragraph of @p text. It marks a point, not a
  /// range. Its paragraph edits like any other; `remove` takes it out.
  /// @throws std::invalid_argument for a line break in @p text, or a
  /// @p date that is neither empty nor `YYYY-MM-DDThh:mm:ss`, optionally
  /// with a fraction and a zone.
  [[nodiscard]] Annotation
  insert_annotation_before(const Text &anchor, const std::string &author,
                           const std::string &date,
                           const std::string &text) const;
  [[nodiscard]] Annotation
  insert_annotation_after(const Text &anchor, const std::string &author,
                          const std::string &date,
                          const std::string &text) const;
  /// A comment as the last child of @p paragraph; as
  /// @ref insert_annotation_after.
  [[nodiscard]] Annotation append_annotation(const Paragraph &paragraph,
                                             const std::string &author,
                                             const std::string &date,
                                             const std::string &text) const;

  /// Splits @p paragraph after @p after - one of its descendants, or an
  /// element that does not exist to move every child - into a new paragraph
  /// of the same style. Refuses where an element between the two is one it
  /// will not split.
  [[nodiscard]] Paragraph split_paragraph(const Paragraph &paragraph,
                                          const Element &after) const;

  /// @p paragraph takes the children of the paragraph after it, which then
  /// goes. What @ref split_paragraph undoes.
  void merge_paragraph_with_next(const Paragraph &paragraph) const;

  /// Undoes @ref merge_paragraph_with_next. Puts back @p next, the paragraph
  /// the merge removed, after @p paragraph, and moves everything after
  /// @p after into it, splitting as @ref split_paragraph does.
  [[nodiscard]] Paragraph unmerge_paragraph(const Paragraph &paragraph,
                                            const Element &after,
                                            ElementIdentifier next) const;

  /// An empty paragraph after @p paragraph, of the same style.
  [[nodiscard]] Paragraph
  insert_paragraph_after(const Paragraph &paragraph) const;

  /// A table of @p rows by @p columns before @p paragraph, a paragraph of the
  /// body or of a section or an index in it: as wide as the page's text, in
  /// columns of one width, with plain borders, each cell holding one empty
  /// paragraph.
  /// @throws std::invalid_argument for no rows or columns, more than 1000
  /// rows or more than 63 columns.
  /// @throws UnsupportedOperation for a paragraph outside the body, as in a
  /// list, a table or a frame.
  [[nodiscard]] Table insert_table_before(const Paragraph &paragraph,
                                          std::uint32_t rows,
                                          std::uint32_t columns) const;

  /// @}

  /// @name Formulas
  /// Deprecated: ask @ref as_spreadsheet. These answer for every document
  /// type, as they did before the handles.
  /// @{

  [[deprecated("use as_spreadsheet().dependents")]] [[nodiscard]]
  std::vector<SheetPosition> dependents(const SheetPosition &position) const;
  [[deprecated("use as_spreadsheet().dependents")]] [[nodiscard]]
  std::vector<SheetPosition>
  dependents(const std::vector<SheetPosition> &positions) const;
  [[deprecated("use as_spreadsheet().unresolved_formulas")]] [[nodiscard]]
  std::vector<SheetPosition> unresolved_formulas() const;
  [[deprecated("use as_spreadsheet().recalculate")]]
  Recalculation recalculate() const;

  /// @}

  /// The files the document is packaged from; empty for a document that is
  /// one file.
  [[nodiscard]] Filesystem as_filesystem() const;

  /// The internal document this wraps.
  [[nodiscard]] std::shared_ptr<internal::abstract::Document> impl() const;

protected:
  /// @p element 's identifier, checked to be one this document holds.
  [[nodiscard]] ElementIdentifier check_(const Element &element) const;

  [[nodiscard]] Frame insert_image_(const Text &anchor, Placement where,
                                    const std::string &data,
                                    const std::string &media_type,
                                    const Measure &width,
                                    const Measure &height) const;
  [[nodiscard]] Annotation
  insert_annotation_(const Text &anchor, Placement where,
                     const internal::abstract::NewAnnotation &annotation) const;
  [[nodiscard]] Frame insert_image_(const Element &page, const Measure &x,
                                    const Measure &y, const Measure &width,
                                    const Measure &height,
                                    const std::string &data,
                                    const std::string &media_type) const;
  [[nodiscard]] Frame insert_stroke_(const Element &page,
                                     std::span<const double> points,
                                     const Color &color,
                                     const Measure &width) const;
  [[nodiscard]] Frame insert_text_box_(const Element &page, const Measure &x,
                                       const Measure &y, const Measure &width,
                                       const Measure &height) const;

private:
  std::shared_ptr<internal::abstract::Document> m_impl;

  void save_file_(const std::string &path, const char *password) const;

  [[nodiscard]] Text insert_text_(const Text &anchor, Placement where,
                                  const std::string &text) const;
  [[nodiscard]] LineBreak insert_line_break_(const Text &anchor,
                                             Placement where) const;

  [[nodiscard]] const internal::abstract::ParagraphView *
  paragraphs_(const Paragraph &paragraph, ElementIdentifier &identifier) const;

  friend DocumentFile;
};

/// A text document.
class TextDocument final : public Document {
private:
  explicit TextDocument(const Document &document);

  friend Document;
};

/// A spreadsheet: its sheets and its formulas.
class Spreadsheet final : public Document {
public:
  /// An empty sheet at @p index among the sheets; the sheet count appends.
  /// An empty @p name takes the first free `SheetN`.
  /// @throws std::out_of_range for an index past the count.
  /// @throws std::invalid_argument for a name another sheet has, ignoring
  /// case, or one Excel and LibreOffice refuse.
  [[nodiscard]] Sheet insert_sheet(std::uint32_t index,
                                   const std::string &name) const;

  /// Puts @p sheet at @p index among the sheets, counted after the move. No
  /// formula is rewritten: a 3D range spans what lies between its ends then.
  /// @throws std::out_of_range for an index past the last sheet.
  void move_sheet(const Sheet &sheet, std::uint32_t index) const;

  /// A freehand stroke on @p sheet, its points from the top left of A1; the
  /// rest as @ref Presentation::insert_stroke. It stays where it is as rows and
  /// columns come and go.
  [[nodiscard]] Frame insert_stroke(const Sheet &sheet,
                                    std::span<const double> points,
                                    const Color &color,
                                    const Measure &width) const;

  /// @name Formulas
  /// The graph is built the first time one of these is asked and kept.
  /// @{

  /// The cells whose formula reads @p position, directly or through another
  /// formula. Sorted by sheet and then in reading order, each named once.
  [[nodiscard]] std::vector<SheetPosition>
  dependents(const SheetPosition &position) const;
  /// The same for a whole batch of edited positions, which costs one walk
  /// rather than one per position.
  [[nodiscard]] std::vector<SheetPosition>
  dependents(std::span<const SheetPosition> positions) const;

  /// The cells holding a formula whose references could not all be read: it
  /// may read any position, so a caller that must be right assumes it does.
  [[nodiscard]] std::vector<SheetPosition> unresolved_formulas() const;

  /// Recomputes stale formulas: edited dependencies, missing results and
  /// untracked reads. Structural edits invalidate all formulas. A save and an
  /// HTML render recalculate after edits, so ask before them for what changed.
  /// @throws UnsupportedOperation if repeated formulas exceed the
  /// recalculation limit.
  Recalculation recalculate() const;

  /// @}

private:
  explicit Spreadsheet(const Document &document);

  friend Document;
};

/// A presentation: its slides.
class Presentation final : public Document {
public:
  /// The layouts @ref insert_slide starts a slide from, each the empty slide
  /// it makes, outside the document and refusing edits; empty where the
  /// engine cannot insert a slide.
  [[nodiscard]] std::vector<Slide> slide_layouts() const;

  /// An empty slide at @p index among the slides, as the @p layout -th of
  /// @ref slide_layouts.
  /// @throws std::out_of_range for an index past the slide count or a layout
  /// past the list.
  [[nodiscard]] Slide insert_slide(std::uint32_t index,
                                   std::uint32_t layout) const;

  /// Puts @p slide at @p index among the slides, counted after the move.
  /// @throws std::out_of_range for an index past the last slide.
  void move_slide(const Slide &slide, std::uint32_t index) const;

  /// A text box on the slide @p page at @p x and @p y and @p width by
  /// @p height, holding one empty paragraph. It draws no fill and
  /// no outline.
  /// @throws std::invalid_argument for a length in a unit of no fixed size,
  /// or a size that is not positive.
  [[nodiscard]] Frame insert_text_box(const Element &page, const Measure &x,
                                      const Measure &y, const Measure &width,
                                      const Measure &height) const;

  /// A picture on the slide @p page at @p x and @p y; the rest as
  /// @ref Document::insert_image_after.
  [[nodiscard]] Frame insert_image(const Element &page, const Measure &x,
                                   const Measure &y, const Measure &width,
                                   const Measure &height,
                                   const std::string &data,
                                   const std::string &media_type) const;

  /// A freehand stroke on the slide @p page, above what is there: @p points
  /// `x0, y0, x1, y1, ...` in points from the page's top left, y down, in
  /// @p color and @p width wide. One pair is a dot.
  /// @throws std::invalid_argument for no or half a pair, a coordinate that is
  /// not finite or beyond 100000, a color that is not opaque, or a width that
  /// has no fixed size or is not from 1/12700pt to 1584pt.
  [[nodiscard]] Frame insert_stroke(const Element &page,
                                    std::span<const double> points,
                                    const Color &color,
                                    const Measure &width) const;

private:
  explicit Presentation(const Document &document);

  friend Document;
};

/// A drawing: its pages.
class Drawing final : public Document {
public:
  /// A text box on the drawing page @p page at @p x and @p y and @p width by
  /// @p height, holding one empty paragraph. It draws no fill and
  /// no outline.
  /// @throws std::invalid_argument for a length in a unit of no fixed size,
  /// or a size that is not positive.
  [[nodiscard]] Frame insert_text_box(const Element &page, const Measure &x,
                                      const Measure &y, const Measure &width,
                                      const Measure &height) const;

  /// A picture on the drawing page @p page at @p x and @p y; the rest as
  /// @ref Document::insert_image_after.
  [[nodiscard]] Frame insert_image(const Element &page, const Measure &x,
                                   const Measure &y, const Measure &width,
                                   const Measure &height,
                                   const std::string &data,
                                   const std::string &media_type) const;

  /// A freehand stroke on the drawing page @p page; the rest as
  /// @ref Presentation::insert_stroke.
  [[nodiscard]] Frame insert_stroke(const Element &page,
                                    std::span<const double> points,
                                    const Color &color,
                                    const Measure &width) const;

private:
  explicit Drawing(const Document &document);

  friend Document;
};

} // namespace odr
