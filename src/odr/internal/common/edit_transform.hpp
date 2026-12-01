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

/// @p ops, made on a state, rewritten to apply after @p applied, made on the
/// same state and applied first. Both are version-3 op arrays whose ids are
/// resolved: an id created before the state is a number. Where an op of each
/// inserts at one place, the side the session ordered first goes first:
/// @p applied where @p applied_first, else @p ops, so both orders converge.
/// @throws EditConflict where an op of @p ops cannot keep its intent.
nlohmann::json transform(const nlohmann::json &ops,
                         const nlohmann::json &applied,
                         bool applied_first = true);

} // namespace odr::internal
