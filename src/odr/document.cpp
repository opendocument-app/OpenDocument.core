#include <odr/document.hpp>

#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/filesystem.hpp>

#include <odr/internal/abstract/document.hpp>
#include <odr/internal/common/edit_replay.hpp>
#include <odr/internal/common/filesystem.hpp>
#include <odr/quantity.hpp>
#include <odr/style.hpp>

#include <odr/internal/common/sheet_dependencies.hpp>
#include <odr/internal/common/sheet_edits.hpp>
#include <odr/internal/common/sheet_recalculation.hpp>
#include <odr/internal/util/document_util.hpp>
#include <odr/internal/util/file_util.hpp>
#include <odr/internal/util/string_util.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <memory>
#include <optional>
#include <regex>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace odr {

namespace {

/// The engines take a terminated string, and LibreOffice refuses a file with an
/// empty password.
void check_password(const std::string &password) {
  if (password.empty() || password.contains('\0')) {
    throw std::invalid_argument("a password is not empty and holds no NUL");
  }
}

} // namespace

Document::Document(std::shared_ptr<internal::abstract::Document> impl)
    : m_impl{std::move(impl)} {
  if (m_impl == nullptr) {
    throw NullPointerError("document is null");
  }
}

TextDocument Document::as_text_document() const {
  if (const DocumentType type = document_type(); type != DocumentType::text) {
    throw WrongDocumentType(DocumentType::text, type);
  }
  return TextDocument(*this);
}

Spreadsheet Document::as_spreadsheet() const {
  if (const DocumentType type = document_type();
      type != DocumentType::spreadsheet) {
    throw WrongDocumentType(DocumentType::spreadsheet, type);
  }
  return Spreadsheet(*this);
}

Presentation Document::as_presentation() const {
  if (const DocumentType type = document_type();
      type != DocumentType::presentation) {
    throw WrongDocumentType(DocumentType::presentation, type);
  }
  return Presentation(*this);
}

Drawing Document::as_drawing() const {
  if (const DocumentType type = document_type();
      type != DocumentType::drawing) {
    throw WrongDocumentType(DocumentType::drawing, type);
  }
  return Drawing(*this);
}

TextDocument::TextDocument(const Document &document) : Document(document) {}

Spreadsheet::Spreadsheet(const Document &document) : Document(document) {}

Presentation::Presentation(const Document &document) : Document(document) {}

Drawing::Drawing(const Document &document) : Document(document) {}

bool Document::is_editable() const noexcept { return m_impl->is_editable(); }

bool Document::is_savable(const bool encrypted) const noexcept {
  return m_impl->is_savable(encrypted);
}

void Document::remove_password() const noexcept { m_impl->remove_password(); }

// Every overload checks before it writes, so an unsavable format leaves no
// empty file behind and no half-written stream.
void Document::save(const std::string &path) const {
  save_file_(path, nullptr);
}

void Document::save(const std::string &path,
                    const std::string &password) const {
  check_password(password);
  save_file_(path, password.c_str());
}

void Document::save_file_(const std::string &path, const char *password) const {
  if (!m_impl->is_savable(password != nullptr)) {
    throw UnsupportedOperation();
  }
  internal::recalculate_edits(*m_impl);
  m_impl->release_source(internal::AbsPath(std::filesystem::absolute(path)));
  internal::util::file::write_atomic(path, [&](std::ostream &out) {
    if (password == nullptr) {
      m_impl->save(out);
    } else {
      m_impl->save(out, password);
    }
  });
}

void Document::save(std::ostream &out) const {
  if (!m_impl->is_savable(false)) {
    throw UnsupportedOperation();
  }
  internal::recalculate_edits(*m_impl);
  m_impl->save(out);
}

void Document::save(std::ostream &out, const std::string &password) const {
  check_password(password);
  if (!m_impl->is_savable(true)) {
    throw UnsupportedOperation();
  }
  internal::recalculate_edits(*m_impl);
  m_impl->save(out, password.c_str());
}

File Document::save_to_memory() const {
  std::ostringstream out;
  save(out);
  return File::from_memory(std::move(out).str());
}

File Document::save_to_memory(const std::string &password) const {
  std::ostringstream out;
  save(out, password);
  return File::from_memory(std::move(out).str());
}

FileType Document::file_type() const noexcept { return m_impl->file_type(); }

DocumentType Document::document_type() const noexcept {
  return m_impl->document_type();
}

