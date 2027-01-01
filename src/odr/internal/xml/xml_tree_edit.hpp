#pragma once

#include <odr/definitions.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>

#include <odr/internal/common/element_registry.hpp>

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <pugixml.hpp>

namespace odr::internal::xml {

/// The top-level element @ref TreeEditor parks removed nodes under.
inline constexpr const char *parking_name = "odr:parked";

/// The nodes one element owns: a run spans several, everything else is one.
struct NodeSpan final {
  pugi::xml_node first;
  pugi::xml_node last;
};

/// Removes @p span and everything between its ends from the tree.
inline void remove_nodes(const NodeSpan span) {
  pugi::xml_node parent = span.first.parent();
  // the loop invalidates `last`, so where it ends is read first
  const pugi::xml_node end = span.last.next_sibling();
  for (pugi::xml_node node = span.first; node != end;) {
    const pugi::xml_node next = node.next_sibling();
    parent.remove_child(node);
    node = next;
  }
}

/// Where @ref TreeEditor keeps what it removed: a second top-level element of
/// @p node's document, which @ref print_document leaves out.
inline pugi::xml_node parking_of(const pugi::xml_node node) {
  pugi::xml_node root = node.root();
  pugi::xml_node parking = root.child(parking_name);
  return parking ? parking : root.append_child(parking_name);
}

/// Moves @p span to the end of @p target.
inline void move_nodes(const NodeSpan span, pugi::xml_node target) {
  // the moves invalidate `next_sibling`, so where the span ends is read first
  // and each step reads its own successor before it moves
  const pugi::xml_node end = span.last.next_sibling();
  for (pugi::xml_node node = span.first; node != end;) {
    const pugi::xml_node next = node.next_sibling();
    target.append_move(node);
    node = next;
  }
}

/// Splices the element tree of a registry whose elements carry a
/// `pugi::xml_node`, keeping the dom and the registry links in step. Every
/// engine holding its dom does this the same way, so nothing here names a tag.
/// The registry keeps `parked_markers()`, where what was removed sat.
template <typename Registry> class TreeEditor final {
public:
  explicit TreeEditor(Registry &registry) : m_registry{&registry} {}

  /// The nodes @p element_id owns: a run ends where its `Text` payload says,
  /// everything else is its node and the subtree under it.
  [[nodiscard]] NodeSpan node_span(const ElementIdentifier element_id) const {
    const auto &element = m_registry->element_at(element_id);
    if (element.type == ElementType::text) {
      return {element.node, m_registry->text_element_at(element_id).last};
    }
    return {element.node, element.node};
  }

  /// Removes @p element_id and its subtree; it keeps its id and stops being
  /// reachable until @ref restore brings it back.
  void remove(const ElementIdentifier element_id) const {
    const ElementType type = m_registry->element_at(element_id).type;
    // a row or a cell takes the grid's spans along, which a table edit does
    if (type == ElementType::sheet_cell || type == ElementType::table_column ||
        type == ElementType::table_row || type == ElementType::table_cell) {
      throw UnsupportedOperation();
    }
    require_owned_node_(element_id);
    remove_(element_id);
  }

  /// Removes @p element_id and frees its nodes, for a rewrite no edit takes
  /// back; its id stays taken.
  void discard(const ElementIdentifier element_id) const {
    require_owned_node_(element_id);
    const NodeSpan span = node_span(element_id);
    m_registry->unlink_child(element_id);
    m_registry->invalidate(element_id);
    remove_nodes(span);
  }

  /// Relinks a table's column chain after inserting or deleting @p count
  /// columns at @p at; @p nodes is the resulting grid, one node per column.
  void relink_columns(const ElementIdentifier table_id,
                      const std::span<const pugi::xml_node> nodes,
                      const std::size_t at, const std::size_t count,
                      const bool insert) const {
    auto &table = m_registry->table_element_at(table_id);
    std::vector<ElementIdentifier> ids;
    for (ElementIdentifier id = table.first_column_id; id != null_element_id;
         id = m_registry->element_at(id).next_sibling_id) {
      ids.push_back(id);
    }
    if (insert) {
      ids.insert(ids.begin() + at, count, null_element_id);
    } else {
      for (std::size_t i = at; i < at + count; ++i) {
        m_registry->invalidate(ids.at(i));
      }
      ids.erase(ids.begin() + at, ids.begin() + at + count);
    }
    table.first_column_id = table.last_column_id = null_element_id;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
      ElementIdentifier id = ids.at(i);
      if (id == null_element_id) {
        id = std::get<0>(
            m_registry->create_element(ElementType::table_column, nodes[i]));
      } else {
        auto &element = m_registry->element_at(id);
        element.node = nodes[i];
        element.parent_id = element.previous_sibling_id =
            element.next_sibling_id = null_element_id;
      }
      m_registry->append_column(table_id, id);
    }
  }

