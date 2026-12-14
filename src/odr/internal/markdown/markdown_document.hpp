#pragma once

#include <odr/internal/common/document.hpp>
#include <odr/internal/markdown/markdown_element_registry.hpp>
#include <odr/internal/markdown/markdown_style.hpp>

#include <iosfwd>
#include <string>
#include <string_view>

namespace odr::internal::markdown {

/// A markdown file as a text document: the whole tree is built up front from
/// the decoded UTF-8 text, which a save copies from wherever no edit reached.
class Document final : public internal::Document {
public:
  explicit Document(std::string_view text);

  [[nodiscard]] bool is_editable() const noexcept override;
  [[nodiscard]] bool is_savable(bool encrypted) const noexcept override;
  /// UTF-8, whatever the source was in.
  void save(std::ostream &out) const override;

  [[nodiscard]] auto &element_registry(this auto &self) {
    return self.m_element_registry;
  }

  [[nodiscard]] const StyleRegistry &style_registry() const;

  /// What a save writes, `ElementRegistry::mark_edited` deciding what is
  /// written anew.
  [[nodiscard]] std::string text() const;

private:
  std::string m_source;
  ElementRegistry m_element_registry;
  StyleRegistry m_style_registry;
};

} // namespace odr::internal::markdown