std::optional<std::string> Document::locale() const { return m_impl->locale(); }

void Document::edit(const std::string_view operations,
                    const Logger & /*logger*/) const {
  internal::EditReplay(*this, m_impl->created_names())
      .apply(nlohmann::json::parse(operations));
}

std::vector<RefusedEdit>
Document::edit_fitting(const std::string_view operations) const {
  nlohmann::json envelope;
  try {
    envelope = nlohmann::json::parse(operations);
  } catch (const nlohmann::json::exception &error) {
    throw std::invalid_argument(error.what());
  }
  return internal::EditReplay(*this, m_impl->created_names())
      .apply_fitting(envelope);
}

Element Document::root_element() const {
  return {m_impl->element_view(), m_impl->element_editor(),
          m_impl->root_element()};
}

Element Document::element_by_id(const ElementIdentifier identifier) const {
  const internal::abstract::ElementView *view = m_impl->element_view();
  if (view == nullptr || identifier == null_element_id) {
    return {};
  }
  try {
    // throwing is how a registry answers an id it does not hold
    static_cast<void>(view->element_type(identifier));
  } catch (const std::out_of_range &) {
    return {};
  }
  return {view, impl()->element_editor(), identifier};
}

ElementIdentifier Document::check_(const Element &element) const {
  if (!element || element_by_id(element.identifier()) != element) {
    throw std::invalid_argument("element is not this document's");
  }
  // a slide outside the root is a layout, which takes no edit
  Element top = element;
  while (const Element parent = top.parent()) {
    top = parent;
  }
  if (top.type() == ElementType::slide) {
    throw std::invalid_argument("a slide layout takes no edit");
  }
  return element.identifier();
}

namespace {

std::uint32_t count_children(const Element &parent, const ElementType type) {
  std::uint32_t result = 0;
  for (const Element child : parent.children()) {
    if (child.type() == type) {
      ++result;
    }
  }
  return result;
}

/// Refuses to move @p element unless it is a child of @p root of @p type and
/// @p index names a place among those children.
void check_move(const Element &root, const Element &element,
                const ElementType type, const std::uint32_t index) {
  const char *noun = type == ElementType::sheet ? "sheet" : "slide";
  if (element.type() != type || element.parent() != root) {
    throw std::invalid_argument("element " +
                                std::to_string(element.identifier()) +
                                " is not a " + noun + " of this document");
  }
  if (const std::uint32_t count = count_children(root, type); index >= count) {
    throw std::out_of_range("index " + std::to_string(index) + " past the " +
                            std::to_string(count) + " " + noun + "s");
  }
}

/// @throws UnsupportedOperation where the engine models or edits no such
/// document.
template <typename T> T &required(T *const view_or_editor) {
  if (view_or_editor == nullptr) {
    throw UnsupportedOperation();
  }
  return *view_or_editor;
}

/// The frame @p element is all of, through the groups between them, or
/// @p element itself: a picture or a table goes with its frame.
Element whole_of(const Element &element) {
  if (element.type() != ElementType::image &&
      element.type() != ElementType::table) {
    return element;
  }
  for (Element inner = element, outer = element.parent(); outer;
       inner = outer, outer = outer.parent()) {
    if (inner.previous_sibling() || inner.next_sibling()) {
      return element;
    }
    if (outer.type() == ElementType::frame) {
      return outer;
    }
    if (outer.type() != ElementType::group) {
      return element;
    }
  }
  return element;
}

} // namespace

void Document::remove(const Element &element) const {
  std::ignore = check_(element);
  if (element.type() == ElementType::sheet &&
      count_children(root_element(), ElementType::sheet) == 1) {
    throw std::invalid_argument("a workbook keeps one sheet");
  }
  required(m_impl->element_editor())
      .element_remove(whole_of(element).identifier());
}

Element Document::restore(const ElementIdentifier identifier) const {
  return element_by_id(
      required(m_impl->element_editor()).element_restore(identifier));
}

void Spreadsheet::move_sheet(const Sheet &sheet,
                             const std::uint32_t index) const {
  const ElementIdentifier identifier = check_(sheet);
  check_move(root_element(), sheet, ElementType::sheet, index);
  required(impl()->spreadsheet_editor())
      .spreadsheet_move_sheet(identifier, index);
}