  /// Undoes @ref remove: puts the removed element that is or holds
  /// @p element_id back where it was, with the same ids, and returns its id.
  /// @throws std::invalid_argument if nothing removed holds @p element_id, or
  /// if the place it was removed from is gone.
  ElementIdentifier restore(const ElementIdentifier element_id) const {
    const ElementIdentifier root_id = m_registry->parked_root(element_id);
    if (root_id == null_element_id) {
      throw std::invalid_argument("element " + std::to_string(element_id) +
                                  " has not been removed");
    }
    const internal::ParkedPlace place = m_registry->unpark(root_id);
    pugi::xml_node at = m_registry->parked_markers().at(root_id);
    pugi::xml_node parent = at.parent();
    if (!place.exact || !is_between_(at, place, root_id)) {
      const bool ahead = place.next_id != null_element_id;
      const NodeSpan span =
          node_span(ahead ? place.next_id : place.previous_id);
      at = ahead ? span.first : span.last.next_sibling();
      parent = span.first.parent();
    }
    move_parked_(root_id, at, parent);
    return root_id;
  }

  /// Undoes @ref merge: puts back @p next_id, the element the merge removed,
  /// with the list items and lists it emptied, and moves everything after
  /// @p after_id into it, splitting as @ref split does. Where a list change
  /// took its place away it goes in as the copy a split makes would.
  /// @p is_locked tells a field, which no edit names, so it may follow
  /// @p after_id and still be @p element_id's own.
  void unmerge(const ElementIdentifier element_id,
               const ElementIdentifier after_id,
               const ElementIdentifier next_id,
               const std::function<bool(ElementIdentifier)> &is_locked) const {
    if (m_registry->parked_root(next_id) != m_registry->resolve_id(next_id)) {
      throw std::invalid_argument("element " + std::to_string(next_id) +
                                  " has not been removed");
    }
    check_split_(element_id, after_id);
    if (m_registry->parked_type(next_id) != ElementType::paragraph) {
      throw std::invalid_argument("TreeEditor::unmerge: not a paragraph");
    }
    const ElementIdentifier cut_id =
        m_registry->unmerge_cut(element_id, after_id, next_id, is_locked);
    const bool merged = m_registry->is_merged_into(next_id, element_id);
    const bool in_place = restore_following_(next_id, element_id, merged);
    if (!in_place) {
      const pugi::xml_node after = node_span(element_id).last;
      m_registry->unpark_after(next_id, element_id);
      move_parked_(m_registry->resolve_id(next_id), after.next_sibling(),
                   after.parent());
    }
    const std::vector<pugi::xml_node> trailing =
        drop_edges_(next_id, element_id, cut_id);
    static_cast<void>(split_(element_id, cut_id, next_id));
    move_behind_(trailing, next_id);
    if (const ElementIdentifier item_id =
            m_registry->element_at(element_id).parent_id;
        !in_place &&
        m_registry->element_at(item_id).type == ElementType::list_item) {
      static_cast<void>(split(item_id, element_id));
    }
  }

  /// Splits @p element_id after @p after_id - one of its descendants, or null
  /// to move every child - and answers the copy holding what followed. Every
  /// element on the way up is split too, and only a span, a link and a group
  /// are ones it will split through.
  ElementIdentifier split(const ElementIdentifier element_id,
                          const ElementIdentifier after_id) const {
    check_split_(element_id, after_id);
    return split_(element_id, after_id, null_element_id);
  }

  /// Cuts the parent of @p element_id around it and answers the part holding
  /// it alone; each part keeps the parent's shell.
  ElementIdentifier isolate(const ElementIdentifier element_id) const {
    ElementIdentifier holder_id = m_registry->element_at(element_id).parent_id;
    if (holder_id == null_element_id) {
      throw std::invalid_argument("TreeEditor::isolate: no parent to cut");
    }
    if (const ElementIdentifier previous_id =
            m_registry->element_at(element_id).previous_sibling_id;
        previous_id != null_element_id) {
      holder_id = split(holder_id, previous_id);
    }
    if (m_registry->element_at(element_id).next_sibling_id != null_element_id) {
      static_cast<void>(split(holder_id, element_id));
    }
    return holder_id;
  }

