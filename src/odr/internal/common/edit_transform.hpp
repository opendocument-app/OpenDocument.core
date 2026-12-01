#pragma once

#include <stdexcept>
#include <string>

#include <nlohmann/json_fwd.hpp>

namespace odr::internal {

/// Two ops whose intents no transform keeps both of; see
/// `docs/design/collaborative-editing.md`, "Conflicts and undo".
class EditConflict final : public std::invalid_argument {
public:
  explicit EditConflict(const std::string &message);
};

/// Rewrites @p ops to run after @p applied. Both were made on the same
/// document; @p applied has already run. Ops compare by the ids they carry.
/// @p applied_first says which side the session ordered first: where both
/// insert at one place, that side's text goes first; where both write one
/// place, the other side's write wins.
/// @throws EditConflict where no rewrite keeps what an op of @p ops meant.
nlohmann::json transform(const nlohmann::json &ops,
                         const nlohmann::json &applied,
                         bool applied_first = true);

} // namespace odr::internal
