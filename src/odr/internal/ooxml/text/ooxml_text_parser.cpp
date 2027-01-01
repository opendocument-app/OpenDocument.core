#include <odr/internal/ooxml/text/ooxml_text_parser.hpp>

#include <odr/document_element.hpp>
#include <odr/internal/ooxml/ooxml_geometry.hpp>
#include <odr/internal/ooxml/ooxml_util.hpp>
#include <odr/internal/ooxml/text/ooxml_text_element_registry.hpp>
#include <odr/internal/ooxml/text/ooxml_text_list.hpp>

#include <algorithm>
#include <functional>
#include <string_view>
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

/// The comment a `w:commentReference` calls in, read from `comments.xml`.
std::tuple<ElementIdentifier, pugi::xml_node>
parse_comment_reference(ElementRegistry &registry,
                        const NumberingRegistry &numbering,
                        const pugi::xml_node node) {
  const pugi::xml_node comment =
      registry.comment(node.attribute("w:id").value());
  if (!comment) {
    return {null_element_id, pugi::xml_node()};
  }
  const auto &[element_id, _] =
      registry.create_element(ElementType::annotation, node);
  parse_any_element_children(registry, numbering, element_id, comment);
  return {element_id, node.next_sibling()};
}

/// A `w:drawing`, or the `mc:AlternateContent` Word wraps one in, whose shape
/// the renderer draws as a line or an outline; its text is not read.
std::tuple<ElementIdentifier, pugi::xml_node>
parse_freeform(ElementRegistry &registry, const pugi::xml_node node) {
  const pugi::xml_node shape = freeform_of(node);
  if (!shape || shape.child("wps:txbx")) {
    return {null_element_id, pugi::xml_node()};
  }
  const auto &[element_id, _] =
      registry.create_element(ElementType::frame, node);
  return {element_id, node.next_sibling()};
}

std::tuple<ElementIdentifier, pugi::xml_node>
parse_drawing(ElementRegistry &registry, const NumberingRegistry &numbering,
              const pugi::xml_node node) {
  if (const auto freeform = parse_freeform(registry, node);
      std::get<0>(freeform) != null_element_id) {
    return freeform;
  }
  return parse_element_tree(registry, numbering, ElementType::frame, node,
                            parse_any_element_children);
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
      {"w:hdr", create_default_tree_parser(ElementType::group)},
      {"w:ftr", create_default_tree_parser(ElementType::group)},
      {"w:t", parse_text_element},
      {"w:tab", parse_text_element},
      {"w:p", create_default_tree_parser(ElementType::paragraph)},
      {"w:r", create_default_tree_parser(ElementType::span)},
      {"w:br", create_default_tree_parser(ElementType::line_break)},
      {"w:bookmarkStart", create_default_tree_parser(ElementType::bookmark)},
      {"w:commentReference", parse_comment_reference},
      {"w:hyperlink", create_default_tree_parser(ElementType::link)},
      {"w:tbl", parse_table_element},
      {"w:gridCol", create_default_tree_parser(ElementType::table_column)},
      {"w:tr", parse_table_row_element},
      {"w:tc", create_default_tree_parser(ElementType::table_cell)},
      {"w:sdt", create_default_tree_parser(ElementType::group)},
      {"w:sdtContent", create_default_tree_parser(ElementType::group)},
      // `w:del` and `w:moveFrom` stay out: their text is gone from the page
      {"w:ins", create_default_tree_parser(ElementType::group)},
      {"w:moveTo", create_default_tree_parser(ElementType::group)},
      {"w:fldSimple", create_default_tree_parser(ElementType::group)},
      {"w:smartTag", create_default_tree_parser(ElementType::group)},
      {"w:customXml", create_default_tree_parser(ElementType::group)},
      {"w:bdo", create_default_tree_parser(ElementType::group)},
      {"w:dir", create_default_tree_parser(ElementType::group)},
      {"w:drawing", parse_drawing},
      {"mc:AlternateContent",
       [](ElementRegistry &r, const NumberingRegistry &,
          const pugi::xml_node n) { return parse_freeform(r, n); }},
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

pugi::xml_node text::drawing_of(const pugi::xml_node node) {
  if (std::string_view(node.name()) != "mc:AlternateContent") {
    return node;
  }
  for (const pugi::xml_node choice : node.children("mc:Choice")) {
    if (std::string_view(choice.attribute("Requires").value()) == "wps") {
      return choice.child("w:drawing");
    }
  }
  return {};
}

pugi::xml_node text::freeform_of(const pugi::xml_node node) {
  const pugi::xml_node shape = drawing_of(node)
                                   .child("wp:anchor")
                                   .child("a:graphic")
                                   .child("a:graphicData")
                                   .child("wps:wsp");
  return is_rgb_freeform(shape.child("wps:spPr")) ? shape : pugi::xml_node();
}

ElementIdentifier text::parse_tree(ElementRegistry &registry,
                                   const NumberingRegistry &numbering,
                                   const pugi::xml_node node) {
  auto [root, _] = parse_any_element_tree(registry, numbering, node);
  return root;
}

ElementIdentifier
text::link_list(ElementRegistry &registry,
                const std::span<const ElementIdentifier> paragraphs) {
  return ooxml::link_list(registry, paragraphs, list_level);
}

} // namespace odr::internal::ooxml
