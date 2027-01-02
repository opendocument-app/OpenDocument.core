#include <odr/internal/common/edit_replay.hpp>

#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>
#include <odr/quantity.hpp>
#include <odr/style.hpp>

#include <odr/internal/common/list_numbering.hpp>
#include <odr/internal/crypto/crypto_util.hpp>
#include <odr/internal/util/document_util.hpp>
#include <odr/internal/util/string_util.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace odr::internal {

namespace {

bool is_list(const Element &element) {
  return element.type() == ElementType::list ||
         element.type() == ElementType::list_item;
}

/// What a merge into @p paragraph takes from: its next sibling, or past the
/// ends of the list items and lists around them, the first element of the
/// next item or of what follows the list.
Element merged_into(const Element &paragraph) {
  Element at = paragraph;
  do {
    while (!at.next_sibling()) {
      at = at.parent();
      if (!at || !is_list(at)) {
        return {};
      }
    }
    at = at.next_sibling();
    while (is_list(at) && at.first_child()) {
      at = at.first_child();
    }
  } while (is_list(at));
  return at;
}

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

/// A length with a fixed size, as `Measure` spells it (`14pt`).
Measure parse_font_size(const std::string &text) {
  const Measure size(text);
  if (!(size.magnitude() > 0) || size.unit().dimension() != Dimension::length) {
    throw std::invalid_argument("not a font size: " + text);
  }
  return size;
}

/// The @p ordinal -th sheet in document order, which is how an op names one.
Sheet sheet_at(const Element &root, const std::uint32_t ordinal) {
  std::uint32_t seen = 0;
  for (const Element child : root.children()) {
    if (child.type() == ElementType::sheet && seen++ == ordinal) {
      return child.as_sheet();
    }
  }
  throw std::invalid_argument("sheet " + std::to_string(ordinal) +
                              " not found");
}

/// The place of @p element among the children of its parent of its type.
std::uint32_t ordinal_of(const Element &element) {
  std::uint32_t result = 0;
  for (Element at = element.previous_sibling(); at;
       at = at.previous_sibling()) {
    if (at.type() == element.type()) {
      ++result;
    }
  }
  return result;
}

/// Whether @p name is a created id, `<client>:<n>` in decimal.
bool is_created_name(const std::string &name) {
  const std::size_t colon = name.find(':');
  const auto digits = [](const std::string_view part) {
    return !part.empty() && std::ranges::all_of(part, [](const char c) {
      return c >= '0' && c <= '9';
    });
  };
  return colon != std::string::npos &&
         digits(std::string_view(name).substr(0, colon)) &&
         digits(std::string_view(name).substr(colon + 1));
}

/// The byte offsets of UTF-16 offsets @p from and @p to into @p text.
std::pair<std::size_t, std::size_t> byte_range(const std::string &text,
                                               const std::uint64_t from,
                                               const std::uint64_t to) {
  const std::array<std::uint64_t, 2> indices{from, to};
  try {
    const std::vector<std::size_t> offsets =
        util::string::utf16_offsets(text, indices);
    return {offsets[0], offsets[1]};
  } catch (const std::exception &) {
    throw std::invalid_argument("offset " + std::to_string(to) +
                                " is no boundary of the run");
  }
}

/// The length of @p text in UTF-16 code units.
std::uint64_t utf16_length(const std::string &text) {
  try {
    return util::string::string_to_u16string(text).size();
  } catch (const std::exception &) {
    throw std::invalid_argument("the text to delete is no UTF-8");
  }
}

/// The keys of @p style and @p from must be the same.
void check_same_keys(const nlohmann::json &style, const nlohmann::json &from) {
  if (!style.is_object() || !from.is_object() || style.size() != from.size()) {
    throw std::invalid_argument("`from` states other keys than `style`");
  }
  for (const auto &[key, value] : style.items()) {
    if (!from.contains(key)) {
      throw std::invalid_argument("`from` does not state " + key);
    }
  }
}

/// One envelope, applied op by op.
class Replay final {
public:
  Replay(const Document &document, abstract::CreatedNames &created,
         EditReplay::MergedLists &merged_lists)
      : m_document{&document}, m_created{&created},
        m_merged_lists{&merged_lists} {}

  /// Applies @p op, and answers its inverse, or nothing for an op that has
  /// none.
  std::optional<nlohmann::json> apply(const nlohmann::json &op) {
    const auto name = op.at("op").get<std::string>();
    if (name == "setText") {
      return set_text(op);
    }
    if (name == "insertText") {
      return insert_text(op);
    }
    if (name == "deleteText") {
      return delete_text(op);
    }
    if (name == "insertRun") {
      return insert_run(op);
    }
    if (name == "insertLineBreak") {
      return insert_line_break(op);
    }
    if (name == "removeElement") {
      return remove_element(op);
    }
    if (name == "restoreElement") {
      return restore_element(op);
    }
    if (name == "splitParagraph") {
      return split_paragraph(op);
    }
    if (name == "mergeParagraph") {
      return merge_paragraph(op);
    }
    if (name == "insertParagraph") {
      return insert_paragraph(op);
    }
    if (name == "setTextStyle") {
      return set_text_style(op);
    }
    if (name == "setFrameBox") {
      return set_frame_box(op);
    }
    if (name == "setParagraphStyle") {
      return set_paragraph_style(op);
    }
    if (name == "setParagraphList") {
      return set_paragraph_list(op);
    }
    if (name == "setListStart") {
      return set_list_start(op);
    }
    if (name == "setListLabel") {
      return set_list_label(op);
    }
    if (name == "setCell") {
      return set_cell(op);
    }
    if (name == "setCellStyle" || name == "setRowStyle" ||
        name == "setColumnStyle") {
      return set_sheet_style(op, name);
    }
    if (name == "insertRows" || name == "deleteRows" ||
        name == "insertColumns" || name == "deleteColumns") {
      return move_cells(op, name);
    }
    if (name == "insertSheet") {
      return insert_sheet(op);
    }
    if (name == "removeSheet") {
      return remove_sheet(op);
    }
    if (name == "moveSheet") {
      return move_sheet(op);
    }
    if (name == "insertSlide") {
      return insert_slide(op);
    }
    if (name == "removeSlide") {
      return remove_slide(op);
    }
    if (name == "moveSlide") {
      return move_slide(op);
    }
    if (name == "insertTextBox") {
      return insert_text_box(op);
    }
    if (name == "insertStroke") {
      return insert_stroke(op);
    }
    if (name == "insertImage") {
      return insert_image(op);
    }
    if (name == "insertTable") {
      return insert_table(op);
    }
    if (name == "insertAnnotation") {
      return insert_annotation(op);
    }
    throw std::invalid_argument("unknown operation " + name);
  }

