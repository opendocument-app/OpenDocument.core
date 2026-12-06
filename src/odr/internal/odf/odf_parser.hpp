#pragma once

#include <odr/definitions.hpp>

#include <string_view>

namespace pugi {
class xml_node;
} // namespace pugi

namespace odr::internal::odf {
class ElementRegistry;

/// The element of @p content_root that holds the document's content.
pugi::xml_node body_content(pugi::xml_node content_root);

/// The outermost element of the part that holds @p node.
pugi::xml_node part_root(pugi::xml_node node);

ElementIdentifier parse_tree(ElementRegistry &registry, pugi::xml_node node);

/// Registers the `table:table` @p node as a sheet, unlinked.
ElementIdentifier parse_sheet_tree(ElementRegistry &registry,
                                   pugi::xml_node node);

/// Registers the `draw:page` @p node of a presentation as a slide, unlinked.
ElementIdentifier parse_slide_tree(ElementRegistry &registry,
                                   pugi::xml_node node);

/// Whether @p name is a text field, whose text its producer computed and
/// whose element is parsed as a group.
bool is_text_field(std::string_view name);

/// Rebuilds the row and cell index of @p sheet_id off its dom, for a write
/// that split a repeat. A cell node keeps the element it already carries.
void reindex_sheet(ElementRegistry &registry, ElementIdentifier sheet_id);

} // namespace odr::internal::odf