void Presentation::move_slide(const Slide &slide,
                              const std::uint32_t index) const {
  const ElementIdentifier identifier = check_(slide);
  check_move(root_element(), slide, ElementType::slide, index);
  required(impl()->presentation_editor())
      .presentation_move_slide(identifier, index);
}

Text Document::insert_text_before(const Text &anchor,
                                  const std::string &text) const {
  return insert_text_(anchor, Placement::before, text);
}

Text Document::insert_text_after(const Text &anchor,
                                 const std::string &text) const {
  return insert_text_(anchor, Placement::after, text);
}

Text Document::insert_text_(const Text &anchor, const Placement where,
                            const std::string &text) const {
  const internal::abstract::ElementView *view = m_impl->element_view();
  const ElementIdentifier anchor_id = check_(anchor);
  const internal::abstract::TextView *runs = view->text_view(anchor_id);
  if (runs == nullptr) {
    throw std::invalid_argument("element " + std::to_string(anchor_id) +
                                " is not a text element");
  }
  const ElementIdentifier identifier =
      required(required(impl()->element_editor()).text_editor(anchor_id))
          .text_insert(anchor_id, where, text);
  return {view, impl()->element_editor(), identifier,
          view->text_view(identifier)};
}

Text Document::append_text(const Element &parent,
                           const std::string &text) const {
  const internal::abstract::ElementView *view = m_impl->element_view();
  const ElementIdentifier identifier =
      required(impl()->element_editor())
          .element_append_text(check_(parent), text);
  return {view, impl()->element_editor(), identifier,
          view->text_view(identifier)};
}

LineBreak Document::insert_line_break_before(const Text &anchor) const {
  return insert_line_break_(anchor, Placement::before);
}

LineBreak Document::insert_line_break_after(const Text &anchor) const {
  return insert_line_break_(anchor, Placement::after);
}

LineBreak Document::insert_line_break_(const Text &anchor,
                                       const Placement where) const {
  const internal::abstract::ElementView *view = m_impl->element_view();
  const ElementIdentifier anchor_id = check_(anchor);
  const internal::abstract::TextView *runs = view->text_view(anchor_id);
  if (runs == nullptr) {
    throw std::invalid_argument("element " + std::to_string(anchor_id) +
                                " is not a text element");
  }
  const ElementIdentifier identifier =
      required(required(impl()->element_editor()).text_editor(anchor_id))
          .text_insert_line_break(anchor_id, where);
  return {view, impl()->element_editor(), identifier,
          view->line_break_view(identifier)};
}

LineBreak Document::append_line_break(const Paragraph &paragraph) const {
  ElementIdentifier paragraph_id{};
  std::ignore = paragraphs_(paragraph, paragraph_id);
  const internal::abstract::ElementView *view = m_impl->element_view();
  const ElementIdentifier identifier =
      required(impl()->element_editor())
          .element_append_line_break(paragraph_id);
  return {view, impl()->element_editor(), identifier,
          view->line_break_view(identifier)};
}

namespace {

/// @throws std::invalid_argument for a picture the editor does not write.
internal::abstract::NewImage new_image(const std::string &data,
                                       const std::string &media_type,
                                       const Measure &width,
                                       const Measure &height) {
  if (media_type != "image/png" && media_type != "image/jpeg" &&
      media_type != "image/gif") {
    throw std::invalid_argument("no picture of type " + media_type);
  }
  if (data.empty()) {
    throw std::invalid_argument("a picture needs data");
  }
  internal::util::document::check_fixed_lengths({width, height});
  if (width.magnitude() <= 0 || height.magnitude() <= 0) {
    throw std::invalid_argument("a picture needs a positive size");
  }
  return {
      .data = data, .media_type = media_type, .width = width, .height = height};
}

/// @throws std::invalid_argument for a stroke the editor does not write.
internal::abstract::NewStroke new_stroke(const std::span<const double> points,
                                         const Color &color,
                                         const Measure &width) {
  if (points.empty() || points.size() % 2 != 0) {
    throw std::invalid_argument("a stroke needs pairs of coordinates");
  }
  if (!std::ranges::all_of(points, [](const double value) {
        return std::abs(value) <= 100000;
      })) {
    throw std::invalid_argument("a stroke leaves every page");
  }
  if (color.alpha != 255) {
    throw std::invalid_argument("a stroke needs an opaque color");
  }
  internal::util::document::check_fixed_lengths({width});
  // [ECMA-376] 20.1.10.35, `ST_LineWidth`, in EMUs
  if (const double emus =
          std::round(width.magnitude_in(KnownUnit::inch) * 914400);
      !(emus >= 1 && emus <= 20116800)) {
    throw std::invalid_argument("a stroke is 1/12700pt to 1584pt wide, not " +
                                width.to_string());
  }
  return {
      .points = {points.begin(), points.end()}, .color = color, .width = width};
}

} // namespace

