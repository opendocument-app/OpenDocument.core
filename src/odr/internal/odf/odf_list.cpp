#include <odr/internal/odf/odf_list.hpp>

#include <odr/document_element.hpp>

#include <odr/internal/common/list_numbering.hpp>
#include <odr/internal/odf/odf_element_registry.hpp>
#include <odr/internal/odf/odf_style.hpp>
#include <odr/internal/xml/xml_tree_edit.hpp>
#include <odr/internal/xml/xml_util.hpp>

#include <odr/exceptions.hpp>

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <pugixml.hpp>

namespace odr::internal::odf {

namespace {

ListNumberFormat parse_number_format(const char *format) {
  const std::string value = format != nullptr ? format : "";

  if (value.empty()) {
    return ListNumberFormat::none;
  }
  if (value == "a") {
    return ListNumberFormat::letter_lower;
  }
  if (value == "A") {
    return ListNumberFormat::letter_upper;
  }
  if (value == "i") {
    return ListNumberFormat::roman_lower;
  }
  if (value == "I") {
    return ListNumberFormat::roman_upper;
  }
  // Anything else is decimal; a leading zero asks for the padded variant.
  return value.front() == '0' ? ListNumberFormat::decimal_zero
                              : ListNumberFormat::decimal;
}

/// `style:num-format` of @p format, which numbers.
const char *number_format_code(const ListNumberFormat format) {
  switch (format) {
  case ListNumberFormat::decimal_zero:
    return "01";
  case ListNumberFormat::letter_lower:
    return "a";
  case ListNumberFormat::letter_upper:
    return "A";
  case ListNumberFormat::roman_lower:
    return "i";
  case ListNumberFormat::roman_upper:
    return "I";
  default:
    return "1";
  }
}

/// The level style for `level` (counted from 0), or the deepest one defined.
pugi::xml_node level_style_node(const pugi::xml_node list_style,
                                const std::uint32_t level) {
  pugi::xml_node result;
  for (const pugi::xml_node child : list_style.children()) {
    const auto child_level = child.attribute("text:level").as_uint(1);
    if (child_level == level + 1) {
      return child;
    }
    if (!result || child_level > result.attribute("text:level").as_uint(1)) {
      result = child;
    }
  }
  return result;
}

// `style:font-name` names a font face, `fo:font-family` the family itself.
std::string bullet_font_family(const pugi::xml_node level_style,
                               const StyleRegistry &styles) {
  const pugi::xml_node properties = level_style.child("style:text-properties");
  if (const pugi::xml_attribute font_name =
          properties.attribute("style:font-name")) {
    if (const pugi::xml_node font_face =
            styles.font_face_node(font_name.value())) {
      return font_face.attribute("svg:font-family").value();
    }
    return font_name.value();
  }
  return properties.attribute("fo:font-family").value();
}

/// Level @p level (counted from 0) of @p list_style, as LibreOffice labels it.
ListLevel read_level(const pugi::xml_node list_style, const std::uint32_t level,
                     const StyleRegistry &styles) {
  const pugi::xml_node level_style = level_style_node(list_style, level);
  const std::string name = level_style.name();

  if (name == "text:list-level-style-number" ||
      name == "text:outline-level-style") {
    const ListNumberFormat format =
        parse_number_format(level_style.attribute("style:num-format").value());
    std::string label = level_style.attribute("style:num-prefix").value();
    if (format != ListNumberFormat::none) {
      const auto display_levels =
          level_style.attribute("text:display-levels").as_uint(1);
      const std::uint32_t first =
          display_levels > level ? 0 : level - display_levels + 1;
      bool joined = false;
      for (std::uint32_t i = first; i <= level; ++i) {
        if (i < level &&
            parse_number_format(level_style_node(list_style, i)
                                    .attribute("style:num-format")
                                    .value()) == ListNumberFormat::none) {
          continue;
        }
        if (joined) {
          label += ".";
        }
        label += ListLevel::level_placeholder;
        label += static_cast<char>(i + 1);
        joined = true;
      }
    }
    label += level_style.attribute("style:num-suffix").value();

    return {format, std::move(label),
            level_style.attribute("text:start-value").as_uint(1)};
  }

  std::string label;
  if (name == "text:list-level-style-bullet") {
    label = level_style.attribute("text:bullet-char").value();
  }
  if (!label.empty()) {
    label =
        resolve_bullet(label, level, bullet_font_family(level_style, styles));
  }
  if (label.empty()) {
    // A bullet without a character, and the image variant, still want a mark.
    label = "•";
  }
  return {ListNumberFormat::bullet, std::move(label), 1};
}

/// LibreOffice's lists and outline have ten levels, a deeper one is the tenth.
constexpr std::uint32_t max_level = 10;

std::uint32_t clamp_level(const std::size_t depth) {
  return static_cast<std::uint32_t>(
      std::min(depth, static_cast<std::size_t>(max_level - 1)));
}

bool is_ordered(const ListNumberFormat format) {
  return format != ListNumberFormat::bullet && format != ListNumberFormat::none;
}

/// Opens each level above @p level that no item has opened yet at its start.
void start_skipped_levels(ListCounter &counter, const pugi::xml_node list_style,
                          const std::uint32_t level,
                          const StyleRegistry &styles) {
  for (std::uint32_t skipped = 0; skipped < level; ++skipped) {
    if (!counter.is_open(skipped)) {
      counter.start(skipped, read_level(list_style, skipped, styles));
    }
  }
}

/// Whether @p list_item has a paragraph to number before any nested list.
bool has_own_paragraph(const pugi::xml_node list_item) {
  for (const pugi::xml_node child : list_item.children()) {
    const std::string_view name = child.name();
    if (name == "text:p" || name == "text:h") {
      return true;
    }
    if (name == "text:list") {
      return false;
    }
  }
  return false;
}

class Resolver final {
public:
  Resolver(ElementRegistry &registry, const StyleRegistry &styles)
      : m_registry{&registry}, m_styles{&styles} {}

