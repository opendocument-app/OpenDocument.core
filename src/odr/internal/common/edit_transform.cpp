#include <odr/internal/common/edit_transform.hpp>

#include <odr/internal/util/string_util.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace odr::internal {

namespace {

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

[[noreturn]] void conflict(const nlohmann::json &op,
                           const nlohmann::json &applied) {
  throw EditConflict(op.at("op").get<std::string>() + " conflicts with " +
                     applied.at("op").get<std::string>() + " applied before");
}

bool is_text_op(const std::string &name) {
  return name == "insertText" || name == "deleteText";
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
  if (at >= over.offset + over.length) {
    return at - over.length;
  }
  return over.offset;
}

/// Rewrites @p op to run after @p applied, both text ops on one run. @p first
/// is true where the session ordered @p op first.
std::vector<nlohmann::json> text_past_text(const nlohmann::json &op,
                                           const nlohmann::json &applied,
                                           const bool first) {
  const TextEdit a = text_edit_of(op);
  const TextEdit b = text_edit_of(applied);

  if (a.insert && b.insert) {
    if (b.offset < a.offset || (b.offset == a.offset && !first)) {
      return {text_op(op, true, a.offset + b.length, a.text)};
    }
    return {op};
  }
  if (a.insert) {
    // text put into a range another deleted lands where the range was
    return {text_op(op, true, past_delete(a.offset, b), a.text)};
  }
  if (b.insert) {
    if (b.offset <= a.offset) {
      return {text_op(op, false, a.offset + b.length, a.text)};
    }
    if (b.offset >= a.offset + a.length) {
      return {op};
    }
    // a deletion around an insertion deletes both sides of it and keeps it
    const std::uint64_t cut = b.offset - a.offset;
    return {text_op(op, false, a.offset, utf16_slice(a.text, 0, cut)),
            text_op(op, false, a.offset + b.length,
                    utf16_slice(a.text, cut, a.length))};
  }
  // two deletions: what the first left of this one
  const std::uint64_t start = std::max(a.offset, b.offset);
  const std::uint64_t end = std::min(a.offset + a.length, b.offset + b.length);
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

/// Whether @p op names @p id in a field that names an element.
bool names(const nlohmann::json &op, const nlohmann::json &id) {
  return std::ranges::any_of(id_fields, [&](const std::string_view field) {
    const auto entry = op.find(field);
    return entry != std::end(op) && *entry == id;
  });
}

/// The ids @p op makes unreachable or moves away from where an op made
/// before it would look.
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

bool is_axis_op(const std::string &name) {
  return name == "insertRows" || name == "deleteRows" ||
         name == "insertColumns" || name == "deleteColumns";
}

/// @p op shifted past @p applied, a row or column insert or delete: what it
/// names on that sheet and axis moves with the rows or columns. Nothing where
/// the two cannot both keep their intent: @p op names what a delete took, or
/// two inserts and deletes of the axis overlap. @p first breaks the tie of
/// two inserts at one place.
std::optional<nlohmann::json> past_axis(const nlohmann::json &op,
                                        const nlohmann::json &applied,
                                        const bool first) {
  const std::string over = applied.at("op").get<std::string>();
  const char *axis = over.ends_with("Rows") ? "row" : "column";
  if (!op.contains("sheet") || op.at("sheet") != applied.at("sheet") ||
      !op.contains(axis)) {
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
    const std::uint64_t end = index + op.at("count").get<std::uint64_t>();
    if (inserts && op_inserts) {
      if (at < index || (at == index && !first)) {
        result[axis] = index + count;
      }
      return result;
    }
    if (op_inserts) {
      // into a deleted range has no place left
      if (index <= at) {
        return result;
      }
      if (index >= at + count) {
        result[axis] = index - count;
        return result;
      }
      return std::nullopt;
    }
    if (inserts) {
      if (at <= index) {
        result[axis] = index + count;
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
    if (at + count <= index) {
      result[axis] = index - count;
      return result;
    }
    return std::nullopt;
  }

  if (inserts) {
    if (index >= at) {
      result[axis] = index + count;
    }
    return result;
  }
  if (index >= at + count) {
    result[axis] = index - count;
    return result;
  }
  if (index >= at) {
    return std::nullopt;
  }
  return result;
}

/// Rewrites @p op to run after @p applied, both made on the same document.
/// @p first is true where the session ordered @p op first.
std::vector<nlohmann::json> past(const nlohmann::json &op,
                                 const nlohmann::json &applied,
                                 const bool first) {
  const std::string name = op.at("op").get<std::string>();
  const std::string over = applied.at("op").get<std::string>();

  for (const nlohmann::json &id : taken_by(applied)) {
    if (names(op, id)) {
      conflict(op, applied);
    }
  }

  const bool same_target = op.contains("id") && applied.contains("id") &&
                           op.at("id") == applied.at("id");

  if (same_target && is_text_op(name) && is_text_op(over)) {
    return text_past_text(op, applied, first);
  }
  if (same_target && (name == "setText" || over == "setText") &&
      (is_text_op(name) || is_text_op(over) || name == over)) {
    // a whole-run replacement and any other text change overwrite each other
    conflict(op, applied);
  }
  if (same_target && name == over &&
      (name == "setTextStyle" || name == "setParagraphStyle")) {
    // the keys of the one the session ordered later win: an earlier op drops
    // them, a later one takes over what the other wrote as its `from`
    nlohmann::json result = op;
    for (const auto &[key, value] : applied.at("style").items()) {
      if (!result.at("style").contains(key)) {
        continue;
      }
      if (first) {
        result["style"].erase(key);
        result["from"].erase(key);
      } else {
        result["from"][key] = value;
      }
    }
    if (result.at("style").empty()) {
      return {};
    }
    return {result};
  }

  // two structural changes of one paragraph have no common order
  if ((name == "splitParagraph" || name == "mergeParagraph") &&
      (over == "splitParagraph" || over == "mergeParagraph") &&
      op.at("paragraph") == applied.at("paragraph")) {
    conflict(op, applied);
  }

  if (is_axis_op(over)) {
    const std::optional<nlohmann::json> shifted = past_axis(op, applied, first);
    if (!shifted.has_value()) {
      conflict(op, applied);
    }
    return {*shifted};
  }
  if (name == "setCell" && over == "setCell" &&
      op.at("sheet") == applied.at("sheet") &&
      op.at("column") == applied.at("column") &&
      op.at("row") == applied.at("row")) {
    // the value the session ordered later wins, and its inverse puts the
    // earlier one back
    if (first) {
      return {};
    }
    nlohmann::json result = op;
    result["from"] = applied.at("value");
    return {result};
  }

  // sheets are named by their place
  if (over == "insertSheet" || over == "removeSheet" || over == "moveSheet") {
    if (name == "insertSheet" || name == "removeSheet" || name == "moveSheet") {
      conflict(op, applied);
    }
    if (!op.contains("sheet")) {
      return {op};
    }
    const auto sheet = op.at("sheet").get<std::uint64_t>();
    nlohmann::json result = op;
    if (over == "insertSheet") {
      if (sheet >= applied.at("index").get<std::uint64_t>()) {
        result["sheet"] = sheet + 1;
      }
    } else if (over == "removeSheet") {
      const auto removed = applied.at("sheet").get<std::uint64_t>();
      if (sheet == removed) {
        conflict(op, applied);
      }
      if (sheet > removed) {
        result["sheet"] = sheet - 1;
      }
    } else {
      const auto from = applied.at("sheet").get<std::uint64_t>();
      const auto to = applied.at("index").get<std::uint64_t>();
      if (sheet == from) {
        result["sheet"] = to;
      } else if (from < sheet && sheet <= to) {
        result["sheet"] = sheet - 1;
      } else if (to <= sheet && sheet < from) {
        result["sheet"] = sheet + 1;
      }
    }
    return {result};
  }

  // slides are placed by index
  const auto places_slides = [](const std::string &kind) {
    return kind == "insertSlide" || kind == "moveSlide" ||
           kind == "removeSlide";
  };
  if (places_slides(name) && places_slides(over) && name != "removeSlide") {
    conflict(op, applied);
  }

  return {op};
}

using Ops = std::vector<nlohmann::json>;

/// Rewrites each list to run after the other: @p ops after @p applied, and
/// @p applied after @p ops. Each op of a list is rewritten past every op of
/// the other, so the ops after it see what it did. @p first is true where
/// the session ordered @p ops first.
std::pair<Ops, Ops> pair(const Ops &ops, const Ops &applied, const bool first) {
  if (ops.empty() || applied.empty()) {
    return {ops, applied};
  }
  if (ops.size() == 1 && applied.size() == 1) {
    return {past(ops.front(), applied.front(), first),
            past(applied.front(), ops.front(), !first)};
  }
  if (ops.size() > 1) {
    auto [head, over] = pair({ops.front()}, applied, first);
    auto [tail, rest] =
        pair(Ops(std::next(std::begin(ops)), std::end(ops)), over, first);
    head.insert(std::end(head), std::begin(tail), std::end(tail));
    return {std::move(head), std::move(rest)};
  }
  auto [moved, head] = pair(ops, {applied.front()}, first);
  auto [result, tail] = pair(
      moved, Ops(std::next(std::begin(applied)), std::end(applied)), first);
  head.insert(std::end(head), std::begin(tail), std::end(tail));
  return {std::move(result), std::move(head)};
}

} // namespace

EditConflict::EditConflict(const std::string &message)
    : std::invalid_argument(message) {}

} // namespace odr::internal

namespace odr {

nlohmann::json internal::transform(const nlohmann::json &ops,
                                   const nlohmann::json &applied,
                                   const bool applied_first) {
  if (!ops.is_array() || !applied.is_array()) {
    throw std::invalid_argument("a transform takes two op arrays");
  }
  try {
    nlohmann::json result = nlohmann::json::array();
    for (nlohmann::json &op :
         pair(Ops(std::begin(ops), std::end(ops)),
              Ops(std::begin(applied), std::end(applied)), !applied_first)
             .first) {
      result.push_back(std::move(op));
    }
    return result;
  } catch (const nlohmann::json::exception &error) {
    throw std::invalid_argument(error.what());
  }
}

} // namespace odr
