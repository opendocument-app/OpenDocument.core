#include <odr/document.hpp>

#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/file.hpp>
#include <odr/filesystem.hpp>

#include <odr/internal/abstract/document.hpp>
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
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace odr {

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

// Every overload checks before it writes, so an unsavable format leaves no
// empty file behind and no half-written stream.
void Document::save(const std::string &path) const {
  save_file_(path, nullptr);
}

void Document::save(const std::string &path,
                    const std::string &password) const {
  save_file_(path, password.c_str());
}

void Document::save_file_(const std::string &path, const char *password) const {
  if (!m_impl->is_savable(password != nullptr)) {
    throw UnsupportedOperation();
  }
  recalculate_edits_();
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
  recalculate_edits_();
  m_impl->save(out);
}

void Document::save(std::ostream &out, const std::string &password) const {
  if (!m_impl->is_savable(true)) {
    throw UnsupportedOperation();
  }
  recalculate_edits_();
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

namespace {

template <typename T> T integer(const nlohmann::json &value) {
  if (value.is_number_unsigned()) {
    const auto number = value.get<std::uint64_t>();
    if (std::in_range<T>(number)) {
      return static_cast<T>(number);
    }
  } else if (value.is_number_integer()) {
    const auto number = value.get<std::int64_t>();
    if (std::in_range<T>(number)) {
      return static_cast<T>(number);
    }
  }
  throw std::invalid_argument("edit integer is out of range");
}

/// `{"type": "number", "number": …, "text": …}`, `"date"` and `"time"` the
/// same with days since 1899-12-30, or `"string"` with the text alone, or
/// `"empty"` for a cell stating nothing, or `"formula"` with the expression
/// in the syntax of the file.
CellValue parse_cell_value(const nlohmann::json &json) {
  const auto type = json.at("type").get<std::string>();
  if (type == "empty") {
    return {};
  }
  if (type == "formula") {
    return CellValue().with_formula(json.at("formula").get<std::string>());
  }
  if (type == "string") {
    return CellValue(json.at("text").get<std::string>());
  }
  if (type == "number") {
    const auto number = json.at("number").get<double>();
    const auto text = json.find("text");
    return text != std::end(json) ? CellValue(number, text->get<std::string>())
                                  : CellValue(number);
  }
  if (type == "date" || type == "time") {
    CellValue result =
        CellValue(type == "date" ? ValueType::date : ValueType::time)
            .with_number(json.at("number").get<double>());
    if (const auto text = json.find("text"); text != std::end(json)) {
      result = result.with_text(text->get<std::string>());
    }
    return result;
  }
  throw std::invalid_argument("unknown cell value type " + type);
}

/// `#rrggbb`, as the page spells one.
Color parse_color(const std::string &text) {
  const auto is_hex = [](const char c) {
    return internal::util::string::hex_digit(c).has_value();
  };
  if (text.size() != 7 || text[0] != '#' ||
      !std::ranges::all_of(text.substr(1), is_hex)) {
    throw std::invalid_argument("not a color: " + text);
  }
  return Color::from_rgb(
      static_cast<std::uint32_t>(std::strtoul(text.c_str() + 1, nullptr, 16)));
}

/// A length with a fixed size, as `Measure` spells it (`14pt`).
Measure parse_font_size(const std::string &text) {
  const Measure size(text);
  if (!(size.magnitude() > 0) || size.unit().dimension() != Dimension::length) {
    throw std::invalid_argument("not a font size: " + text);
  }
  return size;
}

/// The `style` of a `setTextStyle` op: a toggle as a bool, a colour as
/// `#rrggbb`, `null` for no highlight (`docs/design/document-editing.md`).
TextStyle parse_text_style(const nlohmann::json &json) {
  TextStyle style;
  for (const auto &[key, value] : json.items()) {
    if (key == "bold") {
      style.font_weight =
          value.get<bool>() ? FontWeight::bold : FontWeight::normal;
    } else if (key == "italic") {
      style.font_style =
          value.get<bool>() ? FontStyle::italic : FontStyle::normal;
    } else if (key == "underline") {
      style.font_underline = value.get<bool>();
    } else if (key == "strikethrough") {
      style.font_line_through = value.get<bool>();
    } else if (key == "highlight") {
      style.background_color = value.is_null()
                                   ? Color(0, 0, 0, 0)
                                   : parse_color(value.get<std::string>());
    } else if (key == "color") {
      style.font_color = parse_color(value.get<std::string>());
    } else if (key == "size") {
      style.font_size = parse_font_size(value.get<std::string>());
    } else {
      throw std::invalid_argument("unknown text style property " + key);
    }
  }
  return style;
}

/// The `style` of a `setCellStyle` op: the keys of `setTextStyle` but
/// `highlight`, and `fill` and `align`.
std::pair<TableCellStyle, TextStyle>
parse_cell_style(const nlohmann::json &json) {
  TableCellStyle cell_style;
  nlohmann::json text_keys = nlohmann::json::object();
  for (const auto &[key, value] : json.items()) {
    if (key == "fill") {
      cell_style.background_color = value.is_null()
                                        ? Color(0, 0, 0, 0)
                                        : parse_color(value.get<std::string>());
    } else if (key == "align") {
      if (value.is_null()) {
        cell_style.horizontal_align = HorizontalAlign::general;
        continue;
      }
      const auto align = value.get<std::string>();
      if (align == "left") {
        cell_style.horizontal_align = HorizontalAlign::left;
      } else if (align == "center") {
        cell_style.horizontal_align = HorizontalAlign::center;
      } else if (align == "right") {
        cell_style.horizontal_align = HorizontalAlign::right;
      } else {
        throw std::invalid_argument("unknown alignment " + align);
      }
    } else if (key == "highlight") {
      throw std::invalid_argument(
          "a cell has no highlight; `fill` is its ground");
    } else {
      text_keys[key] = value;
    }
  }
  return {cell_style, parse_text_style(text_keys)};
}

/// The `style` of a `setParagraphStyle` op: `align` as `left`, `center`,
/// `right` or `justify`.
ParagraphStyle parse_paragraph_style(const nlohmann::json &json) {
  ParagraphStyle style;
  for (const auto &[key, value] : json.items()) {
    if (key != "align") {
      throw std::invalid_argument("unknown paragraph style property " + key);
    }
    const auto align = value.get<std::string>();
    if (align == "left") {
      style.text_align = TextAlign::left;
    } else if (align == "center") {
      style.text_align = TextAlign::center;
    } else if (align == "right") {
      style.text_align = TextAlign::right;
    } else if (align == "justify") {
      style.text_align = TextAlign::justify;
    } else {
      throw std::invalid_argument("unknown alignment " + align);
    }
  }
  return style;
}

/// The @p ordinal -th sheet in document order, which is how an op names one.
Sheet sheet_at(const Element root, const std::uint32_t ordinal) {
  std::uint32_t seen = 0;
  for (const Element child : root.children()) {
    if (child.type() == ElementType::sheet && seen++ == ordinal) {
      return child.as_sheet();
    }
  }
  throw std::invalid_argument("sheet " + std::to_string(ordinal) +
                              " not found");
}

} // namespace

void Document::edit(const std::string_view operations,
                    const Logger & /*logger*/) const {
  const nlohmann::json json = nlohmann::json::parse(operations);
  if (json.value("version", nlohmann::json{}) != 2) {
    throw std::invalid_argument("unsupported edit version");
  }

  if (!json.at("ops").is_array()) {
    throw std::invalid_argument("edit operations must be an array");
  }

  // an operation that creates an element states a negative id for it, and a
  // later one names it by that number (`docs/design/document-editing.md`)
  std::unordered_map<std::int64_t, ElementIdentifier> minted;

  // the element @p field names, checked to be one this document holds
  const auto element_of = [&](const nlohmann::json &operation,
                              const char *field) {
    const auto &address = operation.at(field);
    ElementIdentifier identifier{};
    if (address.is_number_integer() && address < 0) {
      const auto entry = minted.find(integer<std::int64_t>(address));
      if (entry == std::end(minted)) {
        throw std::invalid_argument("element " + address.dump() +
                                    " has not been created");
      }
      identifier = entry->second;
    } else {
      identifier = integer<ElementIdentifier>(address);
    }
    const Element element = element_by_id(identifier);
    if (!element) {
      throw std::invalid_argument("element " + address.dump() + " not found");
    }
    return element;
  };

  // the run @p field names, refusing an element that is not one
  const auto text_of = [&](const nlohmann::json &operation, const char *field) {
    const Element element = element_of(operation, field);
    const Text text = element.as_text();
    if (!text) {
      throw std::invalid_argument("element " +
                                  std::to_string(element.identifier()) +
                                  " is not a text element");
    }
    return text;
  };

  // the paragraph @p field names, refusing an element that is not one
  const auto paragraph_of = [&](const nlohmann::json &operation,
                                const char *field) {
    const Element element = element_of(operation, field);
    const Paragraph paragraph = element.as_paragraph();
    if (!paragraph) {
      throw std::invalid_argument("element " +
                                  std::to_string(element.identifier()) +
                                  " is not a paragraph");
    }
    return paragraph;
  };

  // the slide @p field names, refusing an element that is not one
  const auto slide_of = [&](const nlohmann::json &operation,
                            const char *field) {
    const Element element = element_of(operation, field);
    const Slide slide = element.as_slide();
    if (!slide) {
      throw std::invalid_argument("element " +
                                  std::to_string(element.identifier()) +
                                  " is not a slide");
    }
    return slide;
  };

  // the negative id an operation reserves, checked before anything is created
  // so that a refusal changes nothing
  const auto reserve_address = [&](const nlohmann::json &value) {
    const auto address = integer<std::int64_t>(value);
    if (address >= 0) {
      throw std::invalid_argument("a created element needs a negative id");
    }
    if (minted.contains(address)) {
      throw std::invalid_argument("element " + std::to_string(address) +
                                  " has been created twice");
    }
    return address;
  };
  const auto reserve = [&](const nlohmann::json &operation) {
    return reserve_address(operation.at("id"));
  };

  // the negative ids @p field lists, one per element the operation creates
  // of that kind, in document order; empty where the operation leaves it out
  const auto reserve_list = [&](const nlohmann::json &operation,
                                const char *field) {
    std::vector<std::int64_t> result;
    if (!operation.contains(field)) {
      return result;
    }
    const nlohmann::json &list = operation.at(field);
    if (!list.is_array()) {
      throw std::invalid_argument(std::string("`") + field +
                                  "` must be an array");
    }
    for (const nlohmann::json &value : list) {
      result.push_back(reserve_address(value));
    }
    return result;
  };

  // one operation reserving the same id twice
  const auto check_distinct = [](std::vector<std::int64_t> addresses) {
    std::ranges::sort(addresses);
    if (const auto twice = std::ranges::adjacent_find(addresses);
        twice != std::end(addresses)) {
      throw std::invalid_argument("element " + std::to_string(*twice) +
                                  " has been created twice");
    }
  };

  const auto measure_of = [](const nlohmann::json &operation,
                             const char *field) {
    return Measure(operation.at(field).get<std::string>());
  };

  for (const nlohmann::json &operation : json.at("ops")) {
    const auto name = operation.at("op").get<std::string>();

    if (name == "setCell") {
      sheet_at(root_element(), integer<std::uint32_t>(operation.at("sheet")))
          .set_cell(integer<std::uint32_t>(operation.at("column")),
                    integer<std::uint32_t>(operation.at("row")),
                    parse_cell_value(operation.at("value")));
      continue;
    }

    if (name == "setCellStyle") {
      const auto [cell_style, text_style] =
          parse_cell_style(operation.at("style"));
      sheet_at(root_element(), integer<std::uint32_t>(operation.at("sheet")))
          .set_cell_style(integer<std::uint32_t>(operation.at("column")),
                          integer<std::uint32_t>(operation.at("row")),
                          cell_style, text_style);
      continue;
    }

    if (name == "setRowStyle") {
      const auto [cell_style, text_style] =
          parse_cell_style(operation.at("style"));
      sheet_at(root_element(), integer<std::uint32_t>(operation.at("sheet")))
          .set_row_style(integer<std::uint32_t>(operation.at("row")),
                         cell_style, text_style);
      continue;
    }

    if (name == "setColumnStyle") {
      const auto [cell_style, text_style] =
          parse_cell_style(operation.at("style"));
      sheet_at(root_element(), integer<std::uint32_t>(operation.at("sheet")))
          .set_column_style(integer<std::uint32_t>(operation.at("column")),
                            cell_style, text_style);
      continue;
    }

    if (name == "insertRows" || name == "deleteRows") {
      const Sheet sheet = sheet_at(
          root_element(), integer<std::uint32_t>(operation.at("sheet")));
      const auto row = integer<std::uint32_t>(operation.at("row"));
      const auto count = integer<std::uint32_t>(operation.at("count"));
      name == "insertRows" ? sheet.insert_rows(row, count)
                           : sheet.delete_rows(row, count);
      continue;
    }

    if (name == "insertColumns" || name == "deleteColumns") {
      const Sheet sheet = sheet_at(
          root_element(), integer<std::uint32_t>(operation.at("sheet")));
      const auto column = integer<std::uint32_t>(operation.at("column"));
      const auto count = integer<std::uint32_t>(operation.at("count"));
      name == "insertColumns" ? sheet.insert_columns(column, count)
                              : sheet.delete_columns(column, count);
      continue;
    }

    if (name == "setText") {
      text_of(operation, "id")
          .set_content(operation.at("text").get<std::string>());
      continue;
    }

    if (name == "setTextStyle") {
      text_of(operation, "id")
          .set_style(parse_text_style(operation.at("style")));
      continue;
    }

    if (name == "setParagraphStyle") {
      paragraph_of(operation, "id")
          .set_style(parse_paragraph_style(operation.at("style")));
      continue;
    }

    if (name == "insertText") {
      const auto text = operation.at("text").get<std::string>();
      const std::int64_t address = reserve(operation);

      // `parent` appends into an element rather than naming a run to sit
      // beside
      if (operation.contains("parent")) {
        if (operation.contains("after") || operation.contains("before")) {
          throw std::invalid_argument(
              "insertText names `parent` or a run to sit beside, not both");
        }
        const Element parent = element_of(operation, "parent");
        minted.emplace(address, append_text(parent, text).identifier());
        continue;
      }

      const bool after = operation.contains("after");
      if (after == operation.contains("before")) {
        throw std::invalid_argument(
            "insertText names one of `after`, `before` and `parent`");
      }
      const Text anchor = text_of(operation, after ? "after" : "before");
      const Text created = after ? insert_text_after(anchor, text)
                                 : insert_text_before(anchor, text);
      minted.emplace(address, created.identifier());
      continue;
    }

    if (name == "removeElement") {
      remove(element_of(operation, "id"));
      continue;
    }

    if (name == "splitParagraph") {
      const std::int64_t address = reserve(operation);
      const Paragraph paragraph = paragraph_of(operation, "paragraph");
      const Element after = operation.contains("after")
                                ? element_of(operation, "after")
                                : Element();
      minted.emplace(address, split_paragraph(paragraph, after).identifier());
      continue;
    }

    if (name == "mergeParagraph") {
      merge_paragraph_with_next(paragraph_of(operation, "paragraph"));
      continue;
    }

    if (name == "insertParagraph") {
      const std::int64_t address = reserve(operation);
      const Paragraph after = paragraph_of(operation, "after");
      minted.emplace(address, insert_paragraph_after(after).identifier());
      continue;
    }

    if (name == "insertSheet") {
      std::ignore = Spreadsheet(*this).insert_sheet(
          integer<std::uint32_t>(operation.at("index")),
          operation.value("name", std::string()));
      continue;
    }

    if (name == "removeSheet") {
      remove(sheet_at(root_element(),
                      integer<std::uint32_t>(operation.at("sheet"))));
      continue;
    }

    if (name == "moveSheet") {
      Spreadsheet(*this).move_sheet(
          sheet_at(root_element(),
                   integer<std::uint32_t>(operation.at("sheet"))),
          integer<std::uint32_t>(operation.at("index")));
      continue;
    }

    if (name == "removeSlide") {
      remove(slide_of(operation, "page"));
      continue;
    }

    if (name == "moveSlide") {
      Presentation(*this).move_slide(
          slide_of(operation, "page"),
          integer<std::uint32_t>(operation.at("index")));
      continue;
    }

    if (name == "insertSlide") {
      const std::int64_t address = reserve(operation);
      const std::vector<std::int64_t> frames =
          reserve_list(operation, "frames");
      const std::vector<std::int64_t> paragraphs =
          reserve_list(operation, "paragraphs");
      std::vector<std::int64_t> all{address};
      all.insert(std::end(all), std::begin(frames), std::end(frames));
      all.insert(std::end(all), std::begin(paragraphs), std::end(paragraphs));
      check_distinct(std::move(all));
      const auto layout = integer<std::uint32_t>(operation.at("layout"));
      // the page drew the slide it expected, and a different one would leave
      // later operations naming the wrong placeholder
      const Presentation presentation(*this);
      if (const std::vector<Slide> layouts = presentation.slide_layouts();
          layout < layouts.size()) {
        std::size_t count = 0;
        for ([[maybe_unused]] const Element child :
             layouts[layout].children()) {
          ++count;
        }
        if ((operation.contains("frames") && frames.size() != count) ||
            (operation.contains("paragraphs") && paragraphs.size() != count)) {
          throw std::invalid_argument(
              "the layout holds " + std::to_string(count) +
              " placeholders, not what `frames` and `paragraphs` list");
        }
      }
      const Slide slide = presentation.insert_slide(
          integer<std::uint32_t>(operation.at("index")), layout);
      minted.emplace(address, slide.identifier());

      std::vector<Element> created;
      for (const Element child : slide.children()) {
        created.push_back(child);
      }
      for (std::size_t i = 0; i < frames.size(); ++i) {
        minted.emplace(frames[i], created[i].identifier());
      }
      for (std::size_t i = 0; i < paragraphs.size(); ++i) {
        minted.emplace(paragraphs[i],
                       internal::util::document::first_paragraph_in(created[i])
                           .identifier());
      }
      continue;
    }

    if (name == "insertTextBox") {
      const std::int64_t address = reserve(operation);
      std::optional<std::int64_t> paragraph;
      if (operation.contains("paragraph")) {
        paragraph = reserve_address(operation.at("paragraph"));
        check_distinct({address, *paragraph});
      }
      const Frame frame = insert_text_box_(
          element_of(operation, "page"), measure_of(operation, "x"),
          measure_of(operation, "y"), measure_of(operation, "width"),
          measure_of(operation, "height"));
      minted.emplace(address, frame.identifier());
      if (paragraph.has_value()) {
        minted.emplace(
            *paragraph,
            internal::util::document::first_paragraph_in(frame).identifier());
      }
      continue;
    }

    throw std::invalid_argument("unknown operation " + name);
  }
}

Element Document::root_element() const {
  return {m_impl->element_adapter(), m_impl->root_element()};
}

Element Document::element_by_id(const ElementIdentifier identifier) const {
  const internal::abstract::ElementAdapter *adapter = m_impl->element_adapter();
  if (adapter == nullptr || identifier == null_element_id) {
    return {};
  }
  try {
    // throwing is how a registry answers an id it does not hold
    static_cast<void>(adapter->element_type(identifier));
  } catch (const std::out_of_range &) {
    return {};
  }
  return {adapter, identifier};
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

/// @throws UnsupportedOperation where the engine models no such document.
template <typename Adapter>
const Adapter &required(const Adapter *const adapter) {
  if (adapter == nullptr) {
    throw UnsupportedOperation();
  }
  return *adapter;
}

} // namespace

void Document::remove(const Element &element) const {
  const ElementIdentifier identifier = check_(element);
  if (element.type() == ElementType::sheet &&
      count_children(root_element(), ElementType::sheet) == 1) {
    throw std::invalid_argument("a workbook keeps one sheet");
  }
  m_impl->element_adapter()->element_remove(identifier);
}

Element Document::restore(const ElementIdentifier identifier) const {
  return element_by_id(m_impl->element_adapter()->element_restore(identifier));
}

void Spreadsheet::move_sheet(const Sheet &sheet,
                             const std::uint32_t index) const {
  const ElementIdentifier identifier = check_(sheet);
  check_move(root_element(), sheet, ElementType::sheet, index);
  required(impl()->spreadsheet_adapter())
      .spreadsheet_move_sheet(identifier, index);
}

void Presentation::move_slide(const Slide &slide,
                              const std::uint32_t index) const {
  const ElementIdentifier identifier = check_(slide);
  check_move(root_element(), slide, ElementType::slide, index);
  required(impl()->presentation_adapter())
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
  const internal::abstract::ElementAdapter *adapter = m_impl->element_adapter();
  const ElementIdentifier anchor_id = check_(anchor);
  const internal::abstract::TextAdapter *runs =
      adapter->text_adapter(anchor_id);
  if (runs == nullptr) {
    throw std::invalid_argument("element " + std::to_string(anchor_id) +
                                " is not a text element");
  }
  const ElementIdentifier identifier =
      runs->text_insert(anchor_id, where, text);
  return {adapter, identifier, adapter->text_adapter(identifier)};
}

Text Document::append_text(const Element &parent,
                           const std::string &text) const {
  const internal::abstract::ElementAdapter *adapter = m_impl->element_adapter();
  const ElementIdentifier identifier =
      adapter->element_append_text(check_(parent), text);
  return {adapter, identifier, adapter->text_adapter(identifier)};
}

/// The adapter @p paragraph answers to, refusing an element that is not a
/// paragraph of this document.
const internal::abstract::ParagraphAdapter *
Document::paragraphs_(const Paragraph &paragraph,
                      ElementIdentifier &identifier) const {
  identifier = check_(paragraph);
  const internal::abstract::ParagraphAdapter *paragraphs =
      m_impl->element_adapter()->paragraph_adapter(identifier);
  if (paragraphs == nullptr) {
    throw std::invalid_argument("element " + std::to_string(identifier) +
                                " is not a paragraph");
  }
  return paragraphs;
}

Paragraph Document::split_paragraph(const Paragraph &paragraph,
                                    const Element &after) const {
  ElementIdentifier paragraph_id{};
  const internal::abstract::ParagraphAdapter *paragraphs =
      paragraphs_(paragraph, paragraph_id);
  // an element that does not exist splits before every child: Enter at the
  // start of the paragraph
  const ElementIdentifier after_id = after ? check_(after) : null_element_id;

  const internal::abstract::ElementAdapter *adapter = m_impl->element_adapter();
  const ElementIdentifier identifier =
      paragraphs->paragraph_split(paragraph_id, after_id);
  return {adapter, identifier, adapter->paragraph_adapter(identifier)};
}

void Document::merge_paragraph_with_next(const Paragraph &paragraph) const {
  ElementIdentifier paragraph_id{};
  paragraphs_(paragraph, paragraph_id)->paragraph_merge_next(paragraph_id);
}

Paragraph Document::unmerge_paragraph(const Paragraph &paragraph,
                                      const Element &after,
                                      const ElementIdentifier next) const {
  ElementIdentifier paragraph_id{};
  const internal::abstract::ParagraphAdapter *paragraphs =
      paragraphs_(paragraph, paragraph_id);
  const ElementIdentifier after_id = after ? check_(after) : null_element_id;
  paragraphs->paragraph_unmerge(paragraph_id, after_id, next);

  const internal::abstract::ElementAdapter *adapter = m_impl->element_adapter();
  return {adapter, next, adapter->paragraph_adapter(next)};
}

Paragraph Document::insert_paragraph_after(const Paragraph &paragraph) const {
  ElementIdentifier paragraph_id{};
  const internal::abstract::ParagraphAdapter *paragraphs =
      paragraphs_(paragraph, paragraph_id);

  const internal::abstract::ElementAdapter *adapter = m_impl->element_adapter();
  const ElementIdentifier identifier =
      paragraphs->paragraph_insert_after(paragraph_id);
  return {adapter, identifier, adapter->paragraph_adapter(identifier)};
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
    return std::ranges::find(taken, internal::util::string::to_lower(
                                        candidate)) != std::end(taken);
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
      required(impl()->spreadsheet_adapter())
          .spreadsheet_insert_sheet(index, chosen);
  const internal::abstract::ElementAdapter *adapter = impl()->element_adapter();
  return {adapter, identifier, adapter->sheet_adapter(identifier)};
}

std::vector<Slide> Presentation::slide_layouts() const {
  const internal::abstract::PresentationAdapter *slides =
      impl()->presentation_adapter();
  if (slides == nullptr) {
    return {};
  }
  const internal::abstract::ElementAdapter *adapter = impl()->element_adapter();
  std::vector<Slide> result;
  for (const ElementIdentifier identifier :
       slides->presentation_slide_layouts()) {
    result.emplace_back(adapter, identifier,
                        adapter->slide_adapter(identifier));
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
  const internal::abstract::PresentationAdapter &presentation =
      required(impl()->presentation_adapter());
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
      presentation.presentation_insert_slide(index, layout);
  const internal::abstract::ElementAdapter *adapter = impl()->element_adapter();
  return {adapter, identifier, adapter->slide_adapter(identifier)};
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
  for (const Measure *length : {&x, &y, &width, &height}) {
    if (length->unit().dimension() != Dimension::length) {
      throw std::invalid_argument("length " + length->to_string() +
                                  " has no fixed size");
    }
  }
  if (width.magnitude() <= 0 || height.magnitude() <= 0) {
    throw std::invalid_argument("a text box needs a positive size");
  }

  const ElementIdentifier page_id = check_(page);
  ElementIdentifier identifier = null_element_id;
  if (const internal::abstract::PresentationAdapter *slides =
          m_impl->presentation_adapter();
      slides != nullptr) {
    identifier =
        slides->presentation_insert_text_box(page_id, x, y, width, height);
  } else {
    identifier = required(m_impl->drawing_adapter())
                     .drawing_insert_text_box(page_id, x, y, width, height);
  }
  const internal::abstract::ElementAdapter *adapter = m_impl->element_adapter();
  return {adapter, identifier, adapter->frame_adapter(identifier)};
}

std::vector<SheetPosition>
Spreadsheet::dependents(const SheetPosition &position) const {
  return dependents(std::span(&position, 1));
}

std::vector<SheetPosition>
Spreadsheet::dependents(const std::span<const SheetPosition> positions) const {
  const internal::abstract::SpreadsheetAdapter *sheets =
      impl()->spreadsheet_adapter();
  if (sheets == nullptr) {
    return {};
  }
  return sheets->spreadsheet_edits().dependencies().dependents(
      std::vector(std::begin(positions), std::end(positions)));
}

std::vector<SheetPosition> Spreadsheet::unresolved_formulas() const {
  const internal::abstract::SpreadsheetAdapter *sheets =
      impl()->spreadsheet_adapter();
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

void Document::recalculate_edits_() const {
  if (!internal::is_edited(*m_impl)) {
    return;
  }
  // a document a recalculation cannot read saves what its edits left
  try {
    std::ignore = Spreadsheet(*this).recalculate();
  } catch (const UnsupportedOperation &) {
    return;
  }
}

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
