#pragma once

#include <odr/definitions.hpp>
#include <odr/document_element.hpp>
#include <odr/style.hpp>

#include <optional>

namespace odr::internal::odf {
class ElementRegistry;
class StyleRegistry;

/// Stamps every list and item, in document order — which is what the counters
/// need.
void resolve_list_numbering(ElementRegistry &registry,
                            const StyleRegistry &styles,
                            ElementIdentifier root_id);

/// The list the paragraph @p paragraph_id is an item of, none where it is in
/// none.
std::optional<ParagraphList> paragraph_list(const ElementRegistry &registry,
                                            ElementIdentifier paragraph_id);

/// The style @p list_id numbers with, its own or its nearest list ancestor's,
/// and that style's levels; none where it names no list style.
std::optional<ListDefinition> list_definition(const ElementRegistry &registry,
                                              const StyleRegistry &styles,
                                              ElementIdentifier list_id);

/// Puts @p paragraph_id into @p list, or takes it out of its list where that
/// is none, as `Paragraph::set_list` says; the numbers are the caller's. A new
/// list has its levels moved in by @p indent, or as those of the list it left.
void set_paragraph_list(ElementRegistry &registry, StyleRegistry &styles,
                        ElementIdentifier paragraph_id,
                        const std::optional<ParagraphList> &list,
                        const std::optional<Measure> &indent);

/// The number @p paragraph_id, a list item, starts its numbering at, as
/// `Paragraph::list_start` says.
std::optional<std::uint32_t>
paragraph_list_start(const ElementRegistry &registry,
                     ElementIdentifier paragraph_id);

/// `Paragraph::set_list_label`, on the level style of the paragraph's list
/// style; the numbers are the caller's.
void set_paragraph_list_label(ElementRegistry &registry, StyleRegistry &styles,
                              ElementIdentifier paragraph_id,
                              const ListLabel &label);

/// `Paragraph::set_list_start`; the numbers are the caller's.
void set_paragraph_list_start(ElementRegistry &registry, StyleRegistry &styles,
                              ElementIdentifier paragraph_id,
                              std::optional<std::uint32_t> start);

} // namespace odr::internal::odf