  /// The ids this envelope created, in the order it created them.
  [[nodiscard]] const std::vector<std::string> &created() const {
    return m_names;
  }

  /// Forgets the ids this envelope created, which a rollback took back.
  void forget_created() const {
    for (const std::string &name : m_names) {
      m_created->erase(name);
    }
  }

private:
  const Document *m_document{nullptr};
  abstract::CreatedNames *m_created{nullptr};
  EditReplay::MergedLists *m_merged_lists{nullptr};
  std::vector<std::string> m_names;

  /// The id @p value names: a number the page wrote, or a created id.
  [[nodiscard]] ElementIdentifier id_of(const nlohmann::json &value) const {
    if (value.is_string()) {
      const auto name = value.get<std::string>();
      const auto entry = m_created->find(name);
      if (entry == std::end(*m_created)) {
        throw std::invalid_argument("element " + name +
                                    " has not been created");
      }
      return entry->second;
    }
    return integer<ElementIdentifier>(value);
  }

  /// The element @p field names, checked to be one this document holds.
  [[nodiscard]] Element element_of(const nlohmann::json &op,
                                   const char *field) const {
    const nlohmann::json &address = op.at(field);
    const Element element = m_document->element_by_id(id_of(address));
    if (!element) {
      throw std::invalid_argument("element " + address.dump() + " not found");
    }
    return element;
  }

  /// The element @p field names, converted with @p as; throws unless it is
  /// @p noun.
  template <typename Handle>
  [[nodiscard]] Handle handle_of(const nlohmann::json &op, const char *field,
                                 Handle (Element::*as)() const,
                                 const char *noun) const {
    const Element element = element_of(op, field);
    const Handle handle = (element.*as)();
    if (!handle) {
      throw std::invalid_argument("element " +
                                  std::to_string(element.identifier()) +
                                  " is not " + noun);
    }
    return handle;
  }

  [[nodiscard]] Text text_of(const nlohmann::json &op,
                             const char *field) const {
    return handle_of(op, field, &Element::as_text, "a text element");
  }

  [[nodiscard]] Paragraph paragraph_of(const nlohmann::json &op,
                                       const char *field) const {
    return handle_of(op, field, &Element::as_paragraph, "a paragraph");
  }

  [[nodiscard]] Slide slide_of(const nlohmann::json &op,
                               const char *field) const {
    return handle_of(op, field, &Element::as_slide, "a slide");
  }

  [[nodiscard]] Sheet sheet_of(const nlohmann::json &op) const {
    return sheet_at(m_document->root_element(),
                    integer<std::uint32_t>(op.at("sheet")));
  }

  /// The created id @p value states, checked to be new.
  [[nodiscard]] std::string reserve_name(const nlohmann::json &value) const {
    if (!value.is_string() || !is_created_name(value.get<std::string>())) {
      throw std::invalid_argument("a created element needs an id "
                                  "`<client>:<n>`, not " +
                                  value.dump());
    }
    auto name = value.get<std::string>();
    if (m_created->contains(name)) {
      throw std::invalid_argument("element " + name +
                                  " has been created twice");
    }
    return name;
  }

  void mint(const std::string &name, const ElementIdentifier id) {
    m_created->emplace(name, id);
    m_names.push_back(name);
  }

  /// The created ids @p field lists, each checked to be new; empty where
  /// the op leaves it out.
  [[nodiscard]] std::vector<std::string> reserve_list(const nlohmann::json &op,
                                                      const char *field) const {
    std::vector<std::string> result;
    if (!op.contains(field)) {
      return result;
    }
    const nlohmann::json &list = op.at(field);
    if (!list.is_array()) {
      throw std::invalid_argument(std::string("`") + field +
                                  "` must be an array");
    }
    result.reserve(list.size());
    for (const nlohmann::json &value : list) {
      result.push_back(reserve_name(value));
    }
    return result;
  }

  /// Refuses an op that creates two elements under one id.
  static void check_distinct(std::vector<std::string> names) {
    std::ranges::sort(names);
    if (const auto twice = std::ranges::adjacent_find(names);
        twice != std::end(names)) {
      throw std::invalid_argument("element " + *twice +
                                  " has been created twice");
    }
  }

  nlohmann::json set_text(const nlohmann::json &op) const {
    const Text text = text_of(op, "id");
    const auto from = op.at("from").get<std::string>();
    const auto to = op.at("text").get<std::string>();
    if (const std::string content = text.content(); content != from) {
      throw std::invalid_argument("run " + std::to_string(text.identifier()) +
                                  " does not hold the text `from` states");
    }
    text.set_content(to);
    return {{"op", "setText"},
            {"id", text.identifier()},
            {"from", to},
            {"text", from}};
  }

  nlohmann::json insert_text(const nlohmann::json &op) const {
    const Text text = text_of(op, "id");
    const auto offset = integer<std::uint64_t>(op.at("offset"));
    const auto inserted = op.at("text").get<std::string>();
    std::string content = text.content();
    const auto [at, unused] = byte_range(content, offset, offset);
    content.insert(at, inserted);
    text.set_content(content);
    return {{"op", "deleteText"},
            {"id", text.identifier()},
            {"offset", offset},
            {"text", inserted}};
  }

  nlohmann::json delete_text(const nlohmann::json &op) const {
    const Text text = text_of(op, "id");
    const auto offset = integer<std::uint64_t>(op.at("offset"));
    const auto deleted = op.at("text").get<std::string>();
    std::string content = text.content();
    const auto [from, to] =
        byte_range(content, offset, offset + utf16_length(deleted));
    if (content.compare(from, to - from, deleted) != 0) {
      throw std::invalid_argument("run " + std::to_string(text.identifier()) +
                                  " does not hold the text to delete");
    }
    content.erase(from, to - from);
    text.set_content(content);
    return {{"op", "insertText"},
            {"id", text.identifier()},
            {"offset", offset},
            {"text", deleted}};
  }

