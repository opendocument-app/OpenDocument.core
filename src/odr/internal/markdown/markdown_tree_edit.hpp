#pragma once

#include <odr/definitions.hpp>
#include <odr/document_element.hpp>

#include <cstdint>
#include <optional>

namespace odr::internal::markdown {

class ElementRegistry;

/// The list the paragraph @p paragraph_id is an item of, none where it is in
/// none. Markdown has no list styles, so none is stated.
[[nodiscard]] std::optional<ParagraphList>
paragraph_list(const ElementRegistry &registry, ElementIdentifier paragraph_id);
/// The start of the list @p paragraph_id opens; none where it opens none.
[[nodiscard]] std::optional<std::uint32_t>
list_start(const ElementRegistry &registry, ElementIdentifier paragraph_id);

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
  /// next item that holds one or of what follows the list. Null where nothing
  /// does.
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

  /// Puts @p paragraph_id into @p list, or takes it out of its list where
  /// that is none, as `Paragraph::set_list` says: the list a level joins has
  /// the kind of the list it is in.
  void set_list(ElementIdentifier paragraph_id,
                const std::optional<ParagraphList> &list) const;
  /// `Paragraph::set_list_start`: a start cuts the list where the item is not
  /// its first.
  void set_list_start(ElementIdentifier paragraph_id,
                      std::optional<std::uint32_t> start) const;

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
  /// Links the merged away @p next_id back where it was, with what held it,
  /// and answers whether it could; throws instead unless @p may_fail.
  [[nodiscard]] bool unpark_following_(ElementIdentifier next_id,
                                       ElementIdentifier element_id,
                                       bool may_fail) const;
  void remove_emptied_(ElementIdentifier holder_id) const;
  void renumber_list_(ElementIdentifier list_id) const;
  [[nodiscard]] bool is_item_(ElementIdentifier element_id) const;
  [[nodiscard]] bool is_list_of_(ElementIdentifier element_id,
                                 ListType type) const;
  [[nodiscard]] std::uint32_t depth_(ElementIdentifier item_id) const;
  /// The item that holds what sits right before @p paragraph_id, or is there
  /// itself where it is empty; null where that is in no list.
  [[nodiscard]] ElementIdentifier
  item_before_(ElementIdentifier paragraph_id) const;
  [[nodiscard]] ElementIdentifier top_list_(ElementIdentifier element_id) const;
  ElementIdentifier new_list_(ListType type) const;
  void leave_(ElementIdentifier paragraph_id) const;
  void join_(ElementIdentifier paragraph_id, ListType type,
             std::uint32_t level) const;
  [[nodiscard]] bool continues_(ElementIdentifier list_id,
                                ElementIdentifier next_id) const;
  void join_lists_(ElementIdentifier list_id, ElementIdentifier next_id) const;
  void move_into_(ElementIdentifier element_id,
                  ElementIdentifier parent_id) const;
};

} // namespace odr::internal::markdown
