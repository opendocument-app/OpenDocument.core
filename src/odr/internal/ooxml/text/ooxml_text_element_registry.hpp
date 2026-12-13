#pragma once

#include <odr/definitions.hpp>
#include <odr/document_element.hpp>

#include <odr/internal/common/element_registry.hpp>
#include <odr/internal/common/list_numbering.hpp>

#include <string>
#include <tuple>
#include <unordered_map>

#include <pugixml.hpp>

namespace odr::internal::ooxml::text {

struct RegistryElement final : ElementNode<ElementIdentifier> {
  pugi::xml_node node;
};

class ElementRegistry final
    : public internal::ElementRegistry<RegistryElement> {
public:
  struct Table final {
    ElementIdentifier first_column_id{null_element_id};
    ElementIdentifier last_column_id{null_element_id};
  };

  struct Text final {
    pugi::xml_node last;
  };

  std::tuple<ElementIdentifier, Element &> create_element(ElementType type,
                                                          pugi::xml_node node);
  std::tuple<ElementIdentifier, Element &, Table &>
  create_table_element(pugi::xml_node node);
  std::tuple<ElementIdentifier, Element &, Text &>
  create_text_element(pugi::xml_node first_node, pugi::xml_node last_node);

  [[nodiscard]] auto &text_element_at(this auto &self,
                                      const ElementIdentifier id) {
    return self.m_texts.at(self.checked_id(id));
  }
  [[nodiscard]] auto &table_element_at(this auto &self,
                                       const ElementIdentifier id) {
    return self.m_tables.at(self.checked_id(id));
  }

  void append_column(ElementIdentifier table_id, ElementIdentifier column_id);

  void set_list_type(ElementIdentifier id, ListType type);
  void set_list_marker(ElementIdentifier id, ListMarker marker);

  [[nodiscard]] ListType list_type(ElementIdentifier id) const;
  [[nodiscard]] const ListMarker &list_marker(ElementIdentifier id) const;

  /// Reads the `w:comment`s of @p comments, the root of `comments.xml`, for
  /// the references a parse meets.
  void set_comments(pugi::xml_node comments);
  void add_comment(const std::string &id, pugi::xml_node comment);
  /// The `w:comment` with `w:id` @p id, or nothing.
  [[nodiscard]] pugi::xml_node comment(const std::string &id) const;

  /// Where `xml::TreeEditor` left the marker of each element it removed.
  [[nodiscard]] SideTable<pugi::xml_node> &parked_markers() {
    return m_parked_markers;
  }

private:
  SideTable<Table> m_tables;
  SideTable<Text> m_texts;
  SideTable<ListType> m_list_types;
  SideTable<ListMarker> m_list_markers;
  SideTable<pugi::xml_node> m_parked_markers;
  std::unordered_map<std::string, pugi::xml_node> m_comments;
};

} // namespace odr::internal::ooxml::text
