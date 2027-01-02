#pragma once

#include <odr/definitions.hpp>
#include <odr/document_element.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace odr::internal {

/// The tree links every registry element carries, stored @p Id wide.
template <typename Id> struct ElementNode {
  Id parent_id{null_element_id};
  Id first_child_id{null_element_id};
  Id last_child_id{null_element_id};
  Id previous_sibling_id{null_element_id};
  Id next_sibling_id{null_element_id};
  ElementType type{ElementType::none};
};

/// A per-type payload keyed by element id, hashed, filled in any order.
/// Prefer @ref SortedSideTable for a payload written when its element is
/// created: it is a binary search over a narrow-keyed array instead.
template <typename T> class SideTable final {
public:
  T &emplace(const ElementIdentifier id, T value) {
    return m_entries.insert_or_assign(id, std::move(value)).first->second;
  }

  void erase(const ElementIdentifier id) { m_entries.erase(id); }

  [[nodiscard]] auto *find(this auto &self, const ElementIdentifier id) {
    const auto it = self.m_entries.find(id);
    return it != std::end(self.m_entries) ? &it->second : nullptr;
  }

  [[nodiscard]] auto &at(this auto &self, const ElementIdentifier id) {
    auto *entry = self.find(id);
    if (entry == nullptr) {
      throw std::out_of_range("SideTable::at: identifier not found");
    }
    return *entry;
  }

  [[nodiscard]] auto begin() const noexcept { return m_entries.begin(); }
  [[nodiscard]] auto end() const noexcept { return m_entries.end(); }

private:
  std::unordered_map<ElementIdentifier, T> m_entries;
};

/// Ordered payloads with binary-search lookup and stable references.
/// `emplace` requires strictly increasing IDs.
template <typename T, typename Id = ElementIdentifier>
class SortedSideTable final {
public:
  T &emplace(const ElementIdentifier id, T value) {
    if (id > std::numeric_limits<Id>::max()) {
      throw std::out_of_range("SortedSideTable::emplace: identifier too wide");
    }
    if (!m_entries.empty() && m_entries.back().first >= id) {
      throw std::invalid_argument(
          "SortedSideTable::emplace: identifier out of order");
    }
    return m_entries.emplace_back(static_cast<Id>(id), std::move(value)).second;
  }

  [[nodiscard]] auto *find(this auto &self, const ElementIdentifier id) {
    const auto it =
        std::ranges::lower_bound(self.m_entries, id, {}, &Entry::first);
    return it != std::end(self.m_entries) && it->first == id ? &it->second
                                                             : nullptr;
  }

  [[nodiscard]] auto &at(this auto &self, const ElementIdentifier id) {
    auto *entry = self.find(id);
    if (entry == nullptr) {
      throw std::out_of_range("SortedSideTable::at: identifier not found");
    }
    return *entry;
  }

  [[nodiscard]] auto begin(this auto &self) noexcept {
    return self.m_entries.begin();
  }
  [[nodiscard]] auto end(this auto &self) noexcept {
    return self.m_entries.end();
  }

private:
  using Entry = std::pair<Id, T>;

  std::deque<Entry> m_entries;
};

/// The siblings a removed element goes back between, null at either end.
struct ParkedPlace final {
  ElementIdentifier previous_id{null_element_id};
  ElementIdentifier next_id{null_element_id};
  /// Whether these are the siblings it had.
  bool exact{true};
};

/// Append-only element store with index-plus-one IDs and stable references.
/// @p ElementT derives from @ref ElementNode.
template <typename ElementT, typename Id = ElementIdentifier>
class ElementRegistry {
public:
  using Element = ElementT;

  [[nodiscard]] std::size_t size() const noexcept { return m_elements.size(); }

  /// The index @p id names; an engine whose ids are not all indices shadows it.
  [[nodiscard]] static ElementIdentifier
  resolve_id(const ElementIdentifier id) noexcept {
    return id;
  }

  [[nodiscard]] ElementIdentifier checked_id(this const auto &self,
                                             const ElementIdentifier id) {
    const ElementIdentifier index = self.resolve_id(id);
    self.check_element_id(index);
    return index;
  }

