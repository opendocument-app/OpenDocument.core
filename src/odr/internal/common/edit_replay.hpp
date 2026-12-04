#pragma once

#include <odr/definitions.hpp>
#include <odr/document.hpp>

#include <string>
#include <unordered_map>
#include <utility>

#include <nlohmann/json_fwd.hpp>

namespace odr {
struct ParagraphStyle;
struct TableCellStyle;
struct TextStyle;
} // namespace odr

namespace odr::internal {

/// The `style` of a `setTextStyle` op: a toggle as a bool, a colour as
/// `#rrggbb`, `null` for no highlight (`docs/design/document-editing.md`).
TextStyle parse_text_style(const nlohmann::json &json);
/// The `style` of a `setCellStyle` op: the keys of `setTextStyle` but
/// `highlight`, and `fill` and `align`.
std::pair<TableCellStyle, TextStyle>
parse_cell_style(const nlohmann::json &json);
/// The `style` of a `setParagraphStyle` op: `align` as `left`, `center`,
/// `right` or `justify`.
ParagraphStyle parse_paragraph_style(const nlohmann::json &json);

/// Applies version-3 edit envelopes to one document; see
/// `docs/design/document-editing.md`. The ids an envelope creates stay
/// nameable by later ones.
class EditReplay final {
public:
  /// @p earlier names elements created before, which an envelope can name too.
  /// One that creates an element under such a name takes it over.
  explicit EditReplay(
      Document document,
      std::unordered_map<std::string, ElementIdentifier> earlier = {});

  /// Applies @p envelope whole or not at all. Answers
  /// `{"ids": {"<client>:<n>": id}, "inverse": [op]}`: the ids it created
  /// and the ops that take it back, in the order they apply; `inverse` is
  /// null where an op has none.
  /// @throws std::invalid_argument for an envelope or an op it refuses; the
  /// document is as it was unless the message says otherwise.
  nlohmann::json apply(const nlohmann::json &envelope);

private:
  Document m_document;
  std::unordered_map<std::string, ElementIdentifier> m_earlier;
  std::unordered_map<std::string, ElementIdentifier> m_created;
};

} // namespace odr::internal
