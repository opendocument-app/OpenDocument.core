#pragma once

#include <odr/definitions.hpp>
#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>

#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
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
    m_registry->unpark(root_id);
    const pugi::xml_node marker = m_registry->parked_markers().at(root_id);
    m_registry->parked_markers().erase(root_id);
    const NodeSpan span = node_span(root_id);
    // the parking holds removed spans one after another, so the span is read
    // out before any of it moves
    std::vector<pugi::xml_node> nodes;
    for (pugi::xml_node node = span.first;; node = node.next_sibling()) {
      nodes.push_back(node);
      if (node == span.last) {
        break;
      }
    }
    pugi::xml_node parent = marker.parent();
    for (const pugi::xml_node node : nodes) {
      parent.insert_move_before(node, marker);
    }
    parent.remove_child(marker);
    return root_id;
  }

  /// Undoes @ref merge: puts back @p next_id, the element the merge removed,
  /// with the list items and lists it emptied, and moves everything after
  /// @p after_id into it, splitting as @ref split does.
  void unmerge(const ElementIdentifier element_id,
               const ElementIdentifier after_id,
               const ElementIdentifier next_id) const {
    if (m_registry->parked_root(next_id) != m_registry->resolve_id(next_id)) {
      throw std::invalid_argument("element " + std::to_string(next_id) +
                                  " has not been removed");
    }
    check_split_(element_id, after_id);
    if (m_registry->parked_type(next_id) != ElementType::paragraph) {
      throw std::invalid_argument("TreeEditor::unmerge: not a paragraph");
    }
    // the outermost first: each is linked back into the one before
    std::vector<ElementIdentifier> holders;
    for (ElementIdentifier holder_id = m_registry->parked_parent(next_id);
         holder_id != null_element_id &&
         m_registry->parked_root(holder_id) == holder_id;
         holder_id = m_registry->parked_parent(holder_id)) {
      holders.push_back(holder_id);
    }
    for (const ElementIdentifier holder_id : holders | std::views::reverse) {
      restore_holder_(holder_id);
    }
    static_cast<void>(restore(next_id));
    if (next_across_lists(element_id) != m_registry->resolve_id(next_id)) {
      const ElementIdentifier holder_id =
          m_registry->element_at(next_id).parent_id;
      remove_(next_id);
      remove_emptied_(holder_id);
      throw std::invalid_argument(
          "TreeEditor::unmerge: the removed element did not follow");
    }
    static_cast<void>(split_(element_id, after_id, next_id));
  }

  /// Splits @p element_id after @p after_id - one of its descendants, or null
  /// to move every child - and answers the copy holding what followed. Every
  /// element on the way up is split too, and only a span and a link are ones
  /// it will split through.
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
  /// next item or of what follows the list. Null where nothing does.
  [[nodiscard]] ElementIdentifier
  next_across_lists(const ElementIdentifier element_id) const {
    ElementIdentifier at_id = m_registry->resolve_id(element_id);
    while (m_registry->element_at(at_id).next_sibling_id == null_element_id) {
      at_id = m_registry->element_at(at_id).parent_id;
      if (at_id == null_element_id || !is_list_(at_id)) {
        return null_element_id;
      }
    }
    ElementIdentifier next_id = m_registry->element_at(at_id).next_sibling_id;
    while (next_id != null_element_id && is_list_(next_id)) {
      next_id = m_registry->element_at(next_id).first_child_id;
    }
    return next_id;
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
    move_children_(next_id, null_element_id, element_id);
    const ElementIdentifier holder_id =
        m_registry->element_at(next_id).parent_id;
    remove_(next_id);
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
      if (type != ElementType::span && type != ElementType::link) {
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
      move_children_(element_id, stays_id, into);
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
    // `w:pPr`, `w:rPr` and their like sit ahead of the first child the
    // registry knows, which is where the content starts and they end
    const pugi::xml_node content = first_child_node_(element_id);
    for (pugi::xml_node child = node.first_child(); child && child != content;
         child = child.next_sibling()) {
      copy.append_copy(child);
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
    const ElementIdentifier copy_id = clone_shell_after_(element_id, true);
    move_children_(element_id, after_id, copy_id);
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
                      const ElementIdentifier target_id) const {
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
      // a marker between the cut and the first moved child stays: restoring
      // its element needs the cut undone first anyway
      while (after_id == null_element_id &&
             is_marker_(span.first.previous_sibling())) {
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

  void relink_(const ElementIdentifier child_id,
               const ElementIdentifier target_id) const {
    m_registry->unlink_child(child_id);
    m_registry->append_child(target_id, child_id);
  }

  /// Whether @p node is the empty text node @ref remove leaves.
  [[nodiscard]] static bool is_marker_(const pugi::xml_node node) {
    return node.type() == pugi::node_pcdata && *node.value() == '\0';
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
    while (after && is_marker_(after.next_sibling())) {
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