Frame Document::insert_image_before(const Text &anchor, const std::string &data,
                                    const std::string &media_type,
                                    const Measure &width,
                                    const Measure &height) const {
  return insert_image_(anchor, Placement::before, data, media_type, width,
                       height);
}

Frame Document::insert_image_after(const Text &anchor, const std::string &data,
                                   const std::string &media_type,
                                   const Measure &width,
                                   const Measure &height) const {
  return insert_image_(anchor, Placement::after, data, media_type, width,
                       height);
}

Frame Document::insert_image_(const Text &anchor, const Placement where,
                              const std::string &data,
                              const std::string &media_type,
                              const Measure &width,
                              const Measure &height) const {
  const internal::abstract::NewImage image =
      new_image(data, media_type, width, height);
  const internal::abstract::ElementView *view = m_impl->element_view();
  const ElementIdentifier anchor_id = check_(anchor);
  const internal::abstract::TextView *runs = view->text_view(anchor_id);
  if (runs == nullptr) {
    throw std::invalid_argument("element " + std::to_string(anchor_id) +
                                " is not a text element");
  }
  const ElementIdentifier identifier =
      required(required(impl()->element_editor()).text_editor(anchor_id))
          .text_insert_image(anchor_id, where, image);
  return {view, impl()->element_editor(), identifier,
          view->frame_view(identifier)};
}

namespace {

internal::abstract::NewAnnotation new_annotation(const std::string &author,
                                                 const std::string &date,
                                                 const std::string &text) {
  if (text.find_first_of("\r\n") != std::string::npos) {
    throw std::invalid_argument("a comment holds one paragraph");
  }
  // both formats store it as `xsd:dateTime`, which Word checks on open
  static const std::regex date_time(
      R"((\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2}):(\d{2})(\.\d+)?(Z|[+-](\d{2}):(\d{2}))?)");
  if (!date.empty()) {
    std::smatch parts;
    bool valid = std::regex_match(date, parts, date_time);
    if (valid) {
      const auto number = [&](const std::size_t part) {
        return std::stoi(parts[part].str());
      };
      const std::chrono::year_month_day day{
          std::chrono::year(number(1)),
          std::chrono::month(static_cast<unsigned>(number(2))),
          std::chrono::day(static_cast<unsigned>(number(3)))};
      const bool midnight =
          number(4) == 24 && number(5) == 0 && number(6) == 0 &&
          parts[7].str().find_first_not_of(".0") == std::string::npos;
      valid = number(1) != 0 && day.ok() && (number(4) < 24 || midnight) &&
              number(5) < 60 && number(6) < 60;
      if (parts[9].matched) {
        valid = valid && number(9) <= 14 && number(10) < 60 &&
                (number(9) != 14 || number(10) == 0);
      }
    }
    if (!valid) {
      throw std::invalid_argument("not an ISO 8601 date and time: " + date);
    }
  }
  return {.author = author, .date = date, .text = text};
}

} // namespace

Annotation Document::insert_annotation_before(const Text &anchor,
                                              const std::string &author,
                                              const std::string &date,
                                              const std::string &text) const {
  return insert_annotation_(anchor, Placement::before,
                            new_annotation(author, date, text));
}

Annotation Document::insert_annotation_after(const Text &anchor,
                                             const std::string &author,
                                             const std::string &date,
                                             const std::string &text) const {
  return insert_annotation_(anchor, Placement::after,
                            new_annotation(author, date, text));
}

Annotation Document::insert_annotation_(
    const Text &anchor, const Placement where,
    const internal::abstract::NewAnnotation &annotation) const {
  const internal::abstract::ElementView *view = m_impl->element_view();
  const ElementIdentifier anchor_id = check_(anchor);
  const internal::abstract::TextView *runs = view->text_view(anchor_id);
  if (runs == nullptr) {
    throw std::invalid_argument("element " + std::to_string(anchor_id) +
                                " is not a text element");
  }
  const ElementIdentifier identifier =
      required(required(impl()->element_editor()).text_editor(anchor_id))
          .text_insert_annotation(anchor_id, where, annotation);
  return {view, impl()->element_editor(), identifier,
          view->annotation_view(identifier)};
}