  void walk(const ElementIdentifier id) {
    for (ElementIdentifier child_id = id; child_id != null_element_id;
         child_id = m_registry->element_at(child_id).next_sibling_id) {
      const ElementRegistry::Element &element =
          m_registry->element_at(child_id);

      switch (element.type) {
      case ElementType::list:
        walk_list_(child_id, element);
        break;
      case ElementType::list_item:
        walk_list_item_(child_id, element);
        break;
      case ElementType::paragraph:
        if (m_open_lists.empty()) {
          number_heading_(child_id, element);
        }
        walk(element.first_child_id);
        break;
      default:
        walk(element.first_child_id);
        break;
      }
    }
  }

private:
  ElementRegistry *m_registry{nullptr};
  const StyleRegistry *m_styles{nullptr};

  std::unordered_map<std::string, ListCounter> m_counters;
  ListCounter m_outline;
  std::vector<std::string> m_open_lists;
  /// How often each style's counters started again, which tells the lists
  /// that count apart.
  std::unordered_map<std::string, std::uint32_t> m_restarts;

  [[nodiscard]] ListLevel level_at_(const std::string &style_name,
                                    const std::uint32_t level) const {
    return read_level(m_styles->list_style_node(style_name), level, *m_styles);
  }

  void walk_list_(const ElementIdentifier id,
                  const ElementRegistry::Element &element) {
    const std::uint32_t level = clamp_level(m_open_lists.size());

    // A nested list usually carries no style of its own and stays on the one
    // its ancestor opened.
    std::string style_name = element.node.attribute("text:style-name").value();
    if (style_name.empty() && !m_open_lists.empty()) {
      style_name = m_open_lists.back();
    }

    // Only an outermost list restarts; a nested one continues under the
    // counters its parent item just reset.
    if (level == 0 &&
        !element.node.attribute("text:continue-numbering").as_bool()) {
      m_counters.erase(style_name);
      ++m_restarts[style_name];
    }

    m_registry->set_list_type(id,
                              is_ordered(level_at_(style_name, level).format())
                                  ? ListType::ordered
                                  : ListType::unordered);

    m_open_lists.push_back(std::move(style_name));
    walk(element.first_child_id);
    m_open_lists.pop_back();
  }

