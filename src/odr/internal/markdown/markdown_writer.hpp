#pragma once

#include <odr/definitions.hpp>

#include <string>
#include <string_view>

namespace odr::internal::markdown {

class ElementRegistry;
class StyleRegistry;

/// The markdown the tree under @p root holds: every block no edit touched as
/// @p source has it, with what lies between, and the rest written anew.
[[nodiscard]] std::string write(const ElementRegistry &registry,
                                const StyleRegistry &style_registry,
                                ElementIdentifier root,
                                std::string_view source);

/// The top-level block @p block of a document read from @p source written
/// anew, each line ended by @p eol.
[[nodiscard]] std::string write_block(const ElementRegistry &registry,
                                      const StyleRegistry &style_registry,
                                      ElementIdentifier block,
                                      std::string_view source,
                                      std::string_view eol);

} // namespace odr::internal::markdown