  /// What a merge into @p element_id takes from: its next sibling, or past the
  /// ends of the list items and lists around them, the first element of the
  /// next item that holds one or of what follows the list. Null where nothing
  /// does.
  [[nodiscard]] ElementIdentifier
  next_across_lists(const ElementIdentifier element_id) const {
    ElementIdentifier at_id = m_registry->resolve_id(element_id);
    do {
      while (m_registry->element_at(at_id).next_sibling_id == null_element_id) {
        at_id = m_registry->element_at(at_id).parent_id;
        if (at_id == null_element_id || !is_list_(at_id)) {
          return null_element_id;
        }
      }
      at_id = m_registry->element_at(at_id).next_sibling_id;
      while (is_list_(at_id) &&
             m_registry->element_at(at_id).first_child_id != null_element_id) {
        at_id = m_registry->element_at(at_id).first_child_id;
      }
    } while (is_list_(at_id));
    return at_id;
  }

  /// Takes the children of @p next_id, which @ref next_across_lists names,
  /// and removes it with the list items and lists that leaves empty.
  void merge(const ElementIdentifier element_id,
             const ElementIdentifier next_id) const {
    if (next_id == null_element_id ||
        next_across_lists(element_id) != m_registry->resolve_id(next_id)) {
      throw std::invalid_argument("TreeEditor::merge: it does not follow");
    }
    require_owned_node_(element_id, true);
    require_owned_node_(next_id, true);
    std::vector<ElementIdentifier> children = m_registry->children_of(next_id);
    move_content_(next_id, element_id);
    const ElementIdentifier holder_id =
        m_registry->element_at(next_id).parent_id;
    remove_(next_id);
    m_registry->note_merged(next_id, element_id, std::move(children));
    remove_emptied_(holder_id);
  }

  /// An empty element of the same kind after @p element_id.
  ElementIdentifier
  insert_sibling_after(const ElementIdentifier element_id) const {
    return clone_shell_after_(element_id);
  }

  /// A new `<tag>` of @p type beside @p element_id, in its parent.
  ElementIdentifier insert_beside(const ElementIdentifier element_id,
                                  const Placement where, const char *tag,
                                  const ElementType type) const {
    const NodeSpan span = node_span(element_id);
    pugi::xml_node parent = span.first.parent();
    const pugi::xml_node node =
        where == Placement::after ? parent.insert_child_after(tag, span.last)
                                  : parent.insert_child_before(tag, span.first);
    const auto &[new_id, unused] = m_registry->create_element(type, node);
    if (where == Placement::after) {
      m_registry->insert_sibling_after(element_id, new_id);
    } else {
      m_registry->insert_sibling_before(element_id, new_id);
    }
    return new_id;
  }

  /// Cuts @p element_id after @p after_id, one of its children, and answers
  /// the copy holding what followed. Unlike @ref split, nothing above moves.
  ElementIdentifier cut_after(const ElementIdentifier element_id,
                              const ElementIdentifier after_id) const {
    return split_level_(element_id, after_id);
  }

  /// Moves @p element_id beside @p anchor_id, in whichever parent that has.
  void move_beside(const ElementIdentifier element_id,
                   const ElementIdentifier anchor_id,
                   const Placement where) const {
    const NodeSpan span = node_span(element_id);
    const NodeSpan anchor = node_span(anchor_id);
    pugi::xml_node parent = anchor.first.parent();
    pugi::xml_node after = anchor.last;
    const pugi::xml_node end = span.last.next_sibling();
    for (pugi::xml_node node = span.first; node != end;) {
      const pugi::xml_node next = node.next_sibling();
      if (where == Placement::after) {
        after = parent.insert_move_after(node, after);
      } else {
        parent.insert_move_before(node, anchor.first);
      }
      node = next;
    }
    m_registry->unlink_child(element_id);
    if (where == Placement::after) {
      m_registry->insert_sibling_after(anchor_id, element_id);
    } else {
      m_registry->insert_sibling_before(anchor_id, element_id);
    }
  }

  /// Moves @p element_id to the end of @p parent_id.
  void move_into(const ElementIdentifier element_id,
                 const ElementIdentifier parent_id) const {
    move_span_(node_span(element_id), parent_id);
    relink_(element_id, parent_id);
  }

  /// A new `<tag>` of @p type at the end of @p parent_id.
  ElementIdentifier append_new(const ElementIdentifier parent_id,
                               const char *tag, const ElementType type) const {
    const pugi::xml_node node =
        m_registry->element_at(parent_id).node.append_child(tag);
    const auto &[new_id, unused] = m_registry->create_element(type, node);
    m_registry->append_child(parent_id, new_id);
    return new_id;
  }

private:
  Registry *m_registry{nullptr};

