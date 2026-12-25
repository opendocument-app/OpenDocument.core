#pragma once

#include <odr/internal/pdf/pdf_destination.hpp>
#include <odr/internal/pdf/pdf_object.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace odr::internal::pdf {

struct Document;
class ObjectSink;
class ObjectUpdate;
struct Page;

/// Copies pages with all they use into another file. What belongs to the
/// document stays behind: its forms, scripts, outline and structure. A form
/// field becomes a stamp with its look, and a link to a page that is not
/// copied goes. Within one file a copy shares what the page uses, and its links
/// lead where those of the page do.
class PageCopier final {
public:
  /// @p target may be @p source.
  PageCopier(ObjectUpdate &source, const Document &document,
             ObjectSink &target);

  /// The object @p page gets. All pages are added before the first is copied,
  /// so that links between them find their way; the first copy of a page is
  /// the one they lead to.
  [[nodiscard]] ObjectReference add_page(const Page &page);

  /// @p reference is what @ref add_page answered.
  void copy_page(const Page &page, const ObjectReference &reference,
                 const ObjectReference &parent, Integer rotate);

  /// @p object with all it refers to.
  [[nodiscard]] Object copy(const Object &object);

  /// The `/OCProperties` (8.11.4) of the layers copied so far; none without
  /// any.
  [[nodiscard]] std::optional<Dictionary> layers();

private:
  using References = std::map<ObjectReference, ObjectReference>;

  /// An annotation to write, and what it is in the source.
  struct PendingAnnotation {
    ObjectReference reference;
    Dictionary source;
    Dictionary copied;
  };

  [[nodiscard]] Object convert(const Object &object);
  /// @p depth is how many references led straight to this one.
  [[nodiscard]] Object convert_reference(const ObjectReference &reference,
                                         int depth = 0);
  [[nodiscard]] Dictionary convert(const Dictionary &dictionary);
  void write_queued();

  /// Null for what does not read.
  [[nodiscard]] Object resolve(Object object) const;
  [[nodiscard]] Array copy_annotations(const Object &annotations,
                                       const ObjectReference &page);
  /// None for an annotation that is left out.
  [[nodiscard]] std::optional<Dictionary>
  convert_annotation(const Dictionary &annotation);
  [[nodiscard]] std::optional<Dictionary>
  convert_field(const Dictionary &annotation);
  /// Its `/A` or `/Dest`, where that works without the document around it.
  [[nodiscard]] Dictionary convert_target(const Dictionary &annotation);
  /// The groups of @p object that are copied, in its nesting.
  [[nodiscard]] Array copied_layers(const Object &object) const;
  /// @p lists are the lists met so far, each walked once.
  [[nodiscard]] Array copied_layers(const Object &object, int depth,
                                    std::set<ObjectReference> &lists) const;

  ObjectUpdate *m_source{nullptr};
  const Document *m_document{nullptr};
  ObjectSink *m_target{nullptr};
  Destinations m_destinations;
  /// Whether `m_target` is the file of `m_source`.
  bool m_shares{false};

  /// The pages of the source, null for one that is not copied.
  std::map<ObjectReference, std::optional<ObjectReference>> m_pages;
  /// Every other object met so far, null for one that is left out.
  std::map<ObjectReference, std::optional<ObjectReference>> m_objects;
  std::vector<std::pair<ObjectReference, ObjectReference>> m_queue;
};

} // namespace odr::internal::pdf
