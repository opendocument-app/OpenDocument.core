#include <odr/internal/util/document_util.hpp>

#include <stdexcept>

namespace odr::internal {

Element util::document::first_paragraph_in(const Element &element) {
  for (const Element child : element.children()) {
    if (child.type() == ElementType::paragraph) {
      return child;
    }
    if (const Element found = first_paragraph_in(child); found) {
      return found;
    }
  }
  return {};
}

void util::document::check_fixed_lengths(
    const std::initializer_list<Measure> lengths) {
  for (const Measure &length : lengths) {
    if (length.unit().dimension() != Dimension::length) {
      throw std::invalid_argument("length " + length.to_string() +
                                  " has no fixed size");
    }
  }
}

} // namespace odr::internal