  void remove_(const ElementIdentifier element_id) const {
    const NodeSpan span = node_span(element_id);
    // an empty text node, which prints as nothing, marks the exact place,
    // also among nodes the registry does not know
    m_registry->parked_markers().emplace(
        m_registry->resolve_id(element_id),
        span.first.parent().insert_child_before(pugi::node_pcdata, span.first));
    m_registry->park(element_id);
    move_nodes(span, parking_of(span.first));
  }

  /// Whether @p marker, of @p element_id, is still between the siblings
  /// @p place names: it does not go along where a list change moves them.
  [[nodiscard]] bool is_between_(const pugi::xml_node marker,
                                 const internal::ParkedPlace &place,
                                 const ElementIdentifier element_id) const {
    if (place.previous_id == null_element_id &&
        place.next_id == null_element_id) {
      return true;
    }
    if (is_parked_(marker)) {
      return false;
    }
    const pugi::xml_node previous = place.previous_id != null_element_id
                                        ? node_span(place.previous_id).last
                                        : pugi::xml_node();
    const pugi::xml_node next = place.next_id != null_element_id
                                    ? node_span(place.next_id).first
                                    : pugi::xml_node();
    if (previous.parent() == marker.parent()) {
      pugi::xml_node at = previous.next_sibling();
      while (at && at != next && at != marker) {
        at = at.next_sibling();
      }
      return at == marker;
    }
    if (next.parent() == marker.parent()) {
      pugi::xml_node at = next.previous_sibling();
      while (at && at != marker) {
        at = at.previous_sibling();
      }
      return at == marker;
    }
    // text may sit in wrappers the registry does not know
    return m_registry->element_at(element_id).type != ElementType::list_item;
  }

  /// Moves the parked nodes of @p element_id before @p at, at the end of
  /// @p parent where that is null, and drops their marker.
  void move_parked_(const ElementIdentifier element_id, const pugi::xml_node at,
                    pugi::xml_node parent) const {
    const NodeSpan span = node_span(element_id);
    // the parking holds removed spans one after another, so the span is read
    // out before any of it moves
    std::vector<pugi::xml_node> nodes;
    for (pugi::xml_node node = span.first;; node = node.next_sibling()) {
      nodes.push_back(node);
      if (node == span.last) {
        break;
      }
    }
    for (const pugi::xml_node node : nodes) {
      if (at) {
        parent.insert_move_before(node, at);
      } else {
        parent.append_move(node);
      }
    }
    const pugi::xml_node marker = m_registry->parked_markers().at(element_id);
    m_registry->parked_markers().erase(element_id);
    marker.parent().remove_child(marker);
  }

  /// Puts the merged away @p next_id back where it was, with what held it,
  /// and answers whether it could, as it cannot once its place is gone or no
  /// longer follows @p element_id.
  /// @throws std::invalid_argument instead unless @p may_fail.
  [[nodiscard]] bool restore_following_(const ElementIdentifier next_id,
                                        const ElementIdentifier element_id,
                                        const bool may_fail) const {
    const std::optional<std::vector<ElementIdentifier>> holders =
        m_registry->parked_holders(next_id);
    if (!holders.has_value()) {
      if (!may_fail) {
        throw std::invalid_argument(
            "TreeEditor::unmerge: where the removed element sat is gone");
      }
      return false;
    }
    // the outermost first: each is linked back into the one before
    for (const ElementIdentifier holder_id : *holders | std::views::reverse) {
      restore_holder_(holder_id);
    }
    static_cast<void>(restore(next_id));
    if (next_across_lists(element_id) == m_registry->resolve_id(next_id)) {
      return true;
    }
    const ElementIdentifier holder_id =
        m_registry->element_at(next_id).parent_id;
    remove_(next_id);
    remove_emptied_(holder_id);
    if (!may_fail) {
      throw std::invalid_argument(
          "TreeEditor::unmerge: the removed element did not follow");
    }
    return false;
  }

  [[nodiscard]] bool is_list_(const ElementIdentifier element_id) const {
    const ElementType type = m_registry->element_at(element_id).type;
    return type == ElementType::list || type == ElementType::list_item;
  }

  /// Whether @p element_id is a list item that only the registry knows, on
  /// the node of the paragraph it holds, as docx builds them. A split or a
  /// removal of one changes the registry alone.
  [[nodiscard]] bool
  is_registry_item_(const ElementIdentifier element_id) const {
    const auto &element = m_registry->element_at(element_id);
    return element.type == ElementType::list_item &&
           element.first_child_id != null_element_id &&
           m_registry->element_at(element.first_child_id).node == element.node;
  }