  /// Where an inserted element goes: last in `parent`, or beside the run
  /// `after` or `before` names.
  struct Anchor {
    Element parent;
    Text run;
    Placement where{Placement::after};
  };

  [[nodiscard]] Anchor anchor_of(const nlohmann::json &op) const {
    const auto name = op.at("op").get<std::string>();
    if (op.contains("parent")) {
      if (op.contains("after") || op.contains("before")) {
        throw std::invalid_argument(
            name + " names `parent` or a run to sit beside, not both");
      }
      return {.parent = element_of(op, "parent"), .run = {}};
    }
    const bool after = op.contains("after");
    if (after == op.contains("before")) {
      throw std::invalid_argument(
          name + " names one of `after`, `before` and `parent`");
    }
    return {.parent = {},
            .run = text_of(op, after ? "after" : "before"),
            .where = after ? Placement::after : Placement::before};
  }

  nlohmann::json insert_run(const nlohmann::json &op) {
    const auto text = op.at("text").get<std::string>();
    const std::string name = reserve_name(op.at("id"));
    const Anchor anchor = anchor_of(op);
    const Text created = anchor.parent
                             ? m_document->append_text(anchor.parent, text)
                         : anchor.where == Placement::after
                             ? m_document->insert_text_after(anchor.run, text)
                             : m_document->insert_text_before(anchor.run, text);
    mint(name, created.identifier());
    return {{"op", "removeElement"}, {"id", created.identifier()}};
  }

  nlohmann::json insert_line_break(const nlohmann::json &op) {
    const std::string name = reserve_name(op.at("id"));
    const Anchor anchor = anchor_of(op);
    const LineBreak created =
        anchor.parent
            ? m_document->append_line_break(anchor.parent.as_paragraph())
        : anchor.where == Placement::after
            ? m_document->insert_line_break_after(anchor.run)
            : m_document->insert_line_break_before(anchor.run);
    mint(name, created.identifier());
    return {{"op", "removeElement"}, {"id", created.identifier()}};
  }

  nlohmann::json remove_element(const nlohmann::json &op) const {
    const Element element = element_of(op, "id");
    m_document->remove(element);
    return {{"op", "restoreElement"}, {"id", element.identifier()}};
  }

  nlohmann::json restore_element(const nlohmann::json &op) const {
    const Element restored = m_document->restore(id_of(op.at("id")));
    return {{"op", "removeElement"}, {"id", restored.identifier()}};
  }

  nlohmann::json split_paragraph(const nlohmann::json &op) {
    const Paragraph paragraph = paragraph_of(op, "paragraph");
    const Element after =
        op.contains("after") ? element_of(op, "after") : Element();
    const nlohmann::json &id = op.at("id");
    ElementIdentifier next_id = null_element_id;
    // an id that names a paragraph already, a page's own or one created
    // before, brings back the one a merge removed: a redo, not a new one
    if (id.is_string() && !m_created->contains(id.get<std::string>())) {
      const std::string name = reserve_name(id);
      next_id = m_document->split_paragraph(paragraph, after).identifier();
      mint(name, next_id);
    } else {
      const Paragraph next =
          m_document->unmerge_paragraph(paragraph, after, id_of(id));
      next_id = next.identifier();
      // one whose place was gone is not back in its list yet
      if (const auto entry = m_merged_lists->find(next_id);
          entry != std::end(*m_merged_lists)) {
        const nlohmann::json list = entry->second.has_value()
                                        ? *entry->second
                                        : paragraph_list_json(paragraph);
        if (list != paragraph_list_json(next)) {
          set_list(next, parse_paragraph_list(list));
        }
      }
    }
    return {{"op", "mergeParagraph"},
            {"paragraph", paragraph.identifier()},
            {"next", next_id}};
  }

  nlohmann::json merge_paragraph(const nlohmann::json &op) const {
    const Paragraph paragraph = paragraph_of(op, "paragraph");
    const Element next = element_of(op, "next");
    if (merged_into(paragraph) != next) {
      throw std::invalid_argument("element " +
                                  std::to_string(next.identifier()) +
                                  " does not follow the paragraph");
    }
    Element last;
    for (const Element child : paragraph.children()) {
      last = child;
    }
    const nlohmann::json into_list = paragraph_list_json(paragraph);
    nlohmann::json list;
    if (const Paragraph removed = next.as_paragraph()) {
      list = paragraph_list_json(removed);
    }
    m_document->merge_paragraph_with_next(paragraph);
    m_merged_lists->insert_or_assign(
        next.identifier(),
        into_list == list ? std::nullopt : std::optional(std::move(list)));
    nlohmann::json inverse = {{"op", "splitParagraph"},
                              {"paragraph", paragraph.identifier()},
                              {"id", next.identifier()}};
    if (last) {
      inverse["after"] = last.identifier();
    }
    return inverse;
  }

  nlohmann::json insert_paragraph(const nlohmann::json &op) {
    const std::string name = reserve_name(op.at("id"));
    const Paragraph created =
        m_document->insert_paragraph_after(paragraph_of(op, "after"));
    mint(name, created.identifier());
    return {{"op", "removeElement"}, {"id", created.identifier()}};
  }

  nlohmann::json set_text_style(const nlohmann::json &op) const {
    const Text text = text_of(op, "id");
    check_same_keys(op.at("style"), op.at("from"));
    std::ignore = parse_text_style(op.at("from"));
    text.set_style(parse_text_style(op.at("style")));
    return {{"op", "setTextStyle"},
            {"id", text.identifier()},
            {"from", op.at("style")},
            {"style", op.at("from")}};
  }