Annotation Document::append_annotation(const Paragraph &paragraph,
                                       const std::string &author,
                                       const std::string &date,
                                       const std::string &text) const {
  const internal::abstract::NewAnnotation annotation =
      new_annotation(author, date, text);
  ElementIdentifier paragraph_id{};
  std::ignore = paragraphs_(paragraph, paragraph_id);
  const internal::abstract::ElementView *view = m_impl->element_view();
  const ElementIdentifier identifier =
      required(impl()->element_editor())
          .element_append_annotation(paragraph_id, annotation);
  return {view, impl()->element_editor(), identifier,
          view->annotation_view(identifier)};
}

Frame Document::append_image(const Paragraph &paragraph,
                             const std::string &data,
                             const std::string &media_type,
                             const Measure &width,
                             const Measure &height) const {
  const internal::abstract::NewImage image =
      new_image(data, media_type, width, height);
  ElementIdentifier paragraph_id{};
  std::ignore = paragraphs_(paragraph, paragraph_id);
  const internal::abstract::ElementView *view = m_impl->element_view();
  const ElementIdentifier identifier =
      required(impl()->element_editor())
          .element_append_image(paragraph_id, image);
  return {view, impl()->element_editor(), identifier,
          view->frame_view(identifier)};
}

Frame Presentation::insert_image(const Element &page, const Measure &x,
                                 const Measure &y, const Measure &width,
                                 const Measure &height, const std::string &data,
                                 const std::string &media_type) const {
  return insert_image_(page, x, y, width, height, data, media_type);
}

Frame Drawing::insert_image(const Element &page, const Measure &x,
                            const Measure &y, const Measure &width,
                            const Measure &height, const std::string &data,
                            const std::string &media_type) const {
  return insert_image_(page, x, y, width, height, data, media_type);
}

Frame Document::insert_image_(const Element &page, const Measure &x,
                              const Measure &y, const Measure &width,
                              const Measure &height, const std::string &data,
                              const std::string &media_type) const {
  const internal::abstract::NewImage image =
      new_image(data, media_type, width, height);
  internal::util::document::check_fixed_lengths({x, y});
  const ElementIdentifier page_id = check_(page);
  ElementIdentifier identifier = null_element_id;
  if (internal::abstract::PresentationEditor *slides =
          m_impl->presentation_editor();
      slides != nullptr) {
    identifier = slides->presentation_insert_image(page_id, x, y, image);
  } else {
    identifier = required(m_impl->drawing_editor())
                     .drawing_insert_image(page_id, x, y, image);
  }
  const internal::abstract::ElementView *view = m_impl->element_view();
  return {view, impl()->element_editor(), identifier,
          view->frame_view(identifier)};
}

Frame Presentation::insert_stroke(const Element &page,
                                  const std::span<const double> points,
                                  const Color &color,
                                  const Measure &width) const {
  return insert_stroke_(page, points, color, width);
}

Frame Drawing::insert_stroke(const Element &page,
                             const std::span<const double> points,
                             const Color &color, const Measure &width) const {
  return insert_stroke_(page, points, color, width);
}

Frame Spreadsheet::insert_stroke(const Sheet &sheet,
                                 const std::span<const double> points,
                                 const Color &color,
                                 const Measure &width) const {
  return insert_stroke_(sheet, points, color, width);
}

Frame Document::insert_stroke(const Paragraph &paragraph,
                              const std::span<const double> points,
                              const Color &color, const Measure &width) const {
  const internal::abstract::NewStroke stroke = new_stroke(points, color, width);
  ElementIdentifier paragraph_id{};
  std::ignore = paragraphs_(paragraph, paragraph_id);
  const internal::abstract::ElementView *view = m_impl->element_view();
  const ElementIdentifier identifier =
      required(
          required(impl()->element_editor()).paragraph_editor(paragraph_id))
          .paragraph_insert_stroke(paragraph_id, stroke);
  return {view, impl()->element_editor(), identifier,
          view->frame_view(identifier)};
}