  /// Removes @p holder_id and the lists and list items above it while each is
  /// empty. One whose node is parked already was on the node of a paragraph
  /// that went, as docx builds them, so only the registry knew it.
  void remove_emptied_(ElementIdentifier holder_id) const {
    while (holder_id != null_element_id && is_list_(holder_id) &&
           m_registry->element_at(holder_id).first_child_id ==
               null_element_id) {
      const ElementIdentifier parent_id =
          m_registry->element_at(holder_id).parent_id;
      if (is_parked_(m_registry->element_at(holder_id).node)) {
        m_registry->park(holder_id);
      } else {
        remove_(holder_id);
      }
      holder_id = parent_id;
    }
  }

  [[nodiscard]] static bool is_parked_(const pugi::xml_node node) {
    const pugi::xml_node parking = node.root().child(parking_name);
    for (pugi::xml_node at = node; at; at = at.parent()) {
      if (at == parking) {
        return true;
      }
    }
    return false;
  }

  /// Undoes one step of @ref remove_emptied_.
  void restore_holder_(const ElementIdentifier holder_id) const {
    if (m_registry->parked_markers().find(holder_id) != nullptr) {
      static_cast<void>(restore(holder_id));
    } else {
      m_registry->unpark(holder_id);
    }
  }

  /// Refuses a split of @p element_id after @p after_id that @ref split would
  /// not make, before anything moves.
  void check_split_(const ElementIdentifier element_id,
                    const ElementIdentifier after_id) const {
    if (!is_registry_item_(element_id)) {
      require_owned_node_(element_id, true);
    }
    if (after_id == null_element_id) {
      return;
    }
    const ElementIdentifier level_id =
        m_registry->element_at(after_id).parent_id;
    if (!is_ancestor_(element_id, level_id)) {
      throw std::invalid_argument(
          "TreeEditor::split: the element to split after is not a "
          "descendant");
    }
    for (ElementIdentifier at_id = level_id; at_id != element_id;
         at_id = m_registry->element_at(at_id).parent_id) {
      const ElementType type = m_registry->element_at(at_id).type;
      if (type != ElementType::span && type != ElementType::link &&
          type != ElementType::group) {
        throw UnsupportedOperation();
      }
    }
  }

  /// Does @ref split once @ref check_split_ passed. What follows the cut
  /// moves into @p into if it is not null, else into a new copy.
  ElementIdentifier split_(const ElementIdentifier element_id,
                           const ElementIdentifier after_id,
                           const ElementIdentifier into) const {
    ElementIdentifier stays_id = after_id;
    ElementIdentifier level_id =
        after_id == null_element_id
            ? element_id
            : ElementIdentifier{m_registry->element_at(after_id).parent_id};
    while (level_id != element_id) {
      if (m_registry->element_at(stays_id).next_sibling_id != null_element_id) {
        split_level_(level_id, stays_id);
      }
      stays_id = level_id;
      level_id = m_registry->element_at(level_id).parent_id;
    }
    if (into != null_element_id) {
      move_children_(element_id, stays_id, into, true);
      return into;
    }
    return split_level_(element_id, stays_id);
  }

  /// Synthetic wrappers share a node and need format-specific structural
  /// edits. A split and a merge handle a list item that does, which
  /// @p in_item allows.
  void require_owned_node_(const ElementIdentifier id,
                           const bool in_item = false) const {
    const auto &element = m_registry->element_at(id);
    if (element.parent_id != null_element_id &&
        !(in_item && is_registry_item_(element.parent_id)) &&
        m_registry->element_at(element.parent_id).node == element.node) {
      throw UnsupportedOperation();
    }
    if (element.first_child_id != null_element_id &&
        m_registry->element_at(element.first_child_id).node == element.node) {
      throw UnsupportedOperation();
    }
  }

  /// A copy of @p element_id right after it, with what the format says about
  /// it and none of its content.
  ElementIdentifier clone_shell_after_(const ElementIdentifier element_id,
                                       const bool in_item = false) const {
    require_owned_node_(element_id, in_item);
    const pugi::xml_node node = m_registry->element_at(element_id).node;
    const ElementType type = m_registry->element_at(element_id).type;

    pugi::xml_node copy = node.parent().insert_child_after(
        node.name(), node_span(element_id).last);
    for (const pugi::xml_attribute attribute : node.attributes()) {
      copy.append_copy(attribute);
    }
    const pugi::xml_node content = first_child_node_(element_id);
    for (pugi::xml_node child = node.first_child(); child && child != content;
         child = child.next_sibling()) {
      if (is_shell_(child)) {
        copy.append_copy(child);
      }
    }

    const auto &[copy_id, unused] = m_registry->create_element(type, copy);
    m_registry->insert_sibling_after(element_id, copy_id);
    return copy_id;
  }