  /// Numbers a heading after the outline style at its `text:outline-level`.
  void number_heading_(const ElementIdentifier id,
                       const ElementRegistry::Element &element) {
    const pugi::xml_node node = element.node;
    if (std::string_view(node.name()) != "text:h" ||
        node.attribute("text:is-list-header").as_bool()) {
      return;
    }
    const std::uint32_t outline_level =
        node.attribute("text:outline-level").as_uint(1);
    const pugi::xml_node outline_style = m_styles->outline_style_node();
    if (outline_level == 0 || !outline_style) {
      return;
    }
    const std::uint32_t level = clamp_level(outline_level - 1);

    ListLevel list_level = read_level(outline_style, level, *m_styles);
    if (node.attribute("text:restart-numbering").as_bool()) {
      list_level = list_level.with_start(
          node.attribute("text:start-value").as_uint(list_level.start()));
      m_outline.restart(level, 0);
    }

    start_skipped_levels(m_outline, outline_style, level, *m_styles);
    ListMarker marker;
    marker.text = m_outline.advance(level, list_level);
    if (!marker.text.empty()) {
      m_registry->set_list_marker(id, std::move(marker));
    }
  }

  void walk_list_item_(const ElementIdentifier id,
                       const ElementRegistry::Element &element) {
    ListMarker marker;
    if (!m_open_lists.empty() &&
        std::string(element.node.name()) != "text:list-header") {
      const std::uint32_t level = clamp_level(m_open_lists.size() - 1);
      const std::string &style_name = m_open_lists.back();
      const pugi::xml_node list_style = m_styles->list_style_node(style_name);

      const pugi::xml_attribute start =
          element.node.attribute("text:start-value");
      ListLevel definition = level_at_(style_name, level);
      if (start) {
        definition = definition.with_start(start.as_uint(1));
      }
      std::vector<ListLevel> above;
      above.reserve(level);
      for (std::uint32_t at = 0; at < level; ++at) {
        above.push_back(read_level(list_style, at, *m_styles));
      }

      // the first item of the first level starts its list, as one given a
      // start does
      bool restart = static_cast<bool>(start);
      if (has_own_paragraph(element.node)) {
        ListCounter &counter = m_counters[style_name];
        restart = restart || (level == 0 && !counter.is_open(0));
        if (restart) {
          counter.restart(level, 0);
        }
        start_skipped_levels(counter, list_style, level, *m_styles);
        marker.text = counter.advance(level, definition);
        if (is_ordered(definition.format())) {
          marker.number = counter.number(level);
        }
      }
      ListCount count(style_name + "#" + std::to_string(m_restarts[style_name]),
                      level, std::move(definition), std::move(above));
      marker.count = restart ? count.with_restart() : std::move(count);
    }
    m_registry->set_list_marker(id, std::move(marker));

    walk(element.first_child_id);
  }
};

using TreeEditor = xml::TreeEditor<ElementRegistry>;

class ListEditor final {
public:
  ListEditor(ElementRegistry &registry, StyleRegistry &styles)
      : m_registry{&registry}, m_styles{&styles}, m_editor{registry} {}

  void set(const ElementIdentifier paragraph_id,
           const std::optional<ParagraphList> &list,
           const std::optional<Measure> &indent) const {
    if (type_(paragraph_id) != ElementType::paragraph) {
      throw std::invalid_argument("only a paragraph is a list item");
    }
    const std::optional<ParagraphList> current =
        paragraph_list(*m_registry, paragraph_id);
    if (!list.has_value()) {
      leave_(paragraph_id);
      return;
    }
    const std::string style = style_for_(paragraph_id, *list, current, indent);
    if (current.has_value() && current->has_style() &&
        current->level() == list->level() && current->style() == style) {
      return;
    }
    if (list->level() >= max_level) {
      throw UnsupportedOperation();
    }
    if (list->level() > 0) {
      // the item before it, as the paragraph will find it once out of its
      // list, is at most one level higher
      const ElementIdentifier before_id = paragraph_before_(paragraph_id);
      if (before_id == null_element_id || !is_item_(parent_(before_id)) ||
          style_of_(top_(before_id)) != style ||
          depth_(parent_(parent_(before_id))) + 1 < list->level()) {
        throw UnsupportedOperation();
      }
    }
    leave_(paragraph_id);
    join_(paragraph_id, style, list->level());
  }