  [[nodiscard]] auto &element_at(this auto &self, const ElementIdentifier id) {
    return self.m_elements[self.checked_id(id) - 1];
  }

  /// Retires an element and its descendants without reusing their ids.
  void invalidate(this auto &self, const ElementIdentifier id) {
    self.element_at(id).type = ElementType::none;
    self.m_has_removed = true;
  }

  /// Unlinks @p id and retires it with its descendants, remembering where it
  /// sat so @ref unpark can link it back under the same id.
  void park(this auto &self, const ElementIdentifier id) {
    const auto &element = self.element_at(id);
    const Parked parked{.type = element.type,
                        .parent_id = element.parent_id,
                        .previous_sibling_id = element.previous_sibling_id,
                        .next_sibling_id = element.next_sibling_id};
    self.unlink_child(id);
    self.invalidate(id);
    self.m_parked.insert_or_assign(self.resolve_id(id), parked);
  }

  /// The parked element that is @p id or contains it; null if there is none.
  [[nodiscard]] ElementIdentifier parked_root(this const auto &self,
                                              const ElementIdentifier id) {
    ElementIdentifier at = self.resolve_id(id);
    if (at == null_element_id || at - 1 >= self.m_elements.size()) {
      return null_element_id;
    }
    while (at != null_element_id) {
      if (self.m_parked.contains(at)) {
        return at;
      }
      if (self.m_elements[at - 1].type == ElementType::none) {
        return null_element_id;
      }
      at = self.m_elements[at - 1].parent_id;
    }
    return null_element_id;
  }

  /// The type of the parked @p id; none if it is not parked.
  [[nodiscard]] ElementType parked_type(this const auto &self,
                                        const ElementIdentifier id) {
    const auto entry = self.m_parked.find(self.resolve_id(id));
    return entry != std::end(self.m_parked) ? entry->second.type
                                            : ElementType::none;
  }

  /// The parent the parked @p id sat in; null if it is not parked.
  [[nodiscard]] ElementIdentifier parked_parent(this const auto &self,
                                                const ElementIdentifier id) {
    const auto entry = self.m_parked.find(self.resolve_id(id));
    return entry != std::end(self.m_parked) ? entry->second.parent_id
                                            : null_element_id;
  }

  [[nodiscard]] std::vector<ElementIdentifier>
  children_of(this const auto &self, const ElementIdentifier id) {
    std::vector<ElementIdentifier> result;
    for (ElementIdentifier child_id = self.element_at(id).first_child_id;
         child_id != null_element_id;
         child_id = self.element_at(child_id).next_sibling_id) {
      result.push_back(child_id);
    }
    return result;
  }

  /// Moves the children of @p from_id to the end of @p to_id, and with them the
  /// places of those parked.
  void move_children(this auto &self, const ElementIdentifier from_id,
                     const ElementIdentifier to_id) {
    for (const ElementIdentifier child_id : self.children_of(from_id)) {
      self.unlink_child(child_id);
      self.append_child(to_id, child_id);
    }
    for (Parked &parked : self.m_parked | std::views::values) {
      if (parked.parent_id == self.resolve_id(from_id)) {
        parked.parent_id = static_cast<Id>(self.resolve_id(to_id));
      }
    }
  }

  /// Whether @p id has children or a parked element goes back into it.
  [[nodiscard]] bool holds_any(this const auto &self,
                               const ElementIdentifier id) {
    return self.element_at(id).first_child_id != null_element_id ||
           std::ranges::contains(self.m_parked | std::views::values,
                                 self.resolve_id(id), &Parked::parent_id);
  }

  /// Notes the children a merge took out of the parked @p id, and into what.
  void note_merged(this auto &self, const ElementIdentifier id,
                   const ElementIdentifier into_id,
                   std::vector<ElementIdentifier> children) {
    Parked &parked = self.m_parked.at(self.resolve_id(id));
    parked.merged_into = static_cast<Id>(self.resolve_id(into_id));
    parked.merged = std::move(children);
  }