  /// Copies @p element_id's shell and moves what follows @p after_id into it.
  ElementIdentifier split_level_(const ElementIdentifier element_id,
                                 const ElementIdentifier after_id) const {
    if (is_registry_item_(element_id)) {
      return split_registry_item_(element_id, after_id);
    }
    // what ends after the last child ends after it still
    const std::vector<pugi::xml_node> trailing = tail_nodes_(element_id);
    const ElementIdentifier copy_id = clone_shell_after_(element_id, true);
    move_children_(element_id, after_id, copy_id);
    move_behind_(trailing, copy_id);
    return copy_id;
  }

  /// @ref split_level_ of a list item on the node of the paragraph it holds:
  /// the new item is on the node of the first child that moves.
  ElementIdentifier
  split_registry_item_(const ElementIdentifier element_id,
                       const ElementIdentifier after_id) const {
    const ElementIdentifier first_id =
        after_id == null_element_id
            ? m_registry->element_at(element_id).first_child_id
            : m_registry->element_at(after_id).next_sibling_id;
    if (first_id == null_element_id) {
      throw std::invalid_argument(
          "TreeEditor::split: a list item needs a paragraph to hold");
    }
    const auto &[copy_id, unused] = m_registry->create_element(
        ElementType::list_item, m_registry->element_at(first_id).node);
    m_registry->insert_sibling_after(element_id, copy_id);
    for (ElementIdentifier child_id = first_id; child_id != null_element_id;) {
      const ElementIdentifier next_id =
          m_registry->element_at(child_id).next_sibling_id;
      relink_(child_id, copy_id);
      child_id = next_id;
    }
    return copy_id;
  }

  /// Moves the children of @p element_id after @p after_id - all of them where
  /// that is null - to the end of @p target_id.
  void move_children_(const ElementIdentifier element_id,
                      const ElementIdentifier after_id,
                      const ElementIdentifier target_id,
                      const bool unmerging = false) const {
    std::vector<ElementIdentifier> children;
    for (ElementIdentifier child_id =
             after_id == null_element_id
                 ? m_registry->element_at(element_id).first_child_id
                 : m_registry->element_at(after_id).next_sibling_id;
         child_id != null_element_id;
         child_id = m_registry->element_at(child_id).next_sibling_id) {
      children.push_back(child_id);
    }
    if (children.empty()) {
      return;
    }
    // the markers of removed children around and between them go along, so
    // a restore after the move lands between the same neighbours
    NodeSpan span{node_span(children.front()).first,
                  node_span(children.back()).last};
    if (span.first.parent() == span.last.parent()) {
      // An unmerge also takes markers of children originally removed from
      // its restored paragraph; markers of the paragraph before it stay.
      while (is_marker_(span.first.previous_sibling()) &&
             (unmerging
                  ? marker_parent_(span.first.previous_sibling()) == target_id
                  : after_id == null_element_id)) {
        span.first = span.first.previous_sibling();
      }
      while (is_marker_(span.last.next_sibling())) {
        span.last = span.last.next_sibling();
      }
      move_span_(span, target_id);
      for (const ElementIdentifier child_id : children) {
        relink_(child_id, target_id);
      }
      return;
    }
    // each lands after the one before, so each is linked before the next
    for (const ElementIdentifier child_id : children) {
      move_span_(node_span(child_id), target_id);
      relink_(child_id, target_id);
    }
  }

  /// Whether @p node says how its parent looks rather than what it holds.
  [[nodiscard]] static bool is_shell_(const pugi::xml_node node) {
    static constexpr std::array<std::string_view, 5> names{
        "w:pPr", "w:rPr", "a:pPr", "a:rPr", "a:endParaRPr"};
    return std::ranges::contains(names, std::string_view(node.name()));
  }

  /// The elements of @p element_id's node the registry does not know ahead of
  /// its first child, or after its last: ends of bookmarks and of commented
  /// ranges, and what is not modelled.
  [[nodiscard]] std::vector<pugi::xml_node>
  edge_nodes_(const ElementIdentifier element_id, const bool leading) const {
    const auto &element = m_registry->element_at(element_id);
    const pugi::xml_node node = element.node;
    pugi::xml_node at = node.first_child();
    pugi::xml_node end;
    if (element.first_child_id != null_element_id) {
      const pugi::xml_node first = node_span(element.first_child_id).first;
      const pugi::xml_node last = node_span(element.last_child_id).last;
      if (first.parent() != node || last.parent() != node) {
        return {};
      }
      at = leading ? at : last.next_sibling();
      end = leading ? first : pugi::xml_node();
    } else if (!leading) {
      return {};
    }
    std::vector<pugi::xml_node> result;
    for (; at && at != end; at = at.next_sibling()) {
      if (at.type() == pugi::node_element && !is_shell_(at)) {
        result.push_back(at);
      }
    }
    return result;
  }

