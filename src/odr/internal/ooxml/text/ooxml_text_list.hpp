#pragma once

#include <odr/definitions.hpp>

#include <odr/internal/common/list_numbering.hpp>

#include <optional>
#include <string>
#include <unordered_map>

#include <pugixml.hpp>

namespace odr::internal::ooxml::text {
class ElementRegistry;

/// The paragraph's Word-compatible numbering level (0–8).
std::uint32_t list_level(pugi::xml_node paragraph);
/// The `w:numId` of the paragraph's own `w:numPr`.
std::string list_num_id(pugi::xml_node paragraph);
/// Indexed list definitions from `word/numbering.xml`.
class NumberingRegistry final {
public:
  NumberingRegistry() = default;
  NumberingRegistry(pugi::xml_node numbering_root, pugi::xml_node styles_root);

  /// The definition `num_id` gives `level` (counted from 0), already resolved
  /// through the abstract numbering and any `w:lvl` override; its start is
  /// the abstract one, as `start_override` applies only once.
  [[nodiscard]] ListLevel level(const std::string &num_id,
                                std::uint32_t level) const;
  /// Whether a `w:num` of @p num_id is defined.
  [[nodiscard]] bool has(const std::string &num_id) const;
  /// Whether @p a and @p b are one `w:numId` or two of one `w:abstractNum`,
  /// which Word shows as one list.
  [[nodiscard]] bool shares_numbering(const std::string &a,
                                      const std::string &b) const;
  /// The `w:abstractNum` @p num_id numbers after, through a style link.
  [[nodiscard]] pugi::xml_node
  abstract_numbering(const std::string &num_id) const;
  /// The name of the counters @p num_id counts with: those of its
  /// `w:abstractNum`, through a style link, which every `w:numId` of it
  /// shares.
  [[nodiscard]] std::string counter(const std::string &num_id) const;
  /// The number @p num_id starts @p level again at where it is first used,
  /// its `w:startOverride`; none where it counts on.
  [[nodiscard]] std::optional<std::uint32_t>
  start_override(const std::string &num_id, std::uint32_t level) const;

private:
  std::unordered_map<std::string, pugi::xml_node> m_abstract_numbering;
  std::unordered_map<std::string, pugi::xml_node> m_numbering;
  std::unordered_map<std::string, std::string> m_style_numbering;

  [[nodiscard]] pugi::xml_node abstract_numbering_(const std::string &num_id,
                                                   std::uint32_t depth) const;
};

/// Whether @p paragraph, a list item, goes on in the list that @p first
/// opened: one on the first level opens its own where its numbering is
/// another.
bool continues_list(const NumberingRegistry &numbering, pugi::xml_node first,
                    pugi::xml_node paragraph);

/// Stamps every list and item, in document order — which is what the counters
/// need.
void resolve_list_numbering(ElementRegistry &registry,
                            const NumberingRegistry &numbering,
                            ElementIdentifier root_id);

} // namespace odr::internal::ooxml::text
