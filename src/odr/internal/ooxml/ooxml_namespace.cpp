#include <odr/internal/ooxml/ooxml_namespace.hpp>

#include <odr/internal/abstract/filesystem.hpp>
#include <odr/internal/common/path.hpp>
#include <odr/internal/xml/xml_util.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <pugixml.hpp>

namespace odr::internal {

namespace {

/// Namespace and the prefix the engines spell it with, transitional and strict.
constexpr std::array<std::pair<std::string_view, std::string_view>, 23>
    known_prefixes{{
        {"http://schemas.openxmlformats.org/spreadsheetml/2006/main", ""},
        {"http://purl.oclc.org/ooxml/spreadsheetml/main", ""},
        {"http://schemas.openxmlformats.org/wordprocessingml/2006/main", "w"},
        {"http://purl.oclc.org/ooxml/wordprocessingml/main", "w"},
        {"http://schemas.openxmlformats.org/presentationml/2006/main", "p"},
        {"http://purl.oclc.org/ooxml/presentationml/main", "p"},
        {"http://schemas.openxmlformats.org/drawingml/2006/main", "a"},
        {"http://purl.oclc.org/ooxml/drawingml/main", "a"},
        {"http://schemas.openxmlformats.org/officeDocument/2006/relationships",
         "r"},
        {"http://purl.oclc.org/ooxml/officeDocument/relationships", "r"},
        {"http://schemas.openxmlformats.org/drawingml/2006/spreadsheetDrawing",
         "xdr"},
        {"http://purl.oclc.org/ooxml/drawingml/spreadsheetDrawing", "xdr"},
        {"http://schemas.openxmlformats.org/drawingml/2006/"
         "wordprocessingDrawing",
         "wp"},
        {"http://purl.oclc.org/ooxml/drawingml/wordprocessingDrawing", "wp"},
        {"http://schemas.openxmlformats.org/drawingml/2006/picture", "pic"},
        {"http://purl.oclc.org/ooxml/drawingml/picture", "pic"},
        {"http://schemas.openxmlformats.org/markup-compatibility/2006", "mc"},
        {"http://schemas.microsoft.com/office/word/2010/wordprocessingShape",
         "wps"},
        {"http://schemas.microsoft.com/office/powerpoint/2010/main", "p14"},
        {"http://schemas.microsoft.com/office/spreadsheetml/2009/9/main",
         "x14"},
        {"http://schemas.microsoft.com/office/excel/2006/main", "xm"},
        {"http://schemas.openxmlformats.org/package/2006/relationships", ""},
        {"http://schemas.openxmlformats.org/package/2006/content-types", ""},
    }};

std::optional<std::string_view> known_prefix(const std::string_view uri) {
  const auto it =
      std::ranges::find(known_prefixes, uri,
                        &std::pair<std::string_view, std::string_view>::first);
  if (it == std::end(known_prefixes)) {
    return std::nullopt;
  }
  return it->second;
}

/// The prefix @p attribute declares, empty for the default namespace.
std::optional<std::string_view>
declared_prefix(const pugi::xml_attribute attribute) {
  const std::string_view name = attribute.name();
  if (name == "xmlns") {
    return "";
  }
  if (name.starts_with("xmlns:")) {
    return name.substr(6);
  }
  return std::nullopt;
}

std::string declaration_name(const std::string_view prefix) {
  return prefix.empty() ? "xmlns" : "xmlns:" + std::string(prefix);
}

std::pair<std::string_view, std::string_view>
split_name(const std::string_view name) {
  const std::size_t colon = name.find(':');
  if (colon == std::string_view::npos) {
    return {"", name};
  }
  return {name.substr(0, colon), name.substr(colon + 1)};
}

std::string join_name(const std::string_view prefix,
                      const std::string_view local) {
  return prefix.empty() ? std::string(local)
                        : std::string(prefix) + ":" + std::string(local);
}

/// Whether @p document declares a known namespace under another prefix.
class UnusualPrefix final : public pugi::xml_tree_walker {
public:
  bool found{false};

  bool for_each(pugi::xml_node &node) override {
    found = std::ranges::any_of(
        node.attributes(), [](const pugi::xml_attribute attribute) {
          const std::optional<std::string_view> prefix =
              declared_prefix(attribute);
          return prefix.has_value() &&
                 known_prefix(attribute.value()).value_or(*prefix) != *prefix;
        });
    return !found;
  }
};

class PrefixNormalizer final {
public:
  void visit(const pugi::xml_node node) {
    const std::size_t read_size = m_read.size();
    const std::size_t written_size = m_written.size();

    rename_declarations(node);
    rename(node);
    for (const pugi::xml_node child : node.children()) {
      if (child.type() == pugi::node_element) {
        visit(child);
      }
    }

    m_read.resize(read_size);
    m_written.resize(written_size);
  }

private:
  struct Declaration {
    std::string prefix;
    std::string_view uri;
  };
  using Scope = std::vector<Declaration>;