  /// Whether a merge into @p into_id is what parked @p id.
  [[nodiscard]] bool is_merged_into(this const auto &self,
                                    const ElementIdentifier id,
                                    const ElementIdentifier into_id) {
    const auto entry = self.m_parked.find(self.resolve_id(id));
    return entry != std::end(self.m_parked) &&
           entry->second.merged_into == self.resolve_id(into_id);
  }

  /// Where to cut @p element_id to give back what a merge took from the parked
  /// @p next_id: @p after_id, or the last after it that no edit names, as a
  /// span whose runs are gone or what @p is_locked holds for, and the merge did
  /// not bring. Null cuts before every child.
  [[nodiscard]] ElementIdentifier
  unmerge_cut(this const auto &self, const ElementIdentifier element_id,
              const ElementIdentifier after_id, const ElementIdentifier next_id,
              const std::function<bool(ElementIdentifier)> &is_locked = {}) {
    const auto entry = self.m_parked.find(self.resolve_id(next_id));
    if (entry == std::end(self.m_parked)) {
      return after_id;
    }
    const auto advance = [&](ElementIdentifier stays_id,
                             ElementIdentifier at_id) {
      while (at_id != null_element_id &&
             !std::ranges::contains(entry->second.merged, at_id) &&
             self.is_bare_(at_id, is_locked)) {
        stays_id = at_id;
        at_id = self.element_at(at_id).next_sibling_id;
      }
      return stays_id;
    };
    if (after_id == null_element_id) {
      return advance(null_element_id,
                     self.element_at(element_id).first_child_id);
    }
    const ElementIdentifier top_id = self.resolve_id(element_id);
    ElementIdentifier stays_id = self.resolve_id(after_id);
    while (true) {
      stays_id = advance(stays_id, self.element_at(stays_id).next_sibling_id);
      const auto &stays = self.element_at(stays_id);
      if (stays.parent_id == top_id ||
          stays.next_sibling_id != null_element_id) {
        return stays_id;
      }
      stays_id = stays.parent_id;
    }
  }

  /// Where the parked @p id goes back between the siblings it sat between, or
  /// the lists they are in by now; null where its parent is gone or those are
  /// no longer side by side, as after a restore out of order.
  [[nodiscard]] std::optional<ParkedPlace>
  parked_place(this auto &self, const ElementIdentifier id) {
    const auto entry = self.m_parked.find(self.resolve_id(id));
    if (entry == std::end(self.m_parked)) {
      return std::nullopt;
    }
    const Parked &parked = entry->second;
    const auto next_of = [&](const ElementIdentifier at_id) {
      return ElementIdentifier{self.m_elements[at_id - 1].next_sibling_id};
    };
    if (!self.is_live_(parked.parent_id)) {
      // a list change puts the paragraphs of an item into another
      if (self.parked_type(parked.parent_id) == ElementType::list_item &&
          self.is_live_(parked.previous_sibling_id) &&
          self.element_at(parked.previous_sibling_id).type ==
              ElementType::paragraph &&
          (parked.next_sibling_id == null_element_id ||
           self.is_live_(parked.next_sibling_id) ||
           self.is_gone_list_(parked.next_sibling_id))) {
        return ParkedPlace{.previous_id = parked.previous_sibling_id,
                           .next_id = next_of(parked.previous_sibling_id),
                           .exact = false};
      }
      return std::nullopt;
    }
    const ElementIdentifier first_id = self.child_chain(parked.parent_id).first;
    const ElementIdentifier previous_id =
        self.child_holding_(parked.parent_id, parked.previous_sibling_id);
    const ElementIdentifier next_id =
        self.child_holding_(parked.parent_id, parked.next_sibling_id);
    if (previous_id != null_element_id ||
        parked.previous_sibling_id == null_element_id) {
      const ElementIdentifier follows_id =
          previous_id != null_element_id ? next_of(previous_id) : first_id;
      // an undone split may have left an empty span behind
      ElementIdentifier at_id = follows_id;
      while (at_id != null_element_id && at_id != next_id &&
             self.is_bare_(at_id)) {
        at_id = next_of(at_id);
      }
      if (at_id == next_id && (next_id != null_element_id ||
                               parked.next_sibling_id == null_element_id)) {
        return ParkedPlace{.previous_id = previous_id,
                           .next_id = follows_id,
                           .exact = previous_id == parked.previous_sibling_id &&
                                    follows_id == parked.next_sibling_id};
      }
      // a list goes once its last item leaves it, and a split takes the end of
      // a span into another, which no op takes back
      if (next_id == null_element_id &&
          (self.is_gone_list_(parked.next_sibling_id) ||
           (follows_id == null_element_id &&
            self.is_wrapper_(parked.parent_id) &&
            self.is_live_(parked.next_sibling_id)))) {
        return ParkedPlace{
            .previous_id = previous_id, .next_id = follows_id, .exact = false};
      }
      return std::nullopt;
    }
    if (next_id == null_element_id ||
        !self.is_gone_list_(parked.previous_sibling_id)) {
      return std::nullopt;
    }
    return ParkedPlace{.previous_id =
                           self.m_elements[next_id - 1].previous_sibling_id,
                       .next_id = next_id,
                       .exact = false};
  }

