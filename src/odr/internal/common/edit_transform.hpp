#pragma once

#include <expected>
#include <string>

#include <nlohmann/json_fwd.hpp>

namespace odr::internal {

/// Rewrites @p ops to run after @p applied. Both were made on the same
/// document; @p applied has already run. Ops compare by the ids they carry.
/// @p applied_first says which side the session ordered first: where both
/// insert at one place, that side's text goes first; where both write one
/// place, the other side's write wins.
/// @throws odr::EditConflict where no rewrite keeps what an op of @p ops
/// meant.
nlohmann::json transform(const nlohmann::json &ops,
                         const nlohmann::json &applied,
                         bool applied_first = true);

/// @ref transform for a caller that cannot catch, the page's wasm module: a
/// conflict is the reason @ref transform throws. @p ops and @p applied must
/// be op arrays.
std::expected<nlohmann::json, std::string>
try_transform(const nlohmann::json &ops, const nlohmann::json &applied,
              bool applied_first = true);

} // namespace odr::internal