  Scope m_read;    ///< as the file declares them
  Scope m_written; ///< as they are after the renaming

  static std::optional<std::string_view> find(const Scope &scope,
                                              const std::string_view prefix) {
    for (auto it = scope.rbegin(); it != scope.rend(); ++it) {
      if (it->prefix == prefix) {
        return it->uri;
      }
    }
    return std::nullopt;
  }

  void rename_declarations(const pugi::xml_node node) {
    for (const pugi::xml_attribute attribute : node.attributes()) {
      if (const auto prefix = declared_prefix(attribute); prefix.has_value()) {
        m_read.push_back({std::string(*prefix), attribute.value()});
      }
    }
    for (pugi::xml_attribute attribute : node.attributes()) {
      const auto prefix = declared_prefix(attribute);
      if (!prefix.has_value()) {
        continue;
      }
      const std::string_view uri = attribute.value();
      std::string written(known_prefix(uri).value_or(*prefix));
      if (written != *prefix) {
        const std::string name = declaration_name(written);
        if (node.attribute(name.c_str()) ||
            find(m_read, written).value_or(uri) != uri) {
          written = *prefix;
        } else {
          attribute.set_name(name.c_str());
        }
      }
      m_written.push_back({std::move(written), uri});
    }
  }

  /// The prefix to write for @p prefix on @p node, declared there if need be.
  std::string written_prefix(pugi::xml_node node, const std::string_view prefix,
                             const bool may_be_default) {
    const std::optional<std::string_view> bound = find(m_read, prefix);
    if (!bound.has_value() && !prefix.empty()) {
      return std::string(prefix);
    }
    const std::string_view uri = bound.value_or("");
    std::string_view known = known_prefix(uri).value_or(prefix);
    if (known.empty() && !may_be_default) {
      known = prefix;
    }
    for (const std::string_view candidate : {known, prefix}) {
      if (find(m_written, candidate).value_or("") == uri) {
        return std::string(candidate);
      }
    }
    std::string result(prefix);
    node.append_attribute(declaration_name(result).c_str())
        .set_value(std::string(uri).c_str());
    m_written.push_back({result, uri});
    return result;
  }

  void rename(pugi::xml_node node) {
    const auto [prefix, local] = split_name(node.name());
    const std::string name =
        join_name(written_prefix(node, prefix, true), local);
    if (name != node.name()) {
      node.set_name(name.c_str());
    }

    const bool choice = name == "mc:Choice";
    for (pugi::xml_attribute attribute : node.attributes()) {
      if (declared_prefix(attribute).has_value()) {
        continue;
      }
      const auto [attribute_prefix, attribute_local] =
          split_name(attribute.name());
      if (attribute_prefix.empty()) {
        if (choice && attribute_local == "Requires") {
          rename_list(node, attribute);
        }
        continue;
      }
      const std::string attribute_name = join_name(
          written_prefix(node, attribute_prefix, false), attribute_local);
      if (attribute_name != attribute.name()) {
        attribute.set_name(attribute_name.c_str());
      }
      if (attribute_name.starts_with("mc:")) {
        rename_list(node, attribute);
      }
    }
  }

  /// [ECMA-376] Part 3: the attributes of markup compatibility list prefixes,
  /// or names with one.
  void rename_list(const pugi::xml_node node, pugi::xml_attribute attribute) {
    std::string result;
    std::istringstream tokens(attribute.value());
    for (std::string token; tokens >> token;) {
      const std::size_t colon = token.find(':');
      if (!result.empty()) {
        result += ' ';
      }
      result += written_prefix(node, token.substr(0, colon), false);
      if (colon != std::string::npos) {
        result += token.substr(colon);
      }
    }
    if (result != attribute.value()) {
      attribute.set_value(result.c_str());
    }
  }
};

} // namespace

void ooxml::normalize_prefixes(pugi::xml_document &document) {
  UnusualPrefix unusual;
  document.traverse(unusual);
  if (unusual.found) {
    PrefixNormalizer().visit(document.document_element());
  }
}

pugi::xml_document
ooxml::parse_part(const abstract::ReadableFilesystem &filesystem,
                  const AbsPath &path) {
  pugi::xml_document result = xml::parse(filesystem, path);
  normalize_prefixes(result);
  return result;
}

} // namespace odr::internal
