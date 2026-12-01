#pragma once

#include <odr/definitions.hpp>
#include <odr/document.hpp>

#include <string>
#include <unordered_map>

#include <nlohmann/json_fwd.hpp>

namespace odr::internal {

/// Applies version-3 edit envelopes to one document; see
/// `docs/design/document-editing.md`. The ids an envelope creates stay
/// nameable by later ones.
class EditReplay final {
public:
  explicit EditReplay(Document document);

  /// Applies @p envelope whole or not at all. Answers
  /// `{"ids": {"<client>:<n>": id}, "inverse": [op]}`: the ids it created
  /// and the ops that take it back, in the order they apply; `inverse` is
  /// null where an op has none.
  /// @throws std::invalid_argument for an envelope or an op it refuses; the
  /// document is as it was unless the message says otherwise.
  nlohmann::json apply(const nlohmann::json &envelope);

private:
  Document m_document;
  std::unordered_map<std::string, ElementIdentifier> m_created;
};

} // namespace odr::internal
