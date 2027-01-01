#pragma once

#include <odr/document_element.hpp>
#include <odr/style.hpp>

#include <odr/internal/xml/xml_tree_edit.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <pugixml.hpp>

namespace pugi {
class xml_attribute;
class xml_document;
class xml_node;
} // namespace pugi

namespace odr::internal::abstract {
class ReadableFilesystem;
} // namespace odr::internal::abstract

namespace odr::internal {
class AbsPath;
} // namespace odr::internal

namespace odr::internal::ooxml {

/// Writes before @p before, or appends: Word text/tab nodes or one DrawingML
/// text node. Empty text still creates a node.
xml::NodeSpan write_text_nodes(pugi::xml_node parent, pugi::xml_node before,
                               const std::string &text,
                               std::string_view prefix);

/// `RRGGBB`, as `w:color/@w:val` and `a:srgbClr/@val` spell one.
std::string hex_color(const Color &color);
/// Whether @p node or a node around it is a @p name.
bool has_ancestor_or_self(pugi::xml_node node, std::string_view name);
/// The `w:highlight` name of @p color, where it is one of the sixteen
/// ([ECMA-376] 17.18.40).
std::optional<std::string_view> highlight_name(const Color &color);

std::optional<std::string> read_string_attribute(pugi::xml_attribute);
/// Whether the `cNvPr` or `wp:docPr` @p properties mark its picture
/// decorative, in an Office extension.
bool is_decorative(pugi::xml_node properties);
/// The text alternative its author gave the picture of @p properties.
std::optional<std::string> read_image_description(pugi::xml_node properties);
std::optional<Color> read_color_attribute(pugi::xml_attribute);
/// The `a:srgbClr` of @p parent, else the value its `a:sysClr` last resolved
/// to. [ECMA-376] 20.1.2.3.32, 20.1.2.3.33
std::optional<Color> read_drawing_rgb_color(pugi::xml_node parent);
/// [ECMA-376] 18.8.19: a negative @p tint moves the lightness toward black, a
/// positive one toward white.
Color apply_tint(const Color &color, double tint);
std::optional<Measure> read_half_point_attribute(pugi::xml_attribute);
std::optional<Measure> read_eighth_point_attribute(pugi::xml_attribute);
std::optional<Measure> read_hundredth_point_attribute(pugi::xml_attribute);
std::optional<Measure> read_emus_attribute(pugi::xml_attribute);
/// [ECMA-376] 20.1.10.31 `ST_LineCap`; a flat one is unset.
std::optional<LineCap> read_line_cap_attribute(pugi::xml_attribute);
/// EMUs written as a node's text, the way `wp:posOffset` states an offset.
std::optional<Measure> read_emus_text(pugi::xml_node);
/// @p length in EMUs; it is a length of fixed size.
std::int64_t emus(const Measure &length);
std::optional<Measure> read_twips_attribute(pugi::xml_attribute);
std::optional<Measure> read_pct_attribute(pugi::xml_attribute);
std::optional<Measure> read_width_attribute(pugi::xml_node);
bool read_on_off_attribute(pugi::xml_attribute);
bool read_on_off_attribute(pugi::xml_node);
std::optional<bool> read_line_attribute(pugi::xml_attribute);
std::optional<bool> read_line_attribute(pugi::xml_node);
std::optional<std::string> read_shadow_attribute(pugi::xml_attribute);
std::optional<std::string> read_shadow_attribute(pugi::xml_node);
std::optional<FontWeight> read_font_weight_attribute(pugi::xml_attribute);
std::optional<FontWeight> read_font_weight_attribute(pugi::xml_node);
std::optional<FontStyle> read_font_style_attribute(pugi::xml_attribute);
std::optional<FontStyle> read_font_style_attribute(pugi::xml_node);
std::optional<TextAlign> read_text_align_attribute(pugi::xml_attribute);
std::optional<TextAlign> read_drawing_text_align_attribute(pugi::xml_attribute);
/// [ECMA-376] 17.3.1.6 `w:bidi`; absent says nothing.
std::optional<TextDirection> read_text_direction_attribute(pugi::xml_node);
/// [ECMA-376] 21.1.2.2.7 `a:pPr/@rtl`.
std::optional<TextDirection>
    read_drawing_text_direction_attribute(pugi::xml_attribute);
std::optional<VerticalAlign> read_vertical_align_attribute(pugi::xml_attribute);
std::optional<VerticalAlign>
    read_drawing_vertical_align_attribute(pugi::xml_attribute);
/// [ECMA-376] 17.3.4 `CT_Border`; `w:sz` is in eighths of a point. `nil` and
/// `none` draw nothing, which is not the same as saying nothing.
std::optional<std::string> read_border_node(pugi::xml_node);
/// The four sides of a `w:tblBorders`/`w:tcBorders`.
DirectionalStyle<std::string> read_borders_node(pugi::xml_node);

/// Resolves a package target against its source part; rejects an empty target.
AbsPath resolve_part_path(const AbsPath &source, std::string_view target);

using Relations = std::unordered_map<std::string, std::string>;
using XmlDocumentsAndRelations =
    std::unordered_map<AbsPath, std::pair<pugi::xml_document, Relations>>;
using SharedStrings = std::vector<pugi::xml_node>;

std::unordered_map<std::string, std::string>
parse_relationships(const pugi::xml_document &relations);
/// The relationships part of the part at @p path.
AbsPath relationships_path(const AbsPath &path);
std::unordered_map<std::string, std::string>
parse_relationships(const abstract::ReadableFilesystem &filesystem,
                    const AbsPath &path);
std::optional<AbsPath>
parse_relationship_target(const abstract::ReadableFilesystem &filesystem,
                          const AbsPath &path, std::string_view type);
/// Every part a relationship of @p type leads to from @p path, in the order
/// the relationships state them.
std::vector<AbsPath>
parse_relationship_targets(const abstract::ReadableFilesystem &filesystem,
                           const AbsPath &path, std::string_view type);

/// The font a Word `.odttf` holds: its first 32 bytes XORed with the
/// `w:fontKey` GUID @p key, its bytes taken last to first.
std::string deobfuscate_font(std::string data, std::string_view key);
/// The font an Embedded OpenType file holds, as PowerPoint stores it in a
/// `.fntdata`; none for one compressed with MicroType Express. A plain
/// TrueType or OpenType font is itself.
std::optional<std::string> embedded_open_type_font(std::string data);

/// Wraps @p paragraphs, a run of list items without a parent, in the lists and
/// items @p level_of nests them in, and answers the outermost list. Word and
/// drawingml write a flat run and leave the nesting to a level: one list per
/// open level, each nested list hanging off the item that opened it, and
/// consecutive items of one level sharing it. Each wrapper shares the node of
/// the paragraph that opens it.
template <typename Registry, typename LevelOf>
ElementIdentifier link_list(Registry &registry,
                            const std::span<const ElementIdentifier> paragraphs,
                            const LevelOf &level_of) {
  const auto &[list_id, _] = registry.create_element(
      ElementType::list, registry.element_at(paragraphs.front()).node);

  std::vector<ElementIdentifier> open_lists{list_id};
  std::vector<ElementIdentifier> open_items{null_element_id};

  for (const ElementIdentifier paragraph_id : paragraphs) {
    const pugi::xml_node node = registry.element_at(paragraph_id).node;
    const std::uint32_t level = level_of(node);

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