  /// The holders that went with the parked @p id, each left empty by the one
  /// before it, innermost first; null where the outermost of them has no
  /// @ref parked_place.
  [[nodiscard]] std::optional<std::vector<ElementIdentifier>>
  parked_holders(this auto &self, const ElementIdentifier id) {
    std::vector<ElementIdentifier> result;
    ElementIdentifier at_id = self.resolve_id(id);
    for (auto entry = self.m_parked.find(at_id);
         entry != std::end(self.m_parked) &&
         self.m_parked.contains(entry->second.parent_id);
         entry = self.m_parked.find(at_id)) {
      if (entry->second.previous_sibling_id != null_element_id ||
          entry->second.next_sibling_id != null_element_id) {
        return std::nullopt;
      }
      at_id = entry->second.parent_id;
      result.push_back(at_id);
    }
    if (!self.parked_place(at_id).has_value()) {
      return std::nullopt;
    }
    return result;
  }

  /// Links the parked @p id back at its @ref parked_place, and returns that.
  /// @throws std::invalid_argument where it has none.
  ParkedPlace unpark(this auto &self, const ElementIdentifier id) {
    const ElementIdentifier index = self.resolve_id(id);
    const auto entry = self.m_parked.find(index);
    if (entry == std::end(self.m_parked)) {
      throw std::invalid_argument("ElementRegistry::unpark: not parked");
    }
    const std::optional<ParkedPlace> place = self.parked_place(index);
    if (!place.has_value()) {
      throw std::invalid_argument(
          "ElementRegistry::unpark: where it sat is gone");
    }
    const ElementIdentifier parent_id = entry->second.parent_id;
    self.m_elements[index - 1].type = entry->second.type;
    self.m_parked.erase(entry);
    if (place->previous_id != null_element_id) {
      self.insert_sibling_after(place->previous_id, index);
    } else if (place->next_id != null_element_id) {
      self.insert_sibling_before(place->next_id, index);
    } else {
      self.append_child(parent_id, index);
    }
    return *place;
  }

  /// Links the parked @p id back after @p anchor_id, wherever it sat.
  void unpark_after(this auto &self, const ElementIdentifier id,
                    const ElementIdentifier anchor_id) {
    const ElementIdentifier index = self.resolve_id(id);
    self.m_elements[index - 1].type = self.m_parked.at(index).type;
    self.m_parked.erase(index);
    self.insert_sibling_after(self.resolve_id(anchor_id), index);
  }

  void invalidate_children(this auto &self, const ElementIdentifier id) {
    // the rewrite that follows frees where the children sat
    const ElementIdentifier index = self.resolve_id(id);
    std::erase_if(self.m_parked, [&](const auto &entry) {
      return entry.second.parent_id == index;
    });
    Element &parent = self.element_at(id);
    for (ElementIdentifier child = parent.first_child_id;
         child != null_element_id;) {
      const ElementIdentifier next = self.element_at(child).next_sibling_id;
      self.invalidate(child);
      child = next;
    }
    parent.first_child_id = parent.last_child_id = null_element_id;
  }