  nlohmann::json set_paragraph_style(const nlohmann::json &op) const {
    const Paragraph paragraph = paragraph_of(op, "id");
    check_same_keys(op.at("style"), op.at("from"));
    std::ignore = parse_paragraph_style(op.at("from"));
    nlohmann::json before = op.at("from");
    if (before.contains("firstLine")) {
      // what no style shows `from` may not know
      if (const std::optional<Measure> indent =
              m_document->impl()
                  ->element_view()
                  ->paragraph_view(paragraph.identifier())
                  ->paragraph_unshown_first_line(paragraph.identifier());
          indent.has_value()) {
        before["firstLine"] = indent->to_string();
      }
    }
    internal::set_paragraph_style(paragraph, op.at("style"));
    return {{"op", "setParagraphStyle"},
            {"id", paragraph.identifier()},
            {"from", op.at("style")},
            {"style", std::move(before)}};
  }

  /// `box` and `from` hold `x` with `y` and `width` with `height`, lengths
  /// in a fixed unit.
  nlohmann::json set_frame_box(const nlohmann::json &op) const {
    const Element element = element_of(op, "id");
    if (element.type() != ElementType::frame) {
      throw std::invalid_argument("setFrameBox names no frame");
    }
    const nlohmann::json &box = op.at("box");
    check_same_keys(box, op.at("from"));
    const auto pair = [&](const char *first, const char *second) {
      if (box.contains(first) != box.contains(second)) {
        throw std::invalid_argument(std::string("setFrameBox has ") + first +
                                    " without " + second);
      }
      return box.contains(first)
                 ? std::optional(
                       std::pair{Measure(box.at(first).get<std::string>()),
                                 Measure(box.at(second).get<std::string>())})
                 : std::nullopt;
    };
    const auto position = pair("x", "y");
    const auto size = pair("width", "height");
    if (box.size() != (position ? 2U : 0U) + (size ? 2U : 0U) ||
        (!position && !size)) {
      throw std::invalid_argument("setFrameBox states no box");
    }
    const Frame frame = element.as_frame();
    // a move refuses where a resize would not, so it goes first; a size the
    // resize would refuse refuses before the move is written
    if (size) {
      util::document::check_fixed_lengths({size->first, size->second});
      if (size->first.magnitude() <= 0 || size->second.magnitude() <= 0) {
        throw std::invalid_argument("setFrameBox needs a positive size");
      }
    }
    if (position) {
      frame.move_to(position->first, position->second);
    }
    if (size) {
      frame.resize(size->first, size->second);
    }
    return {{"op", "setFrameBox"},
            {"id", frame.identifier()},
            {"from", box},
            {"box", op.at("from")}};
  }

  static void set_list(const Paragraph &paragraph,
                       const std::optional<ParagraphList> &list) {
    if (list.has_value()) {
      paragraph.set_list(*list);
    } else {
      paragraph.remove_list();
    }
  }

  /// The inverse states what the document resolved, a style the op left out
  /// among it, so that it takes back exactly this.
  nlohmann::json set_paragraph_list(const nlohmann::json &op) const {
    const Paragraph paragraph = paragraph_of(op, "id");
    std::ignore = parse_paragraph_list(op.at("from"));
    const nlohmann::json before = paragraph_list_json(paragraph);
    set_list(paragraph, parse_paragraph_list(op.at("list")));
    return {{"op", "setParagraphList"},
            {"id", paragraph.identifier()},
            {"from", paragraph_list_json(paragraph)},
            {"list", before}};
  }

  std::optional<nlohmann::json> set_list_start(const nlohmann::json &op) const {
    const Paragraph paragraph = paragraph_of(op, "id");
    std::ignore = list_start_of(op.at("from"));
    const std::optional<std::uint32_t> before = paragraph.list_start();
    const ListItem item = paragraph.parent().as_list_item();
    const bool first = item.parent().first_child() == item;
    paragraph.set_list_start(list_start_of(op.at("start")));
    const std::optional<std::uint32_t> after = paragraph.list_start();
    // a first item that counts on now continues another list, whose style it
    // took and which it may have joined; no op splits that off again
    if (first && before.has_value() && !after.has_value()) {
      return std::nullopt;
    }
    return nlohmann::json{{"op", "setListStart"},
                          {"id", paragraph.identifier()},
                          {"from", list_start_json(after)},
                          {"start", list_start_json(before)}};
  }

  /// The inverse states the label the document had, as it read it.
  nlohmann::json set_list_label(const nlohmann::json &op) const {
    const Paragraph paragraph = paragraph_of(op, "id");
    std::ignore = parse_list_label(op.at("from"));
    const nlohmann::json before = list_label_json(paragraph.list_label());
    paragraph.set_list_label(parse_list_label(op.at("label")));
    return {{"op", "setListLabel"},
            {"id", paragraph.identifier()},
            {"from", list_label_json(paragraph.list_label())},
            {"label", before}};
  }

  static std::optional<std::uint32_t>
  list_start_of(const nlohmann::json &json) {
    if (json.is_null()) {
      return std::nullopt;
    }
    return integer<std::uint32_t>(json);
  }

  static nlohmann::json
  list_start_json(const std::optional<std::uint32_t> start) {
    return start.has_value() ? nlohmann::json(*start) : nlohmann::json();
  }

  nlohmann::json set_cell(const nlohmann::json &op) const {
    std::ignore = parse_cell_value(op.at("from"));
    sheet_of(op).set_cell(integer<std::uint32_t>(op.at("column")),
                          integer<std::uint32_t>(op.at("row")),
                          parse_cell_value(op.at("value")));
    nlohmann::json inverse = op;
    inverse["from"] = op.at("value");
    inverse["value"] = op.at("from");
    return inverse;
  }

  nlohmann::json set_sheet_style(const nlohmann::json &op,
                                 const std::string &name) const {
    check_same_keys(op.at("style"), op.at("from"));
    std::ignore = parse_cell_style(op.at("from"));
    const auto [cell_style, text_style] = parse_cell_style(op.at("style"));
    const Sheet sheet = sheet_of(op);
    if (name == "setCellStyle") {
      sheet.set_cell_style(integer<std::uint32_t>(op.at("column")),
                           integer<std::uint32_t>(op.at("row")), cell_style,
                           text_style);
    } else if (name == "setRowStyle") {
      sheet.set_row_style(integer<std::uint32_t>(op.at("row")), cell_style,
                          text_style);
    } else {
      sheet.set_column_style(integer<std::uint32_t>(op.at("column")),
                             cell_style, text_style);
    }
    nlohmann::json inverse = op;
    inverse["from"] = op.at("style");
    inverse["style"] = op.at("from");
    return inverse;
  }