Frame Document::insert_stroke_(const Element &page,
                               const std::span<const double> points,
                               const Color &color, const Measure &width) const {
  const internal::abstract::NewStroke stroke = new_stroke(points, color, width);
  const ElementIdentifier page_id = check_(page);
  ElementIdentifier identifier = null_element_id;
  if (internal::abstract::PresentationEditor *slides =
          m_impl->presentation_editor();
      slides != nullptr) {
    identifier = slides->presentation_insert_stroke(page_id, stroke);
  } else if (internal::abstract::SpreadsheetEditor *sheets =
                 m_impl->spreadsheet_editor();
             sheets != nullptr) {
    identifier = sheets->spreadsheet_insert_stroke(page_id, stroke);
  } else {
    identifier = required(m_impl->drawing_editor())
                     .drawing_insert_stroke(page_id, stroke);
  }
  const internal::abstract::ElementView *view = m_impl->element_view();
  return {view, impl()->element_editor(), identifier,
          view->frame_view(identifier)};
}

/// The view @p paragraph answers to, refusing an element that is not a
/// paragraph of this document.
const internal::abstract::ParagraphView *
Document::paragraphs_(const Paragraph &paragraph,
                      ElementIdentifier &identifier) const {
  identifier = check_(paragraph);
  const internal::abstract::ParagraphView *paragraphs =
      m_impl->element_view()->paragraph_view(identifier);
  if (paragraphs == nullptr) {
    throw std::invalid_argument("element " + std::to_string(identifier) +
                                " is not a paragraph");
  }
  return paragraphs;
}

namespace {

/// Refuses a cut after @p after inside a field.
void check_cut(const Element &after) {
  if (after && !after.parent().is_editable()) {
    throw UnsupportedOperation();
  }
}

} // namespace

Paragraph Document::split_paragraph(const Paragraph &paragraph,
                                    const Element &after) const {
  ElementIdentifier paragraph_id{};
  std::ignore = paragraphs_(paragraph, paragraph_id);
  // an element that does not exist splits before every child: Enter at the
  // start of the paragraph
  const ElementIdentifier after_id = after ? check_(after) : null_element_id;
  check_cut(after);

  const internal::abstract::ElementView *view = m_impl->element_view();
  const ElementIdentifier identifier =
      required(
          required(impl()->element_editor()).paragraph_editor(paragraph_id))
          .paragraph_split(paragraph_id, after_id);
  return {view, impl()->element_editor(), identifier,
          view->paragraph_view(identifier)};
}

void Document::merge_paragraph_with_next(const Paragraph &paragraph) const {
  ElementIdentifier paragraph_id{};
  std::ignore = paragraphs_(paragraph, paragraph_id);
  required(required(impl()->element_editor()).paragraph_editor(paragraph_id))
      .paragraph_merge_next(paragraph_id);
}

Paragraph Document::unmerge_paragraph(const Paragraph &paragraph,
                                      const Element &after,
                                      const ElementIdentifier next) const {
  ElementIdentifier paragraph_id{};
  std::ignore = paragraphs_(paragraph, paragraph_id);
  const ElementIdentifier after_id = after ? check_(after) : null_element_id;
  check_cut(after);
  required(required(impl()->element_editor()).paragraph_editor(paragraph_id))
      .paragraph_unmerge(paragraph_id, after_id, next);

  const internal::abstract::ElementView *view = m_impl->element_view();
  return {view, impl()->element_editor(), next, view->paragraph_view(next)};
}

Paragraph Document::insert_paragraph_after(const Paragraph &paragraph) const {
  ElementIdentifier paragraph_id{};
  std::ignore = paragraphs_(paragraph, paragraph_id);

  const internal::abstract::ElementView *view = m_impl->element_view();
  const ElementIdentifier identifier =
      required(
          required(impl()->element_editor()).paragraph_editor(paragraph_id))
          .paragraph_insert_after(paragraph_id);
  return {view, impl()->element_editor(), identifier,
          view->paragraph_view(identifier)};
}

Table Document::insert_table_before(const Paragraph &paragraph,
                                    const std::uint32_t rows,
                                    const std::uint32_t columns) const {
  // Word's limit on columns
  if (rows == 0 || columns == 0 || rows > 1000 || columns > 63) {
    throw std::invalid_argument("a table takes 1 to 1000 rows and 1 to 63 "
                                "columns");
  }
  ElementIdentifier paragraph_id{};
  std::ignore = paragraphs_(paragraph, paragraph_id);
  const internal::abstract::ElementView *view = m_impl->element_view();
  // a section, an index or a content control takes one as the body does
  ElementIdentifier parent = view->element_parent(paragraph_id);
  while (parent != null_element_id &&
         view->element_type(parent) == ElementType::group) {
    parent = view->element_parent(parent);
  }
  if (parent != m_impl->root_element()) {
    throw UnsupportedOperation();
  }
  const ElementIdentifier identifier =
      required(
          required(impl()->element_editor()).paragraph_editor(paragraph_id))
          .paragraph_insert_table_before(paragraph_id, rows, columns);
  return {view, impl()->element_editor(), identifier,
          view->table_view(identifier)};
}