  /// The ends of the chain the children of @p id hang in; an engine that keeps
  /// one in a payload shadows it.
  [[nodiscard]] std::pair<Id &, Id &> child_chain(const ElementIdentifier id) {
    Element &element = element_at(id);
    return {element.first_child_id, element.last_child_id};
  }

  void append_child(this auto &self, const ElementIdentifier parent_id,
                    const ElementIdentifier child_id) {
    const auto [first_id, last_id] = self.child_chain(parent_id);
    self.link_child(parent_id, child_id, first_id, last_id);
  }

  void prepend_child(this auto &self, const ElementIdentifier parent_id,
                     const ElementIdentifier child_id) {
    if (const Id first_id = self.child_chain(parent_id).first;
        first_id != null_element_id) {
      self.insert_sibling_before(first_id, child_id);
    } else {
      self.append_child(parent_id, child_id);
    }
  }

  /// Links @p child_id beside @p anchor_id. Indices, as @ref link_child wants
  /// them, in the @ref child_chain of its parent.
  void insert_sibling_after(this auto &self, const ElementIdentifier anchor_id,
                            const ElementIdentifier child_id) {
    self.insert_sibling_(anchor_id, child_id, Placement::after);
  }
  void insert_sibling_before(this auto &self, const ElementIdentifier anchor_id,
                             const ElementIdentifier child_id) {
    self.insert_sibling_(anchor_id, child_id, Placement::before);
  }

  /// Unlinks @p child_id from that same chain; it keeps its id and its
  /// payload and stops being reachable.
  void unlink_child(this auto &self, const ElementIdentifier child_id) {
    Element &child = self.element_at(child_id);
    const Id parent_id = child.parent_id;
    if (parent_id == null_element_id) {
      throw std::invalid_argument(
          "ElementRegistry::unlink_child: child has no parent");
    }
    const Id previous_id = child.previous_sibling_id;
    const Id next_id = child.next_sibling_id;
    const auto [first_id, last_id] = self.child_chain(parent_id);

    if (previous_id != null_element_id) {
      self.element_at(previous_id).next_sibling_id = next_id;
    } else {
      first_id = next_id;
    }
    if (next_id != null_element_id) {
      self.element_at(next_id).previous_sibling_id = previous_id;
    } else {
      last_id = previous_id;
    }

    child.parent_id = null_element_id;
    child.previous_sibling_id = null_element_id;
    child.next_sibling_id = null_element_id;
  }

protected:
  ~ElementRegistry() = default;

  std::tuple<ElementIdentifier, Element &> create_element_(ElementType type) {
    if (m_elements.size() >= std::numeric_limits<Id>::max()) {
      throw std::overflow_error(
          "ElementRegistry::create_element: out of identifiers");
    }

    Element &element = m_elements.emplace_back();
    const ElementIdentifier element_id = m_elements.size();
    element.type = type;
    return {element_id, element};
  }

  /// Links @p child_id as the last child of the chain @p first_id / @p last_id
  /// - the element's own, or one of the secondary chains a payload holds.
  /// Both ids are indices, not whatever @ref resolve_id accepts.
  void link_child(const ElementIdentifier parent_id,
                  const ElementIdentifier child_id, Id &first_id, Id &last_id) {
    Element &child = element_at(child_id);
    if (child.parent_id != null_element_id) {
      throw std::invalid_argument(
          "ElementRegistry::link_child: child already has a parent");
    }

    child.parent_id = static_cast<Id>(parent_id);
    child.previous_sibling_id = last_id;

    if (first_id == null_element_id) {
      first_id = static_cast<Id>(child_id);
    } else {
      element_at(last_id).next_sibling_id = static_cast<Id>(child_id);
    }
    last_id = static_cast<Id>(child_id);
  }