  /// What follows the last child of @p element_id: its trailing
  /// @ref edge_nodes_ and the markers among them.
  [[nodiscard]] std::vector<pugi::xml_node>
  tail_nodes_(const ElementIdentifier element_id) const {
    const ElementIdentifier last_id =
        m_registry->element_at(element_id).last_child_id;
    if (last_id == null_element_id) {
      return {};
    }
    const pugi::xml_node last = node_span(last_id).last;
    if (last.parent() != m_registry->element_at(element_id).node) {
      return {};
    }
    std::vector<pugi::xml_node> result;
    for (pugi::xml_node at = last.next_sibling(); at; at = at.next_sibling()) {
      if (is_marker_(at) ||
          (at.type() == pugi::node_element && !is_shell_(at))) {
        result.push_back(at);
      }
    }
    return result;
  }

  /// Moves the children of @p next_id to the end of @p element_id, between
  /// copies of its @ref edge_nodes_. It keeps its own, for @ref drop_edges_.
  void move_content_(const ElementIdentifier next_id,
                     const ElementIdentifier element_id) const {
    const std::vector<pugi::xml_node> leading = edge_nodes_(next_id, true);
    const std::vector<pugi::xml_node> trailing = tail_nodes_(next_id);
    pugi::xml_node target = m_registry->element_at(element_id).node;
    const ElementIdentifier first_id =
        m_registry->element_at(next_id).first_child_id;
    move_children_(next_id, null_element_id, element_id);

    if (first_id != null_element_id) {
      const pugi::xml_node first = node_span(first_id).first;
      for (const pugi::xml_node node : leading) {
        first.parent().insert_copy_before(node, first);
      }
      pugi::xml_node last =
          node_span(m_registry->element_at(element_id).last_child_id).last;
      for (const pugi::xml_node node : trailing) {
        // a marker is where a removed element comes back, so it goes along
        last = is_marker_(node) ? last.parent().insert_move_after(node, last)
                                : last.parent().insert_copy_after(node, last);
      }
      return;
    }
    const pugi::xml_node close = target.child("a:endParaRPr");
    for (const pugi::xml_node node : leading) {
      if (close) {
        target.insert_copy_before(node, close);
      } else {
        target.append_copy(node);
      }
    }
  }

  /// Whether both hold the same names, attributes and text.
  [[nodiscard]] static bool same_node_(const pugi::xml_node a,
                                       const pugi::xml_node b) {
    pugi::xml_attribute left = a.first_attribute();
    pugi::xml_attribute right = b.first_attribute();
    while (left && right && std::string_view(left.name()) == right.name() &&
           std::string_view(left.value()) == right.value()) {
      left = left.next_attribute();
      right = right.next_attribute();
    }
    if (left || right || a.type() != b.type() ||
        std::string_view(a.name()) != b.name() ||
        std::string_view(a.value()) != b.value()) {
      return false;
    }
    pugi::xml_node in_a = a.first_child();
    pugi::xml_node in_b = b.first_child();
    while (in_a && in_b && same_node_(in_a, in_b)) {
      in_a = in_a.next_sibling();
      in_b = in_b.next_sibling();
    }
    return !in_a && !in_b;
  }

  /// Removes from @p element_id the copies @ref move_content_ made around what
  /// follows @p after_id, or none where they are not those of @p next_id.
  /// Answers what goes after the content @p next_id gets back: nodes of its
  /// own, and the markers among the copies.
  [[nodiscard]] std::vector<pugi::xml_node>
  drop_edges_(const ElementIdentifier next_id,
              const ElementIdentifier element_id,
              const ElementIdentifier after_id) const {
    const std::vector<pugi::xml_node> own = edge_nodes_(next_id, true);
    ElementIdentifier cut_id = after_id;
    while (cut_id != null_element_id &&
           m_registry->element_at(cut_id).parent_id !=
               m_registry->resolve_id(element_id)) {
      cut_id = m_registry->element_at(cut_id).parent_id;
    }
    const ElementIdentifier first_id =
        cut_id == null_element_id
            ? m_registry->element_at(element_id).first_child_id
            : m_registry->element_at(cut_id).next_sibling_id;

    const bool empty =
        m_registry->element_at(element_id).first_child_id == null_element_id;
    std::vector<pugi::xml_node> copies = edge_nodes_(element_id, empty);
    std::vector<pugi::xml_node> tail;
    std::size_t trailing = 0;
    if (first_id != null_element_id) {
      tail = tail_nodes_(element_id);
      trailing = copies.size();
      for (pugi::xml_node at = node_span(first_id).first.previous_sibling();
           at && copies.size() < own.size(); at = at.previous_sibling()) {
        if (at.type() == pugi::node_element) {
          copies.insert(copies.begin(), at);
        }
      }
    } else if (copies.size() > own.size()) {
      copies.erase(copies.begin(), copies.end() - own.size());
    }
    if (!std::ranges::equal(copies, own, same_node_)) {
      return {};
    }
    auto kept = own.end() - trailing;
    for (pugi::xml_node &node : tail) {
      if (!is_marker_(node)) {
        node = *kept++;
      }
    }
    for (pugi::xml_node copy : copies) {
      copy.parent().remove_child(copy);
    }
    return tail;
  }

