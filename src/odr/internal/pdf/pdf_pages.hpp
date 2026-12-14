#pragma once

#include <odr/internal/pdf/pdf_object.hpp>

#include <cstddef>
#include <optional>
#include <span>

namespace odr::internal::pdf {

class IncrementalWriter;
struct Document;

/// One page of the arrangement a save writes.
struct PageSlot {
  /// The source page's index. None for a blank page, which takes the size and
  /// rotation of the page before it, or of the first source page.
  std::optional<std::size_t> source;
  /// Degrees clockwise added to the page's rotation, a multiple of 90.
  Integer rotate{0};
};

/// Rewrite the root page tree to hold `slots` in order, and nothing else. A
/// page from under another node takes what it inherited as its own.
/// Outlines, links and labels that name a page left out stay as they are.
/// @throws std::invalid_argument for a page out of range or arranged twice, a
///         rotation that is no multiple of 90, or no source page at all.
void arrange_pages(IncrementalWriter &writer, const Document &document,
                   std::span<const PageSlot> slots);

} // namespace odr::internal::pdf