  std::optional<nlohmann::json> move_cells(const nlohmann::json &op,
                                           const std::string &name) {
    const bool rows = name.ends_with("Rows");
    const char *axis = rows ? "row" : "column";
    const auto at = integer<std::uint32_t>(op.at(axis));
    const auto count = integer<std::uint32_t>(op.at("count"));
    if (op.contains("id")) {
      move_text_table_cells(op, name, at, count);
    } else {
      move_table_cells(sheet_of(op), name, at, count);
    }
    if (name.starts_with("delete")) {
      return std::nullopt;
    }
    const char *table = op.contains("id") ? "id" : "sheet";
    return nlohmann::json{{"op", rows ? "deleteRows" : "deleteColumns"},
                          {table, op.at(table)},
                          {axis, at},
                          {"count", count}};
  }

  /// A row or column op on a text table; `paragraphs` names the paragraph
  /// of each cell an insert makes, row by row.
  void move_text_table_cells(const nlohmann::json &op, const std::string &name,
                             const std::uint32_t at,
                             const std::uint32_t count) {
    const Table table = handle_of(op, "id", &Element::as_table, "a table");
    const std::vector<std::string> paragraphs = reserve_list(op, "paragraphs");
    check_distinct(paragraphs);
    std::unordered_set<ElementIdentifier> before;
    for (const Element paragraph : cell_paragraphs(table)) {
      before.insert(paragraph.identifier());
    }
    move_table_cells(table, name, at, count);
    if (name.starts_with("delete")) {
      return;
    }

    const bool rows = name == "insertRows";
    std::vector<Element> made;
    for (const Element paragraph : cell_paragraphs(table)) {
      if (!before.contains(paragraph.identifier())) {
        made.push_back(paragraph);
      }
    }
    if (!op.contains("paragraphs")) {
      return;
    }
    if (made.size() != paragraphs.size()) {
      move_table_cells(table, rows ? "deleteRows" : "deleteColumns", at, count);
      throw std::invalid_argument("`paragraphs` names one per new cell");
    }
    for (std::size_t i = 0; i < made.size(); ++i) {
      mint(paragraphs[i], made[i].identifier());
    }
  }

  /// The first paragraph of each cell of @p table not covered, row by row.
  static std::vector<Element> cell_paragraphs(const Table &table) {
    std::vector<Element> result;
    for (const Element row : table.rows()) {
      for (const Element cell : row.children()) {
        if (!cell.as_table_cell().is_covered()) {
          result.push_back(util::document::first_paragraph_in(cell));
        }
      }
    }
    return result;
  }

  /// A sheet or a text table: their edits share names and arguments.
  static void move_table_cells(const auto &table, const std::string &name,
                               const std::uint32_t at,
                               const std::uint32_t count) {
    if (name == "insertRows") {
      table.insert_rows(at, count);
    } else if (name == "deleteRows") {
      table.delete_rows(at, count);
    } else if (name == "insertColumns") {
      table.insert_columns(at, count);
    } else {
      table.delete_columns(at, count);
    }
  }

  nlohmann::json insert_sheet(const nlohmann::json &op) const {
    const auto index = integer<std::uint32_t>(op.at("index"));
    std::ignore = m_document->as_spreadsheet().insert_sheet(
        index, op.value("name", std::string()));
    return {{"op", "removeSheet"}, {"sheet", index}};
  }

  nlohmann::json remove_sheet(const nlohmann::json &op) const {
    const Sheet sheet = sheet_of(op);
    m_document->remove(sheet);
    return nlohmann::json{{"op", "restoreElement"}, {"id", sheet.identifier()}};
  }

  nlohmann::json move_sheet(const nlohmann::json &op) const {
    const auto index = integer<std::uint32_t>(op.at("index"));
    m_document->as_spreadsheet().move_sheet(sheet_of(op), index);
    return {{"op", "moveSheet"}, {"sheet", index}, {"index", op.at("sheet")}};
  }

  nlohmann::json insert_slide(const nlohmann::json &op) {
    const std::string name = reserve_name(op.at("id"));
    const std::vector<std::string> frames = reserve_list(op, "frames");
    const std::vector<std::string> paragraphs = reserve_list(op, "paragraphs");
    std::vector<std::string> names{name};
    names.insert(std::end(names), std::begin(frames), std::end(frames));
    names.insert(std::end(names), std::begin(paragraphs), std::end(paragraphs));
    check_distinct(std::move(names));

    const auto layout = integer<std::uint32_t>(op.at("layout"));
    // the page drew the slide it expected, and a different one would leave
    // later operations naming the wrong placeholder
    const Presentation presentation = m_document->as_presentation();
    if (const std::vector<Slide> layouts = presentation.slide_layouts();
        layout < layouts.size()) {
      std::size_t count = 0;
      for ([[maybe_unused]] const Element child : layouts[layout].children()) {
        ++count;
      }
      if ((op.contains("frames") && frames.size() != count) ||
          (op.contains("paragraphs") && paragraphs.size() != count)) {
        throw std::invalid_argument(
            "the layout holds " + std::to_string(count) +
            " placeholders, not what `frames` and `paragraphs` list");
      }
    }
    const Slide slide = presentation.insert_slide(
        integer<std::uint32_t>(op.at("index")), layout);
    mint(name, slide.identifier());

    std::vector<Element> placeholders;
    for (const Element child : slide.children()) {
      placeholders.push_back(child);
    }
    for (std::size_t i = 0; i < frames.size(); ++i) {
      mint(frames[i], placeholders[i].identifier());
    }
    for (std::size_t i = 0; i < paragraphs.size(); ++i) {
      mint(paragraphs[i],
           util::document::first_paragraph_in(placeholders[i]).identifier());
    }
    return {{"op", "removeSlide"}, {"page", slide.identifier()}};
  }

  nlohmann::json remove_slide(const nlohmann::json &op) const {
    const Slide slide = slide_of(op, "page");
    m_document->remove(slide);
    return nlohmann::json{{"op", "restoreElement"}, {"id", slide.identifier()}};
  }