namespace {

/// [MS-XLSX] 2.2.2 `sheet-name-base-character`, which LibreOffice also
/// enforces, and Excel's cap of 31 characters.
void check_sheet_name(const std::string &name) {
  if (name.find_first_of("[]*?:/\\") != std::string::npos) {
    throw std::invalid_argument("sheet name " + name +
                                " holds one of []*?:/\\");
  }
  if (name.front() == '\'' || name.back() == '\'') {
    throw std::invalid_argument("sheet name " + name +
                                " starts or ends with an apostrophe");
  }
  if (internal::util::string::utf8_length(name) > 31) {
    throw std::invalid_argument("sheet name " + name +
                                " is longer than 31 characters");
  }
}

} // namespace

Sheet Spreadsheet::insert_sheet(const std::uint32_t index,
                                const std::string &name) const {
  const Element root = root_element();
  std::vector<std::string> taken;
  for (const Element child : root.children()) {
    if (child.type() == ElementType::sheet) {
      taken.push_back(
          internal::util::string::to_lower(child.as_sheet().name()));
    }
  }
  if (index > taken.size()) {
    throw std::out_of_range("sheet index " + std::to_string(index) +
                            " past the " + std::to_string(taken.size()) +
                            " sheets");
  }
  const auto is_taken = [&](const std::string &candidate) {
    return std::ranges::contains(taken,
                                 internal::util::string::to_lower(candidate));
  };

  std::string chosen = name;
  if (chosen.empty()) {
    for (std::size_t number = taken.size() + 1;; ++number) {
      chosen = "Sheet" + std::to_string(number);
      if (!is_taken(chosen)) {
        break;
      }
    }
  }
  check_sheet_name(chosen);
  if (is_taken(chosen)) {
    throw std::invalid_argument("a sheet is named " + chosen + " already");
  }

  const ElementIdentifier identifier =
      required(impl()->spreadsheet_editor())
          .spreadsheet_insert_sheet(index, chosen);
  const internal::abstract::ElementView *view = impl()->element_view();
  return {view, impl()->element_editor(), identifier,
          view->sheet_view(identifier)};
}

std::vector<Slide> Presentation::slide_layouts() const {
  const internal::abstract::PresentationView *slides =
      impl()->presentation_view();
  if (slides == nullptr) {
    return {};
  }
  const internal::abstract::ElementView *view = impl()->element_view();
  std::vector<Slide> result;
  for (const ElementIdentifier identifier :
       slides->presentation_slide_layouts()) {
    result.emplace_back(view, impl()->element_editor(), identifier,
                        view->slide_view(identifier));
  }
  return result;
}

Slide Presentation::insert_slide(const std::uint32_t index,
                                 const std::uint32_t layout) const {
  const Element root = root_element();
  std::uint32_t slides = 0;
  for (const Element child : root.children()) {
    if (child.type() == ElementType::slide) {
      ++slides;
    }
  }
  if (index > slides) {
    throw std::out_of_range("slide index " + std::to_string(index) +
                            " past the " + std::to_string(slides) + " slides");
  }
  const internal::abstract::PresentationView &presentation =
      required(impl()->presentation_view());
  if (const std::size_t layouts =
          presentation.presentation_slide_layouts().size();
      layout >= layouts) {
    if (layouts == 0) {
      throw UnsupportedOperation();
    }
    throw std::out_of_range("layout " + std::to_string(layout) + " past the " +
                            std::to_string(layouts) + " layouts");
  }
  const ElementIdentifier identifier =
      required(impl()->presentation_editor())
          .presentation_insert_slide(index, layout);
  const internal::abstract::ElementView *view = impl()->element_view();
  return {view, impl()->element_editor(), identifier,
          view->slide_view(identifier)};
}

