#pragma once

#include <odr/internal/pdf/pdf_object.hpp>

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace odr::internal::pdf {

class DocumentParser;
class ObjectUpdate;
struct Page;

/// A text markup quadrilateral in user space: upper-left, upper-right,
/// lower-left, lower-right — the order producers write, not the
/// counterclockwise one 12.5.6.10 states.
using Quad = std::array<double, 8>;

/// One pen-down to pen-up stroke as flat `x y` pairs in user space.
using InkStroke = std::vector<double>;

enum class TextMarkupKind {
  highlight,  ///< 12.5.6.10, multiplied over the text it covers
  underline,  ///< a bar along the bottom of each quad
  strike_out, ///< a bar across the middle of each quad
  squiggly,   ///< a wave along the bottom of each quad
};

/// Fields every markup annotation carries (12.5.2).
struct AnnotationCommon {
  std::array<double, 3> color{0, 0, 0}; ///< `/C`, DeviceRGB in [0, 1]
  double opacity{1};                    ///< `/CA`
  std::string author;                   ///< `/T`, omitted when empty
  std::string contents;                 ///< `/Contents`, omitted when empty
};

struct TextMarkup {
  TextMarkupKind kind{TextMarkupKind::highlight};
  std::vector<Quad> quads;
  AnnotationCommon common;
};

struct Ink {
  std::vector<InkStroke> strokes;
  double width{1};   ///< `/BS /W`, in points
  bool stamp{false}; ///< `/Subj (Stamp)`, which the view lets the user move
  AnnotationCommon common;
};

using AnnotationMark = std::variant<TextMarkup, Ink>;

/// Reads the marks of one document. Strokes and annotations may share an array,
/// so the size of the file bounds the coordinates of all of them.
class MarkReader final {
public:
  explicit MarkReader(DocumentParser &parser);

  /// The mark an annotation is, its geometry and colour only. None for any
  /// other subtype, malformed or too much geometry, or a `/F` (12.5.3) that
  /// locks it.
  [[nodiscard]] std::optional<AnnotationMark>
  read(const Dictionary &dictionary);

private:
  /// @p object itself, or what it refers to: a copy may be a large one.
  [[nodiscard]] const Object &resolve(const Object &object) const;
  const Object &resolve(Object &&object) const = delete;
  /// An array of finite numbers within the bound; none for anything else.
  [[nodiscard]] std::optional<std::vector<double>>
  read_numbers(const Object &object);
  [[nodiscard]] std::optional<TextMarkup>
  read_text_markup(const Dictionary &dictionary, TextMarkupKind kind);
  [[nodiscard]] std::optional<Ink> read_ink(const Dictionary &dictionary);

  DocumentParser *m_parser{nullptr};
  std::size_t m_numbers_left{0};
};

/// Write the annotation together with the appearance stream it paints through,
/// so no viewer has to synthesize one.
/// @throws std::invalid_argument on empty or malformed geometry.
ObjectReference write_text_markup(ObjectUpdate &writer,
                                  const TextMarkup &markup);
ObjectReference write_ink(ObjectUpdate &writer, const Ink &ink);

/// Take `erased` out of `page`'s `/Annots`, with their popups and replies, and
/// append `added`. Rewrites whichever object holds it — the page dictionary, or
/// the array itself where `/Annots` is indirect and reads as one. Reads the
/// page as this update writes it, else as the source file has it; call it once
/// per page.
void update_page_annotations(ObjectUpdate &writer, const Page &page,
                             std::span<const ObjectReference> added,
                             std::span<const ObjectReference> erased = {});

} // namespace odr::internal::pdf