  void start(const ElementIdentifier paragraph_id,
             const std::optional<std::uint32_t> start) const {
    const ElementIdentifier item_id = parent_(paragraph_id);
    const ElementIdentifier list_id = parent_(item_id);
    if (!is_item_(item_id) || at_(item_id).first_child_id != paragraph_id ||
        is_item_(parent_(list_id)) ||
        m_registry->list_type(list_id) != ListType::ordered) {
      throw UnsupportedOperation();
    }
    pugi::xml_node item = at_(item_id).node;
    if (start.has_value()) {
      xml::set_attribute(item, "text:start-value",
                         std::to_string(*start).c_str());
      return;
    }
    // a list that continued another before the start still does without it
    if (at_(list_id).first_child_id != item_id ||
        (item.attribute("text:start-value") &&
         at_(list_id).node.attribute("text:continue-numbering").as_bool())) {
      item.remove_attribute("text:start-value");
      return;
    }
    const ElementIdentifier numbered_id = numbered_before_(list_id);
    if (numbered_id == null_element_id) {
      return;
    }
    item.remove_attribute("text:start-value");
    const std::string from = style_of_(list_id);
    const std::string to = style_of_(numbered_id);
    xml::set_attribute(at_(list_id).node, "text:style-name", to.c_str());
    xml::set_attribute(at_(list_id).node, "text:continue-numbering", "true");
    if (from != to) {
      for (ElementIdentifier id = next_list_(list_id);
           id != null_element_id && style_of_(id) == from &&
           at_(id).node.attribute("text:continue-numbering").as_bool();
           id = next_list_(id)) {
        xml::set_attribute(at_(id).node, "text:style-name", to.c_str());
      }
    }
    if (at_(list_id).previous_sibling_id == numbered_id) {
      join_lists_(numbered_id, list_id);
    }
  }

  void label(const ElementIdentifier paragraph_id,
             const ListLabel &label) const {
    const std::optional<ParagraphList> list =
        paragraph_list(*m_registry, paragraph_id);
    if (!list.has_value() || !list->has_style()) {
      throw UnsupportedOperation();
    }
    pugi::xml_node list_style = m_styles->list_style_node(list->style());
    pugi::xml_node level_style = level_style_node(list_style, list->level());
    if (std::string_view(level_style.name()) !=
        (label.is_bulleted() ? "text:list-level-style-bullet"
                             : "text:list-level-style-number")) {
      throw UnsupportedOperation();
    }
    if (level_style.attribute("text:level").as_uint(1) != list->level() + 1) {
      level_style = list_style.append_copy(level_style);
      level_style.attribute("text:level").set_value(list->level() + 1);
    }
    if (label.is_bulleted()) {
      xml::set_attribute(level_style, "text:bullet-char",
                         label.bullet().c_str());
      // a glyph in Unicode, not in the symbol font the old one was in
      pugi::xml_node properties = level_style.child("style:text-properties");
      properties.remove_attribute("style:font-name");
      properties.remove_attribute("fo:font-family");
    } else {
      xml::set_attribute(level_style, "style:num-format",
                         number_format_code(label.number_format()));
    }
  }

private:
  ElementRegistry *m_registry{nullptr};
  StyleRegistry *m_styles{nullptr};
  TreeEditor m_editor;

  [[nodiscard]] const ElementRegistry::Element &
  at_(const ElementIdentifier id) const {
    return m_registry->element_at(id);
  }
  [[nodiscard]] ElementType type_(const ElementIdentifier id) const {
    return at_(id).type;
  }
  [[nodiscard]] ElementIdentifier parent_(const ElementIdentifier id) const {
    return at_(id).parent_id;
  }
  [[nodiscard]] bool is_list_(const ElementIdentifier id) const {
    return id != null_element_id && type_(id) == ElementType::list;
  }
  [[nodiscard]] bool is_item_(const ElementIdentifier id) const {
    return id != null_element_id && type_(id) == ElementType::list_item;
  }

  /// The outermost list @p id is in, @p id itself where it is in none.
  [[nodiscard]] ElementIdentifier top_(ElementIdentifier id) const {
    for (ElementIdentifier up_id = id; up_id != null_element_id;
         up_id = parent_(up_id)) {
      if (is_list_(up_id)) {
        id = up_id;
      } else if (!is_item_(up_id) && up_id != id) {
        break;
      }
    }
    return id;
  }

  [[nodiscard]] std::uint32_t depth_(const ElementIdentifier list_id) const {
    std::uint32_t depth = 0;
    for (ElementIdentifier up_id = parent_(list_id); is_item_(up_id);
         up_id = parent_(parent_(up_id))) {
      ++depth;
    }
    return depth;
  }

  [[nodiscard]] std::string style_of_(const ElementIdentifier list_id) const {
    return is_list_(list_id)
               ? at_(list_id).node.attribute("text:style-name").value()
               : "";
  }