  nlohmann::json move_slide(const nlohmann::json &op) const {
    const Slide slide = slide_of(op, "page");
    const std::uint32_t from = ordinal_of(slide);
    if (integer<std::uint32_t>(op.at("from")) != from) {
      throw std::invalid_argument(
          "slide " + std::to_string(slide.identifier()) + " is not at `from`");
    }
    const auto index = integer<std::uint32_t>(op.at("index"));
    m_document->as_presentation().move_slide(slide, index);
    return {{"op", "moveSlide"},
            {"page", slide.identifier()},
            {"from", index},
            {"index", from}};
  }

  nlohmann::json insert_text_box(const nlohmann::json &op) {
    const std::string name = reserve_name(op.at("id"));
    std::optional<std::string> paragraph;
    if (op.contains("paragraph")) {
      paragraph = reserve_name(op.at("paragraph"));
      check_distinct({name, *paragraph});
    }
    const auto measure = [&](const char *field) {
      return Measure(op.at(field).get<std::string>());
    };
    const Element page = element_of(op, "page");
    const Frame frame =
        m_document->document_type() == DocumentType::presentation
            ? m_document->as_presentation().insert_text_box(
                  page, measure("x"), measure("y"), measure("width"),
                  measure("height"))
            : m_document->as_drawing().insert_text_box(
                  page, measure("x"), measure("y"), measure("width"),
                  measure("height"));
    mint(name, frame.identifier());
    if (paragraph.has_value()) {
      mint(*paragraph, util::document::first_paragraph_in(frame).identifier());
    }
    return {{"op", "removeElement"}, {"id", frame.identifier()}};
  }

  nlohmann::json insert_stroke(const nlohmann::json &op) {
    const std::string name = reserve_name(op.at("id"));
    const auto points = op.at("points").get<std::vector<double>>();
    const Color color = parse_color(op.at("color"));
    const Measure width(op.at("width").get<std::string>());
    const auto insert = [&] {
      if (op.contains("sheet")) {
        return m_document->as_spreadsheet().insert_stroke(sheet_of(op), points,
                                                          color, width);
      }
      if (op.contains("paragraph")) {
        return m_document->insert_stroke(
            element_of(op, "paragraph").as_paragraph(), points, color, width);
      }
      const Element page = element_of(op, "page");
      return m_document->document_type() == DocumentType::presentation
                 ? m_document->as_presentation().insert_stroke(page, points,
                                                               color, width)
                 : m_document->as_drawing().insert_stroke(page, points, color,
                                                          width);
    };
    const Frame frame = insert();
    mint(name, frame.identifier());
    return {{"op", "removeElement"}, {"id", frame.identifier()}};
  }

  /// A picture beside a run or last in a paragraph, as `insertLineBreak`
  /// places one, or on the `page` at `x` and `y`.
  nlohmann::json insert_image(const nlohmann::json &op) {
    const std::string name = reserve_name(op.at("id"));
    const auto &encoded = op.at("data").get_ref<const std::string &>();
    if (encoded.size() > max_image_base64) {
      throw std::invalid_argument("a picture takes at most 10 MiB");
    }
    const std::string data = crypto::util::base64_decode(encoded);
    const auto type = op.at("type").get<std::string>();
    const auto measure = [&](const char *field) {
      return Measure(op.at(field).get<std::string>());
    };
    Frame frame;
    if (op.contains("page")) {
      const Element page = element_of(op, "page");
      frame = m_document->document_type() == DocumentType::presentation
                  ? m_document->as_presentation().insert_image(
                        page, measure("x"), measure("y"), measure("width"),
                        measure("height"), data, type)
                  : m_document->as_drawing().insert_image(
                        page, measure("x"), measure("y"), measure("width"),
                        measure("height"), data, type);
    } else {
      const Anchor anchor = anchor_of(op);
      frame =
          anchor.parent ? m_document->append_image(anchor.parent.as_paragraph(),
                                                   data, type, measure("width"),
                                                   measure("height"))
          : anchor.where == Placement::after
              ? m_document->insert_image_after(
                    anchor.run, data, type, measure("width"), measure("height"))
              : m_document->insert_image_before(anchor.run, data, type,
                                                measure("width"),
                                                measure("height"));
    }
    mint(name, frame.identifier());
    return {{"op", "removeElement"}, {"id", frame.identifier()}};
  }

  /// A comment placed as `insertImage` places a picture; `paragraph` and
  /// `run`, where given, name its one paragraph and the run of its text.
  nlohmann::json insert_annotation(const nlohmann::json &op) {
    const auto field = [&](const char *key) {
      return op.value(key, std::string());
    };
    std::vector<std::string> names{reserve_name(op.at("id"))};
    std::optional<std::string> paragraph;
    if (op.contains("paragraph")) {
      paragraph = reserve_name(op.at("paragraph"));
      names.push_back(*paragraph);
    }
    std::optional<std::string> run;
    if (op.contains("run")) {
      if (field("text").empty()) {
        throw std::invalid_argument("a comment without text has no run");
      }
      run = reserve_name(op.at("run"));
      names.push_back(*run);
    }
    const std::string name = names.front();
    check_distinct(std::move(names));
    const Anchor anchor = anchor_of(op);
    const Annotation annotation =
        anchor.parent
            ? m_document->append_annotation(anchor.parent.as_paragraph(),
                                            field("author"), field("date"),
                                            field("text"))
        : anchor.where == Placement::after
            ? m_document->insert_annotation_after(anchor.run, field("author"),
                                                  field("date"), field("text"))
            : m_document->insert_annotation_before(
                  anchor.run, field("author"), field("date"), field("text"));
    mint(name, annotation.identifier());
    if (paragraph.has_value()) {
      mint(*paragraph,
           util::document::first_paragraph_in(annotation).identifier());
    }
    if (run.has_value()) {
      mint(*run, util::document::first_of_type_in(annotation, ElementType::text)
                     .identifier());
    }
    return {{"op", "removeElement"}, {"id", annotation.identifier()}};
  }

