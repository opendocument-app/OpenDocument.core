#include <odr/internal/common/edit_transform.hpp>

#include <odr/exceptions.hpp>

#include <odr/internal/util/string_util.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <iterator>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace odr::internal {

namespace {

/// A list of ops, as `transform` takes and answers them.
using Ops = std::vector<nlohmann::json>;
/// The ops of a rewrite, or why it conflicts.
using Rewritten = std::expected<Ops, std::string>;

/// The fields an op names an element by.
constexpr std::array<std::string_view, 7> id_fields{
    "id", "after", "before", "parent", "paragraph", "next", "page"};

/// What a text op does to its run, in UTF-16 code units.
struct TextEdit final {
  bool insert{false};
  std::uint64_t offset{0};
  std::string text;
  std::uint64_t length{0};
};

std::uint64_t checked_add(const std::uint64_t a, const std::uint64_t b) {
  if (b > std::numeric_limits<std::uint64_t>::max() - a) {
    throw std::invalid_argument("edit position overflows");
  }
  return a + b;
}

std::uint64_t utf16_length(const std::string &text) {
  return util::string::string_to_u16string(text).size();
}

/// The part of @p text from UTF-16 offset @p from to @p to.
std::string utf16_slice(const std::string &text, const std::uint64_t from,
                        const std::uint64_t to) {
  const std::array<std::uint64_t, 2> indices{from, to};
  const std::vector<std::size_t> bytes =
      util::string::utf16_offsets(text, indices);
  return text.substr(bytes[0], bytes[1] - bytes[0]);
}

std::unexpected<std::string> conflict(const nlohmann::json &op,
                                      const nlohmann::json &applied) {
  return std::unexpected(op.at("op").get<std::string>() + " conflicts with " +
                         applied.at("op").get<std::string>() +
                         " applied before");
}

bool is_text_op(const std::string &name) {
  return name == "insertText" || name == "deleteText";
}

bool is_list_op(const std::string &name) {
  return name == "setParagraphList" || name == "setListStart" ||
         name == "setListLabel";
}

bool sets_indent(const nlohmann::json &op) {
  return op.at("op") == "setParagraphStyle" &&
         (op.at("style").contains("indent") ||
          op.at("style").contains("firstLine"));
}

TextEdit text_edit_of(const nlohmann::json &op) {
  TextEdit edit;
  edit.insert = op.at("op") == "insertText";
  edit.offset = op.at("offset").get<std::uint64_t>();
  edit.text = op.at("text").get<std::string>();
  edit.length = utf16_length(edit.text);
  return edit;
}

nlohmann::json text_op(const nlohmann::json &like, const bool insert,
                       const std::uint64_t offset, std::string text) {
  nlohmann::json result = like;
  result["op"] = insert ? "insertText" : "deleteText";
  result["offset"] = offset;
  result["text"] = std::move(text);
  return result;
}

/// Where position @p at goes when @p over deletes its range: before it stays,
/// after it moves back, inside it lands at its start.
std::uint64_t past_delete(const std::uint64_t at, const TextEdit &over) {
  if (at <= over.offset) {
    return at;
  }
  if (at >= checked_add(over.offset, over.length)) {
    return at - over.length;
  }
  return over.offset;
}

/// Rewrites @p op to run after @p applied, both text ops on one run. @p first
/// is true where the session ordered @p op first.
Ops text_past_text(const nlohmann::json &op, const nlohmann::json &applied,
                   const bool first) {
  const TextEdit a = text_edit_of(op);
  const TextEdit b = text_edit_of(applied);

  if (a.insert && b.insert) {
    if (b.offset < a.offset || (b.offset == a.offset && !first)) {
      return {text_op(op, true, checked_add(a.offset, b.length), a.text)};
    }
    return {op};
  }
  if (a.insert) {
    // text put into a range another deleted lands where the range was
    return {text_op(op, true, past_delete(a.offset, b), a.text)};
  }
  if (b.insert) {
    if (b.offset <= a.offset) {
      return {text_op(op, false, checked_add(a.offset, b.length), a.text)};
    }
    if (b.offset >= checked_add(a.offset, a.length)) {
      return {op};
    }
    // a deletion around an insertion deletes both sides of it and keeps it
    const std::uint64_t cut = b.offset - a.offset;
    return {text_op(op, false, a.offset, utf16_slice(a.text, 0, cut)),
            text_op(op, false, checked_add(a.offset, b.length),
                    utf16_slice(a.text, cut, a.length))};
  }
  // two deletions: delete what the other left of this one's range
  const std::uint64_t start = std::max(a.offset, b.offset);
  const std::uint64_t end = std::min(checked_add(a.offset, a.length),
                                     checked_add(b.offset, b.length));
  std::string kept = a.text;
  if (start < end) {
    kept = utf16_slice(a.text, 0, start - a.offset) +
           utf16_slice(a.text, end - a.offset, a.length);
  }
  if (kept.empty()) {
    return {};
  }
  return {text_op(op, false, past_delete(a.offset, b), std::move(kept))};
}

/// The numeric id @p aliases maps @p id to, else @p id itself.
const nlohmann::json *resolved_id(const nlohmann::json *id,
                                  const nlohmann::json *aliases) {
  if (aliases != nullptr && id->is_string()) {
    const auto found = aliases->find(id->get_ref<const std::string &>());
    if (found != aliases->end()) {
      return &*found;
    }
  }
  return id;
}

bool same_id(const nlohmann::json &a, const nlohmann::json &b,
             const nlohmann::json *aliases) {
  return *resolved_id(&a, aliases) == *resolved_id(&b, aliases);
}

/// Whether @p op names @p id in a field that names an element.
bool names(const nlohmann::json &op, const nlohmann::json &id,
           const nlohmann::json *aliases) {
  return std::ranges::any_of(id_fields, [&](const std::string_view field) {
    const auto entry = op.find(field);
    return entry != std::end(op) && same_id(*entry, id, aliases);
  });
}

/// The ids @p op removes: an op made before it can no longer name them.
std::vector<nlohmann::json> taken_by(const nlohmann::json &op) {
  const std::string name = op.at("op").get<std::string>();
  if (name == "removeElement") {
    return {op.at("id")};
  }
  if (name == "mergeParagraph") {
    return {op.at("next")};
  }
  if (name == "removeSlide") {
    return {op.at("page")};
  }
  return {};
}

/// Rewrites @p op past @p applied, two style ops of one kind on one target:
/// the keys of the one the session ordered later win. An earlier @p op drops
/// them, a later one takes over what the other wrote as its `from`. @p first
/// is true where the session ordered @p op first.
Ops past_style(const nlohmann::json &op, const nlohmann::json &applied,
               const bool first, const char *const field = "style") {
  nlohmann::json result = op;
  for (const auto &[key, value] : applied.at(field).items()) {
    if (!result.at(field).contains(key)) {
      continue;
    }
    if (first) {
      result[field].erase(key);
      result["from"].erase(key);
    } else {
      result["from"][key] = value;
    }
  }
  if (result.at(field).empty()) {
    return {};
  }
  return {result};
}

bool is_sheet_style_op(const std::string &name) {
  return name == "setCellStyle" || name == "setRowStyle" ||
         name == "setColumnStyle";
}

/// Whether two sheet style ops on one sheet reach a cell in common: a row
/// style reaches every cell of its row, a column style of its column.
bool styles_meet(const nlohmann::json &op, const nlohmann::json &applied) {
  for (const char *axis : {"column", "row"}) {
    if (op.contains(axis) && applied.contains(axis) &&
        op.at(axis) != applied.at(axis)) {
      return false;
    }
  }
  return true;
}

bool shares_a_key(const nlohmann::json &op, const nlohmann::json &applied) {
  return std::ranges::any_of(
      applied.at("style").items(),
      [&](const auto &entry) { return op.at("style").contains(entry.key()); });
}

bool is_axis_op(const std::string &name) {
  return name == "insertRows" || name == "deleteRows" ||
         name == "insertColumns" || name == "deleteColumns";
}

/// Rewrites @p op to run after @p applied, a row or column insert or delete:
/// a row or column @p op names on that sheet or text table moves along. Nothing
/// where both cannot be kept: @p op names a row or column the delete removed,
/// or two inserts and deletes of the same axis overlap. @p first is true where
/// the session ordered @p op first.
std::optional<nlohmann::json> past_axis(const nlohmann::json &op,
                                        const nlohmann::json &applied,
                                        const bool first,
                                        const nlohmann::json *aliases) {
  const std::string over = applied.at("op").get<std::string>();
  const char *axis = over.ends_with("Rows") ? "row" : "column";
  const bool sheet = applied.contains("sheet");
  if (!op.contains(axis) || !op.contains(sheet ? "sheet" : "id") ||
      (sheet ? op.at("sheet") != applied.at("sheet")
             : !same_id(op.at("id"), applied.at("id"), aliases))) {
    return op;
  }
  const auto at = applied.at(axis).get<std::uint64_t>();
  const auto count = applied.at("count").get<std::uint64_t>();
  const bool inserts = over.starts_with("insert");
  const auto index = op.at(axis).get<std::uint64_t>();
  nlohmann::json result = op;

  if (const std::string name = op.at("op").get<std::string>();
      is_axis_op(name) &&
      name.ends_with(over.ends_with("Rows") ? "Rows" : "Columns")) {
    // two changes of one axis: an insert is a place, a delete a range
    const bool op_inserts = name.starts_with("insert");
    const std::uint64_t end =
        checked_add(index, op.at("count").get<std::uint64_t>());
    if (inserts && op_inserts) {
      if (at < index || (at == index && !first)) {
        result[axis] = checked_add(index, count);
      }
      return result;
    }
    if (op_inserts) {
      // into a deleted range has no place left
      if (index <= at) {
        return result;
      }
      if (index >= checked_add(at, count)) {
        result[axis] = index - count;
        return result;
      }
      return std::nullopt;
    }
    if (inserts) {
      if (at <= index) {
        result[axis] = checked_add(index, count);
        return result;
      }
      if (at >= end) {
        return result;
      }
      return std::nullopt;
    }
    if (end <= at) {
      return result;
    }
    if (checked_add(at, count) <= index) {
      result[axis] = index - count;
      return result;
    }
    return std::nullopt;
  }

  if (inserts) {
    if (index >= at) {
      result[axis] = checked_add(index, count);
    }
    return result;
  }
  if (index >= checked_add(at, count)) {
    result[axis] = index - count;
    return result;
  }
  if (index >= at) {
    return std::nullopt;
  }
  return result;
}

/// Where sheet @p sheet goes when @p applied inserts, removes or moves one;
/// nothing where it removes that one.
std::optional<std::uint64_t> sheet_past(const std::uint64_t sheet,
                                        const nlohmann::json &applied) {
  const std::string over = applied.at("op").get<std::string>();
  if (over == "insertSheet") {
    return sheet >= applied.at("index").get<std::uint64_t>()
               ? checked_add(sheet, 1)
               : sheet;
  }
  if (over == "removeSheet") {
    const auto removed = applied.at("sheet").get<std::uint64_t>();
    if (sheet == removed) {
      return std::nullopt;
    }
    return sheet > removed ? sheet - 1 : sheet;
  }
  const auto from = applied.at("sheet").get<std::uint64_t>();
  const auto to = applied.at("index").get<std::uint64_t>();
  if (sheet == from) {
    return to;
  }
  if (from < sheet && sheet <= to) {
    return sheet - 1;
  }
  if (to <= sheet && sheet < from) {
    return checked_add(sheet, 1);
  }
  return sheet;
}

/// Where @p cell, `{sheet, column, row}`, goes past @p op: along with the
/// rows, columns and sheets it inserts, removes or moves. A cell in deleted
/// rows or columns lands on the one that takes their place. Nothing where
/// its sheet is removed.
std::optional<nlohmann::json> cell_past(nlohmann::json cell,
                                        const nlohmann::json &op) {
  const std::string name = op.at("op").get<std::string>();
  if (name == "insertSheet" || name == "removeSheet" || name == "moveSheet") {
    const std::optional<std::uint64_t> sheet =
        sheet_past(cell.at("sheet").get<std::uint64_t>(), op);
    if (!sheet.has_value()) {
      return std::nullopt;
    }
    cell["sheet"] = *sheet;
    return cell;
  }
  if (!is_axis_op(name) || !op.contains("sheet") ||
      op.at("sheet") != cell.at("sheet")) {
    return cell;
  }
  const char *axis = name.ends_with("Rows") ? "row" : "column";
  const auto at = op.at(axis).get<std::uint64_t>();
  const auto count = op.at("count").get<std::uint64_t>();
  const auto index = cell.at(axis).get<std::uint64_t>();
  if (name.starts_with("insert")) {
    cell[axis] = index >= at ? checked_add(index, count) : index;
  } else if (index >= checked_add(at, count)) {
    cell[axis] = index - count;
  } else if (index >= at) {
    cell[axis] = at;
  }
  return cell;
}

/// Whether @p op says in @p field what @p other says in @p other_field.
bool same_field(const nlohmann::json &op, const char *const field,
                const nlohmann::json &other, const char *const other_field,
                const nlohmann::json *aliases) {
  return op.contains(field) && other.contains(other_field) &&
         same_id(op.at(field), other.at(other_field), aliases);
}

/// Whether what @p op and @p other leave depends on which runs first, beyond
/// what @ref past rewrites. Asked both ways round.
bool order_matters(const nlohmann::json &op, const nlohmann::json &other,
                   const nlohmann::json *aliases) {
  const std::string name = op.at("op").get<std::string>();
  const std::string over = other.at("op").get<std::string>();

  // two elements put at one place
  for (const char *const field : {"after", "before", "parent"}) {
    if (same_field(op, field, other, field, aliases)) {
      return true;
    }
  }
  // the end of a paragraph moves with its split and its merge
  if ((over == "splitParagraph" || over == "mergeParagraph") &&
      same_field(op, "parent", other, "paragraph", aliases)) {
    return true;
  }
  // a stroke leads the paragraph, whose start either may move
  if (name == "insertStroke" &&
      (over == "splitParagraph" || over == "mergeParagraph") &&
      same_field(op, "paragraph", other, "paragraph", aliases)) {
    return true;
  }
  // a new paragraph copies the one before it, and lands next to it
  if (name == "insertParagraph" &&
      (over == "splitParagraph" || over == "mergeParagraph") &&
      same_field(op, "after", other, "paragraph", aliases)) {
    return true;
  }
  if ((name == "setParagraphStyle" || is_list_op(name)) &&
      ((over == "splitParagraph" &&
        same_field(op, "id", other, "paragraph", aliases)) ||
       (over == "insertParagraph" &&
        same_field(op, "id", other, "after", aliases)))) {
    return true;
  }
  // so does a new run, where a split only cuts after one
  if (name == "setTextStyle" && over != "splitParagraph" &&
      (same_field(op, "id", other, "after", aliases) ||
       same_field(op, "id", other, "before", aliases))) {
    return true;
  }
  // a label is the list's, which the paragraphs do not name
  if (name == "setListLabel" && over == "setListLabel") {
    return true;
  }
  if (is_axis_op(name) && is_axis_op(over)) {
    // `paragraphs` names one per new cell, which the other axis counts
    return op.contains("paragraphs") &&
           name.ends_with("Rows") != over.ends_with("Rows") &&
           same_field(op, "id", other, "id", aliases);
  }
  // a formula names cells, of any sheet, that rows and columns move
  return name == "setCell" && is_axis_op(over) && other.contains("sheet") &&
         op.at("value").at("type") == "formula";
}

/// Rewrites @p op to run after @p applied, both made on the same document.
/// @p first is true where the session ordered @p op first.
Rewritten past(const nlohmann::json &op, const nlohmann::json &applied,
               const bool first, const nlohmann::json *aliases) {
  const std::string name = op.at("op").get<std::string>();
  const std::string over = applied.at("op").get<std::string>();

  for (const nlohmann::json &id : taken_by(applied)) {
    if (names(op, id, aliases)) {
      return conflict(op, applied);
    }
  }

  if (order_matters(op, applied, aliases) ||
      order_matters(applied, op, aliases)) {
    return conflict(op, applied);
  }

  // two text ops naming no element both edit a plain file's whole text
  const bool same_target = op.contains("id") && applied.contains("id")
                               ? same_id(op.at("id"), applied.at("id"), aliases)
                               : !op.contains("id") &&
                                     !applied.contains("id") &&
                                     is_text_op(name) && is_text_op(over);

  if (same_target && is_text_op(name) && is_text_op(over)) {
    return text_past_text(op, applied, first);
  }
  if (same_target && (name == "setText" || over == "setText") &&
      (is_text_op(name) || is_text_op(over) || name == over)) {
    // a whole-run replacement and any other text change overwrite each other
    return conflict(op, applied);
  }
  if (same_target && name == over &&
      (name == "setTextStyle" || name == "setParagraphStyle")) {
    return past_style(op, applied, first);
  }
  if (same_target && name == over && name == "setFrameBox") {
    return past_style(op, applied, first, "box");
  }
  // on a slide a list change writes the indents too
  if (same_target && ((name == "setParagraphList" && sets_indent(applied)) ||
                      (over == "setParagraphList" && sets_indent(op)))) {
    return conflict(op, applied);
  }
  // where a paragraph lands and what it counts from depend on which list
  // change came last
  if (same_target && is_list_op(name) && is_list_op(over)) {
    return conflict(op, applied);
  }
  if (is_sheet_style_op(name) && is_sheet_style_op(over) &&
      op.at("sheet") == applied.at("sheet") && styles_meet(op, applied)) {
    if (name == over) {
      return past_style(op, applied, first);
    }
    // a row or column style against a cell or line it crosses: what the cell
    // shows depends on the order, so only different keys go together
    if (shares_a_key(op, applied)) {
      return conflict(op, applied);
    }
    return Ops{op};
  }

  // two structural changes of one paragraph have no common order
  if ((name == "splitParagraph" || name == "mergeParagraph") &&
      (over == "splitParagraph" || over == "mergeParagraph") &&
      same_id(op.at("paragraph"), applied.at("paragraph"), aliases)) {
    return conflict(op, applied);
  }

  if (is_axis_op(over)) {
    const std::optional<nlohmann::json> shifted =
        past_axis(op, applied, first, aliases);
    if (!shifted.has_value()) {
      return conflict(op, applied);
    }
    return Ops{*shifted};
  }
  if (name == "setCell" && over == "setCell" &&
      op.at("sheet") == applied.at("sheet") &&
      op.at("column") == applied.at("column") &&
      op.at("row") == applied.at("row")) {
    // the value the session ordered later wins, and its inverse puts the
    // earlier one back
    if (first) {
      return Ops{};
    }
    nlohmann::json result = op;
    result["from"] = applied.at("value");
    return Ops{result};
  }

  // ops name a sheet by its position, which inserts, removals and moves
  // shift
  if (over == "insertSheet" || over == "removeSheet" || over == "moveSheet") {
    if (name == "insertSheet" || name == "removeSheet" || name == "moveSheet") {
      return conflict(op, applied);
    }
    if (!op.contains("sheet")) {
      return Ops{op};
    }
    const std::optional<std::uint64_t> sheet =
        sheet_past(op.at("sheet").get<std::uint64_t>(), applied);
    if (!sheet.has_value()) {
      return conflict(op, applied);
    }
    nlohmann::json result = op;
    result["sheet"] = *sheet;
    return Ops{result};
  }

  // two ops that place slides by index have no common order
  const auto places_slides = [](const std::string &kind) {
    return kind == "insertSlide" || kind == "moveSlide" ||
           kind == "removeSlide";
  };
  if (places_slides(name) && places_slides(over) && name != "removeSlide") {
    return conflict(op, applied);
  }

  return Ops{op};
}

/// Both lists of `pair`, or why they conflict.
using Pair = std::expected<std::pair<Ops, Ops>, std::string>;

/// Rewrites each list to run after the other: @p ops after @p applied, and
/// @p applied after @p ops. Each op of a list is rewritten past every op of
/// the other, so the ops after it see what it did. @p first is true where
/// the session ordered @p ops first.
Pair pair(const Ops &ops, const Ops &applied, const bool first,
          const nlohmann::json *aliases) {
  if (ops.empty() || applied.empty()) {
    return std::pair{ops, applied};
  }
  if (ops.size() == 1 && applied.size() == 1) {
    Rewritten moved = past(ops.front(), applied.front(), first, aliases);
    if (!moved.has_value()) {
      return std::unexpected(std::move(moved.error()));
    }
    Rewritten over = past(applied.front(), ops.front(), !first, aliases);
    if (!over.has_value()) {
      return std::unexpected(std::move(over.error()));
    }
    return std::pair{*std::move(moved), *std::move(over)};
  }
  if (ops.size() > 1) {
    Pair head = pair({ops.front()}, applied, first, aliases);
    if (!head.has_value()) {
      return head;
    }
    Pair tail = pair(Ops(std::next(std::begin(ops)), std::end(ops)),
                     head->second, first, aliases);
    if (!tail.has_value()) {
      return tail;
    }
    head->first.insert(std::end(head->first), std::begin(tail->first),
                       std::end(tail->first));
    return std::pair{std::move(head->first), std::move(tail->second)};
  }
  Pair head = pair(ops, {applied.front()}, first, aliases);
  if (!head.has_value()) {
    return head;
  }
  Pair tail =
      pair(head->first, Ops(std::next(std::begin(applied)), std::end(applied)),
           first, aliases);
  if (!tail.has_value()) {
    return tail;
  }
  head->second.insert(std::end(head->second), std::begin(tail->second),
                      std::end(tail->second));
  return std::pair{std::move(tail->first), std::move(head->second)};
}

} // namespace

} // namespace odr::internal