  void insert_sibling_(this auto &self, const ElementIdentifier anchor_id,
                       const ElementIdentifier child_id,
                       const Placement where) {
    Element &anchor = self.element_at(anchor_id);
    const Id parent_id = anchor.parent_id;
    if (parent_id == null_element_id) {
      throw std::invalid_argument(
          "ElementRegistry::insert_sibling: anchor has no parent");
    }
    Element &child = self.element_at(child_id);
    if (child.parent_id != null_element_id) {
      throw std::invalid_argument(
          "ElementRegistry::insert_sibling: child already has a parent");
    }

    const Id previous_id = where == Placement::after
                               ? static_cast<Id>(anchor_id)
                               : anchor.previous_sibling_id;
    const Id next_id = where == Placement::after ? anchor.next_sibling_id
                                                 : static_cast<Id>(anchor_id);

    child.parent_id = parent_id;
    child.previous_sibling_id = previous_id;
    child.next_sibling_id = next_id;

    const auto [first_id, last_id] = self.child_chain(parent_id);
    if (previous_id != null_element_id) {
      self.element_at(previous_id).next_sibling_id = static_cast<Id>(child_id);
    } else {
      first_id = static_cast<Id>(child_id);
    }
    if (next_id != null_element_id) {
      self.element_at(next_id).previous_sibling_id = static_cast<Id>(child_id);
    } else {
      last_id = static_cast<Id>(child_id);
    }
  }

  /// Whether @p id is a wrapper of text, or a mark in it, that holds nothing
  /// an edit names.
  [[nodiscard]] bool
  is_bare_(const ElementIdentifier id,
           const std::function<bool(ElementIdentifier)> &is_locked = {}) const {
    if (is_locked && is_locked(id)) {
      return true;
    }
    const Element &element = m_elements[id - 1];
    if (!is_wrapper_(id) && element.type != ElementType::bookmark) {
      return false;
    }
    for (ElementIdentifier child_id = element.first_child_id;
         child_id != null_element_id;
         child_id = m_elements[child_id - 1].next_sibling_id) {
      if (!is_bare_(child_id, is_locked)) {
        return false;
      }
    }
    return true;
  }

  [[nodiscard]] bool is_live_(const ElementIdentifier id) const {
    try {
      check_element_id(id);
      return true;
    } catch (const std::out_of_range &) {
      return false;
    }
  }

  [[nodiscard]] bool is_wrapper_(const ElementIdentifier id) const {
    const ElementType type = m_elements[id - 1].type;
    return type == ElementType::span || type == ElementType::link ||
           type == ElementType::group;
  }

  /// The child of @p parent_id that is @p id or holds it, null for none.
  [[nodiscard]] ElementIdentifier
  child_holding_(const ElementIdentifier parent_id,
                 const ElementIdentifier id) const {
    if (!is_live_(id)) {
      return null_element_id;
    }
    ElementIdentifier at_id = id;
    while (at_id != null_element_id &&
           m_elements[at_id - 1].parent_id != parent_id) {
      at_id = m_elements[at_id - 1].parent_id;
    }
    return at_id;
  }

  [[nodiscard]] bool is_gone_list_(const ElementIdentifier id) const {
    const auto entry = m_parked.find(id);
    return entry != std::end(m_parked) &&
           entry->second.type == ElementType::list;
  }

  void check_element_id(const ElementIdentifier id) const {
    if (id == null_element_id) {
      throw std::out_of_range(
          "ElementRegistry::check_element_id: null identifier");
    }
    if (id - 1 >= m_elements.size()) {
      throw std::out_of_range(
          "ElementRegistry::check_element_id: identifier out of range");
    }
    if (m_has_removed) {
      for (ElementIdentifier at = id; at != null_element_id;
           at = m_elements[at - 1].parent_id) {
        if (m_elements[at - 1].type == ElementType::none) {
          throw std::out_of_range("element has been removed");
        }
      }
    }
  }

  std::deque<Element> m_elements;

private:
  struct Parked final {
    ElementType type{ElementType::none};
    Id parent_id{null_element_id};
    Id previous_sibling_id{null_element_id};
    Id next_sibling_id{null_element_id};
    Id merged_into{null_element_id};
    std::vector<ElementIdentifier> merged{};
  };

  bool m_has_removed{false};
  std::unordered_map<ElementIdentifier, Parked> m_parked;
};

} // namespace odr::internal
