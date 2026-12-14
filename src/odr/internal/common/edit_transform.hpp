#pragma once

#include <expected>
#include <optional>
#include <string>

#include <nlohmann/json_fwd.hpp>

namespace odr::internal {

/// Rewrites @p ops to run after @p applied. Both were made on the same
/// document; @p applied has already run. Ops compare by the ids they carry.
/// @p aliases optionally maps created names to numeric ids for comparison.
/// @p applied_first says which side the session ordered first: where both
/// insert at one place, that side's text goes first; where both write one
/// place, the other side's write wins.
/// @throws odr::EditConflict where no rewrite keeps what an op of @p ops
/// meant; std::invalid_argument if a transformed coordinate overflows.
nlohmann::json transform(const nlohmann::json &ops,
                         const nlohmann::json &applied,
                         bool applied_first = true,
                         const nlohmann::json *aliases = nullptr);

/// @ref transform for a caller that cannot catch, the page's wasm module: a
/// conflict is the reason @ref transform throws. @p ops and @p applied must
/// be valid op arrays with coordinates that remain representable after
/// rewriting.
std::expected<nlohmann::json, std::string>
try_transform(const nlohmann::json &ops, const nlohmann::json &applied,
              bool applied_first = true,
              const nlohmann::json *aliases = nullptr);

/// Where @p position, `{element, offset}` with a UTF-16 offset into the text
/// of the run `element` names, lands once @p ops ran. A plain file's has no
/// `element`, its offset counts into the whole text. Text inserted right at
/// it goes after it, unless @p moves_with_insert. Nothing where @p ops
/// remove the element. A cell, `{sheet, column, row}`, moves with the rows,
/// columns and sheets @p ops insert, delete and move; nothing where they
/// remove its sheet.
std::optional<nlohmann::json> transform_position(const nlohmann::json &position,
                                                 const nlohmann::json &ops,
                                                 bool moves_with_insert);

} // namespace odr::internal