  /// The paragraph before @p id in the lists around it and the one before
  /// them, null where there is none.
  [[nodiscard]] ElementIdentifier
  paragraph_before_(ElementIdentifier id) const {
    while (at_(id).previous_sibling_id == null_element_id) {
      id = parent_(id);
      if (!is_item_(id) && !is_list_(id)) {
        return null_element_id;
      }
    }
    id = at_(id).previous_sibling_id;
    while (is_list_(id) || is_item_(id)) {
      id = at_(id).last_child_id;
    }
    return id;
  }

  /// The paragraph after @p id in the lists around it and the one after them.
  [[nodiscard]] ElementIdentifier paragraph_after_(ElementIdentifier id) const {
    while (at_(id).next_sibling_id == null_element_id) {
      id = parent_(id);
      if (!is_item_(id) && !is_list_(id)) {
        return null_element_id;
      }
    }
    id = at_(id).next_sibling_id;
    while (is_list_(id) || is_item_(id)) {
      id = at_(id).first_child_id;
    }
    return id;
  }

  /// The nearest list before the outermost list @p list_id, in document
  /// order, that numbers its first level; null where there is none.
  [[nodiscard]] ElementIdentifier
  numbered_before_(ElementIdentifier list_id) const {
    for (ElementIdentifier id = list_id;;) {
      if (const ElementIdentifier previous_id = at_(id).previous_sibling_id;
          previous_id != null_element_id) {
        id = previous_id;
        while (!is_list_(id) && at_(id).last_child_id != null_element_id) {
          id = at_(id).last_child_id;
        }
      } else if (id = parent_(id); id == null_element_id) {
        return null_element_id;
      }
      if (is_list_(id) && m_registry->list_type(id) == ListType::ordered) {
        return id;
      }
    }
  }

  /// The next outermost list after the outermost list @p list_id, in
  /// document order; null where there is none.
  [[nodiscard]] ElementIdentifier next_list_(ElementIdentifier id) const {
    for (bool descend = false;;) {
      if (const ElementIdentifier child_id = at_(id).first_child_id;
          descend && !is_list_(id) && child_id != null_element_id) {
        id = child_id;
      } else {
        while (at_(id).next_sibling_id == null_element_id) {
          if (id = parent_(id); id == null_element_id) {
            return null_element_id;
          }
        }
        id = at_(id).next_sibling_id;
      }
      if (is_list_(id)) {
        return id;
      }
      descend = true;
    }
  }

  [[nodiscard]] bool is_kind_(const std::string &style, const ListType type,
                              const std::uint32_t level) const {
    const pugi::xml_node list_style = m_styles->list_style_node(style);
    return list_style &&
           is_ordered(read_level(list_style, level, *m_styles).format()) ==
               (type == ListType::ordered);
  }

  /// Whether items of @p style show a marker on @p level.
  [[nodiscard]] bool shows_marker_(const std::string &style,
                                   const std::uint32_t level) const {
    const pugi::xml_node list_style = m_styles->list_style_node(style);
    return list_style && read_level(list_style, level, *m_styles).format() !=
                             ListNumberFormat::none;
  }

  /// @p list's style, else the paragraph's own of that kind, else the one of a
  /// list of its kind next to it that shows a marker, else the document's
  /// default.
  [[nodiscard]] std::string
  style_for_(const ElementIdentifier paragraph_id, const ParagraphList &list,
             const std::optional<ParagraphList> &current,
             const std::optional<Measure> &indent) const {
    if (list.has_style()) {
      if (!m_styles->list_style_node(list.style())) {
        throw std::invalid_argument("no list style " + list.style());
      }
      return list.style();
    }
    if (current.has_value() && current->has_style() &&
        is_kind_(current->style(), list.type(), list.level())) {
      return current->style();
    }
    for (const ElementIdentifier near_id :
         {paragraph_before_(paragraph_id), paragraph_after_(paragraph_id)}) {
      if (near_id != null_element_id && is_item_(parent_(near_id))) {
        if (std::string style = style_of_(top_(near_id));
            is_kind_(style, list.type(), list.level()) &&
            shows_marker_(style, list.level())) {
          return style;
        }
      }
    }
    return m_styles->default_list_style(
        automatic_styles_of(at_(paragraph_id).node), list.type(),
        current.has_value()
            ? m_styles->list_indent(style_of_(top_(paragraph_id)))
            : indent);
  }

