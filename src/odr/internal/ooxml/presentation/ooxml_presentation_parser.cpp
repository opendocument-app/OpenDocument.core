#include <odr/internal/ooxml/presentation/ooxml_presentation_parser.hpp>

#include <odr/document_element.hpp>
#include <odr/internal/ooxml/presentation/ooxml_presentation_element_registry.hpp>

#include <functional>
#include <unordered_map>

namespace odr::internal::ooxml::presentation {

namespace {

using TreeParser = std::function<std::tuple<ElementIdentifier, pugi::xml_node>(
    ElementRegistry &registry, const ParseContext &context,
    pugi::xml_node node)>;
using ChildrenParser =
    std::function<void(ElementRegistry &registry, const ParseContext &context,
                       ElementIdentifier parent_id, pugi::xml_node node)>;

std::tuple<ElementIdentifier, pugi::xml_node>
parse_any_element_tree(ElementRegistry &registry, const ParseContext &context,
                       pugi::xml_node node);

void parse_any_element_children(ElementRegistry &registry,
                                const ParseContext &context,
                                const ElementIdentifier parent_id,
                                const pugi::xml_node node) {
  for (pugi::xml_node child_node = node.first_child(); child_node;) {
    if (const auto [child_id, next_sibling] =
            parse_any_element_tree(registry, context, child_node);
        child_id == null_element_id) {
      child_node = child_node.next_sibling();
    } else {
      registry.append_child(parent_id, child_id);
      child_node = next_sibling;
    }
  }
}

std::tuple<ElementIdentifier, pugi::xml_node>
parse_element_tree(ElementRegistry &registry, const ParseContext &context,
                   const ElementType type, const pugi::xml_node node,
                   const ChildrenParser &children_parser) {
  if (!node) {
    return {null_element_id, pugi::xml_node()};
  }

  const auto &[element_id, _] = registry.create_element(type, node);

  children_parser(registry, context, element_id, node);

  return {element_id, node.next_sibling()};
}

bool is_text_node(const pugi::xml_node node) {
  if (!node) {
    return false;
  }

  const std::string name = node.name();

  if (name == "a:t") {
    return true;
  }
  if (name == "a:tab") {
    return true;
  }

  return false;
}

std::tuple<ElementIdentifier, pugi::xml_node>
parse_text_element(ElementRegistry &registry,
                   [[maybe_unused]] const ParseContext &context,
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

void parse_slide_children(ElementRegistry &registry,
                          const ParseContext &context,
                          const ElementIdentifier parent_id,
                          const pugi::xml_node node) {
  parse_any_element_children(registry, context, parent_id,
                             node.child("p:cSld").child("p:spTree"));
}

void parse_graphic_frame_children(ElementRegistry &registry,
                                  const ParseContext &context,
                                  const ElementIdentifier parent_id,
                                  const pugi::xml_node node) {
  parse_any_element_children(registry, context, parent_id,
                             node.child("a:graphic").child("a:graphicData"));
}

/// A picture is a frame holding one image, its `p:blipFill`.
void parse_picture_children(ElementRegistry &registry,
                            [[maybe_unused]] const ParseContext &context,
                            const ElementIdentifier parent_id,
                            const pugi::xml_node node) {
  if (const pugi::xml_node fill = node.child("p:blipFill")) {
    const auto &[image_id, _] =
        registry.create_element(ElementType::image, fill);
    registry.append_child(parent_id, image_id);
  }
}

std::tuple<ElementIdentifier, pugi::xml_node>
parse_table_element(ElementRegistry &registry, const ParseContext &context,
                    const pugi::xml_node node) {
  if (!node) {
    return {null_element_id, pugi::xml_node()};
  }

  const auto &[element_id, unused1, unused2] =
      registry.create_table_element(node);

  for (const pugi::xml_node column_node :
       node.child("a:tblGrid").children("a:gridCol")) {
    const auto &[column_id, _] =
        registry.create_element(ElementType::table_column, column_node);
    registry.append_column(element_id, column_id);
  }

  for (const pugi::xml_node row_node : node.children("a:tr")) {
    const auto [row_id, _] =
        parse_element_tree(registry, context, ElementType::table_row, row_node,
                           parse_any_element_children);
    registry.append_child(element_id, row_id);
  }

  return {element_id, node.next_sibling()};
}

void parse_presentation_children(ElementRegistry &registry,
                                 const ParseContext &context,
                                 const ElementIdentifier root_id,
                                 const pugi::xml_node node) {
  for (const pugi::xml_node child_node :
       node.child("p:sldIdLst").children("p:sldId")) {
    const std::string id = child_node.attribute("r:id").value();
    const pugi::xml_node slide_node =
        context.slides_xml().at(id).document_element();
    auto [child_id, _] =
        parse_element_tree(registry, context, ElementType::slide, slide_node,
                           parse_slide_children);
    registry.append_child(root_id, child_id);
  }
}

std::tuple<ElementIdentifier, pugi::xml_node>
parse_any_element_tree(ElementRegistry &registry, const ParseContext &context,
                       const pugi::xml_node node) {
  const auto create_default_tree_parser =
      [](const ElementType type,
         const ChildrenParser &children_parser = parse_any_element_children) {
        return
            [type, children_parser](ElementRegistry &r, const ParseContext &c,
                                    const pugi::xml_node n) {
              return parse_element_tree(r, c, type, n, children_parser);
            };
      };

  static std::unordered_map<std::string, TreeParser> parser_table{
      {"p:presentation", create_default_tree_parser(
                             ElementType::root, parse_presentation_children)},
      {"p:sld",
       create_default_tree_parser(ElementType::slide, parse_slide_children)},
      {"p:sp", create_default_tree_parser(ElementType::frame)},
      {"p:pic",
       create_default_tree_parser(ElementType::frame, parse_picture_children)},
      {"p:graphicFrame", create_default_tree_parser(
                             ElementType::frame, parse_graphic_frame_children)},
      {"p:txBody", create_default_tree_parser(ElementType::group)},
      {"a:txBody", create_default_tree_parser(ElementType::group)},
      {"a:t", parse_text_element},
      {"a:tab", parse_text_element},
      {"a:br", create_default_tree_parser(ElementType::line_break)},
      {"a:p", create_default_tree_parser(ElementType::paragraph)},
      {"a:r", create_default_tree_parser(ElementType::span)},
      {"a:fld", create_default_tree_parser(ElementType::group)},
      {"a:tbl", parse_table_element},
      {"a:tc", create_default_tree_parser(ElementType::table_cell)},
  };

  if (const auto constructor_it = parser_table.find(node.name());
      constructor_it != std::end(parser_table)) {
    return constructor_it->second(registry, context, node);
  }

  return {null_element_id, pugi::xml_node()};
}

} // namespace

} // namespace odr::internal::ooxml::presentation

namespace odr::internal::ooxml {

ElementIdentifier presentation::parse_tree(ElementRegistry &registry,
                                           const ParseContext &context,
                                           const pugi::xml_node node) {
  auto [root, _] = parse_any_element_tree(registry, context, node);
  return root;
}

} // namespace odr::internal::ooxml
