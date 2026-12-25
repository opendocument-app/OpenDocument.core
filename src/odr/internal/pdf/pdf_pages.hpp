#pragma once

#include <odr/internal/pdf/pdf_object.hpp>

#include <cstddef>
#include <iosfwd>
#include <optional>
#include <span>

namespace odr::internal::pdf {

class IncrementalWriter;
class ObjectUpdate;
struct Document;

/// One page of the arrangement a save writes.
struct PageSlot {
  /// The page's index. None for a blank page, which takes the size and rotation
  /// of the page before it, or of the first that is not blank.
  std::optional<std::size_t> page{};
  /// Degrees clockwise added to the page's rotation, a multiple of 90.
  Integer rotate{0};
  /// The index of the other file the page is of. None for the file's own.
  std::optional<std::size_t> source{};
};

/// A file that pages are taken from.
struct PageSource {
  ObjectUpdate *update{nullptr};
  const Document *document{nullptr};
};

/// Rewrite the root page tree to hold `slots` in order, and nothing else. A
/// page from under another node takes what it inherited as its own, and one
/// that is there again is a copy of what `writer` has of it. A page of
/// `sources` brings all it uses.
/// Outlines, links and labels that name a page left out stay as they are.
/// @throws std::invalid_argument for a page out of range, a rotation that is no
///         multiple of 90, or no page of the file's own.
void arrange_pages(IncrementalWriter &writer, const Document &document,
                   std::span<const PageSource> sources,
                   std::span<const PageSlot> slots);

/// Write `slots` as a file of their own, each page with all it uses, as `own`
/// or its other source has it. A page may be there twice.
/// @throws std::invalid_argument for a page out of range, a rotation that is no
///         multiple of 90, or only blank pages.
void export_pages(const PageSource &own, std::span<const PageSource> sources,
                  std::span<const PageSlot> slots, std::ostream &out);

[[nodiscard]] Object rectangle(const PdfRect &rect);

} // namespace odr::internal::pdf