  /// Takes @p paragraph_id out of every list around it. The items and lists
  /// it leaves are cut around it, and what follows at the top counts on.
  void leave_(const ElementIdentifier paragraph_id) const {
    while (is_item_(parent_(paragraph_id))) {
      const ElementIdentifier item_id = parent_(paragraph_id);
      const ElementIdentifier list_id = parent_(item_id);
      const bool item_emptied = at_(item_id).first_child_id == paragraph_id;
      const bool list_emptied =
          item_emptied && at_(list_id).first_child_id == item_id;
      const std::string start =
          item_emptied ? at_(item_id).node.attribute("text:start-value").value()
                       : "";

      if (at_(paragraph_id).next_sibling_id != null_element_id) {
        pugi::xml_node rest =
            at_(m_editor.cut_after(item_id, paragraph_id)).node;
        rest.remove_attribute("text:start-value");
        if (!item_emptied) {
          rest.remove_attribute("xml:id");
        }
      }
      if (at_(item_id).next_sibling_id != null_element_id) {
        const ElementIdentifier rest_id = m_editor.cut_after(list_id, item_id);
        pugi::xml_node rest = at_(rest_id).node;
        if (!start.empty()) {
          xml::set_attribute(at_(at_(rest_id).first_child_id).node,
                             "text:start-value", start.c_str());
        }
        if (!list_emptied) {
          rest.remove_attribute("xml:id");
          if (!is_item_(parent_(list_id))) {
            xml::set_attribute(rest, "text:continue-numbering", "true");
          }
        }
      }
      m_editor.move_beside(paragraph_id, list_id, Placement::after);
      if (item_emptied) {
        m_editor.remove(item_id);
      }
      if (list_emptied) {
        m_editor.remove(list_id);
      }
    }
  }

  /// Puts @p paragraph_id, in no list, into an item of @p style at @p level:
  /// of the list before it, else the one after it, else a new one.
  void join_(const ElementIdentifier paragraph_id, const std::string &style,
             const std::uint32_t level) const {
    const ElementIdentifier previous_id = at_(paragraph_id).previous_sibling_id;
    const ElementIdentifier next_id = at_(paragraph_id).next_sibling_id;

    if (level == 0 && style_of_(previous_id) != style &&
        style_of_(next_id) == style) {
      const ElementIdentifier first_id = at_(next_id).first_child_id;
      const ElementIdentifier item_id = m_editor.append_new(
          next_id, "text:list-item", ElementType::list_item);
      m_editor.move_beside(item_id, first_id, Placement::before);
      m_editor.move_into(paragraph_id, item_id);
      // a restart stays with the numbering
      pugi::xml_node first = at_(first_id).node;
      if (const pugi::xml_attribute start =
              first.attribute("text:start-value")) {
        xml::set_attribute(at_(item_id).node, "text:start-value",
                           start.value());
        first.remove_attribute(start);
      }
      return;
    }

    ElementIdentifier list_id = previous_id;
    if (style_of_(previous_id) != style) {
      list_id = m_editor.insert_beside(paragraph_id, Placement::before,
                                       "text:list", ElementType::list);
      xml::set_attribute(at_(list_id).node, "text:style-name", style.c_str());
    }
    for (std::uint32_t depth = 0; depth < level; ++depth) {
      const ElementIdentifier item_id = at_(list_id).last_child_id;
      const ElementIdentifier last_id = at_(item_id).last_child_id;
      list_id = is_list_(last_id) ? last_id
                                  : m_editor.append_new(item_id, "text:list",
                                                        ElementType::list);
    }
    const ElementIdentifier item_id =
        m_editor.append_new(list_id, "text:list-item", ElementType::list_item);
    m_editor.move_into(paragraph_id, item_id);

    const ElementIdentifier top_id = top_(paragraph_id);
    if (const ElementIdentifier after_id = at_(top_id).next_sibling_id;
        style_of_(after_id) == style &&
        at_(after_id).node.attribute("text:continue-numbering").as_bool()) {
      join_lists_(top_id, after_id);
    }
  }

