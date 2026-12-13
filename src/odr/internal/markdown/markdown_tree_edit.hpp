#pragma once

#include <odr/definitions.hpp>

namespace odr::internal::markdown {

class ElementRegistry;

/// Splices the element tree of a markdown document. The registry is the whole
/// document, so unlike `xml::TreeEditor` nothing else moves along. Every
/// change marks the top-level blocks it reaches for writing anew.
class TreeEditor final {
public:
  explicit TreeEditor(ElementRegistry &registry) : m_registry{&registry} {}

  /// Splits @p element_id after @p after_id - one of its descendants, or null
  /// to move every child - and answers the copy holding what followed. Every
  /// element on the way up is split too, and only a span and a link are ones
  /// it will split through.
  ElementIdentifier split(ElementIdentifier element_id,
                          ElementIdentifier after_id) const;

  /// What a merge into @p element_id takes from: its next sibling, or past the
  /// ends of the list items and lists around them, the first element of the
  /// next item or of what follows the list. Null where nothing does.
  [[nodiscard]] ElementIdentifier
  next_across_lists(ElementIdentifier element_id) const;

  /// Takes the children of @p next_id, which @ref next_across_lists names,
  /// and removes it with the list items and lists that leaves empty.
  void merge(ElementIdentifier element_id, ElementIdentifier next_id) const;

  /// Undoes @ref merge: puts back @p next_id with the list items and lists it
  /// emptied, and moves everything after @p after_id into it.
  void unmerge(ElementIdentifier element_id, ElementIdentifier after_id,
               ElementIdentifier next_id) const;

  void remove(ElementIdentifier element_id) const;
  /// Puts the removed element that is or holds @p element_id back.
  ElementIdentifier restore(ElementIdentifier element_id) const;

  /// An empty element of the same kind and style after @p element_id.
  ElementIdentifier insert_sibling_after(ElementIdentifier element_id) const;

  /// Cuts the spans and links above the run @p element_id around it, up to
  /// the first element of another kind, and answers the outermost of them
  /// that now holds the run alone; the run itself where none is above it.
  ElementIdentifier isolate(ElementIdentifier element_id) const;

  /// Numbers the items of every list in the top-level block of @p element_id
  /// again, and gives each its marker.
  void renumber(ElementIdentifier element_id) const;

private:
  ElementRegistry *m_registry{nullptr};

  [[nodiscard]] bool is_list_(ElementIdentifier element_id) const;
  [[nodiscard]] bool is_inline_wrapper_(ElementIdentifier element_id) const;
  void check_split_(ElementIdentifier element_id,
                    ElementIdentifier after_id) const;
  ElementIdentifier split_(ElementIdentifier element_id,
                           ElementIdentifier after_id,
                           ElementIdentifier into) const;
  ElementIdentifier split_level_(ElementIdentifier element_id,
                                 ElementIdentifier after_id) const;
  ElementIdentifier clone_shell_after_(ElementIdentifier element_id) const;
  void move_children_(ElementIdentifier element_id, ElementIdentifier after_id,
                      ElementIdentifier target_id) const;
  void remove_emptied_(ElementIdentifier holder_id) const;
  void renumber_list_(ElementIdentifier list_id) const;
};

} // namespace odr::internal::markdown