  /// A table before the paragraph `before`; `paragraphs`, where given, names
  /// the one paragraph of each cell, row by row.
  nlohmann::json insert_table(const nlohmann::json &op) {
    const std::string name = reserve_name(op.at("id"));
    const std::vector<std::string> paragraphs = reserve_list(op, "paragraphs");
    std::vector<std::string> names{name};
    names.insert(std::end(names), std::begin(paragraphs), std::end(paragraphs));
    check_distinct(std::move(names));
    const auto rows = integer<std::uint32_t>(op.at("rows"));
    const auto columns = integer<std::uint32_t>(op.at("columns"));
    if (op.contains("paragraphs") &&
        paragraphs.size() != std::size_t{rows} * columns) {
      throw std::invalid_argument("`paragraphs` names one per cell");
    }

    const Table table = m_document->insert_table_before(
        paragraph_of(op, "before"), rows, columns);
    mint(name, table.identifier());
    std::size_t at = 0;
    for (const Element row : table.rows()) {
      for (const Element cell : row.children()) {
        if (at < paragraphs.size()) {
          mint(paragraphs[at++],
               util::document::first_paragraph_in(cell).identifier());
        }
      }
    }
    return {{"op", "removeElement"}, {"id", table.identifier()}};
  }

  /// 10 MiB, base64-encoded
  static constexpr std::size_t max_image_base64 =
      std::size_t{10} * 1024 * 1024 / 3 * 4;
};

/// Numbers what is under @p element in the order of the document.
void number_elements(const Element &element,
                     std::unordered_map<ElementIdentifier, std::size_t> &out) {
  for (const Element child : element.children()) {
    out.emplace(child.identifier(), out.size());
    number_elements(child, out);
  }
}

/// @p inverses, one per op, in the order that takes the ops back: last first,
/// but list changes side by side in the order of @p document, as an item goes
/// in below the one before it.
std::vector<nlohmann::json> taking_back(std::vector<nlohmann::json> inverses,
                                        const Document &document) {
  std::unordered_map<ElementIdentifier, std::size_t> order;
  std::ranges::reverse(inverses);
  for (auto begin = std::begin(inverses); begin != std::end(inverses);) {
    auto end = begin;
    while (end != std::end(inverses) && end->at("op") == "setParagraphList" &&
           std::none_of(begin, end, [&](const nlohmann::json &op) {
             return op.at("id") == end->at("id");
           })) {
      ++end;
    }
    std::reverse(begin, end);
    if (end - begin > 1) {
      if (order.empty()) {
        number_elements(document.root_element(), order);
      }
      // one removed since has no place, and stays ahead of the others
      std::ranges::stable_sort(begin, end, {}, [&](const nlohmann::json &op) {
        const auto entry = order.find(op.at("id").get<ElementIdentifier>());
        return entry != std::end(order) ? entry->second : 0;
      });
    }
    begin = end == begin ? std::next(begin) : end;
  }
  return inverses;
}

nlohmann::json list_level_json(const ListLevel &level) {
  return {{"format", list_number_format_name(level.format())},
          {"label", level.label()},
          {"start", level.start()}};
}

} // namespace

namespace {

void check_envelope(const nlohmann::json &envelope) {
  if (!envelope.is_object() ||
      envelope.value("version", nlohmann::json{}) != 3) {
    throw std::invalid_argument("unsupported edit version");
  }
  if (!envelope.contains("ops") || !envelope.at("ops").is_array()) {
    throw std::invalid_argument("edit operations must be an array");
  }
}

/// Whether the ops after @p name mean the same without it: it sets something
/// in place, where any other moves or names what they edit.
bool stands_alone(const std::string_view name) {
  return name.starts_with("set") && name != "setText";
}

} // namespace

EditReplay::EditReplay(Document document,
                       std::shared_ptr<abstract::CreatedNames> created)
    : m_document{std::move(document)}, m_created{std::move(created)} {}

nlohmann::json EditReplay::apply(const nlohmann::json &envelope) {
  check_envelope(envelope);

  Replay replay(m_document, *m_created, m_merged_lists);
  std::vector<nlohmann::json> inverses;
  bool irreversible = false;
  try {
    for (const nlohmann::json &op : envelope.at("ops")) {
      std::optional<nlohmann::json> inverse;
      try {
        inverse = replay.apply(op);
      } catch (const nlohmann::json::exception &error) {
        // a field missing or of the wrong kind is a refused op like any other
        throw std::invalid_argument(error.what());
      } catch (const std::out_of_range &error) {
        throw std::invalid_argument(error.what());
      }
      if (inverse.has_value()) {
        inverses.push_back(*std::move(inverse));
      } else {
        irreversible = true;
        inverses.clear();
      }
    }
  } catch (const std::exception &error) {
    // a failed take-back, or an op without an inverse, leaves the document
    // changed
    Replay rollback(m_document, *m_created, m_merged_lists);
    bool restored = !irreversible;
    for (const nlohmann::json &inverse :
         taking_back(std::move(inverses), m_document)) {
      try {
        std::ignore = rollback.apply(inverse);
      } catch (const std::exception &) {
        restored = false;
        break;
      }
    }
    if (!restored) {
      // what stayed keeps its names, so a later envelope can still reach it
      throw EditRollbackFailed(std::string(error.what()) +
                               "; the edits before it could not be taken back");
    }
    replay.forget_created();
    throw;
  }

  nlohmann::json ids = nlohmann::json::object();
  for (const std::string &name : replay.created()) {
    ids[name] = m_created->at(name);
  }
  // an op without an inverse leaves none for the envelope as a whole
  nlohmann::json inverse = nullptr;
  if (!irreversible) {
    inverse = nlohmann::json::array();
    for (nlohmann::json &op : taking_back(std::move(inverses), m_document)) {
      inverse.push_back(std::move(op));
    }
  }
  return {{"ids", std::move(ids)}, {"inverse", std::move(inverse)}};
}