Frame Presentation::insert_text_box(const Element &page, const Measure &x,
                                    const Measure &y, const Measure &width,
                                    const Measure &height) const {
  return insert_text_box_(page, x, y, width, height);
}

Frame Drawing::insert_text_box(const Element &page, const Measure &x,
                               const Measure &y, const Measure &width,
                               const Measure &height) const {
  return insert_text_box_(page, x, y, width, height);
}

Frame Document::insert_text_box_(const Element &page, const Measure &x,
                                 const Measure &y, const Measure &width,
                                 const Measure &height) const {
  internal::util::document::check_fixed_lengths({x, y, width, height});
  if (width.magnitude() <= 0 || height.magnitude() <= 0) {
    throw std::invalid_argument("a text box needs a positive size");
  }

  const ElementIdentifier page_id = check_(page);
  ElementIdentifier identifier = null_element_id;
  if (internal::abstract::PresentationEditor *slides =
          m_impl->presentation_editor();
      slides != nullptr) {
    identifier =
        slides->presentation_insert_text_box(page_id, x, y, width, height);
  } else {
    identifier = required(m_impl->drawing_editor())
                     .drawing_insert_text_box(page_id, x, y, width, height);
  }
  const internal::abstract::ElementView *view = m_impl->element_view();
  return {view, impl()->element_editor(), identifier,
          view->frame_view(identifier)};
}

std::vector<SheetPosition>
Spreadsheet::dependents(const SheetPosition &position) const {
  return dependents(std::span(&position, 1));
}

std::vector<SheetPosition>
Spreadsheet::dependents(const std::span<const SheetPosition> positions) const {
  internal::abstract::SpreadsheetEditor *sheets = impl()->spreadsheet_editor();
  if (sheets == nullptr) {
    return {};
  }
  return sheets->spreadsheet_edits().dependencies().dependents(
      std::vector(std::begin(positions), std::end(positions)));
}

std::vector<SheetPosition> Spreadsheet::unresolved_formulas() const {
  internal::abstract::SpreadsheetEditor *sheets = impl()->spreadsheet_editor();
  if (sheets == nullptr) {
    return {};
  }
  return sheets->spreadsheet_edits().dependencies().unresolved();
}

Recalculation Spreadsheet::recalculate() const {
  internal::SheetRecalculation result = internal::recalculate(*impl());
  return Recalculation(std::move(result.changed), std::move(result.circular),
                       std::move(result.unevaluated));
}

std::vector<SheetPosition>
Document::dependents(const SheetPosition &position) const {
  return Spreadsheet(*this).dependents(position);
}

std::vector<SheetPosition>
Document::dependents(const std::vector<SheetPosition> &positions) const {
  return Spreadsheet(*this).dependents(positions);
}

std::vector<SheetPosition> Document::unresolved_formulas() const {
  return Spreadsheet(*this).unresolved_formulas();
}

Recalculation Document::recalculate() const {
  return Spreadsheet(*this).recalculate();
}

RefusedEdit::RefusedEdit(const std::uint32_t index, std::string op,
                         std::string message) noexcept
    : m_index{index}, m_op{std::move(op)}, m_message{std::move(message)} {}

std::uint32_t RefusedEdit::index() const noexcept { return m_index; }

const std::string &RefusedEdit::op() const noexcept { return m_op; }

const std::string &RefusedEdit::message() const noexcept { return m_message; }

Recalculation::Recalculation(std::vector<SheetPosition> changed,
                             std::vector<SheetPosition> circular,
                             std::vector<SheetPosition> unevaluated) noexcept
    : m_changed{std::move(changed)}, m_circular{std::move(circular)},
      m_unevaluated{std::move(unevaluated)} {}

const std::vector<SheetPosition> &Recalculation::changed() const noexcept {
  return m_changed;
}

const std::vector<SheetPosition> &Recalculation::circular() const noexcept {
  return m_circular;
}

const std::vector<SheetPosition> &Recalculation::unevaluated() const noexcept {
  return m_unevaluated;
}

std::shared_ptr<internal::abstract::Document> Document::impl() const {
  return m_impl;
}

Filesystem Document::as_filesystem() const {
  if (std::shared_ptr<internal::abstract::ReadableFilesystem> files =
          m_impl->as_filesystem()) {
    return Filesystem(std::move(files));
  }
  // a document that is one file has no files of its own rather than no answer
  return Filesystem(std::make_shared<internal::VirtualFilesystem>());
}

} // namespace odr