namespace odr {

std::expected<nlohmann::json, std::string>
internal::try_transform(const nlohmann::json &ops,
                        const nlohmann::json &applied, const bool applied_first,
                        const nlohmann::json *aliases) {
  Pair rewritten = pair(Ops(std::begin(ops), std::end(ops)),
                        Ops(std::begin(applied), std::end(applied)),
                        !applied_first, aliases);
  if (!rewritten.has_value()) {
    return std::unexpected(std::move(rewritten.error()));
  }
  nlohmann::json result = nlohmann::json::array();
  for (nlohmann::json &op : rewritten->first) {
    result.push_back(std::move(op));
  }
  return result;
}

std::optional<nlohmann::json>
internal::transform_position(const nlohmann::json &position,
                             const nlohmann::json &ops,
                             const bool moves_with_insert) {
  if (position.contains("sheet")) {
    std::optional<nlohmann::json> cell = position;
    for (const nlohmann::json &op : ops) {
      cell = cell_past(*std::move(cell), op);
      if (!cell.has_value()) {
        return std::nullopt;
      }
    }
    return cell;
  }
  const auto element = position.find("element");
  const bool plain = element == std::end(position);
  auto at = position.at("offset").get<std::uint64_t>();
  for (const nlohmann::json &op : ops) {
    if (!plain) {
      const std::vector<nlohmann::json> taken = taken_by(op);
      if (std::ranges::contains(taken, *element)) {
        return std::nullopt;
      }
    }
    const auto target = op.find("id");
    if (plain ? target != std::end(op)
              : target == std::end(op) || *target != *element) {
      continue;
    }
    const std::string name = op.at("op").get<std::string>();
    if (is_text_op(name)) {
      const TextEdit edit = text_edit_of(op);
      if (!edit.insert) {
        at = past_delete(at, edit);
      } else if (edit.offset < at || (edit.offset == at && moves_with_insert)) {
        at = checked_add(at, edit.length);
      }
    } else if (name == "setText") {
      at = std::min(at, utf16_length(op.at("text").get<std::string>()));
    }
  }
  nlohmann::json result = position;
  result["offset"] = at;
  return result;
}

nlohmann::json internal::transform(const nlohmann::json &ops,
                                   const nlohmann::json &applied,
                                   const bool applied_first,
                                   const nlohmann::json *aliases) {
  if (!ops.is_array() || !applied.is_array()) {
    throw std::invalid_argument("a transform takes two op arrays");
  }
  std::expected<nlohmann::json, std::string> result;
  try {
    result = try_transform(ops, applied, applied_first, aliases);
  } catch (const nlohmann::json::exception &error) {
    throw std::invalid_argument(error.what());
  }
  if (!result.has_value()) {
    throw EditConflict(result.error());
  }
  return *std::move(result);
}

} // namespace odr
