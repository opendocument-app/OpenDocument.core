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

/// The `w:drawing` of a frame's @p node, which Word wraps in an
/// `mc:AlternateContent` where it holds a shape.
pugi::xml_node drawing_of(pugi::xml_node node);
/// The anchored `wps:wsp` a frame's @p node holds where that is a freeform the
/// renderer draws.
pugi::xml_node freeform_of(pugi::xml_node node);

/// Wraps @p paragraphs, a run of `w:p` that are list items and have no parent,
/// in the lists and items their `w:ilvl` nest them in, and answers the
/// outermost list.
ElementIdentifier link_list(ElementRegistry &registry,
                            std::span<const ElementIdentifier> paragraphs);

} // namespace odr::internal::ooxml::text
