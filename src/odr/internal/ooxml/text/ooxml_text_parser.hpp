#pragma once

#include <odr/definitions.hpp>

#include <span>

namespace pugi {
class xml_node;
}

namespace odr::internal::ooxml::text {
class ElementRegistry;
class NumberingRegistry;

ElementIdentifier parse_tree(ElementRegistry &registry,
                             const NumberingRegistry &numbering,
                             pugi::xml_node node);

/// Wraps @p paragraphs, a run of `w:p` that are list items and have no parent,
/// in the lists and items their `w:ilvl` nest them in, and answers the
/// outermost list.
ElementIdentifier link_list(ElementRegistry &registry,
                            std::span<const ElementIdentifier> paragraphs);

} // namespace odr::internal::ooxml::text
