#include <odr/internal/ooxml/text/ooxml_text_parser.hpp>

#include <odr/document_element.hpp>
#include <odr/internal/ooxml/text/ooxml_text_element_registry.hpp>
#include <odr/internal/ooxml/text/ooxml_text_list.hpp>

#include <algorithm>
#include <functional>
#include <unordered_map>
#include <vector>

#include <pugixml.hpp>

namespace odr::internal::ooxml::text {

namespace {

using TreeParser = std::function<std::tuple<ElementIdentifier, pugi::xml_node>(
    ElementRegistry &registry, const NumberingRegistry &numbering,
    pugi::xml_node node)>;
using ChildrenParser = std::function<void(
    ElementRegistry &registry, const NumberingRegistry &numbering,
    ElementIdentifier parent_id, pugi::xml_node node)>;

std::tuple<ElementIdentifier, pugi::xml_node>
parse_any_element_tree(ElementRegistry &registry,
                       const NumberingRegistry &numbering, pugi::xml_node node);

void parse_any_element_children(ElementRegistry &registry,
                                const NumberingRegistry &numbering,
                                const ElementIdentifier parent_id,
                                const pugi::xml_node node) {
  for (pugi::xml_node child_node = node.first_child(); child_node;) {
    if (const auto [child_id, next_sibling] =
            parse_any_element_tree(registry, numbering, child_node);
        child_id == null_element_id) {
      child_node = child_node.next_sibling();
    } else {
      registry.append_child(parent_id, child_id);
      child_node = next_sibling;
    }
  }
}

std::tuple<ElementIdentifier, pugi::xml_node>
parse_element_tree(ElementRegistry &registry,
                   const NumberingRegistry &numbering, const ElementType type,
                   const pugi::xml_node node,
                   const ChildrenParser &children_parser) {
  if (!node) {
    return {null_element_id, pugi::xml_node()};
  }

  const auto &[element_id, _] = registry.create_element(type, node);

  children_parser(registry, numbering, element_id, node);

  return {element_id, node.next_sibling()};
}

bool is_text_node(const pugi::xml_node node) {
  if (!node) {
    return false;
  }

  const std::string name = node.name();

  if (name == "w:t") {
    return true;
  }
  if (name == "w:tab") {
    return true;
  }

  return false;
}

std::tuple<ElementIdentifier, pugi::xml_node>
parse_text_element(ElementRegistry &registry,
                   [[maybe_unused]] const NumberingRegistry &numbering,
                   const pugi::xml_node first) {
  if (!first) {
    return {null_element_id, pugi::xml_node()};
  }

  pugi::xml_node last;
  for (last = first; is_text_node(last.next_sibling());
       last = last.next_sibling()) {
  }

  const auto &[element_id, unused1, unused2] =
      registry.create_text_element(first, last);

  return {element_id, last.next_sibling()};
}

bool is_list_item(const pugi::xml_node node) {
  return node.child("w:pPr").child("w:numPr");
}

std::tuple<ElementIdentifier, pugi::xml_node>
parse_list_element(ElementRegistry &registry,
                   const NumberingRegistry &numbering, pugi::xml_node node) {
  if (!node) {
    return {null_element_id, pugi::xml_node()};
  }

  std::vector<ElementIdentifier> paragraphs;
  for (const pugi::xml_node first = node;
       is_list_item(node) && continues_list(numbering, first, node);
       node = node.next_sibling()) {
    auto [child_id, unused] =
        parse_element_tree(registry, numbering, ElementType::paragraph, node,
                           parse_any_element_children);
    paragraphs.push_back(child_id);
  }
  return {link_list(registry, paragraphs), node};
}

std::tuple<ElementIdentifier, pugi::xml_node>
parse_table_row_element(ElementRegistry &registry,
                        const NumberingRegistry &numbering,
                        const pugi::xml_node node) {
  if (!node) {
    return {null_element_id, pugi::xml_node()};
  }

  const auto &[element_id, _] =
      registry.create_element(ElementType::table_row, node);

  for (const pugi::xml_node cell_node : node.children("w:tc")) {
    auto [cell_id, _] =
        parse_element_tree(registry, numbering, ElementType::table_cell,
                           cell_node, parse_any_element_children);
    registry.append_child(element_id, cell_id);
  }

  return {element_id, node.next_sibling()};
}

std::tuple<ElementIdentifier, pugi::xml_node>
parse_table_element(ElementRegistry &registry,
                    const NumberingRegistry &numbering,
                    const pugi::xml_node node) {
  if (!node) {
    return {null_element_id, pugi::xml_node()};
  }

  const auto &[element_id, unused1, unused2] =
      registry.create_table_element(node);

  for (const pugi::xml_node column_node :
       node.child("w:tblGrid").children("w:gridCol")) {
    const auto [column_id, _] =
        parse_element_tree(registry, numbering, ElementType::table_column,
                           column_node, parse_any_element_children);
    registry.append_column(element_id, column_id);
  }

  for (const pugi::xml_node row_node : node.children("w:tr")) {
    const auto [row_id, _] =
        parse_element_tree(registry, numbering, ElementType::table_row,
                           row_node, parse_any_element_children);
    registry.append_child(element_id, row_id);
  }

  return {element_id, node.next_sibling()};
}

std::tuple<ElementIdentifier, pugi::xml_node>
parse_any_element_tree(ElementRegistry &registry,
                       const NumberingRegistry &numbering,
                       const pugi::xml_node node) {
  const auto create_default_tree_parser =
      [](const ElementType type,
         const ChildrenParser &children_parser = parse_any_element_children) {
        return [type, children_parser](ElementRegistry &r,
                                       const NumberingRegistry &m,
                                       const pugi::xml_node n) {
          return parse_element_tree(r, m, type, n, children_parser);
        };
      };

  static std::unordered_map<std::string, TreeParser> parser_table{
      {"w:body", create_default_tree_parser(ElementType::root)},
      {"w:t", parse_text_element},
      {"w:tab", parse_text_element},
      {"w:p", create_default_tree_parser(ElementType::paragraph)},
      {"w:r", create_default_tree_parser(ElementType::span)},
      {"w:br", create_default_tree_parser(ElementType::line_break)},
      {"w:bookmarkStart", create_default_tree_parser(ElementType::bookmark)},
      {"w:hyperlink", create_default_tree_parser(ElementType::link)},
      {"w:tbl", parse_table_element},
      {"w:gridCol", create_default_tree_parser(ElementType::table_column)},
      {"w:tr", parse_table_row_element},
      {"w:tc", create_default_tree_parser(ElementType::table_cell)},
      {"w:sdt", create_default_tree_parser(ElementType::group)},
      {"w:sdtContent", create_default_tree_parser(ElementType::group)},
      {"w:drawing", create_default_tree_parser(ElementType::frame)},
      {"wp:anchor", create_default_tree_parser(ElementType::group)},
      {"wp:inline", create_default_tree_parser(ElementType::group)},
      {"a:graphic", create_default_tree_parser(ElementType::group)},
      {"a:graphicData", create_default_tree_parser(ElementType::image)},
  };

  if (is_list_item(node)) {
    return parse_list_element(registry, numbering, node);
  }

  if (const auto constructor_it = parser_table.find(node.name());
      constructor_it != std::end(parser_table)) {
    return constructor_it->second(registry, numbering, node);
  }

  return {null_element_id, pugi::xml_node()};
}

} // namespace

} // namespace odr::internal::ooxml::text

