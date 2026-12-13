#include <odr/internal/markdown/markdown_tree_edit.hpp>

#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>

#include <odr/internal/markdown/markdown_element_registry.hpp>

#include <ranges>
#include <stdexcept>
#include <string>
#include <vector>

namespace odr::internal::markdown {

ElementIdentifier TreeEditor::split(const ElementIdentifier element_id,
                                    const ElementIdentifier after_id) const {
  check_split_(element_id, after_id);
  m_registry->mark_edited(element_id);
  return split_(element_id, after_id, null_element_id);
}

ElementIdentifier
TreeEditor::next_across_lists(const ElementIdentifier element_id) const {
  ElementIdentifier at_id = element_id;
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

void TreeEditor::merge(const ElementIdentifier element_id,
                       const ElementIdentifier next_id) const {
  if (next_id == null_element_id || next_across_lists(element_id) != next_id) {
    throw std::invalid_argument("markdown::TreeEditor::merge: no next");
  }
  m_registry->mark_edited(element_id);
  m_registry->mark_edited(next_id);
  move_children_(next_id, null_element_id, element_id);
  const ElementIdentifier holder_id = m_registry->element_at(next_id).parent_id;
  m_registry->park(next_id);
  remove_emptied_(holder_id);
  renumber(element_id);
}

void TreeEditor::unmerge(const ElementIdentifier element_id,
                         const ElementIdentifier after_id,
                         const ElementIdentifier next_id) const {
  if (m_registry->parked_root(next_id) != next_id) {
    throw std::invalid_argument("element " + std::to_string(next_id) +
                                " has not been removed");
  }
  check_split_(element_id, after_id);
  // the outermost first: each is linked back into the one before
  std::vector<ElementIdentifier> holders;
  for (ElementIdentifier holder_id = m_registry->parked_parent(next_id);
       holder_id != null_element_id &&
       m_registry->parked_root(holder_id) == holder_id;
       holder_id = m_registry->parked_parent(holder_id)) {
    holders.push_back(holder_id);
  }
  for (const ElementIdentifier holder_id : holders | std::views::reverse) {
    m_registry->unpark(holder_id);
  }
  m_registry->unpark(next_id);
  if (next_across_lists(element_id) != next_id) {
    const ElementIdentifier holder_id =
        m_registry->element_at(next_id).parent_id;
    m_registry->park(next_id);
    remove_emptied_(holder_id);
    throw std::invalid_argument(
        "markdown::TreeEditor::unmerge: the removed element did not follow");
  }
  m_registry->mark_edited(element_id);
  m_registry->mark_edited(next_id);
  static_cast<void>(split_(element_id, after_id, next_id));
  renumber(element_id);
  renumber(next_id);
}

void TreeEditor::remove(const ElementIdentifier element_id) const {
  const ElementType type = m_registry->element_at(element_id).type;
  if (type == ElementType::table_column || type == ElementType::table_row ||
      type == ElementType::table_cell) {
    throw UnsupportedOperation();
  }
  // a top-level block goes with its source, and a restore brings it back
  if (m_registry->top_level_block(element_id) != element_id) {
    m_registry->mark_edited(element_id);
  }
  const ElementIdentifier parent_id =
      m_registry->element_at(element_id).parent_id;
  m_registry->park(element_id);
  renumber(parent_id);
}

ElementIdentifier
TreeEditor::restore(const ElementIdentifier element_id) const {
  const ElementIdentifier root_id = m_registry->parked_root(element_id);
  if (root_id == null_element_id) {
    throw std::invalid_argument("element " + std::to_string(element_id) +
                                " has not been removed");
  }
  m_registry->unpark(root_id);
  if (m_registry->top_level_block(root_id) != root_id) {
    m_registry->mark_edited(root_id);
  }
  renumber(root_id);
  return root_id;
}

ElementIdentifier
TreeEditor::insert_sibling_after(const ElementIdentifier element_id) const {
  const ElementIdentifier copy_id = clone_shell_after_(element_id);
  m_registry->mark_edited(element_id);
  return copy_id;
}

ElementIdentifier
TreeEditor::isolate(const ElementIdentifier element_id) const {
  ElementIdentifier top_id = element_id;
  while (is_inline_wrapper_(m_registry->element_at(top_id).parent_id)) {
    top_id = m_registry->element_at(top_id).parent_id;
  }
  if (top_id == element_id) {
    return element_id;
  }
  m_registry->mark_edited(element_id);
  // the deepest one with something before it is where the first cut goes
  for (ElementIdentifier at_id = element_id; at_id != top_id;
       at_id = m_registry->element_at(at_id).parent_id) {
    if (const ElementIdentifier previous_id =
            m_registry->element_at(at_id).previous_sibling_id;
        previous_id != null_element_id) {
      top_id = split_(top_id, previous_id, null_element_id);
      break;
    }
  }
  for (ElementIdentifier at_id = element_id; at_id != top_id;
       at_id = m_registry->element_at(at_id).parent_id) {
    if (m_registry->element_at(at_id).next_sibling_id != null_element_id) {
      static_cast<void>(split_(top_id, element_id, null_element_id));
      break;
    }
  }
  return top_id;
}

void TreeEditor::renumber(const ElementIdentifier element_id) const {
  const ElementIdentifier block_id = m_registry->top_level_block(element_id);
  if (block_id == null_element_id) {
    return;
  }
  std::vector<ElementIdentifier> pending{block_id};
  while (!pending.empty()) {
    const ElementIdentifier at_id = pending.back();
    pending.pop_back();
    if (m_registry->element_at(at_id).type == ElementType::list) {
      renumber_list_(at_id);
    }
    for (ElementIdentifier child_id =
             m_registry->element_at(at_id).first_child_id;
         child_id != null_element_id;
         child_id = m_registry->element_at(child_id).next_sibling_id) {
      pending.push_back(child_id);
    }
  }
}

bool TreeEditor::is_list_(const ElementIdentifier element_id) const {
  const ElementType type = m_registry->element_at(element_id).type;
  return type == ElementType::list || type == ElementType::list_item;
}

bool TreeEditor::is_inline_wrapper_(const ElementIdentifier element_id) const {
  if (element_id == null_element_id) {
    return false;
  }
  const ElementType type = m_registry->element_at(element_id).type;
  return type == ElementType::span || type == ElementType::link;
}

void TreeEditor::check_split_(const ElementIdentifier element_id,
                              const ElementIdentifier after_id) const {
  if (after_id == null_element_id) {
    return;
  }
  ElementIdentifier at_id = m_registry->element_at(after_id).parent_id;
  for (; at_id != element_id; at_id = m_registry->element_at(at_id).parent_id) {
    if (at_id == null_element_id) {
      throw std::invalid_argument(
          "markdown::TreeEditor::split: the element to split after is not a "
          "descendant");
    }
    if (!is_inline_wrapper_(at_id)) {
      throw UnsupportedOperation();
    }
  }
}

ElementIdentifier TreeEditor::split_(const ElementIdentifier element_id,
                                     const ElementIdentifier after_id,
                                     const ElementIdentifier into) const {
  ElementIdentifier stays_id = after_id;
  ElementIdentifier level_id =
      after_id == null_element_id
          ? element_id
          : ElementIdentifier{m_registry->element_at(after_id).parent_id};
  while (level_id != element_id) {
    if (m_registry->element_at(stays_id).next_sibling_id != null_element_id) {
      static_cast<void>(split_level_(level_id, stays_id));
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

ElementIdentifier
TreeEditor::split_level_(const ElementIdentifier element_id,
                         const ElementIdentifier after_id) const {
  const ElementIdentifier copy_id = clone_shell_after_(element_id);
  move_children_(element_id, after_id, copy_id);
  return copy_id;
}

ElementIdentifier
TreeEditor::clone_shell_after_(const ElementIdentifier element_id) const {
  const ElementType type = m_registry->element_at(element_id).type;
  ElementIdentifier copy_id = null_element_id;
  switch (type) {
  case ElementType::link: {
    const auto [id, element, link] = m_registry->create_link_element();
    link.href = m_registry->link_element_at(element_id).href;
    copy_id = id;
  } break;
  case ElementType::list: {
    const auto [id, element, list] = m_registry->create_list_element();
    list = m_registry->list_element_at(element_id);
    copy_id = id;
  } break;
  case ElementType::list_item: {
    const auto [id, element, item] = m_registry->create_list_item_element();
    // a new task is not done yet
    if (m_registry->list_item_element_at(element_id).checked.has_value()) {
      item.checked = false;
    }
    copy_id = id;
  } break;
  case ElementType::paragraph:
  case ElementType::span:
    copy_id = std::get<0>(m_registry->create_element(type));
    break;
  default:
    throw UnsupportedOperation();
  }
  m_registry->set_element_text_style_index(
      copy_id, m_registry->element_text_style_index(element_id));
  m_registry->set_element_paragraph_style_index(
      copy_id, m_registry->element_paragraph_style_index(element_id));
  m_registry->insert_sibling_after(element_id, copy_id);
  return copy_id;
}

void TreeEditor::move_children_(const ElementIdentifier element_id,
                                const ElementIdentifier after_id,
                                const ElementIdentifier target_id) const {
  for (ElementIdentifier child_id =
           after_id == null_element_id
               ? m_registry->element_at(element_id).first_child_id
               : m_registry->element_at(after_id).next_sibling_id;
       child_id != null_element_id;) {
    const ElementIdentifier next_id =
        m_registry->element_at(child_id).next_sibling_id;
    m_registry->unlink_child(child_id);
    m_registry->append_child(target_id, child_id);
    child_id = next_id;
  }
}

void TreeEditor::remove_emptied_(ElementIdentifier holder_id) const {
  while (holder_id != null_element_id && is_list_(holder_id) &&
         m_registry->element_at(holder_id).first_child_id == null_element_id) {
    const ElementIdentifier parent_id =
        m_registry->element_at(holder_id).parent_id;
    m_registry->park(holder_id);
    holder_id = parent_id;
  }
}

void TreeEditor::renumber_list_(const ElementIdentifier list_id) const {
  const ElementRegistry::List &list = m_registry->list_element_at(list_id);
  std::uint32_t number = list.start;
  for (ElementIdentifier item_id =
           m_registry->element_at(list_id).first_child_id;
       item_id != null_element_id;
       item_id = m_registry->element_at(item_id).next_sibling_id, ++number) {
    ElementRegistry::ListItem &item = m_registry->list_item_element_at(item_id);
    if (list.type == ListType::ordered) {
      item.number = number;
      item.marker = std::to_string(number) + list.mark;
    } else {
      item.marker = "•";
    }
    if (item.checked.has_value()) {
      item.marker = *item.checked ? "☑" : "☐";
    }
  }
}

} // namespace odr::internal::markdown