std::vector<RefusedEdit>
EditReplay::apply_fitting(const nlohmann::json &envelope) {
  check_envelope(envelope);

  Replay replay(m_document, *m_created, m_merged_lists);
  std::vector<RefusedEdit> refused;
  bool stopped = false;
  std::uint32_t index = 0;
  for (const nlohmann::json &op : envelope.at("ops")) {
    std::string name;
    if (op.is_object() && op.contains("op") && op.at("op").is_string()) {
      name = op.at("op").get<std::string>();
    }
    if (stopped) {
      refused.emplace_back(index, std::move(name),
                           "it follows an operation that was refused");
    } else {
      try {
        std::ignore = replay.apply(op);
      } catch (const std::exception &error) {
        stopped = !stands_alone(name);
        refused.emplace_back(index, std::move(name), error.what());
      }
    }
    ++index;
  }
  return refused;
}

} // namespace odr::internal

namespace odr {

Color internal::parse_color(const std::string &text) {
  const auto is_hex = [](const char c) {
    return util::string::hex_digit(c).has_value();
  };
  if (text.size() != 7 || text[0] != '#' ||
      !std::ranges::all_of(text.substr(1), is_hex)) {
    throw std::invalid_argument("not a color: " + text);
  }
  return Color::from_rgb(
      static_cast<std::uint32_t>(std::strtoul(text.c_str() + 1, nullptr, 16)));
}

TextStyle internal::parse_text_style(const nlohmann::json &json) {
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
      style.font_color = value.is_null()
                             ? Color(0, 0, 0, 0)
                             : parse_color(value.get<std::string>());
    } else if (key == "size") {
      style.font_size = parse_font_size(value.get<std::string>());
    } else if (key == "font") {
      style.font_name = value.get<std::string>();
      if (style.font_name->empty()) {
        throw std::invalid_argument("a font needs a name");
      }
    } else if (key == "position") {
      const auto position = value.get<std::string>();
      if (position == "super") {
        style.font_position = FontPosition::super;
      } else if (position == "sub") {
        style.font_position = FontPosition::sub;
      } else if (position == "normal") {
        style.font_position = FontPosition::normal;
      } else {
        throw std::invalid_argument("unknown position " + position);
      }
    } else {
      throw std::invalid_argument("unknown text style property " + key);
    }
  }
  return style;
}

std::pair<TableCellStyle, TextStyle>
internal::parse_cell_style(const nlohmann::json &json) {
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
      } else if (align == "justify") {
        cell_style.horizontal_align = HorizontalAlign::justify;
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

std::optional<ParagraphList>
internal::parse_paragraph_list(const nlohmann::json &json) {
  if (json.is_null()) {
    return std::nullopt;
  }
  for (const auto &[key, value] : json.items()) {
    if (key != "type" && key != "level" && key != "style" && key != "indent") {
      throw std::invalid_argument("unknown list property " + key);
    }
  }
  const auto type = json.at("type").get<std::string>();
  if (type != "ordered" && type != "unordered") {
    throw std::invalid_argument("unknown list type " + type);
  }
  ParagraphList list(type == "ordered" ? ListType::ordered
                                       : ListType::unordered,
                     integer<std::uint32_t>(json.at("level")));
  if (const auto style = json.find("style"); style != std::end(json)) {
    list = list.with_style(style->get<std::string>());
  }
  if (const auto indent = json.find("indent"); indent != std::end(json)) {
    list = list.with_indent(Measure(indent->get<std::string>()));
  }
  return list;
}

nlohmann::json internal::list_count_json(const ListCount &count) {
  nlohmann::json result = list_level_json(count.definition());
  result["counter"] = count.counter();
  result["level"] = count.level();
  if (count.restarts()) {
    result["restart"] = true;
  }
  for (const ListLevel &above : count.above()) {
    result["above"].push_back(list_level_json(above));
  }
  return result;
}

nlohmann::json
internal::list_definition_json(const ListDefinition &definition) {
  nlohmann::json result = {{"style", definition.style()},
                           {"levels", nlohmann::json::array()}};
  if (definition.has_family()) {
    result["family"] = definition.family();
  }
  if (!definition.can_restart()) {
    result["restarts"] = false;
  }
  if (definition.numbers_headings()) {
    result["headings"] = true;
  }
  if (definition.has_indent()) {
    result["indent"] = definition.indent().to_string();
  }
  for (const ListLevel &level : definition.levels()) {
    result["levels"].push_back(list_level_json(level));
  }
  return result;
}

nlohmann::json internal::paragraph_list_json(const Paragraph &paragraph) {
  const std::optional<ParagraphList> list = paragraph.list();
  if (!list.has_value()) {
    return nullptr;
  }
  nlohmann::json result = {
      {"type", list->type() == ListType::ordered ? "ordered" : "unordered"},
      {"level", list->level()}};
  if (list->has_style()) {
    result["style"] = list->style();
  }
  return result;
}

ListLabel internal::parse_list_label(const nlohmann::json &json) {
  if (!json.is_object() || json.size() != 1) {
    throw std::invalid_argument("a list label is a format or a bullet");
  }
  if (const auto bullet = json.find("bullet"); bullet != json.end()) {
    return ListLabel::bulleted(bullet->get<std::string>());
  }
  const std::optional<ListNumberFormat> format =
      parse_list_number_format(json.at("format").get<std::string>());
  if (!format.has_value()) {
    throw std::invalid_argument("unknown number format");
  }
  return ListLabel::numbered(*format);
}

nlohmann::json internal::list_label_json(const ListLabel &label) {
  if (label.is_bulleted()) {
    return {{"bullet", label.bullet()}};
  }
  return {{"format", list_number_format_name(label.number_format())}};
}

ParagraphStyle internal::parse_paragraph_style(const nlohmann::json &json) {
  ParagraphStyle style;
  for (const auto &[key, value] : json.items()) {
    if (key == "indent" || key == "firstLine") {
      if (!value.is_null()) {
        (key == "indent" ? style.margin.left : style.text_indent) =
            Measure(value.get<std::string>());
      }
      continue;
    }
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

void internal::set_paragraph_style(const Paragraph &paragraph,
                                   const nlohmann::json &json) {
  // refuses before anything is written
  paragraph.set_style(parse_paragraph_style(json));
  if (json.contains("indent") && json.at("indent").is_null()) {
    paragraph.remove_indent();
  }
  if (json.contains("firstLine") && json.at("firstLine").is_null()) {
    paragraph.remove_text_indent();
  }
}

} // namespace odr
