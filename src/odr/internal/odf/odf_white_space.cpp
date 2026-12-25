#include <odr/internal/odf/odf_white_space.hpp>

#include <odr/internal/abstract/file.hpp>
#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/xml/xml_util.hpp>

#include <algorithm>
#include <array>
#include <string_view>

#include <pugixml.hpp>

namespace odr::internal::odf {

namespace {

constexpr std::string_view white_space = " \t\n\r";

bool is_white_space(const std::string_view text) {
  return text.find_first_not_of(white_space) == std::string_view::npos;
}

bool has_line_break(const std::string_view text) {
  return text.find_first_of("\n\r") != std::string_view::npos;
}

void remove_node(const pugi::xml_node node) {
  node.parent().remove_child(node);
}

/// The text of one paragraph as a reader collapses it, across its elements.
class Flow final {
public:
  /// White space between two elements.
  void add_gap(const pugi::xml_node node) {
    if (m_after_space || m_gap) {
      remove_node(node);
    } else {
      m_gap = node;
    }
  }

  void add_text(const std::string_view text) {
    if (text.empty()) {
      return;
    }
    if (m_gap && white_space.contains(text.front())) {
      remove_node(m_gap);
      m_gap = {};
    }
    keep_gap();
    m_after_space = white_space.contains(text.back());
  }

  /// What is no text and ends a run of white space.
  void add_object() {
    keep_gap();
    m_after_space = false;
  }

  /// A space at the end stays, as in LibreOffice; indentation does not.
  void finish() {
    if (m_gap && has_line_break(m_gap.value())) {
      remove_node(m_gap);
    } else {
      keep_gap();
    }
  }

private:
  bool m_after_space{true};
  pugi::xml_node m_gap;

  void keep_gap() {
    if (m_gap && std::string_view(m_gap.value()) != " ") {
      m_gap.set_value(" ");
    }
    m_gap = {};
  }
};

bool is_paragraph(const std::string_view name) {
  return name == "text:p" || name == "text:h";
}

/// Whether the content of @p name is text of the paragraph around it.
bool is_inline(const std::string_view name) {
  static constexpr std::array<std::string_view, 6> names{
      "text:span",       "text:a",         "text:meta",
      "text:meta-field", "text:ruby-base", "loext:content-control"};
  return std::ranges::contains(names, name);
}

/// Whether @p name marks a place in the text, which white space collapses
/// across.
bool is_mark(const std::string_view name) {
  static constexpr std::array<std::string_view, 6> prefixes{
      "text:bookmark",        "text:reference-mark",
      "text:toc-mark",        "text:alphabetical-index-mark",
      "text:user-index-mark", "text:change"};
  return name != "text:bookmark-ref" &&
         std::ranges::any_of(prefixes, [&](const std::string_view prefix) {
           return name.starts_with(prefix);
         });
}

/// Drops the white space under @p node that is layout. @p flow is the
/// paragraph @p node is an inline part of, null for any other element.
void drop_layout(const pugi::xml_node node, Flow *const flow) {
  const pugi::xml_node first = node.first_child();
  const bool lone = first && !first.next_sibling();
  const bool in_ruby = std::string_view(node.name()) == "text:ruby";

  for (pugi::xml_node child = first; child;) {
    const pugi::xml_node next = child.next_sibling();
    if (child.type() == pugi::node_pcdata) {
      const std::string_view text = child.value();
      if (!is_white_space(text) || (lone && !has_line_break(text))) {
        if (flow != nullptr) {
          flow->add_text(text);
        }
      } else if (flow != nullptr && !in_ruby) {
        flow->add_gap(child);
      } else {
        remove_node(child);
      }
    } else if (const std::string_view name = child.name(); is_paragraph(name)) {
      Flow paragraph;
      drop_layout(child, &paragraph);
      paragraph.finish();
    } else if (flow != nullptr && (is_inline(name) || name == "text:ruby")) {
      drop_layout(child, flow);
    } else {
      if (flow != nullptr && name != "text:ruby-text" && !is_mark(name)) {
        flow->add_object();
      }
      drop_layout(child, nullptr);
    }
    child = next;
  }
}

} // namespace

} // namespace odr::internal::odf

namespace odr::internal {

pugi::xml_document odf::parse_xml(const std::string &text) {
  pugi::xml_document result = xml::parse(text, xml::WhiteSpace::all);
  drop_layout(result, nullptr);
  return result;
}

pugi::xml_document odf::parse_xml(const abstract::File &file) {
  pugi::xml_document result = xml::parse(file, xml::WhiteSpace::all);
  drop_layout(result, nullptr);
  return result;
}

pugi::xml_document odf::parse_xml(const abstract::ReadableFilesystem &files,
                                  const AbsPath &path) {
  pugi::xml_document result = xml::parse(files, path, xml::WhiteSpace::all);
  drop_layout(result, nullptr);
  return result;
}

} // namespace odr::internal
