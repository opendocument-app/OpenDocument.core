#include <odr/internal/util/document_util.hpp>

#include <cmath>
#include <stdexcept>

namespace odr::internal {

Element util::document::first_of_type_in(const Element &element,
                                         const ElementType type) {
  for (const Element child : element.children()) {
    if (child.type() == type) {
      return child;
    }
    if (const Element found = first_of_type_in(child, type); found) {
      return found;
    }
  }
  return {};
}

Element util::document::first_paragraph_in(const Element &element) {
  return first_of_type_in(element, ElementType::paragraph);
}

void util::document::check_fixed_lengths(
    const std::initializer_list<Measure> lengths) {
  for (const Measure &length : lengths) {
    if (length.unit().dimension() != Dimension::length ||
        !std::isfinite(length.magnitude())) {
      throw std::invalid_argument("length " + length.to_string() +
                                  " has no fixed size");
    }
  }
}

double util::document::text_width_cm(const PageLayout &layout) {
  const auto cm = [](const std::optional<Measure> &length) {
    return length.has_value() ? length->magnitude_in(KnownUnit::centimetre)
                              : 0.0;
  };
  const double width =
      cm(layout.width) - cm(layout.margin.left) - cm(layout.margin.right);
  // Word's default, a letter page with inch margins, where none is stated
  return width > 0 ? width : 16.51;
}

} // namespace odr::internal
