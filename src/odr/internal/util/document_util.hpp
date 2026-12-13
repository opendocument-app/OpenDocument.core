#pragma once

#include <odr/document_element.hpp>
#include <odr/quantity.hpp>
#include <odr/style.hpp>

#include <initializer_list>

namespace odr::internal::util::document {

/// The first element of @p type under @p element, depth first; null where it
/// holds none.
[[nodiscard]] Element first_of_type_in(const Element &element,
                                       ElementType type);
/// The first paragraph under @p element; as @ref first_of_type_in.
[[nodiscard]] Element first_paragraph_in(const Element &element);

/// @throws std::invalid_argument for a length in @p lengths that has no
/// fixed size.
void check_fixed_lengths(std::initializer_list<Measure> lengths);

/// The width between @p layout's side margins, in cm; Word's default of
/// 16.51 where @p layout leaves none.
[[nodiscard]] double text_width_cm(const PageLayout &layout);

} // namespace odr::internal::util::document