namespace odr::internal::ooxml {

ElementIdentifier text::parse_tree(ElementRegistry &registry,
                                   const NumberingRegistry &numbering,
                                   const pugi::xml_node node) {
  auto [root, _] = parse_any_element_tree(registry, numbering, node);
  return root;
}

ElementIdentifier
text::link_list(ElementRegistry &registry,
                const std::span<const ElementIdentifier> paragraphs) {
  const auto &[list_id, _] = registry.create_element(
      ElementType::list, registry.element_at(paragraphs.front()).node);

  // Word writes a flat run of paragraphs and leaves the nesting to `w:ilvl`, so
  // the tree is rebuilt here: one list per open level, each nested list hanging
  // off the item that opened it, and consecutive items of one level sharing it.
  std::vector<ElementIdentifier> open_lists{list_id};
  std::vector<ElementIdentifier> open_items{null_element_id};

  for (const ElementIdentifier paragraph_id : paragraphs) {
    const pugi::xml_node node = registry.element_at(paragraph_id).node;
    const auto level = list_level(node);

    while (open_lists.size() > level + 1) {
      open_lists.pop_back();
      open_items.pop_back();
    }
    while (open_lists.size() <= level) {
      const auto &[nested_id, unused] =
          registry.create_element(ElementType::list, node);

      registry.append_child(open_items.back() != null_element_id
                                ? open_items.back()
                                : open_lists.back(),
                            nested_id);

      open_lists.push_back(nested_id);
      open_items.push_back(null_element_id);
    }

    const auto &[item_id, unused] =
        registry.create_element(ElementType::list_item, node);

    registry.append_child(open_lists.back(), item_id);
    open_items.back() = item_id;
    registry.append_child(item_id, paragraph_id);
  }

  return list_id;
}

} // namespace odr::internal::ooxml