  /// Moves @p nodes, of @p element_id, to right after its last child.
  void move_behind_(const std::span<const pugi::xml_node> nodes,
                    const ElementIdentifier element_id) const {
    const ElementIdentifier last_id =
        m_registry->element_at(element_id).last_child_id;
    if (last_id == null_element_id) {
      return;
    }
    pugi::xml_node last = node_span(last_id).last;
    for (const pugi::xml_node node : nodes) {
      last = last.parent().insert_move_after(node, last);
    }
  }

  void relink_(const ElementIdentifier child_id,
               const ElementIdentifier target_id) const {
    m_registry->unlink_child(child_id);
    m_registry->append_child(target_id, child_id);
  }

  /// Whether @p node is the empty text node @ref remove leaves.
  [[nodiscard]] static bool is_marker_(const pugi::xml_node node) {
    return node.type() == pugi::node_pcdata && *node.value() == '\0';
  }

  [[nodiscard]] ElementIdentifier
  marker_parent_(const pugi::xml_node marker) const {
    for (const auto &[id, node] : m_registry->parked_markers()) {
      if (node == marker) {
        return m_registry->parked_parent(id);
      }
    }
    return null_element_id;
  }

  /// Moves @p span to the end of @p target_id's content: after its last
  /// child, or ahead of what closes an element of no content, as
  /// `a:endParaRPr` closes an `a:p`. Before the registry links it.
  void move_span_(const NodeSpan span,
                  const ElementIdentifier target_id) const {
    pugi::xml_node target = m_registry->element_at(target_id).node;
    const ElementIdentifier last_id =
        m_registry->element_at(target_id).last_child_id;
    pugi::xml_node after =
        last_id != null_element_id ? node_span(last_id).last : pugi::xml_node();
    const ElementType type = m_registry->element_at(target_id).type;
    // past the ends of ranges too, in what holds text
    const bool in_text =
        after.parent() == target &&
        (type == ElementType::paragraph || type == ElementType::span ||
         type == ElementType::link);
    while (after && (is_marker_(after.next_sibling()) ||
                     (in_text && after.next_sibling() &&
                      !is_shell_(after.next_sibling())))) {
      after = after.next_sibling();
    }
    const pugi::xml_node close = target.child("a:endParaRPr");
    // the moves invalidate `next_sibling`, so where the span ends is read
    // first and each step reads its own successor before it moves
    const pugi::xml_node end = span.last.next_sibling();
    for (pugi::xml_node node = span.first; node != end;) {
      const pugi::xml_node next = node.next_sibling();
      if (after) {
        after = after.parent().insert_move_after(node, after);
      } else if (close) {
        target.insert_move_before(node, close);
      } else {
        target.append_move(node);
      }
      node = next;
    }
  }

  /// Whether @p element_id is @p at_id or one of the elements above it.
  [[nodiscard]] bool is_ancestor_(const ElementIdentifier element_id,
                                  const ElementIdentifier at_id) const {
    for (ElementIdentifier walk_id = at_id; walk_id != null_element_id;
         walk_id = m_registry->element_at(walk_id).parent_id) {
      if (walk_id == element_id) {
        return true;
      }
    }
    return false;
  }

  /// The node @p element_id's first child starts at, null where it has none.
  [[nodiscard]] pugi::xml_node
  first_child_node_(const ElementIdentifier element_id) const {
    const ElementIdentifier child_id =
        m_registry->element_at(element_id).first_child_id;
    return child_id == null_element_id ? pugi::xml_node()
                                       : node_span(child_id).first;
  }
};

} // namespace odr::internal::xml
