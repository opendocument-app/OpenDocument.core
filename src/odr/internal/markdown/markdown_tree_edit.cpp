#include <odr/internal/markdown/markdown_tree_edit.hpp>

#include <odr/document_element.hpp>
#include <odr/exceptions.hpp>

#include <odr/internal/markdown/markdown_element_registry.hpp>

#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace odr::internal::markdown {

namespace {

bool is_item(const ElementRegistry &registry,
             const ElementIdentifier element_id) {
  return element_id != null_element_id &&
         registry.element_at(element_id).type == ElementType::list_item;
}

std::uint32_t depth(const ElementRegistry &registry,
                    const ElementIdentifier item_id) {
  std::uint32_t result = 0;
  for (ElementIdentifier at_id =
           registry.element_at(registry.element_at(item_id).parent_id)
               .parent_id;
       is_item(registry, at_id);
       at_id = registry.element_at(registry.element_at(at_id).parent_id)
                   .parent_id) {
    ++result;
  }
  return result;
}

} // namespace

ElementIdentifier TreeEditor::split(const ElementIdentifier element_id,
                                    const ElementIdentifier after_id) const {
  check_split_(element_id, after_id);
  m_registry->mark_edited(element_id);
  return split_(element_id, after_id, null_element_id);
}

ElementIdentifier
TreeEditor::next_across_lists(const ElementIdentifier element_id) const {
  ElementIdentifier at_id = element_id;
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

void TreeEditor::merge(const ElementIdentifier element_id,
                       const ElementIdentifier next_id) const {
  if (next_id == null_element_id || next_across_lists(element_id) != next_id) {
    throw std::invalid_argument("markdown::TreeEditor::merge: no next");
  }
  m_registry->mark_edited(element_id);
  m_registry->mark_edited(next_id);
  std::vector<ElementIdentifier> children = m_registry->children_of(next_id);
  move_children_(next_id, null_element_id, element_id);
  const ElementIdentifier holder_id = m_registry->element_at(next_id).parent_id;
  m_registry->park(next_id);
  m_registry->note_merged(next_id, element_id, std::move(children));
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
  if (m_registry->parked_type(next_id) != ElementType::paragraph) {
    throw std::invalid_argument(
        "markdown::TreeEditor::unmerge: not a paragraph");
  }
  const ElementIdentifier cut_id =
      m_registry->unmerge_cut(element_id, after_id, next_id);
  const bool merged = m_registry->is_merged_into(next_id, element_id);
  const bool in_place = unpark_following_(next_id, element_id, merged);
  if (!in_place) {
    m_registry->unpark_after(next_id, element_id);
  }
  m_registry->mark_edited(element_id);
  m_registry->mark_edited(next_id);
  static_cast<void>(split_(element_id, cut_id, next_id));
  if (const ElementIdentifier item_id =
          m_registry->element_at(element_id).parent_id;
      !in_place && is_item(*m_registry, item_id)) {
    static_cast<void>(split_level_(item_id, element_id));
  }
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

void TreeEditor::set_list(const ElementIdentifier paragraph_id,
                          const std::optional<ParagraphList> &list) const {
  if (m_registry->element_at(paragraph_id).type != ElementType::paragraph) {
    throw std::invalid_argument("only a paragraph is a list item");
  }
  // a table cell holds a line, and a code block lines of code
  for (ElementIdentifier at_id = m_registry->element_at(paragraph_id).parent_id;
       at_id != null_element_id;
       at_id = m_registry->element_at(at_id).parent_id) {
    if (m_registry->element_at(at_id).type == ElementType::table_cell ||
        m_registry->code_block_element(at_id) != nullptr) {
      throw UnsupportedOperation();
    }
  }
  const std::optional<ParagraphList> current =
      markdown::paragraph_list(*m_registry, paragraph_id);
  if (list.has_value() && current.has_value() &&
      current->type() == list->type() && current->level() == list->level()) {
    return;
  }
  if (list.has_value() && list->level() > 0) {
    // the item before it is at most one level higher, in lists of any kind
    const ElementIdentifier item_id = item_before_(paragraph_id);
    // and in the list right before it, once it is out of its own
    const ElementIdentifier top_id = top_list_(item_id);
    const ElementIdentifier own_id =
        top_list_(m_registry->element_at(paragraph_id).parent_id);
    // an item that holds nothing takes no list: taking that back would drop
    // the item, and with it the place of a paragraph removed from it
    if (item_id == null_element_id || depth_(item_id) + 1 < list->level() ||
        (depth_(item_id) < list->level() &&
         m_registry->element_at(item_id).first_child_id == null_element_id) ||
        (top_id != own_id &&
         top_id !=
             m_registry
                 ->element_at(own_id != null_element_id ? own_id : paragraph_id)
                 .previous_sibling_id)) {
      throw UnsupportedOperation();
    }
  }
  m_registry->mark_edited(paragraph_id);
  leave_(paragraph_id);
  if (list.has_value()) {
    join_(paragraph_id, list->type(), list->level());
  }
  m_registry->mark_edited(paragraph_id);
  // the lists a cut or a join left beside it count again too
  const ElementIdentifier block_id = m_registry->top_level_block(paragraph_id);
  for (const ElementIdentifier id :
       {m_registry->element_at(block_id).previous_sibling_id, block_id,
        m_registry->element_at(block_id).next_sibling_id}) {
    if (id != null_element_id) {
      renumber(id);
    }
  }
}

void TreeEditor::set_list_start(
    const ElementIdentifier paragraph_id,
    const std::optional<std::uint32_t> start) const {
  const ElementIdentifier item_id =
      m_registry->element_at(paragraph_id).parent_id;
  if (!is_item_(item_id) ||
      m_registry->element_at(item_id).first_child_id != paragraph_id) {
    throw UnsupportedOperation();
  }
  ElementIdentifier list_id = m_registry->element_at(item_id).parent_id;
  if (!is_list_of_(list_id, ListType::ordered) ||
      is_item_(m_registry->element_at(list_id).parent_id)) {
    throw UnsupportedOperation();
  }
  m_registry->mark_edited(list_id);
  const ElementIdentifier previous_item_id =
      m_registry->element_at(item_id).previous_sibling_id;
  if (start.has_value()) {
    if (previous_item_id != null_element_id) {
      list_id = split_level_(list_id, previous_item_id);
    }
    m_registry->list_element_at(list_id).start = *start;
  } else if (previous_item_id == null_element_id) {
    // counting on from the numbered list before it, which one right before it
    // with the same delimiter is in markdown
    std::uint32_t before = 0;
    for (ElementIdentifier at_id =
             m_registry->element_at(list_id).previous_sibling_id;
         at_id != null_element_id;
         at_id = m_registry->element_at(at_id).previous_sibling_id) {
      if (!is_list_of_(at_id, ListType::ordered)) {
        continue;
      }
      if (at_id == m_registry->element_at(list_id).previous_sibling_id &&
          m_registry->list_element_at(at_id).mark ==
              m_registry->list_element_at(list_id).mark) {
        join_lists_(at_id, list_id);
        list_id = at_id;
        break;
      }
      before = m_registry->list_element_at(at_id).start;
      for (ElementIdentifier counted_id =
               m_registry->element_at(at_id).first_child_id;
           counted_id != null_element_id;
           counted_id = m_registry->element_at(counted_id).next_sibling_id) {
        ++before;
      }
      m_registry->list_element_at(list_id).start = before;
      break;
    }
  }
  renumber(list_id);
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

bool TreeEditor::unpark_following_(const ElementIdentifier next_id,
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
    m_registry->unpark(holder_id);
  }
  m_registry->unpark(next_id);
  if (next_across_lists(element_id) == next_id) {
    return true;
  }
  const ElementIdentifier holder_id = m_registry->element_at(next_id).parent_id;
  m_registry->park(next_id);
  remove_emptied_(holder_id);
  if (!may_fail) {
    throw std::invalid_argument(
        "markdown::TreeEditor::unmerge: the removed element did not follow");
  }
  return false;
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

bool TreeEditor::is_item_(const ElementIdentifier element_id) const {
  return is_item(*m_registry, element_id);
}

bool TreeEditor::is_list_of_(const ElementIdentifier element_id,
                             const ListType type) const {
  return element_id != null_element_id &&
         m_registry->element_at(element_id).type == ElementType::list &&
         m_registry->list_element_at(element_id).type == type;
}

std::uint32_t TreeEditor::depth_(const ElementIdentifier item_id) const {
  return depth(*m_registry, item_id);
}

ElementIdentifier
TreeEditor::item_before_(const ElementIdentifier paragraph_id) const {
  ElementIdentifier at_id = paragraph_id;
  while (m_registry->element_at(at_id).previous_sibling_id == null_element_id) {
    at_id = m_registry->element_at(at_id).parent_id;
    if (at_id == null_element_id || !is_list_(at_id)) {
      return null_element_id;
    }
  }
  at_id = m_registry->element_at(at_id).previous_sibling_id;
  while (is_list_(at_id) &&
         m_registry->element_at(at_id).last_child_id != null_element_id) {
    at_id = m_registry->element_at(at_id).last_child_id;
  }
  if (!is_item_(at_id)) {
    at_id = m_registry->element_at(at_id).parent_id;
  }
  return is_item_(at_id) ? at_id : null_element_id;
}

ElementIdentifier
TreeEditor::top_list_(const ElementIdentifier element_id) const {
  ElementIdentifier top_id = null_element_id;
  for (ElementIdentifier at_id = element_id;
       at_id != null_element_id && is_list_(at_id);
       at_id = m_registry->element_at(at_id).parent_id) {
    top_id = at_id;
  }
  return top_id;
}

ElementIdentifier TreeEditor::new_list_(const ListType type) const {
  const auto [list_id, element, list] = m_registry->create_list_element();
  list.type = type;
  list.mark = type == ListType::ordered ? '.' : '-';
  return list_id;
}

void TreeEditor::leave_(const ElementIdentifier paragraph_id) const {
  while (is_item_(m_registry->element_at(paragraph_id).parent_id)) {
    const ElementIdentifier item_id =
        m_registry->element_at(paragraph_id).parent_id;
    const ElementIdentifier list_id = m_registry->element_at(item_id).parent_id;
    const bool item_emptied =
        m_registry->element_at(item_id).first_child_id == paragraph_id;
    const bool list_emptied =
        item_emptied &&
        m_registry->element_at(list_id).first_child_id == item_id;
    if (m_registry->element_at(paragraph_id).next_sibling_id !=
        null_element_id) {
      // what stays holds no paragraph, which a task box needs
      const ElementIdentifier rest_id = split_level_(item_id, paragraph_id);
      m_registry->list_item_element_at(rest_id).checked = std::nullopt;
    }
    if (m_registry->element_at(item_id).next_sibling_id != null_element_id) {
      // what follows counts on
      std::uint32_t kept = 0;
      for (ElementIdentifier at_id =
               m_registry->element_at(list_id).first_child_id;
           at_id != m_registry->element_at(item_id).next_sibling_id;
           at_id = m_registry->element_at(at_id).next_sibling_id) {
        ++kept;
      }
      const ElementIdentifier rest_id = split_level_(list_id, item_id);
      m_registry->list_element_at(rest_id).start +=
          kept - (item_emptied ? 1 : 0);
    }
    m_registry->unlink_child(paragraph_id);
    m_registry->insert_sibling_after(list_id, paragraph_id);
    if (item_emptied) {
      m_registry->park(item_id);
    }
    if (list_emptied) {
      m_registry->park(list_id);
    }
  }
}

void TreeEditor::join_(const ElementIdentifier paragraph_id,
                       const ListType type, const std::uint32_t level) const {
  const ElementIdentifier previous_id =
      m_registry->element_at(paragraph_id).previous_sibling_id;
  const ElementIdentifier next_id =
      m_registry->element_at(paragraph_id).next_sibling_id;

  ElementIdentifier list_id = previous_id;
  if (level == 0 && !is_list_of_(previous_id, type) &&
      is_list_of_(next_id, type)) {
    // the rest of the item the paragraph left takes it back
    if (const ElementIdentifier rest_id =
            m_registry->element_at(next_id).first_child_id;
        m_registry->element_at(rest_id).first_child_id != null_element_id &&
        m_registry->element_at(m_registry->element_at(rest_id).first_child_id)
                .type == ElementType::list) {
      m_registry->unlink_child(paragraph_id);
      m_registry->insert_sibling_before(
          m_registry->element_at(rest_id).first_child_id, paragraph_id);
      return;
    }
    const auto [item_id, element, item] =
        m_registry->create_list_item_element();
    m_registry->insert_sibling_before(
        m_registry->element_at(next_id).first_child_id, item_id);
    move_into_(paragraph_id, item_id);
    return;
  }
  if (level == 0 && !is_list_of_(previous_id, type)) {
    list_id = new_list_(type);
    m_registry->insert_sibling_before(paragraph_id, list_id);
  }
  for (std::uint32_t depth = 0; depth < level; ++depth) {
    const ElementIdentifier item_id =
        m_registry->element_at(list_id).last_child_id;
    const ElementIdentifier last_id =
        m_registry->element_at(item_id).last_child_id;
    if (depth + 1 < level || is_list_of_(last_id, type)) {
      list_id = last_id;
    } else {
      list_id = new_list_(type);
      m_registry->append_child(item_id, list_id);
    }
  }
  // the list after it joins where it counts on from this one, as one a cut
  // left does
  const ElementIdentifier top_id = top_list_(list_id);
  ElementIdentifier after_id = m_registry->element_at(top_id).next_sibling_id;
  if (after_id == paragraph_id) {
    after_id = m_registry->element_at(paragraph_id).next_sibling_id;
  }
  const bool continued = continues_(top_id, after_id);
  const auto [item_id, element, item] = m_registry->create_list_item_element();
  m_registry->append_child(list_id, item_id);
  move_into_(paragraph_id, item_id);
  if (continued) {
    join_lists_(top_id, after_id);
  }
}

bool TreeEditor::continues_(const ElementIdentifier list_id,
                            const ElementIdentifier next_id) const {
  if (next_id == null_element_id ||
      m_registry->element_at(next_id).type != ElementType::list) {
    return false;
  }
  const ElementRegistry::List &list = m_registry->list_element_at(list_id);
  const ElementRegistry::List &next = m_registry->list_element_at(next_id);
  if (list.type != next.type || list.mark != next.mark) {
    return false;
  }
  if (list.type == ListType::unordered) {
    return true;
  }
  std::uint32_t end = list.start;
  for (ElementIdentifier at_id = m_registry->element_at(list_id).first_child_id;
       at_id != null_element_id;
       at_id = m_registry->element_at(at_id).next_sibling_id) {
    ++end;
  }
  return next.start == end;
}

void TreeEditor::join_lists_(const ElementIdentifier list_id,
                             const ElementIdentifier next_id) const {
  for (ElementIdentifier item_id =
           m_registry->element_at(next_id).first_child_id;
       item_id != null_element_id;) {
    const ElementIdentifier following_id =
        m_registry->element_at(item_id).next_sibling_id;
    const ElementIdentifier last_id =
        m_registry->element_at(list_id).last_child_id;
    const ElementIdentifier first_id =
        m_registry->element_at(item_id).first_child_id;
    // an item holding no paragraph of its own goes into the item before it
    if (is_item_(last_id) && first_id != null_element_id &&
        m_registry->element_at(first_id).type == ElementType::list) {
      for (ElementIdentifier child_id = first_id;
           child_id != null_element_id;) {
        const ElementIdentifier sibling_id =
            m_registry->element_at(child_id).next_sibling_id;
        if (const ElementIdentifier tail_id =
                m_registry->element_at(last_id).last_child_id;
            child_id == first_id && tail_id != null_element_id &&
            m_registry->element_at(tail_id).type == ElementType::list) {
          join_lists_(tail_id, child_id);
        } else {
          move_into_(child_id, last_id);
        }
        child_id = sibling_id;
      }
      m_registry->park(item_id);
    } else {
      move_into_(item_id, list_id);
    }
    item_id = following_id;
  }
  m_registry->park(next_id);
}

void TreeEditor::move_into_(const ElementIdentifier element_id,
                            const ElementIdentifier parent_id) const {
  m_registry->unlink_child(element_id);
  m_registry->append_child(parent_id, element_id);
}

} // namespace odr::internal::markdown

namespace odr::internal {

std::optional<ParagraphList>
markdown::paragraph_list(const ElementRegistry &registry,
                         const ElementIdentifier paragraph_id) {
  const ElementIdentifier item_id = registry.element_at(paragraph_id).parent_id;
  if (!is_item(registry, item_id)) {
    return std::nullopt;
  }
  const ElementIdentifier list_id = registry.element_at(item_id).parent_id;
  return ParagraphList(registry.list_element_at(list_id).type,
                       depth(registry, item_id));
}

std::optional<std::uint32_t>
markdown::list_start(const ElementRegistry &registry,
                     const ElementIdentifier paragraph_id) {
  const ElementIdentifier item_id = registry.element_at(paragraph_id).parent_id;
  if (!is_item(registry, item_id) ||
      registry.element_at(item_id).first_child_id != paragraph_id ||
      registry.element_at(item_id).previous_sibling_id != null_element_id) {
    return std::nullopt;
  }
  const ElementRegistry::List &list =
      registry.list_element_at(registry.element_at(item_id).parent_id);
  return list.type == ListType::ordered ? std::optional(list.start)
                                        : std::nullopt;
}

} // namespace odr::internal