  /// Moves the items of @p next_id, the list right after @p list_id, into it
  /// and removes it. An item with no paragraph of its own goes into the item
  /// before it.
  void join_lists_(const ElementIdentifier list_id,
                   const ElementIdentifier next_id) const {
    for (ElementIdentifier item_id = at_(next_id).first_child_id;
         item_id != null_element_id;) {
      const ElementIdentifier following_id = at_(item_id).next_sibling_id;
      const ElementIdentifier last_id = at_(list_id).last_child_id;
      const ElementIdentifier first_id = at_(item_id).first_child_id;
      if (is_item_(last_id) && is_list_(first_id)) {
        for (ElementIdentifier child_id = first_id;
             child_id != null_element_id;) {
          const ElementIdentifier sibling_id = at_(child_id).next_sibling_id;
          if (const ElementIdentifier tail_id = at_(last_id).last_child_id;
              child_id == first_id && is_list_(tail_id)) {
            join_lists_(tail_id, child_id);
          } else {
            m_editor.move_into(child_id, last_id);
          }
          child_id = sibling_id;
        }
        m_editor.remove(item_id);
      } else {
        m_editor.move_into(item_id, list_id);
      }
      item_id = following_id;
    }
    m_editor.remove(next_id);
  }
};

} // namespace

std::optional<ParagraphList>
paragraph_list(const ElementRegistry &registry,
               const ElementIdentifier paragraph_id) {
  const ElementIdentifier item_id = registry.element_at(paragraph_id).parent_id;
  if (item_id == null_element_id ||
      registry.element_at(item_id).type != ElementType::list_item ||
      std::string_view(registry.element_at(item_id).node.name()) ==
          "text:list-header") {
    return std::nullopt;
  }
  ElementIdentifier list_id = registry.element_at(item_id).parent_id;
  const ListType type = registry.list_type(list_id);
  std::uint32_t level = 0;
  std::string style;
  for (; list_id != null_element_id;
       list_id = registry.element_at(list_id).parent_id) {
    const ElementRegistry::Element &element = registry.element_at(list_id);
    if (element.type == ElementType::list) {
      if (const char *name = element.node.attribute("text:style-name").value();
          *name != '\0') {
        style = name;
      }
      ++level;
    } else if (element.type != ElementType::list_item) {
      break;
    }
  }
  return ParagraphList(type, level - 1).with_style(std::move(style));
}

std::optional<ListDefinition> list_definition(const ElementRegistry &registry,
                                              const StyleRegistry &styles,
                                              ElementIdentifier list_id) {
  std::string style;
  for (; list_id != null_element_id && style.empty();
       list_id = registry.element_at(list_id).parent_id) {
    const ElementRegistry::Element &element = registry.element_at(list_id);
    if (element.type == ElementType::list) {
      style = element.node.attribute("text:style-name").value();
    } else if (element.type != ElementType::list_item) {
      break;
    }
  }
  const pugi::xml_node list_style = styles.list_style_node(style);
  if (!list_style) {
    return std::nullopt;
  }
  std::vector<ListLevel> levels;
  levels.reserve(max_level);
  for (std::uint32_t level = 0; level < max_level; ++level) {
    levels.push_back(read_level(list_style, level, styles));
  }
  const std::optional<Measure> indent = styles.list_indent(style);
  const ListDefinition result(std::move(style), std::move(levels));
  return indent.has_value() ? result.with_indent(*indent) : result;
}

void set_paragraph_list(ElementRegistry &registry, StyleRegistry &styles,
                        const ElementIdentifier paragraph_id,
                        const std::optional<ParagraphList> &list,
                        const std::optional<Measure> &indent) {
  ListEditor(registry, styles).set(paragraph_id, list, indent);
}

std::optional<std::uint32_t>
paragraph_list_start(const ElementRegistry &registry,
                     const ElementIdentifier paragraph_id) {
  const std::optional<ListCount> &count =
      registry.list_marker(registry.element_at(paragraph_id).parent_id).count;
  return count.has_value() && count->restarts() &&
                 is_ordered(count->definition().format())
             ? std::optional(count->definition().start())
             : std::nullopt;
}

void set_paragraph_list_start(ElementRegistry &registry, StyleRegistry &styles,
                              const ElementIdentifier paragraph_id,
                              const std::optional<std::uint32_t> start) {
  ListEditor(registry, styles).start(paragraph_id, start);
}

void set_paragraph_list_label(ElementRegistry &registry, StyleRegistry &styles,
                              const ElementIdentifier paragraph_id,
                              const ListLabel &label) {
  ListEditor(registry, styles).label(paragraph_id, label);
}

void resolve_list_numbering(ElementRegistry &registry,
                            const StyleRegistry &styles,
                            const ElementIdentifier root_id) {
  if (root_id == null_element_id) {
    return;
  }
  Resolver{registry, styles}.walk(registry.element_at(root_id).first_child_id);
}

} // namespace odr::internal::odf
