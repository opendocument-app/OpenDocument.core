#pragma once

#include <odr/document.hpp>

#include <odr/internal/abstract/document.hpp>

#include <memory>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include <nlohmann/json.hpp>

namespace odr {
struct Color;
struct ParagraphStyle;
struct TableCellStyle;
struct TextStyle;
} // namespace odr

namespace odr::internal {

/// Replay failed after a change that could not be rolled back.
struct EditRollbackFailed final : std::invalid_argument {
  using std::invalid_argument::invalid_argument;
};

/// The `#rrggbb` of an op.
Color parse_color(const std::string &text);
/// The `style` of a `setTextStyle` op: a toggle as a bool, a colour as
/// `#rrggbb`, `null` for no highlight (`docs/design/document-editing.md`).
TextStyle parse_text_style(const nlohmann::json &json);
/// The `style` of a `setCellStyle` op: the keys of `setTextStyle` but
/// `highlight`, and `fill` and `align`.
std::pair<TableCellStyle, TextStyle>
parse_cell_style(const nlohmann::json &json);
/// The `style` of a `setParagraphStyle` op: `align` as `left`, `center`,
/// `right` or `justify`, `indent`, the left margin, and `firstLine`, what the
/// first line adds to it. Leaves out the latter two where `null`.
ParagraphStyle parse_paragraph_style(const nlohmann::json &json);
/// States the `style` of a `setParagraphStyle` op on @p paragraph; a `null`
/// `indent` or `firstLine` takes the paragraph's own away.
void set_paragraph_style(const Paragraph &paragraph,
                         const nlohmann::json &json);
/// The `list` of a `setParagraphList` op: `type` as `ordered` or `unordered`,
/// `level` from 0 and an optional `style` and `indent`; `null` for none.
std::optional<ParagraphList> parse_paragraph_list(const nlohmann::json &json);
/// @ref parse_paragraph_list's form of the list @p paragraph is in.
nlohmann::json paragraph_list_json(const Paragraph &paragraph);
/// @p count as the page reads it from `data-odr-count`: its definition's
/// `format`, `label` and `start`, with `counter`, `level`, `restart` where it
/// restarts and `above`, each level spelled the same.
nlohmann::json list_count_json(const ListCount &count);
/// @p definition as the page reads it from `data-odr-list`: `style` and
/// `levels`.
nlohmann::json list_definition_json(const ListDefinition &definition);
/// The `label` of a `setListLabel` op: `{"format": "roman_lower"}` for a
/// number format, `{"bullet": "–"}` for a bullet.
ListLabel parse_list_label(const nlohmann::json &json);
/// @ref parse_list_label's form of @p label.
nlohmann::json list_label_json(const ListLabel &label);

/// Applies version-3 edit envelopes to one document; see
/// `docs/design/editing.md`. The ids an envelope creates stay
/// nameable by later ones.
class EditReplay final {
public:
  /// The list of each paragraph a merge removed, null where that was the one
  /// of the paragraph it went into.
  using MergedLists =
      std::unordered_map<ElementIdentifier, std::optional<nlohmann::json>>;

  /// Keeps the ids it creates in @p created, which may hold earlier ones.
  explicit EditReplay(Document document,
                      std::shared_ptr<abstract::CreatedNames> created =
                          std::make_shared<abstract::CreatedNames>());

  /// Applies @p envelope, rolling back reversible operations on failure.
  /// Answers `{"ids": {"<client>:<n>": id}, "inverse": [op]}`: the ids it
  /// created and the ops that take it back, in the order they apply; `inverse`
  /// is null where an op has none.
  /// @throws std::invalid_argument for an envelope or an op it refuses; the
  /// document is as it was unless the message says otherwise.
  nlohmann::json apply(const nlohmann::json &envelope);

private:
  Document m_document;
  std::shared_ptr<abstract::CreatedNames> m_created;
  MergedLists m_merged_lists;
};

} // namespace odr::internal
